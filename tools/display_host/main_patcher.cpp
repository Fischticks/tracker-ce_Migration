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
    char* pp[8];
    char* vp[8];
    char pb[8][20], vb[8][28];
    hControl createAll(PatcherSession* s)
    {
        session = s;
        strControlProperties prop{};
        prop.value = 255;
        prop.style = controlStyleNoTransparency | controlStyleShow;
        prop.x = 0; prop.w = 800; prop.y = 425; prop.h = 54;
        bg = display.createControl<cBgLabel>(&prop);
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
        strControlProperties gp{};
        gp.style = controlStyleShow;
        gp.data = s;
        grid = display.createControl<cPatcherGrid>(&gp);
        list.valueEditActive = 0; list.start = -1; list.length = 0; list.linesCount = 6;
        for (int i = 0; i < 8; ++i) { pp[i] = pb[i]; vp[i] = vb[i]; }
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
        if (rows > 8) rows = 8;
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
    s.softKey(0);
    if (s.mode() != Mode::kChoose) return false;
    while (s.chooserIndex() < typeIndex) s.arrow(Arrow::kDown);
    while (s.chooserIndex() > typeIndex) s.arrow(Arrow::kUp);
    s.softKey(0);
    return s.mode() == Mode::kBrowse;
}
enum { kOsc = 0, kLfo = 1, kFilter = 2, kOutput = 3 };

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
    s.padPressed(pad(1, 1));
    render(dir, "02_cursor_on_empty_pad");

    CHECK(place(s, kOsc, 0, 0));
    render(dir, "03_osc_placed");
    CHECK(place(s, kFilter, 5, 0));
    CHECK(place(s, kOutput, 0, 1));
    CHECK(place(s, kLfo, 0, 2));
    s.padPressed(pad(1, 0)); // Osc Freq
    for (int i = 0; i < 5; i++) s.encoder(1);
    render(dir, "04_four_modules_osc_freq_focused");
    s.padPressed(pad(7, 3));
    s.softKey(0);
    CHECK(s.mode() == Mode::kChoose);
    render(dir, "05_choose_module");
    s.softKey(2); // cancel
    CHECK(s.mode() == Mode::kBrowse);

    // Osc.Out -> Filter.In, Filter.Out -> Output.In, LFO.Out -> Filter.CV In
    s.padPressed(pad(4, 0));
    s.softKey(3);
    CHECK(s.mode() == Mode::kConnect);
    render(dir, "06_connect_mode_targets");
    s.padPressed(pad(5, 0));
    CHECK(patch.connectionCount() == 1);
    s.padPressed(pad(10, 0)); // Filter Out
    s.softKey(3);
    s.padPressed(pad(0, 1)); // Output In
    CHECK(patch.connectionCount() == 2);
    s.padPressed(pad(3, 2)); // LFO Out
    s.softKey(3);
    s.padPressed(pad(7, 0)); // Filter CV In
    CHECK(patch.connectionCount() == 3);
    s.padPressed(pad(8, 0)); // Filter Reso
    render(dir, "07_connected_patch");

    // Move mode
    s.padPressed(pad(0, 2));
    s.softKey(1);
    s.padPressed(pad(2, 3));
    render(dir, "09_move_mode");
    s.softKey(2);

    // Cross-page link: move LFO to page 2 then show both pages
    s.padPressed(pad(0, 2));
    s.softKey(1);
    s.softKey(7);
    s.padPressed(pad(2, 1));
    render(dir, "10_page2_after_move");
    s.softKey(6);
    render(dir, "11_page1_cross_page_link");
    CHECK(patch.checkInvariants());

    // Worst case: all 48 cells filled with Filters (6 blocks x 2 per row x 4 rows), max links.
    {
        static PatchModel stress;
        static PatcherSession ss(stress);
        view.session = &ss;
        display.setControlData(view.grid, &ss);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 12; c += 6) CHECK(place(ss, kFilter, c, r));
        std::vector<std::pair<ModuleId, PortKey>> outs, ins;
        const ModuleTypeDescriptor* fd = catalogAt(kFilter);
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 12; c += 6)
            {
                ModuleId id = ss.blockAt(c, r).module;
                for (uint8_t b = 0; b < fd->blockCount; b++)
                {
                    if (fd->blocks[b].role == BlockRole::kOutput) outs.push_back({ id, fd->blocks[b].key });
                    if (fd->blocks[b].role == BlockRole::kInput) ins.push_back({ id, fd->blocks[b].key });
                }
            }
        int made = 0;
        for (auto& o : outs)
            for (auto& i : ins)
            {
                if (made >= 128) break;
                Edit e;
                e.kind = EditKind::kConnect;
                e.connection.srcModule = o.first; e.connection.srcPort = o.second;
                e.connection.dstModule = i.first; e.connection.dstPort = i.second;
                e.connection.strength = 1.0f;
                if (stress.apply(e) == EditResult::kOk) ++made;
            }
        std::printf("stress: %u modules, %u connections\n", stress.moduleCount(), stress.connectionCount());
        ss.padPressed(pad(7, 1));
        render(dir, "12_worst_case_48_cells");
        CHECK(stress.checkInvariants());
    }

    std::printf("rasteriser: executed %u, unsupported %u; dropped commands %u\n", raster->executed,
                raster->unsupported, displayList::droppedCommands);
    CHECK(displayList::droppedCommands == 0);
    std::printf(failures == 0 ? "patcher harness: all checks passed\n" : "patcher harness: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
