#include "ModularFilePage.h"

#ifdef MODULAR_INSTRUMENT

#include "../audio/ModularAudio.h"
#include "../storage/LoopStore.h"
#include "ModuleAudioFiles.h"
#include "../pool/PoolSession.h"
#include "../storage/PlatformFileIo.h"
#include "core/interface.h"
#include "core/interfacePopups.h"
#include "core/songTimer.h"
#include "display.h"
#include "fileBrowser/GlobalFileBrowser.h"
#include "fileManager/FileManagerModule.h"

#include <cstdio>
#include <cstring>

namespace modular::pages
{

ModularFilePage filePage;

namespace
{
using storage::StoreResult;

ModularFilePage* PE = &filePage;

void openBrowser(bool save);
void performPending();

// "/ModularProjects/Jams/My Song" -> "Jams/My Song": the project path below /ModularProjects, at any depth.
bool projectNameFromPath(const std::string& fullPath, char* name, size_t size)
{
    std::string p = fullPath;
    while (!p.empty() && p.front() == '/')
    {
        p.erase(p.begin());
    }
    while (!p.empty() && p.back() == '/')
    {
        p.pop_back();
    }
    const std::string root = std::string(storage::kProjectsDir) + "/";
    if (p.compare(0, root.size(), root) != 0)
    {
        return false;
    }
    std::snprintf(name, size, "%s", p.c_str() + root.size());
    return storage::ProjectStore::validName(name);
}

// The patch was replaced by Open or New: the engine follows it and the patcher forgets its selection.
void patchReplaced(bool engineSynced = false)
{
    if (!engineSynced)
    {
        audio::sync(patch());
    }
    patcher.notifyPatchReplaced();
}

char loopsProjectDir[96];
const char* projectDirOf(const char* name)
{
    std::snprintf(loopsProjectDir, sizeof(loopsProjectDir), "%s/%s", storage::kProjectsDir, name);
    return loopsProjectDir;
}

void failed(const char* what, StoreResult r)
{
    const char* why = r == StoreResult::kBadFile    ? "The file is not a valid Modular project."
                      : r == StoreResult::kNotFound ? "The project was not found."
                      : r == StoreResult::kBadName  ? "Invalid project name."
                                                    : "SD card error.";
    mtPopups.show(1, what, why);
}

bool save(const char* name)
{
    const StoreResult r = store().saveProject(name);
    if (r != StoreResult::kOk)
    {
        failed("Could not save the project.", r);
        return false;
    }
    if (!pool::saveProjectPool(name))
    {
        mtPopups.show(1, "The sample pool was not saved.", "SD card error.");
    }
    if (!storage::saveLoops(storage::platformFileIo(), loopHost(), patch(), projectDirOf(name)))
    {
        mtPopups.show(1, "The loops were not saved.", "SD card error.");
    }
    return true;
}

void doNew()
{
    store().newProject();
    pool::resetPool();
    patchReplaced();
    PE->showDefaultScreen();
}

void doOpen(const char* name)
{
    const StoreResult r = store().loadProject(name);
    if (r != StoreResult::kOk)
    {
        failed("Could not open the project.", r);
    }
    else
    {
        if (!pool::loadProjectPool(name))
        {
            mtPopups.show(1, "The sample pool was not loaded.", "SD card error or busy.");
        }
        // the loops are restored while the engine follows the patch (loadLoops syncs it)
        const bool loopsOk = storage::loadLoops(storage::platformFileIo(), loopHost(), patch(), projectDirOf(name));
        patchReplaced(true);
        if (!loopsOk)
        {
            mtPopups.show(1, "A loop was not loaded.", "SD card error.");
        }
    }
    PE->showDefaultScreen();
}

void performPending()
{
    const ModularFilePage::Pending p = PE->pending;
    PE->pending = ModularFilePage::Pending::kNone;
    if (p == ModularFilePage::Pending::kNew)
    {
        doNew();
    }
    else if (p == ModularFilePage::Pending::kOpen)
    {
        doOpen(PE->pendingName);
    }
}

// ---- save changes? window (New / Open with unsaved changes)
void functSaveChangesCancel()
{
    const bool wasOpen = PE->pending == ModularFilePage::Pending::kOpen;
    PE->pending = ModularFilePage::Pending::kNone;
    PE->ip->unblockAllInputs();
    mtPopups.hideInfoPopup();
    PE->setDefaultScreenFunct();
    PE->showDefaultScreen();
    if (wasOpen)
    {
        openBrowser(false);
    }
}

void functSaveChangesDontSave()
{
    PE->ip->unblockAllInputs();
    mtPopups.hideInfoPopup();
    PE->setDefaultScreenFunct();
    PE->showDefaultScreen();
    performPending();
}

void functSaveChangesSave()
{
    PE->ip->unblockAllInputs();
    mtPopups.hideInfoPopup();
    PE->setDefaultScreenFunct();
    PE->showDefaultScreen();
    if (store().hasName())
    {
        char name[storage::kMaxProjectPath + 1];
        std::snprintf(name, sizeof(name), "%s", store().currentName());
        if (save(name))
        {
            performPending();
        }
        else
        {
            PE->pending = ModularFilePage::Pending::kNone;
        }
    }
    else
    {
        openBrowser(true); // untitled: name it first; the pending action runs after the save
    }
}

void askSaveChanges(ModularFilePage::Pending action)
{
    PE->pending = action;
    PE->ip->blockAllInputsExceptScreenButtons();
    PE->ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    PE->ip->setButtonObj(interfaceButton5, buttonPress, functSaveChangesCancel);
    PE->ip->setButtonObj(interfaceButton6, buttonPress, functSaveChangesDontSave);
    PE->ip->setButtonObj(interfaceButton7, buttonPress, functSaveChangesSave);
    PE->showSaveLastWindow();
}

// ---- buttons
void functNewProject()
{
    if (store().modified())
    {
        askSaveChanges(ModularFilePage::Pending::kNew);
        return;
    }
    doNew();
}

void functOpenProject() { openBrowser(false); }

void functSaveProject()
{
    if (!store().hasName())
    {
        openBrowser(true);
        return;
    }
    char name[storage::kMaxProjectPath + 1];
    std::snprintf(name, sizeof(name), "%s", store().currentName());
    if (save(name))
    {
        PE->showDefaultScreen();
    }
}

void functSaveAsProject() { openBrowser(true); }

void functOpenFileManager()
{
    mtInterface.deactivateModule(&filePage);
    mtInterface.activateModule(&fileManagerModule, 0);
}


void openOrAsk(const char* name)
{
    std::snprintf(PE->pendingName, sizeof(PE->pendingName), "%s", name);
    if (store().modified())
    {
        askSaveChanges(ModularFilePage::Pending::kOpen);
        return;
    }
    PE->pending = ModularFilePage::Pending::kOpen;
    performPending();
}

void openBrowser(bool saveAs)
{
    storage::platformFileIo().makeDir(storage::kProjectsDir, false);

    GlobalFileBrowserConfig cfg;
    cfg.returnModule = PE;
    cfg.returnModuleOptions = 0;
    cfg.packageMarkerFile = storage::kPatchFileName;
    cfg.initialDirectory = std::string("/") + storage::kProjectsDir;
    cfg.contextKey = "modular_projects";

    // Only projects directly inside /ModularProjects can be deleted, and never the open one.
    cfg.canDelete = [](const std::string& fullPath, bool, bool isPackage, std::string& deny) -> bool
    {
        char name[storage::kMaxProjectPath + 1];
        if (!isPackage || !projectNameFromPath(fullPath, name, sizeof(name)))
        {
            deny = "Only Modular projects can be deleted here.";
            return false;
        }
        if (std::strcmp(name, store().currentName()) == 0)
        {
            deny = "You cannot delete active project.";
            return false;
        }
        return true;
    };
    cfg.onDelete = [](const std::string& fullPath, bool, bool) -> bool
    {
        char name[storage::kMaxProjectPath + 1];
        return projectNameFromPath(fullPath, name, sizeof(name)) &&
               store().deleteProject(name) == StoreResult::kOk;
    };

    if (!saveAs)
    {
        cfg.mode = GlobalFileBrowserConfig::Mode::kLoadFolderPackage;
        cfg.title = "Open Project";
        cfg.confirmButtonLabel = "Open";
        store().loadRecent();
        if (store().recentCount() > 0)
        {
            cfg.secondaryListTitle = "Recent";
            for (int i = 0; i < store().recentCount(); ++i)
            {
                cfg.secondaryListItems.emplace_back(store().recentName(i));
            }
            cfg.onSecondaryConfirm = [](int, const std::string& item) { openOrAsk(item.c_str()); };
        }
        cfg.onConfirm = [](const std::string& fullPath)
        {
            char name[storage::kMaxProjectPath + 1];
            if (!projectNameFromPath(fullPath, name, sizeof(name)))
            {
                mtPopups.show(1, "Modular projects must be inside", "the ModularProjects folder.");
                return;
            }
            openOrAsk(name);
        };
    }
    else
    {
        cfg.mode = GlobalFileBrowserConfig::Mode::kSaveFolderPackage;
        cfg.title = "Save Project As";
        cfg.defaultFileName = store().hasName() ? store().currentLeaf() : "New Project";
        if (store().hasName() && std::strchr(store().currentName(), '/') != nullptr)
        {
            // Start in the folder the project came from.
            std::string dir = std::string("/") + storage::kProjectsDir + "/" + store().currentName();
            dir.erase(dir.rfind('/'));
            cfg.initialDirectory = dir;
        }
        cfg.maxNameLength = storage::kMaxProjectName; // the folder's own name; the browser lets you create folders and save inside them
        cfg.onConfirm = [](const std::string& fullPath)
        {
            char name[storage::kMaxProjectPath + 1];
            if (!projectNameFromPath(fullPath, name, sizeof(name)))
            {
                PE->pending = ModularFilePage::Pending::kNone;
                mtPopups.show(1, "Modular projects must be saved inside", "the ModularProjects folder.");
                return;
            }
            if (save(name))
            {
                performPending(); // a New or Open that was waiting for this save
            }
            else
            {
                PE->pending = ModularFilePage::Pending::kNone;
            }
        };
        cfg.onCancel = []() { PE->pending = ModularFilePage::Pending::kNone; };
    }
    openGlobalFileBrowser(cfg);
}
} // namespace

void ModularFilePage::initDisplayControls()
{
    strControlProperties prop2;
    for (uint8_t i = 0; i < 8; i++)
    {
        prop2.value = 1;
        prop2.colors = display.getTheme().activeButtonLabelsColors;
        prop2.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        prop2.x = (800 / 8) * i + (800 / 16);
        prop2.w = 800 / 8 - 6;
        prop2.y = 424;
        prop2.h = 55;
        label[i] = display.createControl<cLabel>(&prop2);
    }

    prop2.text = nullptr;
    prop2.colors = nullptr;
    prop2.value = 255;
    prop2.style = controlStyleNoTransparency | controlStyleShow;
    prop2.x = 0;
    prop2.w = 800;
    prop2.y = 425;
    prop2.h = 54;
    bgLabel = display.createControl<cBgLabel>(&prop2);

    strControlProperties prop8;
    prop8.value = 0;
    prop8.data = nullptr;
    prop8.text = nullptr;
    prop8.colors = display.getTheme().blankSpaceCoverLabelColors;
    prop8.style = controlStyleBackground |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    prop8.x = 1;
    prop8.w = 800 - 2;
    prop8.y = 29;
    prop8.h = 394;
    blankSpaceCover = display.createControl<cLabel>(&prop8);
}

void ModularFilePage::showDefaultScreen()
{
    titleBar->show(true);
    titleBar->setTitle("File");
    std::snprintf(titleName, sizeof(titleName), "%s", store().hasName() ? store().currentLeaf() : "New Project");
    titleBar->showRightLabel(true);
    titleBar->setRightLabel(titleName);

    // Same labels as the Tracker CE File page; Import Mod and Export do not exist here.
    static const char* const text[8] = { "New", "Open", "", "Save", "Save As", "", "", "File" };
    static const char* const text2[8] = { "Project", "", "", "", "", "", "", "Manager" };
    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], 0);
        display.setControlText(label[i], text[i]);
        display.setControlText2(label[i], text2[i]);
        display.setControlColors(label[i], display.getTheme().activeButtonLabelsColors);
        display.setControlStyle(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }
    display.setControlValue(label[0], 1);
    display.setControlValue(label[7], 1);
    display.refreshControl(label[0]);
    display.refreshControl(label[7]);

    display.setControlValue(bgLabel, 255);
    display.refreshControl(bgLabel);

    mtPopups.hideInfoPopup();

    display.setControlShow(blankSpaceCover);
    display.refreshControl(blankSpaceCover);
    display.synchronizeRefresh();
}

void ModularFilePage::showSaveLastWindow()
{
    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], 0);
        display.setControlText(label[i], "");
        display.setControlText2(label[i], "");
    }
    display.setControlText(label[5], "Cancel");
    display.setControlText(label[6], "Don't Save");
    display.setControlText(label[7], "Save");
    for (uint8_t i = 5; i < 8; i++)
    {
        display.setControlColors(label[i], display.getTheme().highlightedButtonLabelsColors);
        display.setAddControlStyle(label[i], controlStyleBackground);
    }

    std::snprintf(currentInfo, sizeof(currentInfo), "\"%s\"?", store().hasName() ? store().currentLeaf() : "New Project");
    mtPopups.showInfoPopup("Do you want to save the changes to ", currentInfo);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }
    display.setControlValue(bgLabel, 255);
    display.refreshControl(bgLabel);
    display.synchronizeRefresh();
}

void ModularFilePage::setDefaultScreenFunct()
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    ip->clearAllPots();
    registerPageSwitchButtons(this);
    ip->setButtonObj(interfaceButton0, buttonPress, functNewProject);
    ip->setButtonObj(interfaceButton1, buttonPress, functOpenProject);
    ip->setButtonObj(interfaceButton3, buttonPress, functSaveProject);
    ip->setButtonObj(interfaceButton4, buttonPress, functSaveAsProject);
    ip->setButtonObj(interfaceButton7, buttonPress, functOpenFileManager);
}

void ModularFilePage::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    songTimer.hide();
    ensureWorkspaceRestored();
    showDefaultScreen();
    setDefaultScreenFunct();
}

void ModularFilePage::stop()
{
    moduleRefresh = 0;
    unregisterPageSwitchOwner(this);
    mtPopups.hideInfoPopup();
    if (storage::cardInserted())
    {
        store().autosaveWorkspace();
    }
}

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
