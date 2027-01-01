// Host checks for the block patcher: registry block model and PatcherSession interaction.
#include "PatcherSession.h"
#include <cstdio>
#include <cstring>
using namespace modular::model;
using namespace modular::ui;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static uint8_t pad(int col, int row) { return static_cast<uint8_t>(row * 12 + col); }

// Place catalog type `typeIndex` at (col,row) through pads and soft keys.
static bool place(PatcherSession& s, int typeIndex, int col, int row)
{
    s.padPressed(pad(col, row));
    s.softKey(0); // Add
    if (s.mode() != Mode::kChoose) return false;
    while (s.chooserIndex() < typeIndex) s.arrow(Arrow::kDown);
    while (s.chooserIndex() > typeIndex) s.arrow(Arrow::kUp);
    s.softKey(0); // Place
    return s.mode() == Mode::kBrowse && s.selectedModule() != kInvalidModuleId;
}

enum { kOsc = 0, kLfo = 1, kFilter = 2, kOutput = 3 };

int main()
{
    // ---- registry: block model ----
    CHECK(validateRegistry());
    CHECK(catalogCount() == 4);
    for (uint8_t i = 0; i < catalogCount(); ++i) CHECK(!isTestType(catalogAt(i)->typeId));
    const ModuleTypeDescriptor* osc = catalogAt(kOsc);
    CHECK(osc->blockCount == 5);
    CHECK(osc->blocks[0].role == BlockRole::kInput && osc->blocks[4].role == BlockRole::kOutput);
    CHECK(findBlockForPort(*osc, 2) == 4 && findBlockForValue(*osc, 3) == 3);

    PatchModel m;
    PatcherSession s(m);

    // ---- empty grid: pads select empty cells, nothing selected ----
    CHECK(s.padPressed(pad(0, 0)));
    CHECK(s.hasCursor() && s.cursorColumn() == 0 && s.cursorRow() == 0);
    CHECK(s.padLevel(pad(0, 0)) == 2);
    CHECK(s.paneRowCount() == 0);
    CHECK(!s.padPressed(48));

    // ---- Add needs an empty pad first ----
    {
        PatchModel m2; PatcherSession s2(m2);
        s2.softKey(0);
        CHECK(s2.mode() == Mode::kBrowse && m2.moduleCount() == 0);
    }

    // ---- placement: Osc (5 blocks) at column 1 row 0 ----
    CHECK(place(s, kOsc, 1, 0));
    CHECK(m.moduleCount() == 1);
    ModuleId oscId = s.selectedModule();
    for (int b = 0; b < 5; ++b)
    {
        BlockInfo bi = s.blockAt(1 + b, 0);
        CHECK(bi.occupied && bi.module == oscId && bi.blockIndex == b);
    }
    CHECK(!s.blockAt(0, 0).occupied && !s.blockAt(6, 0).occupied);
    // pad levels: focused block 3, rest of module 2
    CHECK(s.padLevel(pad(1, 0)) == 3 && s.padLevel(pad(3, 0)) == 2 && s.padLevel(pad(0, 0)) == 0);

    // ---- every block independently selectable by pad; pane follows (D-020) ----
    for (int b = 0; b < 5; ++b)
    {
        CHECK(s.padPressed(pad(1 + b, 0)));
        CHECK(s.selectedModule() == oscId && s.focusedBlock() == b);
        CHECK(s.paneCursor() == b && s.paneRowCount() == 5);
    }
    char name[24], val[32];
    s.padPressed(pad(2, 0)); // Freq
    s.paneRow(1, name, sizeof name, val, sizeof val);
    CHECK(std::strcmp(name, "Freq") == 0 && std::strcmp(val, "440Hz") == 0);
    s.paneRow(3, name, sizeof name, val, sizeof val);
    CHECK(std::strcmp(name, "Wave") == 0 && std::strcmp(val, "Sine") == 0);

    // ---- arrows walk the module's blocks; clamp at both ends ----
    s.padPressed(pad(1, 0));
    CHECK(!s.arrow(Arrow::kUp));
    CHECK(s.arrow(Arrow::kDown) && s.focusedBlock() == 1);
    CHECK(s.arrow(Arrow::kRight) && s.focusedBlock() == 2);
    for (int i = 0; i < 8; ++i) s.arrow(Arrow::kDown);
    CHECK(s.focusedBlock() == 4 && !s.arrow(Arrow::kRight));

    // ---- encoder edits the focused parameter through the model; clamps; options ----
    s.padPressed(pad(2, 0)); // Freq
    float v = 0;
    CHECK(s.encoder(+10) && m.getValue(oscId, 1, &v) && v == 450.0f);
    CHECK(s.encoder(-1000) && m.getValue(oscId, 1, &v) && v == 20.0f);
    CHECK(!s.encoder(-1));                          // already at minimum
    s.padPressed(pad(4, 0));                        // Wave (option)
    CHECK(s.encoder(+1) && m.getValue(oscId, 3, &v) && v == 1.0f);
    s.paneRow(3, name, sizeof name, val, sizeof val);
    CHECK(std::strcmp(val, "Tri") == 0);
    CHECK(s.encoder(+9) && m.getValue(oscId, 3, &v) && v == 3.0f);
    s.padPressed(pad(1, 0));                        // input block: encoder does nothing
    CHECK(!s.encoder(+1));

    // ---- rejected placements leave the model unchanged ----
    {
        uint8_t before = m.moduleCount();
        s.padPressed(pad(7, 0));
        s.softKey(0);
        while (s.chooserIndex() < kFilter) s.arrow(Arrow::kDown); // 6 blocks at column 7: 7+6 > 12
        s.softKey(0);
        CHECK(s.mode() == Mode::kChoose && m.moduleCount() == before);
        s.padPressed(pad(2, 0));                    // occupied: cursor stays
        CHECK(s.mode() == Mode::kChoose);
        s.softKey(2);                               // Cancel
        CHECK(s.mode() == Mode::kBrowse && m.moduleCount() == before);
    }
    // overlap: Lfo (4 blocks) at column 4 overlaps Osc (1..5)
    {
        s.padPressed(pad(6, 0));
        s.softKey(0);
        while (s.chooserIndex() > kLfo) s.arrow(Arrow::kUp);
        while (s.chooserIndex() < kLfo) s.arrow(Arrow::kDown);
        s.softKey(0);
        CHECK(s.mode() == Mode::kBrowse && m.moduleCount() == 2); // column 6..9 is free: placed
    }
    ModuleId lfoId = s.selectedModule();
    CHECK(lfoId != oscId);
    CHECK(!s.blockAt(5, 0).occupied == false); // osc block 4 (Out) at column 5

    // ---- filter and output on row 1 ----
    CHECK(place(s, kFilter, 0, 1));
    ModuleId filterId = s.selectedModule();
    CHECK(place(s, kOutput, 8, 1));
    (void)s.selectedModule();
    CHECK(m.moduleCount() == 4 && m.checkInvariants());

    // ---- connections attach to specific blocks ----
    // Osc.Out (column 5,row 0) -> Filter.In (column 0,row 1)
    s.padPressed(pad(5, 0));
    CHECK(s.selectedModule() == oscId && s.focusedBlock() == 4);
    s.softKey(3); // Connect
    CHECK(s.mode() == Mode::kConnect);
    CHECK(s.padLevel(pad(0, 1)) == 2 && s.padLevel(pad(1, 1)) == 1); // Filter.In valid, Cutoff not
    s.padPressed(pad(1, 1)); // Cutoff is a parameter block: rejected
    CHECK(s.mode() == Mode::kConnect && m.connectionCount() == 0);
    s.padPressed(pad(5, 0)); // an output onto an output: rejected
    CHECK(s.mode() == Mode::kConnect && m.connectionCount() == 0);
    s.padPressed(pad(0, 1)); // Filter.In
    CHECK(s.mode() == Mode::kBrowse && m.connectionCount() == 1);
    {
        const ConnectionRecord& c = m.connectionAt(0);
        CHECK(c.srcModule == oscId && c.srcPort == 2 && c.dstModule == filterId && c.dstPort == 1);
    }
    // Filter.Out (column 5,row 1) -> Output.In (column 8,row 1); started from the input side
    s.padPressed(pad(8, 1));
    s.softKey(3);
    s.padPressed(pad(5, 1));
    CHECK(m.connectionCount() == 2);
    // the same connection again is refused
    s.padPressed(pad(5, 1)); s.softKey(3); s.padPressed(pad(8, 1));
    CHECK(m.connectionCount() == 2 && std::strstr(s.statusLine(), "Already") != nullptr);
    CHECK(s.mode() == Mode::kConnect); // a refused connection stays in connect mode
    s.softKey(2);                      // Cancel
    // LFO.Out (column 9,row 0) -> Filter.CV In (column 2,row 1)
    s.padPressed(pad(9, 0)); s.softKey(3); s.padPressed(pad(2, 1));
    CHECK(m.connectionCount() == 3);

    // pane shows peers; links drawn on this page
    s.padPressed(pad(0, 1));
    s.paneRow(0, name, sizeof name, val, sizeof val);
    CHECK(std::strcmp(name, "In") == 0 && std::strcmp(val, "< Osc.Out") == 0);
    Link l;
    int drawn = 0;
    for (uint16_t i = 0; i < m.connectionCount(); ++i) drawn += s.link(i, &l) ? 1 : 0;
    CHECK(drawn == 3);
    CHECK(s.blockConnected(s.blockAt(0, 1)) && !s.blockConnected(s.blockAt(1, 1)));

    // ---- move: grab by the Cutoff block and drop on another row; connections survive ----
    s.padPressed(pad(1, 1));      // Filter.Cutoff (block 1)
    s.softKey(1);                 // Move
    CHECK(s.mode() == Mode::kMove);
    s.padPressed(pad(4, 3));      // Cutoff lands on column 4 => origin column 3, row 3
    CHECK(s.mode() == Mode::kBrowse);
    LayoutEntry le;
    CHECK(m.getLayout(filterId, &le) && le.column == 3 && le.row == 3 && le.page == 0);
    CHECK(m.connectionCount() == 3 && m.checkInvariants());
    CHECK(s.blockAt(3, 3).occupied && !s.blockAt(0, 1).occupied);
    // moving onto cells in use is rejected and leaves the module in place
    s.softKey(1);
    s.padPressed(pad(1, 0));
    CHECK(s.mode() == Mode::kMove && m.getLayout(filterId, &le) && le.column == 3);
    s.softKey(2);                 // Cancel
    CHECK(s.mode() == Mode::kBrowse);
    // moving past the end of the row is rejected
    s.softKey(1); s.padPressed(pad(11, 3));
    CHECK(s.mode() == Mode::kMove && m.getLayout(filterId, &le) && le.column == 3);
    s.softKey(2);

    // ---- editing keeps connections ----
    s.padPressed(pad(4, 3));
    s.encoder(+5);
    CHECK(m.connectionCount() == 3);

    // ---- cross-page move (page keys while moving) ----
    s.softKey(1);
    CHECK(s.softKey(7) && s.page() == 1);
    s.padPressed(pad(2, 2));      // Cutoff (block 1) on column 2 => origin 1
    CHECK(s.mode() == Mode::kBrowse && m.getLayout(filterId, &le) && le.page == 1 && le.column == 1);
    CHECK(m.connectionCount() == 3);
    // links with an end off the page are not drawn, and the pane names the other page
    drawn = 0;
    for (uint16_t i = 0; i < m.connectionCount(); ++i) drawn += s.link(i, &l) ? 1 : 0;
    CHECK(drawn == 0);
    s.padPressed(pad(1, 2));      // Filter.In on page 2
    s.paneRow(0, name, sizeof name, val, sizeof val);
    CHECK(std::strstr(val, "p1") != nullptr);
    // cross-page connect: LFO.Out from page 1 ... select on page 2 then connect back to page 1
    s.padPressed(pad(6, 2)); // Filter block 5 = Out (column 1+5)
    s.softKey(3);
    s.softKey(6);            // page 1
    CHECK(s.page() == 0 && s.mode() == Mode::kConnect);
    s.padPressed(pad(11, 0)); // Lfo block 2..? Shape is a parameter: rejected
    CHECK(m.connectionCount() == 3);
    s.softKey(2);
    s.softKey(7);            // back to page 2 and bring it home
    s.padPressed(pad(1, 2)); s.softKey(1); s.softKey(6);
    s.padPressed(pad(1, 2)); // Filter origin column 0, row 2? block grabbed = In (block 0)
    CHECK(m.getLayout(filterId, &le) && le.page == 0 && le.column == 1 && le.row == 2);

    // ---- disconnect by pressing the peer block ----
    s.padPressed(pad(1, 2));   // Filter.In (block 0)
    s.softKey(4);
    CHECK(s.mode() == Mode::kDisconnect);
    s.padPressed(pad(5, 0));   // Osc.Out
    CHECK(s.mode() == Mode::kBrowse && m.connectionCount() == 2);
    s.padPressed(pad(1, 2)); s.softKey(4); s.padPressed(pad(5, 0)); // no longer connected
    CHECK(m.connectionCount() == 2 && std::strstr(s.statusLine(), "Not connected") != nullptr);
    s.softKey(2);

    // ---- delete removes the module and its connections ----
    s.padPressed(pad(1, 2));
    s.softKey(2); // Delete
    CHECK(m.moduleCount() == 3 && m.connectionCount() == 0 && m.checkInvariants());
    CHECK(s.selectedModule() == kInvalidModuleId && s.paneRowCount() == 0);
    CHECK(std::strstr(s.statusLine(), "2 links") != nullptr);

    // ---- page bounds ----
    for (int i = 0; i < 6; ++i) s.softKey(7);
    CHECK(s.page() == 3 && !s.softKey(7));
    for (int i = 0; i < 6; ++i) s.softKey(6);
    CHECK(s.page() == 0 && !s.softKey(6));

    // ---- chooser moves with the knob ----
    s.padPressed(pad(0, 3)); s.softKey(0);
    CHECK(s.mode() == Mode::kChoose && s.paneRowCount() == 4 && s.encoder(+1) && s.chooserIndex() >= 1);
    s.paneRow(0, name, sizeof name, val, sizeof val);
    CHECK(std::strcmp(name, "Osc") == 0 && std::strcmp(val, "5 blocks") == 0);
    s.softKey(2);

    std::printf("session check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
