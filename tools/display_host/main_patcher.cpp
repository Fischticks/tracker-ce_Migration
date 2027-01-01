// Host render of the Patcher page through the firmware's real display stack.
// Usage: patcher <output-directory>
// Drives PatcherSession with pad / soft-key / arrow / encoder events, builds the same controls the
// firmware PatcherPage builds (cPatcherGrid, cParamValueList, soft-key labels, status text), renders
// the display lists with the software rasteriser and writes PNGs. Also checks frame budgets.
// NOTE: the control layout below mirrors PatcherPage::initDisplayControls (core/modular/pages).
#include "DisplayList.h"
#include "HostDisplayDriver.h"
#include "HostTimer.h"
#include "PatcherGridControl.h"
#include "PatcherSession.h"
#include "Rasterizer.h"
#include "commonControls.h"
#include "display.h"
#include "paramValueList.h"
#include <cstdio>
#include <cstring>
#include <string>

using namespace modular;
using namespace modular::model;
using namespace modular::ui;

static HostDisplayDriver driver;
static HostTimer timer;
static Rasterizer* raster;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static uint8_t pad(int col, int row) { return static_cast<uint8_t>(row * 12 + col); }

struct PageView
{
    PatcherSession* session = nullptr;
    hControl bg, labels[8], grid, pane, paneTitle, statusBox;
    strParamValueList list{};
    char* pp[16];
    char* vp[16];
    char pb[16][24], vb[16][24];
    hControl createAll(PatcherSession* s)
    {
        session = s;
        strControlProperties lp{};
        lp.colors = display.getTheme().activeLabelsColors;
        lp.w = 800 / 8 - 6; lp.y = 424; lp.h = 55;
        for (int i = 0; i < 8; ++i)
        {
            lp.x = (800 / 8) * i + (800 / 16);
            lp.text = "";
            lp.style = controlStyleShow | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
            labels[i] = display.createControl<cLabel>(&lp);
        }
        strControlProperties prop{};
        prop.value = 255;
        prop.style = controlStyleNoTransparency | controlStyleShow;
        prop.x = 0; prop.w = 800; prop.y = 425; prop.h = 54;
        bg = display.createControl<cBgLabel>(&prop);
        display.setControlShow(bg);
        display.refreshControl(bg);
        strControlProperties gp{};
        gp.style = controlStyleShow;
        gp.data = s;
        grid = display.createControl<cPatcherGrid>(&gp);
        list.valueEditActive = 0; list.start = -1; list.length = 0; list.linesCount = 6;
        for (int i = 0; i < 16; ++i) { pp[i] = pb[i]; vp[i] = vb[i]; }
        list.params = pp; list.values = vp;
        strControlProperties lsp{};
        lsp.style = controlStyleShow | controlStyleBackground | controlStyleFont1 |
                    (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
        lsp.x = 16; lsp.y = 226; lsp.w = 480; lsp.h = 6 * 27 + 8;
        lsp.data = &list;
        pane = display.createControl<cParamValueList>(&lsp);
        strControlProperties tp{};
        tp.colors = display.getTheme().activeLabelsColors; tp.w = 270; tp.h = 24;
        tp.style = controlStyleShow | controlStyleFont3;
        tp.x = 516; tp.y = 240; tp.text = "";
        paneTitle = display.createControl<cLabel>(&tp);
        strControlProperties xp{};
        xp.style = controlStyleShow | controlStyleFont5;
        xp.colors = display.getTheme().configItemEditorTextLabelColors;
        xp.value = 3; xp.x = 516; xp.y = 262; xp.w = 270; xp.h = 150;
        statusBox = display.createControl<cTextBox>(&xp);
        return grid;
    }
    void refresh()
    {
        uint8_t rows = session->paneRowCount();
        if (rows > 16) rows = 16;
        for (uint8_t r = 0; r < rows; ++r) session->paneRow(r, pb[r], sizeof pb[r], vb[r], sizeof vb[r]);
        int8_t cur = session->paneCursor();
        list.length = rows;
        list.start = (rows == 0 || cur < 0) ? -1 : (cur >= rows ? rows - 1 : cur);
        display.setControlData(pane, &list);
        display.refreshControl(pane);
        display.refreshControl(grid);
        display.setControlText(paneTitle, session->paneTitle());
        display.refreshControl(paneTitle);
        display.setControlText(statusBox, session->statusLine());
        display.refreshControl(statusBox);
        for (int i = 0; i < 8; ++i)
        {
            display.setControlText(labels[i], session->softKeyLabel(i));
            display.refreshControl(labels[i]);
        }
    }
};

static PageView view;
static void render(const char* dir, const char* name)
{
    uint32_t before = displayList::overflows;
    view.refresh();
    for (int i = 0; i < 200; i++) { timer.advanceMs(2); display.update(); }
    uint32_t words = 0;
    display.composedFrame(words);
    CHECK(displayList::overflows == before);
    std::string path = std::string(dir) + "/" + name + ".png";
    raster->writePng(path.c_str());
    std::printf("%-30s words %4u overflows %u\n", name, words, displayList::overflows - before);
}

static bool place(PatcherSession& s, int typeIndex, int col, int row)
{
    s.padPressed(pad(col, row));
    s.padReleased(pad(col, row));
    s.softKey(0);
    if (s.mode() != Mode::kChoose) return false;
    while (s.chooserIndex() < typeIndex) s.arrow(Arrow::kDown);
    while (s.chooserIndex() > typeIndex) s.arrow(Arrow::kUp);
    s.softKey(0);
    return s.mode() == Mode::kBrowse;
}
static void tap(PatcherSession& s, int col, int row) { s.padPressed(pad(col, row)); s.padReleased(pad(col, row)); }
// Hold the block at (c1,r1), press the block at (c2,r2), release.
static void holdConnect(PatcherSession& s, int c1, int r1, int c2, int r2)
{
    s.padPressed(pad(c1, r1));
    s.padPressed(pad(c2, r2));
    s.padReleased(pad(c2, r2));
    s.padReleased(pad(c1, r1));
}
enum { kOutput = 0, kOsc = 1, kLfo = 2, kSvf = 3, kVca = 4, kAdsr = 5, kNoise = 6, kEnv = 7, kValue = 8, kInvert = 9 };

int main(int argc, char** argv)
{
    const char* dir = argc > 1 ? argv[1] : ".";
    raster = new Rasterizer(driver.memoryG());
    driver.onSwap = [&](const uint32_t* l) { raster->execute(l, HostDisplayDriver::kListWords); };
    display.begin(&driver, &timer, nullptr);
    display.turnOn();

    static PatchModel patch;
    static PatcherSession s(patch);
    view.createAll(&s);

    render(dir, "01_empty_page");
    tap(s, 1, 1);
    render(dir, "02_cursor_on_empty_pad");

    CHECK(place(s, kOsc, 0, 0));
    render(dir, "03_osc_placed");
    CHECK(place(s, kSvf, 4, 0));
    CHECK(place(s, kOutput, 0, 1));
    CHECK(place(s, kLfo, 0, 2));
    CHECK(place(s, kVca, 3, 2));
    CHECK(place(s, kAdsr, 6, 2));
    CHECK(place(s, kValue, 0, 3));
    tap(s, 0, 0);
    s.softKey(0);
    render(dir, "04_seven_modules_placed");
    tap(s, 7, 3);
    s.softKey(0);
    CHECK(s.mode() == Mode::kChoose);
    for (int i = 0; i < 6; i++) s.arrow(Arrow::kDown);
    render(dir, "05_choose_module");
    s.softKey(2);
    CHECK(s.mode() == Mode::kBrowse);

    // Connect with the ZOIA gesture: hold a block, press another.
    holdConnect(s, 3, 0, 4, 0);  // Osc Out -> SV Filter In
    CHECK(patch.connectionCount() == 1);
    holdConnect(s, 7, 0, 0, 1);  // SVF LP -> Output In L
    holdConnect(s, 7, 0, 1, 1);  // SVF LP -> Output In R
    holdConnect(s, 1, 2, 5, 0);  // LFO Out -> SVF Freq (a parameter block takes CV)
    CHECK(patch.connectionCount() == 4);
    render(dir, "06_svf_selected_strength_focused");
    s.encoder(-30); // connection strength 70 %
    render(dir, "07_strength_edited");

    // Hold gesture in progress + the connection list of another module
    tap(s, 5, 0);
    render(dir, "08_svf_freq_cv_connected");
    s.arrow(Arrow::kDown);
    for (int i = 0; i < 6; i++) s.arrow(Arrow::kDown);
    render(dir, "09_svf_connection_rows");
    tap(s, 0, 0);
    for (int i = 0; i < 6; i++) s.arrow(Arrow::kDown);
    render(dir, "10_osc_option_row");
    s.encoder(-1);

    // Soft-key connect mode
    tap(s, 3, 2);  // VCA Out? (VCA blocks at cols 3..5, Out = col 5)
    tap(s, 5, 2);
    s.softKey(3);
    CHECK(s.mode() == Mode::kConnect);
    render(dir, "11_connect_mode_targets");
    s.softKey(2);

    // Move mode
    tap(s, 0, 3);
    s.softKey(1);
    CHECK(s.mode() == Mode::kMove);
    s.padPressed(pad(2, 3));
    CHECK(s.mode() == Mode::kMove && patch.moduleAtCell(0, 0, 3) != kInvalidModuleId);
    render(dir, "12_move_latch_preview");
    s.padPressed(pad(4, 3));            // change of mind: the module has not moved yet
    s.softKey(0);                       // Place
    CHECK(s.mode() == Mode::kBrowse);
    render(dir, "12b_after_move");
    CHECK(patch.checkInvariants());

    // Page picker: hold the page button, the pads become pages 1-48
    s.softKey(7);
    render(dir, "16_page_picker_held");
    s.padPressed(1); s.softKeyReleased(7);
    CHECK(s.page() == 1);

    // Clock, sequencer and an option-dependent layout on page 2
    {
        auto set = [&](ModuleId id, int key, float v) {
            Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
            CHECK(patch.apply(e) == EditResult::kOk); };
        CHECK(place(s, 10, 0, 0));      // Clock Divider
        const ModuleId clk = s.selectedModule();
        CHECK(place(s, 11, 0, 1));      // Sequencer, default 4 steps
        const ModuleId seq = s.selectedModule();
        CHECK(place(s, kOsc, 0, 2));
        const ModuleId osc = s.selectedModule();
        CHECK(place(s, kOutput, 5, 2));
        set(clk, 2, 4.0f);
        set(seq, 20, 7.0f); set(seq, 21, 1.0f);       // 8 steps + restart: 11 blocks
        set(seq, 1, 20.0f); set(seq, 2, 45.0f); set(seq, 3, 70.0f);
        holdConnect(s, 5, 0, 8, 1);    // Clock Out -> Seq Gate In
        holdConnect(s, 10, 1, 1, 2);   // Seq Out -> Osc Freq (CV)
        tap(s, 0, 1);
        render(dir, "14_clock_sequencer_page2");
        // switch the clock to tap: the first block becomes the Tap input
        tap(s, 0, 0);
        for (int i = 0; i < 5; ++i) s.arrow(Arrow::kDown);
        s.encoder(1);
        render(dir, "15_clock_tap_option");
        CHECK(patch.checkInvariants());
        (void)osc;
    }
    s.softKey(7); s.padPressed(2); s.softKeyReleased(7);

    // Page 3: the larger modules added in round 2 stage 7
    {
        auto set = [&](ModuleId id, int key, float v) {
            Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
            CHECK(patch.apply(e) == EditResult::kOk); };
        CHECK(place(s, 18, 0, 0));      // Mixer
        const ModuleId mx = s.selectedModule();
        set(mx, 10, 2.0f);              // 4 channels
        CHECK(place(s, 22, 0, 1));      // Compressor
        CHECK(place(s, 17, 0, 2));      // Delay
        CHECK(place(s, 15, 0, 3));      // Tracker Clock
        CHECK(place(s, 19, 6, 3));      // Panner
        tap(s, 0, 0);
        render(dir, "17_mixer_compressor_delay_page3");
        CHECK(patch.checkInvariants());
    }
    s.softKey(7); s.padPressed(0); s.softKeyReleased(7);

    // Page 4: the effects added in round 2 stage 11
    s.softKey(7); s.padPressed(3); s.softKeyReleased(7);
    {
        CHECK(place(s, 36, 0, 0));      // Ring Mod
        CHECK(place(s, 37, 6, 0));      // Tremolo
        CHECK(place(s, 38, 0, 1));      // Phaser
        CHECK(place(s, 39, 0, 2));      // Chorus
        CHECK(place(s, 40, 0, 3));      // Flanger
        CHECK(place(s, 41, 6, 2));      // Reverb
        tap(s, 0, 0);
        render(dir, "18_effects_page4");
        CHECK(patch.checkInvariants());
    }
    s.softKey(7); s.padPressed(0); s.softKeyReleased(7);

    // Page 5: module wrapping. A 16-input switch (18 blocks) wraps onto a second row; an 8-voice
    // MIDI Notes module (18 blocks) starts at column 6, so it wraps within 6 columns.
    s.softKey(7); s.padPressed(4); s.softKeyReleased(7);
    {
        CHECK(place(s, 33, 0, 0));      // In Sw
        {
            model::Edit e; e.kind = model::EditKind::kSetValue; e.moduleId = s.selectedModule(); e.key = 2; e.value = 14.0f;
            CHECK(patch.apply(e) == model::EditResult::kOk);
        }
        CHECK(place(s, 27, 6, 1));      // Midi Note
        {
            model::Edit e; e.kind = model::EditKind::kSetValue; e.moduleId = s.selectedModule(); e.key = 2; e.value = 7.0f;
            CHECK(patch.apply(e) == model::EditResult::kOk);
        }
        tap(s, 0, 0);
        render(dir, "19_wrapped_modules_page5");
        CHECK(patch.checkInvariants());
    }
    s.softKey(7); s.padPressed(0); s.softKeyReleased(7);

    // Worst case: all 48 cells filled with SV Filters (6 blocks, 2 per row, 4 rows), 128 links.
    {
        static PatchModel stress;
        static PatcherSession ss(stress);
        view.session = &ss;
        display.setControlData(view.grid, &ss);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 12; c += 6) CHECK(place(ss, kSvf, c, r));
        std::vector<ModuleId> ids;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 12; c += 6) ids.push_back(ss.blockAt(c, r).module);
        int made = 0;
        const uint16_t outs[] = { 20, 21, 22 }, ins[] = { 10, 101, 102 };
        for (ModuleId a : ids)
            for (ModuleId b : ids)
                for (uint16_t o : outs)
                    for (uint16_t i : ins)
                    {
                        if (made >= 128) break;
                        Edit e;
                        e.kind = EditKind::kConnect;
                        e.connection.srcModule = a; e.connection.srcPort = o;
                        e.connection.dstModule = b; e.connection.dstPort = i;
                        e.connection.strength = 1.0f;
                        if (stress.apply(e) == EditResult::kOk) ++made;
                    }
        std::printf("stress: %u modules, %u connections\n", stress.moduleCount(), stress.connectionCount());
        tap(ss, 7, 1);
        for (int i = 0; i < 9; i++) ss.arrow(Arrow::kDown);
        render(dir, "13_worst_case_48_cells");
        CHECK(stress.checkInvariants());
    }

    std::printf("rasteriser: executed %u, unsupported %u; dropped commands %u\n", raster->executed,
                raster->unsupported, displayList::droppedCommands);
    CHECK(displayList::droppedCommands == 0);
    std::printf(failures == 0 ? "patcher harness: all checks passed\n" : "patcher harness: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
