#include "PatcherPage.h"
#include <type_traits>

#ifdef MODULAR_INSTRUMENT

#include "../audio/ModularAudio.h"
#include "../storage/PageFile.h"
#include "../storage/PlatformFileIo.h"
#include "../ui/PatcherGridControl.h"
#include "ModuleAudioFiles.h"
#include "ModularPages.h"
#include "core/interface.h"
#include "core/interfacePopups.h"
#include "fileBrowser/GlobalFileBrowser.h"
#include "core/songTimer.h"
#include "mtConfig.h"
#include "mtPadsBacklight.h"
#include "mtSequencer.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <new>
#include <string>

namespace modular::pages
{

PatcherPage patcher;

// The list control indexes its rows by absolute position, so every row of the parameter / chooser list
// needs text. With 40+ modules in the chooser that is several KB, which fast RAM (DTC) cannot spare; the
// buffers are plain text read only while composing the screen, so they live in external RAM. They are
// not initialised by the loader (noinit): start() sets the pointers and refresh() writes every row that
// is shown before the control reads it.
#if defined(__arm__)
#define MODULAR_ROWS_RAM __attribute__((section(".noinit.$EXTERNAL_RAM")))
#else
#define MODULAR_ROWS_RAM
#endif
namespace
{
struct RowStore
{
    char* paramPtr[ui::kMaxPaneRows];
    char* valuePtr[ui::kMaxPaneRows];
    char paramBuf[ui::kMaxPaneRows][24];
    char valueBuf[ui::kMaxPaneRows][24];
};
MODULAR_ROWS_RAM RowStore gRows;
// Copy / Paste buffer (about 8 KB), also in external RAM; start() empties it once after boot.
MODULAR_ROWS_RAM ui::PatcherClipboard gClipboard;
// Anything placed in the external-RAM noinit section must be trivially constructible, otherwise a static
// constructor writes to external RAM before it is usable and the firmware does not boot.
static_assert(std::is_trivially_default_constructible<RowStore>::value, "RowStore must not have a constructor");
static_assert(std::is_trivially_default_constructible<ui::PatcherClipboard>::value,
              "PatcherClipboard must not have a constructor");
bool gClipboardReady = false;
// Page being exported / imported (its own buffer: Copy's clipboard stays as it was).
MODULAR_ROWS_RAM ui::PatcherClipboard gPageFile;
static_assert(std::is_trivially_default_constructible<ui::PatcherClipboard>::value, "gPageFile must not have a constructor");
} // namespace

PatcherPage::PatcherPage()
  : session(patch())
{
}

// ---------------------------------------------------------------------------- input handlers

static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    (void)velo;
    if (state == buttonPress)
    {
        patcher.onPad(pad);
    }
    else if (state == buttonRelease)
    {
        patcher.onPadRelease(pad);
    }
}

static void functSoftKey(uint8_t button)
{
    patcher.onSoftKey(static_cast<uint8_t>(button - interfaceButton0));
}

// The page button reports both states through one binding (a button holds a single handler).
static void functPageButton(uint8_t button, uint8_t state)
{
    const uint8_t index = static_cast<uint8_t>(button - interfaceButton0);
    if (state == buttonPress)
    {
        patcher.onSoftKey(index);
    }
    else if (state == buttonRelease)
    {
        patcher.onSoftKeyRelease(index);
    }
}

// Shift is the fine key: held while turning the knob it makes large-range steps a tenth the size.
static void functShift(uint8_t, uint8_t state)
{
    if (state == buttonPress)
    {
        patcher.onFine(true);
    }
    else if (state == buttonRelease)
    {
        patcher.onFine(false);
    }
}

static void functUp(uint8_t) { patcher.onArrow(ui::Arrow::kUp); }
static void functDown(uint8_t) { patcher.onArrow(ui::Arrow::kDown); }
static void functLeft(uint8_t) { patcher.onArrow(ui::Arrow::kLeft); }
static void functRight(uint8_t) { patcher.onArrow(ui::Arrow::kRight); }
static void functEncoder(int16_t value) { patcher.onEncoder(value); }
static void functDelete(uint8_t) { patcher.onDelete(); }
static void functCopy(uint8_t) { patcher.onCopy(); }
static void functRec(uint8_t) { patcher.onToggleInteraction(); }
static void functInsert(uint8_t) { patcher.onInsert(); }
// Play starts and stops the Tracker transport, which drives the pattern sequencer (Pattern Notes modules).
static void functPlay(uint8_t)
{
    if (sequencer.getSeqState() == Sequencer::SEQ_STATE_STOP)
    {
        sequencer.playPattern();
    }
    else
    {
        sequencer.stop();
    }
}

// A UI Button module is "pressed" while its pad is held, and only in Interaction mode (Record key). The press
// also selects the block, as for any other module. Momentary: the output is high until the pad is released;
// Latched (a module option): each press toggles the output. Edit mode never presses.
static uint8_t sButtonPad = 0xFF;
static model::ModuleId sButtonModule = model::kInvalidModuleId;

void PatcherPage::onPad(uint8_t pad)
{
    session.padPressed(pad);
    const model::ModuleId id = session.selectedModule();
    if (interaction && id != model::kInvalidModuleId && session.holding())
    {
        const model::ModuleRecord* rec = patch().findModule(id);
        if (rec != nullptr && rec->type.typeId == 0x59) // UI Button
        {
            sButtonPad = pad;
            sButtonModule = id;
            audio::uiButton(id, true);
        }
    }
}

void PatcherPage::onPadRelease(uint8_t pad)
{
    session.padReleased(pad);
    if (pad == sButtonPad && sButtonModule != model::kInvalidModuleId)
    {
        audio::uiButton(sButtonModule, false);
        sButtonPad = 0xFF;
        sButtonModule = model::kInvalidModuleId;
    }
}
void PatcherPage::releaseUiButton()
{
    if (sButtonModule != model::kInvalidModuleId)
    {
        audio::uiButton(sButtonModule, false);
    }
    sButtonPad = 0xFF;
    sButtonModule = model::kInvalidModuleId;
}

void PatcherPage::showMode()
{
    titleBar->setTitle(interaction ? "Patcher - Interact" : "Patcher");
    titleBar->setTitleAccent(interaction);
}

// Record toggles Edit / Interaction mode.
void PatcherPage::onToggleInteraction()
{
    interaction = !interaction;
    if (!interaction)
    {
        releaseUiButton();
    }
    showMode();
}

void PatcherPage::onSoftKey(uint8_t index)
{
    if ((index == 5 || index == 6) && session.mode() == ui::Mode::kBrowse && session.pageSelecting())
    {
        if (index == 5)
        {
            exportPageFile();
        }
        else
        {
            importPageFile();
        }
        return;
    }
    if (index == 5 && session.mode() == ui::Mode::kBrowse && !session.pageSelecting() && session.exportKind() != ui::PatcherSession::kExportNone)
    {
        exportModuleAudio(session.selectedModule(), session.exportKind() == ui::PatcherSession::kExportSample, &patcher);
        return;
    }
    session.softKey(index);
}

// ---------------------------------------------------------------------------- page files

namespace
{
const char* relativePath(const std::string& fullPath)
{
    return (!fullPath.empty() && fullPath[0] == '/') ? fullPath.c_str() + 1 : fullPath.c_str();
}

void openPageBrowser(bool save, const char* defaultName, std::function<void(const std::string&)> onConfirm)
{
    storage::platformFileIo().makeDir(storage::kPagesDir, false);
    GlobalFileBrowserConfig cfg;
    cfg.mode = save ? GlobalFileBrowserConfig::Mode::kSaveGenericFile : GlobalFileBrowserConfig::Mode::kLoadGenericFile;
    cfg.title = save ? "Export Page" : "Import Page";
    cfg.initialDirectory = std::string("/") + storage::kPagesDir;
    cfg.defaultFileName = defaultName;
    cfg.extensionFilter = storage::kPageExtension;
    cfg.contextKey = "modular_pages";
    cfg.maxNameLength = 16;
    cfg.returnModule = &patcher;
    cfg.returnModuleOptions = 0;
    cfg.onConfirm = std::move(onConfirm);
    openGlobalFileBrowser(cfg);
}
} // namespace

void PatcherPage::exportPageFile()
{
    if (!storage::cardInserted())
    {
        mtPopups.show(1, "No SD card.", "");
        return;
    }
    if (!session.exportPage(&gPageFile))
    {
        return; // the session says why (empty page)
    }
    char name[20];
    const char* pageName = patch().pageName(session.page());
    std::snprintf(name, sizeof(name), "%s", pageName[0] != '\0' ? pageName : "Page");
    openPageBrowser(true, name, [](const std::string& fullPath)
    {
        uint8_t* buf = new (std::nothrow) uint8_t[storage::kMaxPageFileBytes];
        bool ok = false;
        if (buf != nullptr)
        {
            const size_t n = storage::serializePage(gPageFile, buf, storage::kMaxPageFileBytes);
            ok = n != 0 && storage::platformFileIo().writeAll(relativePath(fullPath), buf, n);
            delete[] buf;
        }
        if (!ok)
        {
            mtPopups.show(1, "Could not export the page.", "SD card error.");
        }
    });
}

void PatcherPage::applyImportedPage() { session.importPage(gPageFile); }

void PatcherPage::importPageFile()
{
    if (!storage::cardInserted())
    {
        mtPopups.show(1, "No SD card.", "");
        return;
    }
    if (session.pageHasModules(session.page()))
    {
        session.importPage(gPageFile); // not empty: the session refuses and says so (gPageFile is not read)
        return;
    }
    openPageBrowser(false, "", [](const std::string& fullPath)
    {
        uint8_t* buf = new (std::nothrow) uint8_t[storage::kMaxPageFileBytes];
        size_t n = 0;
        bool read = false;
        if (buf != nullptr)
        {
            read = storage::platformFileIo().readAll(relativePath(fullPath), buf, storage::kMaxPageFileBytes, &n);
        }
        if (!read || storage::deserializePage(buf, n, &gPageFile) != storage::PageFileResult::kOk)
        {
            mtPopups.show(1, "Not a valid page file.", "");
        }
        else
        {
            patcher.applyImportedPage();
        }
        delete[] buf;
    });
}
void PatcherPage::onSoftKeyRelease(uint8_t index) { session.softKeyReleased(index); }
void PatcherPage::onFine(bool fine) { session.setFine(fine); }
void PatcherPage::onArrow(ui::Arrow direction) { session.arrow(direction); }
void PatcherPage::onEncoder(int16_t delta) { session.encoder(delta); }
// Delete restores the focused value's default (Tracker convention); with a module's pad held it deletes the
// module, and with the page button held it asks to clear the page.
void PatcherPage::onDelete() { session.deleteKey(!interaction); }
// Copy copies the selected module (the page with the page button held); Shift + Copy pastes (as in the Pattern editor).
void PatcherPage::onInsert() { session.insertKey(); }

void PatcherPage::onCopy()
{
    if (session.fine())
    {
        session.pasteKey();
    }
    else
    {
        session.copyKey();
    }
}

// ------------------------------------------------------------------------------------ module

void PatcherPage::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    if (!gClipboardReady)
    {
        gClipboard.kind = ui::PatcherClipboard::kEmpty;
        gClipboardReady = true;
    }
    session.setClipboard(&gClipboard);
    songTimer.hide();
    ensureWorkspaceRestored();
    if (resetPending)
    {
        resetPending = false;
        session.resetForNewPatch();
    }

    titleBar->show(true);
    showMode();
    titleBar->showRightLabel(true);

    registerPageSwitchButtons(this);
    for (uint8_t i = 0; i < 8; ++i)
    {
        ip->setButtonObj(static_cast<uint8_t>(interfaceButton0 + i), buttonPress, functSoftKey);
    }
    ip->setButtonObj(interfaceButton7, functPageButton); // the page button is held: press and release
    ip->setButtonObj(interfaceButtonShift, functShift);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functDelete);
    ip->setButtonObj(interfaceButtonCopy, buttonPress, functCopy);
    ip->setButtonObj(interfaceButtonRec, buttonPress, functRec);
    ip->setButtonObj(interfaceButtonInsert, buttonPress, functInsert);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    ip->setPotObj(interfacePot0, functEncoder);
    ip->setPadsGlobal(functPads);

    shownRevision = 0; // force the first refresh
    refresh();
}

void PatcherPage::stop()
{
    moduleRefresh = 0;
    if (storage::cardInserted())
    {
        store().autosaveWorkspace(); // working copy; a failure is not fatal
    }
    ip->clearButton(interfaceButtonDelete);
    ip->clearButton(interfaceButtonCopy);
    ip->clearButton(interfaceButtonRec);
    ip->clearButton(interfaceButtonInsert);
    ip->clearButton(interfaceButtonPlay);
    releaseUiButton();
    titleBar->setTitleAccent(false);
    unregisterPageSwitchOwner(this);
    padsBacklight.clearGlobalPads(1, 1, 1);
}

void PatcherPage::update()
{
    if (session.revision() != shownRevision)
    {
        refresh();
    }
}

void PatcherPage::initDisplayControls()
{
    strControlProperties prop{};

    strControlProperties labelProp{};
    labelProp.colors = display.getTheme().activeLabelsColors;
    labelProp.w = 800 / 8 - 6;
    labelProp.y = 424;
    labelProp.h = 55;
    for (uint8_t i = 0; i < 8; ++i)
    {
        labelProp.x = (800 / 8) * i + (800 / 16);
        labelProp.text = "";
        labelProp.style = controlStyleShow | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        softLabel[i] = display.createControl<cLabel>(&labelProp);
        labelShown[i][0] = '\x01'; // never equal to a label: the first refresh sets it
        labelShown[i][1] = '\0';
    }

    // Controls are drawn in reverse creation order, so the strip is created AFTER the labels to sit
    // underneath them (as the Tracker pages do).
    prop.value = 255;
    prop.style = controlStyleNoTransparency | controlStyleShow;
    prop.x = 0;
    prop.w = 800;
    prop.y = 425;
    prop.h = 54;
    bgLabel = display.createControl<cBgLabel>(&prop);
    display.setControlShow(bgLabel);
    display.refreshControl(bgLabel);

    strControlProperties gridProp{};
    gridProp.style = controlStyleShow;
    gridProp.data = &session;
    grid = display.createControl<cPatcherGrid>(&gridProp);

    list.valueEditActive = 0;
    list.start = -1;
    list.length = 0;
    list.linesCount = kVisibleRows;
    for (uint8_t i = 0; i < kMaxRows; ++i)
    {
        gRows.paramPtr[i] = gRows.paramBuf[i];
        gRows.valuePtr[i] = gRows.valueBuf[i];
    }
    list.params = gRows.paramPtr;
    list.values = gRows.valuePtr;

    strControlProperties listProp{};
    listProp.style = controlStyleShow | controlStyleBackground | controlStyleFont1 |
                     (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    listProp.x = 16;
    listProp.y = 226;
    listProp.w = 480;
    listProp.h = 6 * 27 + 8;
    listProp.data = &list;
    pane = display.createControl<cParamValueList>(&listProp);

    strControlProperties titleProp{};
    titleProp.colors = display.getTheme().activeLabelsColors;
    titleProp.w = 270;
    titleProp.h = 24;
    titleProp.style = controlStyleShow | controlStyleFont3;
    titleProp.x = 516;
    titleProp.y = 240;
    titleProp.text = "";
    paneTitle = display.createControl<cLabel>(&titleProp);

    strControlProperties textProp{};
    textProp.style = controlStyleShow | controlStyleFont5;
    textProp.colors = display.getTheme().configItemEditorTextLabelColors;
    textProp.value = 3;
    textProp.x = 516;
    textProp.y = 262;
    textProp.w = 270;
    textProp.h = 150;
    statusBox = display.createControl<cTextBox>(&textProp);
}

void PatcherPage::destroyDisplayControls()
{
    // Controls are destroyed in bulk by Interface::deactivateModule.
    bgLabel = grid = pane = paneTitle = statusBox = -1;
    for (hControl& h : softLabel)
    {
        h = -1;
    }
}

void PatcherPage::refresh()
{
    shownRevision = session.revision();
    audio::sync(patch()); // engine follows every edit (cheap; the UI thread publishes a snapshot)

    // Parameter / chooser list.
    uint8_t rows = session.paneRowCount();
    if (rows > kMaxRows)
    {
        rows = kMaxRows;
    }
    for (uint8_t r = 0; r < rows; ++r)
    {
        session.paneRow(r, gRows.paramBuf[r], sizeof(gRows.paramBuf[r]), gRows.valueBuf[r], sizeof(gRows.valueBuf[r]));
    }
    int8_t cursor = session.paneCursor();
    list.length = rows;
    list.start = (rows == 0 || cursor < 0) ? -1 : (cursor >= rows ? rows - 1 : cursor);
    display.setControlData(pane, &list);
    display.refreshControl(pane);

    display.refreshControl(grid);

    display.setControlText(paneTitle, session.paneTitle());
    display.refreshControl(paneTitle);
    display.setControlText(statusBox, session.statusLine());
    display.refreshControl(statusBox);

    for (uint8_t i = 0; i < 8; ++i)
    {
        const char* text = session.softKeyLabel(i);
        if (strcmp(text, labelShown[i]) != 0)
        {
            snprintf(labelShown[i], sizeof(labelShown[i]), "%s", text);
            display.setControlText(softLabel[i], text);
            display.refreshControl(softLabel[i]);
        }
    }

    snprintf(pageText, sizeof(pageText), "Page %u/%u", static_cast<unsigned>(session.page() + 1),
             static_cast<unsigned>(model::kMaxPages));
    titleBar->setRightLabel(pageText);

    applyPadLeds();
}

// D-020: blocks slightly brighter than empty pads, the selected module's blocks brighter, the
// focused block brightest. No blinking.
void PatcherPage::applyPadLeds()
{
    for (uint8_t pad = 0; pad < ui::kPadCount; ++pad)
    {
        switch (session.padLevel(pad))
        {
            case 0: padsBacklight.setBackLayer(0, 0, pad); break;
            case 1: padsBacklight.setBackLayer(1, mtConfig.values.padsLightBackDim, pad); break;
            case 2: padsBacklight.setBackLayer(1, mtConfig.values.padsLightBack, pad); break;
            default: padsBacklight.setBackLayer(1, mtConfig.values.padsLightFront, pad); break;
        }
    }
}

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
