// Host checks for the block patcher: registry block model and PatcherSession interaction.
#include "PatcherSession.h"
#include "../../core/modular/storage/PageFile.h"
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace modular::model;
using namespace modular::ui;
namespace storage = modular::storage;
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
    const int position = catalogDisplayPosition(static_cast<uint8_t>(typeIndex)); // the chooser lists by category
    while (s.chooserIndex() < position) s.arrow(Arrow::kDown);
    while (s.chooserIndex() > position) s.arrow(Arrow::kUp);
    s.softKey(0); // Place
    return s.mode() == Mode::kBrowse && s.selectedModule() != kInvalidModuleId;
}
// The page button: hold soft key 7, press the pad of the page, release.
static void gotoPage(PatcherSession& s, int page)
{
    s.softKey(7); s.padPressed(static_cast<uint8_t>(page)); s.padReleased(static_cast<uint8_t>(page)); s.softKeyReleased(7);
}
static void tap(PatcherSession& s, int col, int row) { s.padPressed(pad(col, row)); s.padReleased(pad(col, row)); }

enum { kOutput = 0, kOsc = 1, kLfo = 2, kSvf = 3, kVca = 4, kAdsr = 5, kNoise = 6, kEnv = 7, kValue = 8, kInvert = 9,
       kClock = 10, kSeq = 11, kTrigger = 12, kSampleHold = 13, kRandom = 14,
       kTrkClk = 15, kAudioIn = 16, kDelay = 17, kMixer = 18, kPanner = 19, kSlew = 20, kMult = 21, kComp = 22,
       kQuant = 23, kCmp = 24, kFlip = 25, kRect = 26, kMidiNote = 27,
       kSteps = 28, kCvMix = 29, kTapCv = 30, kCrush = 31, kBalance = 32, kInSw = 33, kOutSw = 34,
       kMidiCc = 35 };

static void rowText(PatcherSession& s, int r, char* name, char* val)
{
    s.paneRow(r, name, 24, val, 24);
}

int main()
{
    // ---- registry: ZOIA-style block layouts ----
    CHECK(validateRegistry());
    CHECK(catalogCount() == 73);
    for (uint8_t i = 0; i < catalogCount(); ++i) CHECK(!isTestType(catalogAt(i)->typeId));
    struct Expect { int type; const char* name; int blocks; } ex[] = {
        { kOutput, "Output", 3 }, { kOsc, "Osc", 4 }, { kLfo, "LFO", 2 }, { kSvf, "SV Filter", 6 },
        { kVca, "VCA", 3 }, { kAdsr, "ADSR", 6 }, { kNoise, "Noise", 1 }, { kEnv, "Env Fol", 4 },
        { kValue, "Value", 2 }, { kInvert, "Inverter", 3 }, { kClock, "Clk Div", 6 },
        { kSeq, "Seq", 6 }, { kTrigger, "Trigger", 2 }, { kSampleHold, "S and H", 3 },
        { kRandom, "Random", 2 }, { kTrkClk, "Trk Clk", 1 }, { kAudioIn, "Audio In", 2 },
        { kDelay, "Delay", 3 }, { kMixer, "Mixer", 5 }, { kPanner, "Panner", 4 }, { kSlew, "Slew", 3 },
        { kMult, "Multiply", 3 }, { kComp, "Compress", 3 },
        { kQuant, "Quantize", 4 }, { kCmp, "Compare", 3 }, { kFlip, "Flip Flop", 2 }, { kRect, "Rectify", 3 },
        { kMidiNote, "Midi Note", 3 },
        { kSteps, "Steps", 3 }, { kCvMix, "CV Mixer", 5 }, { kTapCv, "Tap CV", 2 }, { kCrush, "Bit Crush", 3 },
        { kBalance, "Balance", 4 }, { kInSw, "In Sw", 4 }, { kOutSw, "Out Sw", 4 },
        { kMidiCc, "Midi CC", 1 } };
    // blocks = width of a new module with default options; blockCount = widest layout
    for (auto& e : ex)
    {
        const ModuleTypeDescriptor* t = catalogAt(e.type);
        CHECK(t && std::strcmp(t->name, e.name) == 0 && presentBlockCount(nullptr, *t) == e.blocks &&
              t->blockCount >= e.blocks && t->blockCount <= 18);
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
    CHECK(!place(s, kSvf, 9, 3));   // 6 blocks do not fit from column 9
    CHECK(s.mode() == Mode::kChoose);
    s.softKey(2);                   // cancel out of the chooser
    CHECK(m.moduleCount() == 1);

    // ---- pads select blocks; rows = 4 blocks + 3 options ----
    for (int b = 0; b < 4; ++b)
    {
        tap(s, 1 + b, 0);
        CHECK(s.selectedModule() == oscId && s.focusedBlock() == b);
        CHECK(s.paneCursor() == b && s.paneRowCount() == 7);
    }
    char name[24], val[24];
    tap(s, 1, 0); // Freq
    rowText(s, 0, name, val);
    CHECK(std::strcmp(name, "Freq") == 0 && std::strcmp(val, "440.0Hz") == 0);
    rowText(s, 2, name, val);
    CHECK(std::strcmp(name, "Duty") == 0 && std::strcmp(val, "50%") == 0);
    rowText(s, 4, name, val); // the option row
    CHECK(std::strcmp(name, "Wave") == 0 && std::strcmp(val, "Sine") == 0);

    // ---- arrows walk blocks then the option row; focus follows only on block rows ----
    tap(s, 1, 0);
    s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 1 && s.focusedBlock() == 1);
    s.arrow(Arrow::kDown); s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 3);
    s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 4 && s.focusedBlock() == 3); // option row
    s.arrow(Arrow::kDown); s.arrow(Arrow::kDown); CHECK(s.paneCursor() == 6);
    CHECK(!s.arrow(Arrow::kDown));
    s.arrow(Arrow::kUp); s.arrow(Arrow::kUp); CHECK(s.paneCursor() == 4);
    // encoder on the option cycles the waveform (clamped)
    CHECK(s.encoder(-1)); rowText(s, 4, name, val); CHECK(std::strcmp(val, "Saw") == 0);
    CHECK(s.encoder(-5)); rowText(s, 4, name, val); CHECK(std::strcmp(val, "Square") == 0);
    CHECK(!s.encoder(-1));
    float wave = -1; m.getValue(oscId, 3, &wave); CHECK(wave == 0.0f);
    // Delete restores the option / parameter under the cursor to its default (Tracker CE convention)
    CHECK(s.resetToDefault()); wave = -1; m.getValue(oscId, 3, &wave); CHECK(wave == 3.0f);
    CHECK(!s.resetToDefault()); // already at the default

    // ---- encoder: Osc frequency moves 0.1 Hz per slow detent, 1 Hz per detent when turned faster, 100 Hz with Shift ----
    tap(s, 1, 0); // Freq
    float f0 = 0; m.getValue(oscId, 1, &f0);
    CHECK(f0 == 440.0f);
    float fv = 0;
    CHECK(s.encoder(1)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 440.1f) < 1e-3f);        // slow: 0.1 Hz
    CHECK(s.encoder(1)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 440.2f) < 1e-3f);
    CHECK(s.encoder(-2)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 438.0f) < 1e-3f);      // faster: 1 Hz per detent (snaps to whole Hz)
    CHECK(s.encoder(10)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 448.0f) < 1e-3f);
    s.setFine(true);
    CHECK(s.encoder(1)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 500.0f) < 1e-3f);       // Shift: 100 Hz (snaps to multiples of 100)
    CHECK(s.encoder(-3)); m.getValue(oscId, 1, &fv); CHECK(std::fabs(fv - 200.0f) < 1e-3f);
    s.setFine(false);
    { char n2[24], v2[24]; s.paneRow(static_cast<uint8_t>(s.paneCursor()), n2, 24, v2, 24); CHECK(std::strcmp(v2, "200.0Hz") == 0); }
    CHECK(s.encoder(3)); CHECK(s.resetToDefault()); { float fd = 0; m.getValue(oscId, 1, &fd); CHECK(fd == 440.0f); } // Delete on Freq
    CHECK(s.encoder(30000));
    float fmax = 0; m.getValue(oscId, 1, &fmax); CHECK(fmax == 23999.0f);
    CHECK(s.encoder(-30000)); m.getValue(oscId, 1, &fv); CHECK(fv == 27.5f);
    CHECK(s.resetToDefault());
    for (int i = 0; i < 400; ++i) s.encoder(1);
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
    // the selected module (LFO) lists the connection as a row: 2 blocks + 7 options + 1 connection
    CHECK(s.selectedModule() == lfoId && s.paneRowCount() == 10);
    rowText(s, 9, name, val);
    CHECK(std::strstr(name, "> Osc.Freq") != nullptr && std::strcmp(val, "+1.00x") == 0);

    // ---- strength: arrow to the connection row, knob edits, in volts (1.00 V = unity, +-10.00 V = 10x; knob 0.01 V, fine key 1 V) ----
    for (int i = 0; i < 9; ++i) s.arrow(Arrow::kDown);
    CHECK(s.focusedConnection() == 0);
    CHECK(std::strcmp(s.softKeyLabel(2), "Del Con.") == 0);
    CHECK(s.encoder(-25)); CHECK(std::fabs(m.connectionAt(0).strength - 0.75f) < 1e-4f);
    rowText(s, 9, name, val); CHECK(std::strcmp(val, "+0.75x") == 0);
    s.setFine(true); CHECK(s.encoder(-2)); s.setFine(false);
    CHECK(std::fabs(m.connectionAt(0).strength - (-1.25f)) < 1e-4f);    // Shift: whole volts
    CHECK(s.encoder(-5000)); CHECK(m.connectionAt(0).strength == -10.0f);
    CHECK(!s.encoder(-1));
    CHECK(s.encoder(1500)); CHECK(m.connectionAt(0).strength == 5.0f);
    rowText(s, 9, name, val); CHECK(std::strcmp(val, "+5.00x") == 0);
    CHECK(s.encoder(-400)); CHECK(m.connectionAt(0).strength == 1.0f);
    Link lk; CHECK(s.link(0, &lk) && lk.focused && lk.touchesSelection);
    // Edit::kSetStrength validation
    { Edit e; e.kind = EditKind::kSetStrength; e.connection = m.connectionAt(0); e.connection.strength = 10.5f;
      CHECK(m.apply(e) == EditResult::kInvalidValue);
      Edit inv; e.connection.strength = 0.25f; CHECK(m.apply(e, &inv) == EditResult::kOk);
      CHECK(inv.kind == EditKind::kSetStrength && inv.connection.strength == 1.0f);
      CHECK(m.apply(inv) == EditResult::kOk && m.connectionAt(0).strength == 1.0f); }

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
        CHECK(rows == 6 + 3 + 2);         // 6 blocks, 3 options, 2 connections (LP->L, LP->R)
        for (int i = 0; i < 9; ++i) s.arrow(Arrow::kDown);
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

    // ---- Move is a latch: pads choose the place, Place confirms, nothing changes before that ----
    tap(s, 0, 1);
    s.softKey(1);
    CHECK(s.mode() == Mode::kMove);
    CHECK(std::strcmp(s.softKeyLabel(0), "Place") == 0 && std::strcmp(s.softKeyLabel(2), "Cancel") == 0);
    CHECK(s.softKey(0) && s.mode() == Mode::kMove);                  // Place with no target: refused
    s.padPressed(pad(2, 2));                                          // the LFO's block 0 would go here
    CHECK(s.mode() == Mode::kMove && s.blockAt(0, 1).module == lfoId && !s.blockAt(2, 2).occupied);
    CHECK(s.padLevel(pad(2, 2)) == 3 && s.padLevel(pad(3, 2)) == 2);  // target footprint previewed
    s.padPressed(pad(5, 2));                                          // change of mind
    CHECK(s.padLevel(pad(5, 2)) == 3 && s.padLevel(pad(2, 2)) == 0 && m.connectionCount() > 0);
    s.padPressed(pad(1, 3));                                          // overlaps the Output module: preview refused
    CHECK(s.softKey(0) && s.mode() == Mode::kMove && s.blockAt(0, 1).module == lfoId); // stays latched
    s.softKey(2);                                                     // cancel: nothing moved
    CHECK(s.mode() == Mode::kBrowse && s.blockAt(0, 1).module == lfoId);
    tap(s, 0, 1);
    s.softKey(1);
    s.padPressed(pad(5, 2));
    CHECK(s.softKey(1 + 0 - 1));                                      // Place
    CHECK(s.mode() == Mode::kBrowse && s.blockAt(5, 2).module == lfoId && !s.blockAt(0, 1).occupied);
    tap(s, 5, 2); s.softKey(1);                                       // move again, across a page change
    gotoPage(s, 1);
    CHECK(s.mode() == Mode::kMove && s.page() == 1);
    s.padPressed(pad(2, 2));
    CHECK(s.softKey(0) && s.mode() == Mode::kBrowse && s.page() == 1 && s.blockAt(2, 2).module == lfoId);
    gotoPage(s, 0);
    CHECK(s.page() == 0);
    gotoPage(s, 1);
    tap(s, 2, 2); s.softKey(1); s.padPressed(pad(2, 2)); s.softKey(0);  // stays where it is: fine
    CHECK(s.blockAt(2, 2).module == lfoId);
    {
        int before = m.connectionCount();
        tap(s, 2, 2);
        CHECK(s.softKey(2)); // Delete module (block row focused)
        CHECK(m.findModule(lfoId) == nullptr && m.connectionCount() == before - 1);
    }

    // ---- page selector: one button, hold it and press a pad ----
    gotoPage(s, 0);
    CHECK(std::strcmp(s.softKeyLabel(7), "Page 1") == 0 && std::strcmp(s.softKeyLabel(6), "") == 0 && std::strcmp(s.softKeyLabel(5), "") == 0);
    CHECK(s.softKey(7) && s.pageSelecting());
    // Export and Import sit on the same keys among the Page actions while Page is held
    CHECK(std::strcmp(s.softKeyLabel(5), "Export") == 0 && std::strcmp(s.softKeyLabel(6), "Import") == 0 &&
          std::strcmp(s.softKeyLabel(0), "Copy") == 0);
    CHECK(!s.arrow(Arrow::kDown) && !s.encoder(1));   // only the pads work while it is held
    CHECK(s.padLevel(0) == 3 && s.padLevel(1) == 0 && s.padLevel(2) == 0 && s.pageHasModules(0));  // current page lit; empty pages dark
    CHECK(s.padPressed(47) && s.page() == 47 && s.pageSelecting() && s.padLevel(47) == 3);
    CHECK(std::strcmp(s.softKeyLabel(7), "Page 48") == 0);
    CHECK(s.padPressed(12) && s.page() == 12);
    CHECK(s.softKeyReleased(7) && !s.pageSelecting());
    CHECK(!s.padPressed(48));
    CHECK(s.blockAt(0, 0).occupied == false && s.page() == 12);       // an empty page
    tap(s, 3, 3); CHECK(s.hasCursor());
    gotoPage(s, 5); CHECK(s.page() == 5 && !s.hasCursor());           // leaving the page clears the selection
    gotoPage(s, 0); CHECK(s.blockAt(1, 0).occupied);
    CHECK(kMaxPages == 48);

    // ---- option-dependent layouts ----
    {
        PatchModel m3; PatcherSession s3(m3);
        CHECK(place(s3, kOsc, 0, 0));
        const ModuleId o = s3.selectedModule();
        CHECK(place(s3, kLfo, 5, 0));
        const ModuleId l = s3.selectedModule();
        CHECK(place(s3, kOutput, 0, 2));
        const ModuleId out = s3.selectedModule();
        auto connect = [&](ModuleId sm, PortKey sp, ModuleId dm, PortKey dp) {
            Edit e; e.kind = EditKind::kConnect; e.connection.srcModule = sm; e.connection.srcPort = sp;
            e.connection.dstModule = dm; e.connection.dstPort = dp; e.connection.strength = 0.5f;
            return m3.apply(e) == EditResult::kOk; };
        auto setOpt = [&](ModuleId id, ValueKey k, float v, Edit* inv = nullptr) {
            Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = k; e.value = v;
            return m3.apply(e, inv); };
        CHECK(connect(o, 20, out, 10) && connect(l, 20, o, 10) && connect(l, 20, out, 11) && connect(l, 20, o, 101));
        CHECK(m3.connectionCount() == 4);

        // hiding FM In (osc option 4): width 3, Out moves one cell left, its connection to FM goes
        static Edit inv;
        CHECK(setOpt(o, 4, 0.0f, &inv) == EditResult::kOk);
        CHECK(m3.connectionCount() == 3 && inv.restoredConnectionCount == 1);
        CHECK(s3.blockAt(1, 0).desc && std::strcmp(s3.blockAt(1, 0).desc->label, "Duty") == 0);
        CHECK(std::strcmp(s3.blockAt(2, 0).desc->label, "Out") == 0 && !s3.blockAt(3, 0).occupied);
        CHECK(s3.blockAt(2, 0).blockIndex == 3 && s3.blockAt(2, 0).ordinal == 2 && s3.blockAt(2, 0).width == 3);
        CHECK(m3.moduleAtCell(0, 2, 0) == o && m3.moduleAtCell(0, 3, 0) == kInvalidModuleId);
        CHECK(m3.checkInvariants());
        // the wire that ended on FM In is gone; the Out wire still starts at the moved block
        { Link lk2; bool any = false; for (uint16_t i = 0; i < m3.connectionCount(); ++i) any |= s3.link(i, &lk2) && lk2.fromColumn == 2 && lk2.fromRow == 0; CHECK(any); }
        // connecting to the hidden block is refused
        CHECK(!connect(l, 20, o, 10));
        // undo: block and connection come back
        CHECK(m3.apply(inv) == EditResult::kOk && m3.connectionCount() == 4);
        CHECK(std::strcmp(s3.blockAt(1, 0).desc->label, "FM In") == 0 && std::strcmp(s3.blockAt(3, 0).desc->label, "Out") == 0);
        CHECK(m3.checkInvariants());

        // widening needs room: an LFO at columns 4.. blocks the Osc from growing after FM is off
        CHECK(setOpt(o, 4, 0.0f) == EditResult::kOk);
        CHECK(place(s3, kTrigger, 3, 0));             // two cells right behind the 3-wide Osc
        const ModuleId t = s3.selectedModule();
        (void)t;
        const uint16_t before = m3.connectionCount();
        CHECK(setOpt(o, 4, 1.0f) == EditResult::kPlacementOverlap && m3.connectionCount() == before);
        float fm = 9; m3.getValue(o, 4, &fm); CHECK(fm == 0.0f);

        // same through the patcher: the knob on the option row reports it and changes nothing
        tap(s3, 0, 0);
        for (int i = 0; i < 4; ++i) s3.arrow(Arrow::kDown);      // 3 blocks + option rows: FM In is the 2nd option
        CHECK(s3.paneCursor() == 4);
        CHECK(s3.encoder(1));
        CHECK(s3.statusLine()[0] != '\0');
        m3.getValue(o, 4, &fm); CHECK(fm == 0.0f);

        // hiding Output's In R (Channels: left) removes that connection; focus stays valid
        CHECK(s3.selectedModule() == o);
        tap(s3, 0, 2); tap(s3, 1, 2);
        for (int i = 0; i < 2; ++i) s3.arrow(Arrow::kDown);      // rows: 3 blocks, options Channels, Gain Ctl
        CHECK(s3.paneCursor() == 3);
        CHECK(s3.encoder(1));
        rowText(s3, 2, name, val); CHECK(std::strcmp(name, "Channels") == 0 && std::strcmp(val, "Left") == 0);
        CHECK(s3.paneRowCount() >= 2 + 2 && !s3.blockAt(2, 2).occupied);
        CHECK(std::strstr(s3.statusLine(), "removed") != nullptr);
        CHECK(m3.checkInvariants());
        // Sequencer: step blocks follow the Steps option (default 4 steps)
        CHECK(place(s3, kSeq, 0, 3));
        const ModuleId q = s3.selectedModule();
        CHECK(s3.blockAt(3, 3).occupied && std::strcmp(s3.blockAt(3, 3).desc->label, "Step 4") == 0 &&
              std::strcmp(s3.blockAt(4, 3).desc->label, "Gate In") == 0 && !s3.blockAt(6, 3).occupied);
        CHECK(setOpt(q, 20, 7.0f) == EditResult::kOk);           // 8 steps
        CHECK(std::strcmp(s3.blockAt(7, 3).desc->label, "Step 8") == 0 && std::strcmp(s3.blockAt(9, 3).desc->label, "Out") == 0);
        CHECK(setOpt(q, 22, 1.0f) == EditResult::kOk);           // gate out
        CHECK(setOpt(q, 21, 1.0f) == EditResult::kOk);           // restart: 12 blocks, the whole row
        CHECK(std::strcmp(s3.blockAt(11, 3).desc->label, "Gate") == 0);
        CHECK(place(s3, kVca, 9, 2));                            // 3 wide at the right edge
        const ModuleId v = s3.selectedModule();
        CHECK(setOpt(v, 2, 1.0f) == EditResult::kPlacementOverlap); // 2 channels: 5 blocks wrap onto the sequencer row
        CHECK(setOpt(q, 20, 0.0f) == EditResult::kOk);           // 1 step
        CHECK(s3.blockAt(0, 3).desc && std::strcmp(s3.blockAt(1, 3).desc->label, "Gate In") == 0);
        CHECK(setOpt(q, 21, 1.0f) == EditResult::kOk);           // restart shows in Gate mode only
        CHECK(std::strcmp(s3.blockAt(2, 3).desc->label, "Restart") == 0);
        CHECK(setOpt(q, 24, 1.0f) == EditResult::kOk);           // Index mode: Gate In and Restart give way to Index
        CHECK(std::strcmp(s3.blockAt(1, 3).desc->label, "Index") == 0 && std::strcmp(s3.blockAt(2, 3).desc->label, "Out") == 0);
        CHECK(setOpt(q, 27, 1.0f) == EditResult::kOk);           // trigger out
        CHECK(std::strcmp(s3.blockAt(3, 3).desc->label, "Gate") == 0 && std::strcmp(s3.blockAt(4, 3).desc->label, "Trig") == 0);
        CHECK(m3.checkInvariants());
    }

    // ---- fine key (Value: -10..10 V, step 0.01 V; fine is a tenth of that) ----
    {
        PatchModel m2; PatcherSession s2(m2);
        CHECK(place(s2, kValue, 0, 0));
        ModuleId v = s2.selectedModule();
        tap(s2, 0, 0);
        s2.setFine(true); CHECK(s2.encoder(3)); s2.setFine(false);
        float x = 0; m2.getValue(v, 1, &x); CHECK(std::fabs(x - 0.003f) < 1e-5f);
        char n2[24], v2[24]; s2.paneRow(static_cast<uint8_t>(s2.paneCursor()), n2, 24, v2, 24);
        CHECK(std::strstr(v2, "0.00") != nullptr);
        CHECK(s2.encoder(2)); m2.getValue(v, 1, &x); CHECK(std::fabs(x - 0.02f) < 1e-4f); // the coarse step snaps to the 0.01 V grid
    }

    // ---- chooser lists the catalog ----
    {
        PatchModel m2; PatcherSession s2(m2);
        s2.padPressed(pad(0, 0)); s2.padReleased(pad(0, 0)); s2.softKey(0);
        CHECK(s2.paneRowCount() == catalogCount());
        // by category (Interface, Analysis, Audio, CV, Effects), alphabetical inside a category
        s2.paneRow(0, name, 24, val, 24); CHECK(std::strcmp(val, "Interface 1") != 0 && std::strncmp(val, "Interface", 9) == 0);
        uint8_t lastCat = 0; bool ordered = true; char prev[24] = "";
        for (uint8_t p = 0; p < catalogCount(); ++p)
        {
            const uint8_t c = static_cast<uint8_t>(catalogDisplayCategory(p));
            s2.paneRow(p, name, 24, val, 24);
            if (c < lastCat) ordered = false;
            if (c == lastCat && p > 0 && strcasecmp(prev, name) > 0) ordered = false;
            lastCat = c; std::snprintf(prev, sizeof prev, "%s", name);
        }
        CHECK(ordered);
        CHECK(categoryFirstPosition(ModuleCategory::kInterface) == 0);
        uint8_t seenTypes = 0; for (uint8_t p = 0; p < catalogCount(); ++p) seenTypes += catalogDisplayAt(p) != nullptr;
        CHECK(seenTypes == catalogCount());
        for (uint8_t i = 0; i < catalogCount(); ++i) CHECK(catalogDisplayAt(catalogDisplayPosition(i)) == catalogAt(i));
        // Shift + Down jumps to the start of the next category, Shift + Up to the start of this one, then the previous
        s2.setFine(true);
        s2.arrow(Arrow::kDown); CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kAnalysis));
        s2.arrow(Arrow::kDown); CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kAudio));
        s2.setFine(false); s2.arrow(Arrow::kDown); s2.setFine(true);
        CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kAudio) + 1);
        s2.arrow(Arrow::kUp); CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kAudio));
        s2.arrow(Arrow::kUp); CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kAnalysis));
        for (int k = 0; k < 6; ++k) s2.arrow(Arrow::kDown);
        CHECK(s2.chooserIndex() == categoryFirstPosition(ModuleCategory::kEffects)); // the last category stays put
        CHECK(s2.insertKey() && s2.chooserIndex() == 0);                                // Shift + Insert = top
        s2.setFine(false); s2.arrow(Arrow::kDown); CHECK(!s2.insertKey() && s2.chooserIndex() == 1);
    }

    // ---- clipboard: module copy / paste, Shift + Delete, page copy / paste / clear ----
    {
        PatchModel m2; PatcherSession s2(m2); PatcherClipboard clip; clip.kind = PatcherClipboard::kEmpty;
        CHECK(s2.pasteKey()); CHECK(m2.moduleCount() == 0);              // no clipboard set: message only
        s2.setClipboard(&clip);
        s2.pasteKey(); CHECK(m2.moduleCount() == 0);                      // nothing copied yet
        CHECK(place(s2, kOsc, 0, 0));
        const ModuleId o1 = s2.selectedModule();
        Edit e; e.kind = EditKind::kSetValue; e.moduleId = o1; e.key = 1; e.value = 0.5f;
        CHECK(m2.apply(e) == EditResult::kOk);
        s2.copyKey();
        CHECK(clip.kind == PatcherClipboard::kModule);
        s2.pasteKey();                                                    // no cursor: first free place
        CHECK(m2.moduleCount() == 2);
        const ModuleId o2 = s2.selectedModule();
        CHECK(o2 != o1);
        float x = 0; m2.getValue(o2, 1, &x); CHECK(x == 0.5f);            // values carried over
        LayoutEntry le; CHECK(m2.getLayout(o2, &le) && le.column == 4 && le.row == 0); // Osc is 4 wide
        tap(s2, 0, 2); s2.pasteKey();                                     // cursor cell chosen
        CHECK(m2.moduleCount() == 3);
        CHECK(m2.getLayout(s2.selectedModule(), &le) && le.column == 0 && le.row == 2);
        CHECK(s2.deleteKey(true) && m2.moduleCount() == 3);              // nothing held: Delete only restores a default
        s2.padPressed(pad(0, 2));                                         // hold the module's pad ...
        CHECK(s2.holding());
        s2.deleteKey(false); CHECK(m2.moduleCount() == 3);                        // (module delete switched off, e.g. Interaction mode)
        CHECK(s2.deleteKey(true)); CHECK(m2.moduleCount() == 2);          // ... and Delete removes that module
        s2.padReleased(pad(0, 2)); CHECK(!s2.holding());
        CHECK(m2.checkInvariants());

        // page copy: two modules and a link, paste onto an empty page
        PatchModel m3; PatcherSession s3(m3); s3.setClipboard(&clip);
        CHECK(place(s3, kLfo, 0, 0)); const ModuleId l = s3.selectedModule();
        CHECK(place(s3, kOsc, 0, 1)); const ModuleId o = s3.selectedModule();
        Edit c; c.kind = EditKind::kConnect; c.connection.srcModule = l; c.connection.dstModule = o;
        { const ModuleTypeDescriptor* lt = catalogAt(kLfo); const ModuleTypeDescriptor* ot = catalogAt(kOsc);
          for (uint8_t i = 0; i < lt->portCount; ++i) if (lt->ports[i].direction == PortDirection::kOutput) { c.connection.srcPort = lt->ports[i].key; break; }
          for (uint8_t i = 0; i < ot->portCount; ++i) if (ot->ports[i].direction == PortDirection::kInput) { c.connection.dstPort = ot->ports[i].key; break; } }
        c.connection.strength = 0.5f;
        CHECK(m3.apply(c) == EditResult::kOk);
        s3.softKey(7); CHECK(std::strcmp(s3.softKeyLabel(0), "Copy") == 0 && std::strcmp(s3.softKeyLabel(1), "Paste") == 0 && std::strcmp(s3.softKeyLabel(2), "Delete") == 0 && std::strcmp(s3.softKeyLabel(3), "") == 0 && std::strcmp(s3.softKeyLabel(5), "Export") == 0 && std::strcmp(s3.softKeyLabel(6), "Import") == 0 && std::strcmp(s3.softKeyLabel(7), "Page 1") == 0); s3.copyKey(); CHECK(clip.kind != PatcherClipboard::kPage); s3.softKey(0); s3.softKeyReleased(7);
        CHECK(clip.kind == PatcherClipboard::kPage && clip.moduleCount == 2 && clip.connectionCount == 1);
        gotoPage(s3, 1);
        s3.softKey(7); s3.pasteKey(); CHECK(m3.moduleCount() == 2); s3.softKey(1); s3.softKeyReleased(7);
        CHECK(m3.moduleCount() == 4 && m3.connectionCount() == 2);
        CHECK(std::fabs(m3.connectionAt(1).strength - 0.5f) < 1e-6f && m3.connectionAt(1).srcModule != l);
        CHECK(m3.checkInvariants());
        s3.softKey(7); s3.softKey(1); s3.softKeyReleased(7);              // page 2 no longer empty
        CHECK(m3.moduleCount() == 4);
        // clearing the page asks first: Cancel keeps it, Clear removes the page's modules and their links
        s3.softKey(7); CHECK(!s3.deleteKey(true) && s3.mode() == Mode::kBrowse); s3.softKey(2); s3.softKeyReleased(7);
        CHECK(s3.mode() == Mode::kConfirmClear && m3.moduleCount() == 4);
        CHECK(std::strcmp(s3.softKeyLabel(0), "Clear") == 0 && std::strcmp(s3.softKeyLabel(2), "Cancel") == 0);
        s3.padPressed(pad(5, 3)); s3.arrow(Arrow::kDown); s3.encoder(1);  // everything but the soft keys is ignored
        CHECK(s3.mode() == Mode::kConfirmClear && m3.moduleCount() == 4);
        s3.softKey(2); CHECK(s3.mode() == Mode::kBrowse && m3.moduleCount() == 4);
        s3.softKey(7); s3.softKey(2); s3.softKeyReleased(7);
        s3.softKey(0); CHECK(s3.mode() == Mode::kBrowse && m3.moduleCount() == 2 && m3.connectionCount() == 1);
        s3.softKey(7); s3.softKey(2); CHECK(s3.mode() == Mode::kBrowse); s3.softKeyReleased(7); // already empty
        CHECK(m3.checkInvariants());

        // links to modules on other pages are never part of a page copy or export, and stay where they were
        {
            PatchModel mx; PatcherSession sx(mx); static PatcherClipboard cx; cx.kind = PatcherClipboard::kEmpty; sx.setClipboard(&cx);
            CHECK(place(sx, kLfo, 0, 0)); const ModuleId a = sx.selectedModule();
            CHECK(place(sx, kOsc, 0, 1)); const ModuleId b = sx.selectedModule();
            gotoPage(sx, 1);
            CHECK(place(sx, kOsc, 0, 0)); const ModuleId far = sx.selectedModule();
            Edit e1; e1.kind = EditKind::kConnect; e1.connection.strength = 1.0f;
            { const ModuleTypeDescriptor* lt = catalogAt(kLfo); const ModuleTypeDescriptor* ot = catalogAt(kOsc);
              for (uint8_t i = 0; i < lt->portCount; ++i) if (lt->ports[i].direction == PortDirection::kOutput) { e1.connection.srcPort = lt->ports[i].key; break; }
              for (uint8_t i = 0; i < ot->portCount; ++i) if (ot->ports[i].direction == PortDirection::kInput) { e1.connection.dstPort = ot->ports[i].key; break; } }
            e1.connection.srcModule = a; e1.connection.dstModule = b; CHECK(mx.apply(e1) == EditResult::kOk);  // inside page 1
            e1.connection.dstModule = far; CHECK(mx.apply(e1) == EditResult::kOk);                            // page 1 -> page 2
            CHECK(mx.connectionCount() == 2);
            gotoPage(sx, 0);
            sx.softKey(7); sx.softKey(0); sx.softKeyReleased(7);
            CHECK(cx.kind == PatcherClipboard::kPage && cx.moduleCount == 2 && cx.connectionCount == 1);      // only the internal link
            static PatcherClipboard ex; ex.kind = PatcherClipboard::kEmpty;
            CHECK(sx.exportPage(&ex) && ex.connectionCount == 1);
            gotoPage(sx, 2); sx.softKey(7); sx.softKey(1); sx.softKeyReleased(7);
            CHECK(mx.moduleCount() == 5 && mx.connectionCount() == 3);                                        // 2 originals + 1 internal copy
            for (uint16_t i = 0; i < mx.connectionCount(); ++i)
            {
                LayoutEntry l1, l2;
                CHECK(mx.getLayout(mx.connectionAt(i).srcModule, &l1) && mx.getLayout(mx.connectionAt(i).dstModule, &l2));
                if (mx.connectionAt(i).srcModule != a) CHECK(l1.page == l2.page);                              // the copy never links across pages
            }
            CHECK(mx.checkInvariants());
        }
        gotoPage(s3, 0); CHECK(s3.pageHasModules(0));
    }

    // ---- page files: export, serialise, corrupt, import ----
    {
        PatchModel ma; PatcherSession sa(ma);
        CHECK(place(sa, kLfo, 0, 0)); const ModuleId l = sa.selectedModule();
        CHECK(place(sa, kOsc, 0, 1)); const ModuleId o = sa.selectedModule();
        Edit e; e.kind = EditKind::kSetValue; e.moduleId = o; e.key = 1; e.value = 0.25f; CHECK(ma.apply(e) == EditResult::kOk);
        Edit c; c.kind = EditKind::kConnect; c.connection.srcModule = l; c.connection.dstModule = o; c.connection.strength = -0.5f;
        { const ModuleTypeDescriptor* lt = catalogAt(kLfo); const ModuleTypeDescriptor* ot = catalogAt(kOsc);
          for (uint8_t i = 0; i < lt->portCount; ++i) if (lt->ports[i].direction == PortDirection::kOutput) { c.connection.srcPort = lt->ports[i].key; break; }
          for (uint8_t i = 0; i < ot->portCount; ++i) if (ot->ports[i].direction == PortDirection::kInput) { c.connection.dstPort = ot->ports[i].key; break; } }
        CHECK(ma.apply(c) == EditResult::kOk);
        Edit nm; nm.kind = EditKind::kSetPageName; nm.page = 0; std::strcpy(nm.name, "Bass voice"); CHECK(ma.apply(nm) == EditResult::kOk);

        static PatcherClipboard out, back;
        out.kind = PatcherClipboard::kEmpty; back.kind = PatcherClipboard::kEmpty;
        { PatchModel mE; PatcherSession sE(mE); CHECK(!sE.exportPage(&out) && out.kind == PatcherClipboard::kEmpty); } // empty page
        CHECK(sa.exportPage(&out) && out.kind == PatcherClipboard::kPage && out.moduleCount == 2 && out.connectionCount == 1);
        uint8_t buf[storage::kMaxPageFileBytes];
        const size_t n = storage::serializePage(out, buf, sizeof(buf));
        CHECK(n > 16 && n < sizeof(buf));
        { uint8_t tiny[20]; CHECK(storage::serializePage(out, tiny, sizeof(tiny)) == 0); }
        CHECK(storage::deserializePage(buf, n, &back) == storage::PageFileResult::kOk && back.moduleCount == 2 &&
              back.connectionCount == 1 && std::strcmp(back.pageName, "Bass voice") == 0);
        PatchModel mb; PatcherSession sb(mb);
        CHECK(sb.importPage(back) && mb.moduleCount() == 2 && mb.connectionCount() == 1 && std::fabs(mb.connectionAt(0).strength + 0.5f) < 1e-6f);
        CHECK(std::strcmp(mb.pageName(0), "Bass voice") == 0 && mb.checkInvariants());
        CHECK(!sb.importPage(back) && mb.moduleCount() == 2); // not empty: refused
        // corruption is caught and leaves the patch alone
        { uint8_t bad[storage::kMaxPageFileBytes]; std::memcpy(bad, buf, n); bad[n - 3] ^= 0x40;
          PatcherClipboard t; t.kind = PatcherClipboard::kEmpty;
          CHECK(storage::deserializePage(bad, n, &t) == storage::PageFileResult::kBadChecksum && t.kind == PatcherClipboard::kEmpty);
          CHECK(storage::deserializePage(buf, 10, &t) == storage::PageFileResult::kTooShort);
          CHECK(storage::deserializePage(buf, n - 1, &t) == storage::PageFileResult::kTooShort);
          std::memcpy(bad, buf, n); bad[0] = 'X'; CHECK(storage::deserializePage(bad, n, &t) == storage::PageFileResult::kBadMagic); }
        // a page whose module type is unknown rolls back completely
        { PatcherClipboard t = back; t.mods[1].typeId = 0x7FFF; PatchModel mc; PatcherSession sc(mc);
          CHECK(!sc.importPage(t) && mc.moduleCount() == 0 && mc.connectionCount() == 0); }
        // exported page 2 imports onto another page of a patch that has modules elsewhere
        { gotoPage(sb, 3); CHECK(sb.importPage(back) && mb.moduleCount() == 4 && mb.checkInvariants()); }
    }
    CHECK(m.checkInvariants());

    std::printf("session check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
