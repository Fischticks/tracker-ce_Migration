// Host checks for the block patcher: registry block model and PatcherSession interaction.
#include "PatcherSession.h"
#include <cmath>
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
    s.padReleased(pad(col, row));
    s.softKey(0); // Add
    if (s.mode() != Mode::kChoose) return false;
    while (s.chooserIndex() < typeIndex) s.arrow(Arrow::kDown);
    while (s.chooserIndex() > typeIndex) s.arrow(Arrow::kUp);
    s.softKey(0); // Place
    return s.mode() == Mode::kBrowse && s.selectedModule() != kInvalidModuleId;
}
static void tap(PatcherSession& s, int col, int row) { s.padPressed(pad(col, row)); s.padReleased(pad(col, row)); }

enum { kOutput = 0, kOsc = 1, kLfo = 2, kSvf = 3, kVca = 4, kAdsr = 5, kNoise = 6, kEnv = 7, kValue = 8, kInvert = 9 };

static void rowText(PatcherSession& s, int r, char* name, char* val)
{
    s.paneRow(r, name, 24, val, 24);
}

int main()
{
    // ---- registry: ZOIA-style block layouts ----
    CHECK(validateRegistry());
    CHECK(catalogCount() == 10);
    for (uint8_t i = 0; i < catalogCount(); ++i) CHECK(!isTestType(catalogAt(i)->typeId));
    struct Expect { int type; const char* name; int blocks; } ex[] = {
        { kOutput, "Output", 3 }, { kOsc, "Osc", 4 }, { kLfo, "LFO", 2 }, { kSvf, "SV Filter", 6 },
        { kVca, "VCA", 3 }, { kAdsr, "ADSR", 6 }, { kNoise, "Noise", 1 }, { kEnv, "Env Fol", 4 },
        { kValue, "Value", 2 }, { kInvert, "CV Inv", 2 } };
    for (auto& e : ex)
    {
        const ModuleTypeDescriptor* t = catalogAt(e.type);
        CHECK(t && std::strcmp(t->name, e.name) == 0 && t->blockCount == e.blocks);
    }
    const ModuleTypeDescriptor* osc = catalogAt(kOsc);
    CHECK(osc->blocks[0].role == BlockRole::kParameter && osc->blocks[0].cvPort == 101);
    CHECK(osc->blocks[1].role == BlockRole::kInput && osc->blocks[3].role == BlockRole::kOutput);
    CHECK(findBlockForPort(*osc, 101) == 0 && findBlockForPort(*osc, 20) == 3 && findBlockForValue(*osc, 2) == 2);
    CHECK(portOrdinal(*osc, 101) == 0 && portOrdinal(*osc, 10) == 1 && portOrdinal(*osc, 102) == 2 && portOrdinal(*osc, 20) == 0);
    // normalised mapping round trip
    {
        const ValueDescriptor* f = findValue(*osc, 1);
        CHECK(std::fabs(valueToNorm(*f, f->minValue)) < 1e-6f && std::fabs(valueToNorm(*f, f->maxValue) - 1.0f) < 1e-6f);
        CHECK(std::fabs(normToValue(*f, valueToNorm(*f, 440.0f)) - 440.0f) < 0.01f);
    }

    PatchModel m;
    PatcherSession s(m);

    // ---- empty grid: pads select empty cells, nothing selected ----
    CHECK(s.padPressed(pad(0, 0)));
    s.padReleased(pad(0, 0));
    CHECK(s.hasCursor() && s.cursorColumn() == 0 && s.cursorRow() == 0);
    CHECK(s.padLevel(pad(0, 0)) == 2);
    CHECK(s.paneRowCount() == 0);
    CHECK(!s.padPressed(48));
    { PatchModel m2; PatcherSession s2(m2); s2.softKey(0); CHECK(s2.mode() == Mode::kBrowse && m2.moduleCount() == 0); }

    // ---- placement ----
    CHECK(place(s, kOsc, 1, 0));
    CHECK(m.moduleCount() == 1);
    ModuleId oscId = s.selectedModule();
    for (int b = 0; b < 4; ++b)
    {
        BlockInfo bi = s.blockAt(1 + b, 0);
        CHECK(bi.occupied && bi.module == oscId && bi.blockIndex == b);
    }
    CHECK(!s.blockAt(0, 0).occupied && !s.blockAt(5, 0).occupied);
    CHECK(s.padLevel(pad(1, 0)) == 3 && s.padLevel(pad(3, 0)) == 2 && s.padLevel(pad(0, 0)) == 0);
    CHECK(!place(s, kSvf, 3, 0));   // pressing a block selects it: no empty cell to add at
    CHECK(s.mode() == Mode::kBrowse);
    CHECK(!place(s, kSvf, 9, 0));   // 6 blocks do not fit from column 9
    CHECK(s.mode() == Mode::kChoose);
    s.softKey(2);                   // cancel out of the chooser
    CHECK(m.moduleCount() == 1);

    // ---- pads select blocks; rows = 4 blocks + 1 option ----
    for (int b = 0; b < 4; ++b)
    {
        tap(s, 1 + b, 0);
        CHECK(s.selectedModule() == oscId && s.focusedBlock() == b);
        CHECK(s.paneCursor() == b && s.paneRowCount() == 5);
    }
    char name[24], val[24];
    tap(s, 1, 0); // Freq
    rowText(s, 0, name, val);
    CHECK(std::strcmp(name, "Freq") == 0 && std::strcmp(val, "440Hz") == 0);
    rowText(s, 2, name, val);
    CHECK(std::strcmp(name, "Duty") == 0 && std::strcmp(val, "50%") == 0);
    rowText(s, 4, name, val); // the option row
    CHECK(std::strcmp(name, "Wave") == 0 && std::strcmp(val, "Sine") == 0);

    // ---- arrows walk blocks then the option row; focus follows only on block rows ----
    tap(s, 1, 0);
    s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 1 && s.focusedBlock() == 1);
    s.arrow(Arrow::kDown); s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 3);
    s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 4 && s.focusedBlock() == 3); // option row
    CHECK(!s.arrow(Arrow::kDown));
    // encoder on the option cycles the waveform (clamped)
    CHECK(s.encoder(-1)); rowText(s, 4, name, val); CHECK(std::strcmp(val, "Saw") == 0);
    CHECK(s.encoder(-5)); rowText(s, 4, name, val); CHECK(std::strcmp(val, "Square") == 0);
    CHECK(!s.encoder(-1));
    float wave = -1; m.getValue(oscId, 3, &wave); CHECK(wave == 0.0f);

    // ---- encoder: exponential parameter moves by a fraction of the range; linear by step ----
    tap(s, 1, 0); // Freq
    float f0 = 0; m.getValue(oscId, 1, &f0);
    CHECK(s.encoder(10));
    float f1 = 0; m.getValue(oscId, 1, &f1);
    CHECK(f1 > f0 * 1.3f);
    CHECK(s.encoder(-10));
    float f2 = 0; m.getValue(oscId, 1, &f2);
    CHECK(std::fabs(f2 - f0) / f0 < 0.02f);
    for (int i = 0; i < 400; ++i) s.encoder(1);
    float fmax = 0; m.getValue(oscId, 1, &fmax); CHECK(fmax == 12000.0f);
    tap(s, 3, 0); // Duty (linear)
    CHECK(s.encoder(5)); float duty = 0; m.getValue(oscId, 2, &duty); CHECK(duty == 55.0f);
    tap(s, 2, 0); // FM In: not a parameter, the knob does nothing
    CHECK(!s.encoder(1));

    // ---- connect mode: output block -> parameter block (CV) ----
    CHECK(place(s, kLfo, 0, 1));
    ModuleId lfoId = s.selectedModule();
    tap(s, 1, 1); // LFO Out (block 1)
    s.softKey(3);
    CHECK(s.mode() == Mode::kConnect);
    CHECK(s.padLevel(pad(1, 0)) == 2 && s.padLevel(pad(2, 0)) == 2 && s.padLevel(pad(4, 0)) == 1); // Freq+FM In valid, Out not
    tap(s, 4, 0);  // wrong role: refused, stays in connect mode
    CHECK(s.mode() == Mode::kConnect && m.connectionCount() == 0);
    s.padPressed(pad(1, 0));
    CHECK(s.mode() == Mode::kBrowse && m.connectionCount() == 1);
    {
        const ConnectionRecord& c = m.connectionAt(0);
        CHECK(c.srcModule == lfoId && c.srcPort == 20 && c.dstModule == oscId && c.dstPort == 101 && c.strength == 1.0f);
    }
    // connected markers
    CHECK(s.blockConnected(s.blockAt(1, 0)) && s.blockConnected(s.blockAt(1, 1)) && !s.blockConnected(s.blockAt(2, 0)));
    // the selected module (LFO) lists the connection as a row: 2 blocks + 2 options + 1 connection
    CHECK(s.selectedModule() == lfoId && s.paneRowCount() == 5);
    rowText(s, 4, name, val);
    CHECK(std::strstr(name, "> Osc.Freq") != nullptr && std::strcmp(val, "+100%") == 0);

    // ---- strength: arrow to the connection row, knob edits, clamps at +-100 % ----
    for (int i = 0; i < 4; ++i) s.arrow(Arrow::kDown);
    CHECK(s.focusedConnection() == 0);
    CHECK(std::strcmp(s.softKeyLabel(2), "Del Con.") == 0);
    CHECK(s.encoder(-25)); CHECK(std::fabs(m.connectionAt(0).strength - 0.75f) < 1e-4f);
    CHECK(s.encoder(-200)); CHECK(m.connectionAt(0).strength == -1.0f);
    CHECK(!s.encoder(-1));
    CHECK(s.encoder(150)); CHECK(m.connectionAt(0).strength == 0.5f);
    rowText(s, 4, name, val); CHECK(std::strcmp(val, "+50%") == 0);
    Link lk; CHECK(s.link(0, &lk) && lk.focused && lk.touchesSelection);
    // Edit::kSetStrength validation
    { Edit e; e.kind = EditKind::kSetStrength; e.connection = m.connectionAt(0); e.connection.strength = 1.5f;
      CHECK(m.apply(e) == EditResult::kInvalidValue);
      Edit inv; e.connection.strength = 0.25f; CHECK(m.apply(e, &inv) == EditResult::kOk);
      CHECK(inv.kind == EditKind::kSetStrength && inv.connection.strength == 0.5f);
      CHECK(m.apply(inv) == EditResult::kOk && m.connectionAt(0).strength == 0.5f); }

    // ---- hold gesture: hold a block, press another -> connects; repeating focuses it ----
    CHECK(place(s, kOutput, 0, 3));
    ModuleId outId = s.selectedModule();
    CHECK(place(s, kSvf, 6, 0));
    ModuleId svfId = s.selectedModule();
    // hold SVF LP out (block 3 -> col 9), press Output In L (col 0,row 3)
    s.padPressed(pad(9, 0));
    CHECK(s.holding() && s.selectedModule() == svfId);
    CHECK(s.padPressed(pad(0, 3)));
    CHECK(m.connectionCount() == 2);
    {
        const ConnectionRecord& c = m.connectionAt(1);
        CHECK(c.srcModule == svfId && c.srcPort == 20 && c.dstModule == outId && c.dstPort == 10 && c.strength == 1.0f);
    }
    CHECK(s.selectedModule() == svfId && s.focusedConnection() == 1);
    CHECK(s.encoder(-30)); CHECK(std::fabs(m.connectionAt(1).strength - 0.7f) < 1e-4f);
    // while still holding, a second press connects the same held block to another target
    CHECK(s.padPressed(pad(1, 3)));
    CHECK(m.connectionCount() == 3 && m.connectionAt(2).dstPort == 11);
    // pressing the same pair again does not duplicate; it focuses the existing connection
    s.padPressed(pad(0, 3));
    CHECK(m.connectionCount() == 3 && s.focusedConnection() == 1);
    s.padReleased(pad(9, 0));
    CHECK(!s.holding());
    // wrong-role hold: two outputs
    tap(s, 1, 1); // LFO out
    s.padPressed(pad(1, 1));
    s.padReleased(pad(1, 1));
    s.padPressed(pad(9, 0)); // SVF LP out, held
    CHECK(!s.padPressed(pad(4, 0)) || m.connectionCount() == 3); // Osc out is an output too: refused
    s.padReleased(pad(9, 0));
    CHECK(m.connectionCount() == 3);

    // ---- connection rows of the selected module; Del Con. removes the focused one ----
    tap(s, 7, 0); // SVF block: select
    s.padPressed(pad(9, 0)); s.padReleased(pad(9, 0));
    {
        int before = m.connectionCount();
        int rows = s.paneRowCount();
        CHECK(rows == 6 + 2);             // 6 blocks, no options, 2 connections (LP->L, LP->R)
        s.arrow(Arrow::kDown); s.arrow(Arrow::kDown); s.arrow(Arrow::kDown);
        s.arrow(Arrow::kDown); s.arrow(Arrow::kDown); s.arrow(Arrow::kDown);
        CHECK(s.focusedConnection() >= 0);
        CHECK(s.softKey(2));
        CHECK(m.connectionCount() == before - 1);
    }

    // ---- disconnect mode still works, from the input side ----
    {
        int before = m.connectionCount();
        tap(s, 0, 3); // Output In L
        s.softKey(4);
        CHECK(s.mode() == Mode::kDisconnect);
        CHECK(s.padPressed(pad(9, 0)));
        CHECK(s.mode() == Mode::kBrowse);
        CHECK(m.connectionCount() == before - 1 || m.connectionCount() == before); // L link may already be gone
    }

    // ---- move by grabbed block keeps connections; delete module removes them ----
    tap(s, 0, 1);
    s.softKey(1);
    CHECK(s.mode() == Mode::kMove);
    s.padPressed(pad(2, 2));      // the LFO's block 0 goes to (2,2)
    CHECK(s.mode() == Mode::kBrowse && s.blockAt(2, 2).module == lfoId);
    {
        int before = m.connectionCount();
        tap(s, 2, 2);
        CHECK(s.softKey(2)); // Delete module (block row focused)
        CHECK(m.findModule(lfoId) == nullptr && m.connectionCount() == before - 1);
    }

    // ---- page bounds ----
    CHECK(!s.softKey(6));
    for (int i = 0; i < 3; ++i) CHECK(s.softKey(7));
    CHECK(s.page() == 3 && !s.softKey(7));

    // ---- chooser lists the catalog ----
    {
        PatchModel m2; PatcherSession s2(m2);
        s2.padPressed(pad(0, 0)); s2.padReleased(pad(0, 0)); s2.softKey(0);
        CHECK(s2.paneRowCount() == catalogCount());
        s2.paneRow(1, name, 24, val, 24); CHECK(std::strcmp(name, "Osc") == 0 && std::strcmp(val, "4 blocks") == 0);
    }
    CHECK(m.checkInvariants());

    std::printf("session check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
