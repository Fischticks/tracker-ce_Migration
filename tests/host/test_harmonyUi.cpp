// Host tests for the dependency-free Harmony pad dispatch seam, runtime model adapter,
// and Config navigation model.
//
// Build:
//   g++ -std=c++17 -Wall -Wextra -DMOD_CHORD_PAD_HARMONY -Icore/interface -Icore/source/harmonyEngine \
//       tests/host/test_harmonyUi.cpp core/interface/harmony/harmonyPadContext.cpp \
//       core/interface/harmony/harmonyConfigModel.cpp core/interface/harmony/harmonyModel.cpp \
//       core/source/harmonyEngine/*.cpp -o /tmp/test_harmonyUi && /tmp/test_harmonyUi

#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyModel.h"
#include "harmony/harmonyPadContext.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;
#define CHECK(c)                                                                                 \
    do                                                                                           \
    {                                                                                            \
        checks++;                                                                                \
        if (!(c))                                                                                \
        {                                                                                        \
            failures++;                                                                          \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                                \
        }                                                                                        \
    } while (0)

using namespace harmonyPad;

int main()
{
    // --- mode state ---------------------------------------------------------------------------
    CHECK(mode() == Mode::Default);
    setMode(Mode::Harmony);
    CHECK(mode() == Mode::Harmony);
    setMode(Mode::Default);
    CHECK(mode() == Mode::Default);

    // --- pad -> cell mapping covers all 48 pads exactly once ---------------------------------
    bool seen[kColumns][kRows] = {};
    for (uint8_t pad = 0; pad < kPads; ++pad)
    {
        uint8_t col = 99, voice = 99;
        CHECK(padToCell(pad, col, voice));
        CHECK(col < kColumns && voice < kRows);
        CHECK(!seen[col][voice]);
        seen[col][voice] = true;
        CHECK(col == pad % 12);
    }
    uint8_t col = 0, voice = 0;
    CHECK(!padToCell(kPads, col, voice));
    CHECK(padToCell(0, col, voice) && col == 0 && voice == 3);
    CHECK(padToCell(47, col, voice) && col == 11 && voice == 0);

    // --- dispatch preserves stock behavior and maps valid Harmony pads ------------------------
    NoteGrid grid;
    grid.valid = true;
    for (uint8_t c = 0; c < kColumns; ++c)
    {
        for (uint8_t v = 0; v < kRows; ++v)
        {
            grid.notes[c][v] = static_cast<uint8_t>(48 + c + v * 12);
        }
    }
    for (uint8_t pad = 0; pad < kPads; ++pad)
    {
        const uint8_t stock = static_cast<uint8_t>(10 + pad);
        CHECK(resolveNote(Mode::Default, pad, false, stock, grid) == stock);
        CHECK(resolveNote(Mode::Default, pad, true, stock, grid) == stock);
        CHECK(resolveNote(Mode::Harmony, pad, true, stock, grid) == stock);
        uint8_t c = 0, v = 0;
        CHECK(padToCell(pad, c, v));
        CHECK(resolveNote(Mode::Harmony, pad, false, stock, grid) == grid.notes[c][v]);
    }
    CHECK(resolveNote(Mode::Harmony, 48, false, 77, grid) == 77);
    CHECK(resolveNote(Mode::Harmony, 255, false, 77, grid) == 77);
    grid.valid = false;
    CHECK(resolveNote(Mode::Harmony, 0, false, 77, grid) == 77);

    // --- integrated engine/model smoke test ---------------------------------------------------
    CHECK(!harmonyModel::hasGenerated());
    CHECK(strcmp(harmonyModel::statusLabel(), "Empty") == 0);
    harmonyModel::Settings settings = harmonyModel::getSettings();
    CHECK(settings.key == 0 && settings.scale == 0);
    CHECK(settings.adventurousness == 2 && settings.voiceLeadingFreedom == 2);
    CHECK(settings.low == 36 && settings.high == 84);
    CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
    CHECK(harmonyModel::hasGenerated() && harmonyModel::noteGrid().valid);
    CHECK(strcmp(harmonyModel::statusLabel(), "Ready") == 0);
    const uint32_t firstSeed = harmonyModel::lastSeed();
    for (uint8_t c = 0; c < kColumns; ++c)
    {
        CHECK(harmonyModel::chordLabel(c)[0] != 0);
        CHECK(harmonyModel::qualityLabel(c)[0] != 0);
        CHECK(harmonyModel::functionLabel(c)[0] != 0);
        CHECK(harmonyModel::spanLabel(c)[0] != 0);
        uint8_t previous = 0;
        for (uint8_t v = 0; v < kRows; ++v)
        {
            const uint8_t note = harmonyModel::noteAt(c, v);
            CHECK(note > previous);
            previous = note;
            CHECK(harmonyModel::noteRoleLabel(c, v)[0] != 0);
        }
    }
    settings.key = 7; settings.scale = 1; settings.adventurousness = 4;
    settings.voiceLeadingFreedom = 1; settings.low = 43; settings.high = 79;
    CHECK(harmonyModel::setSettings(settings));
    CHECK(strcmp(harmonyModel::statusLabel(), "Needs Generate") == 0);
    CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
    CHECK(harmonyModel::lastSeed() == firstSeed + 1);
    CHECK(strcmp(harmonyModel::statusLabel(), "Ready") == 0);
    for (uint8_t c = 0; c < kColumns; ++c)
    {
        uint8_t previous = 0;
        for (uint8_t v = 0; v < kRows; ++v)
        {
            const uint8_t note = harmonyModel::noteAt(c, v);
            CHECK(note >= 43 && note <= 79 && note > previous);
            previous = note;
        }
    }
    settings.high = 42;
    CHECK(!harmonyModel::setSettings(settings));
    for (uint8_t pad = 0; pad < kPads; ++pad)
    {
        uint8_t c = 0, v = 0;
        CHECK(padToCell(pad, c, v));
        CHECK(resolveNote(Mode::Harmony, pad, false, 60, harmonyModel::noteGrid()) == harmonyModel::noteAt(c, v));
    }
    {
        const uint32_t gen = harmonyModel::loadGeneration();
        harmonyModel::resetToDefaults();
        CHECK(harmonyModel::loadGeneration() == gen + 1);
    }
    CHECK(!harmonyModel::hasGenerated());
    CHECK(strcmp(harmonyModel::statusLabel(), "Empty") == 0);

    // --- Config navigation model ----------------------------------------------------------------
    namespace hc = harmonyConfig;
    using hc::State;
    using hc::Special;
    using hc::kFieldTotal;
    using hc::kGroups;
    using hc::moveFocus;
    using hc::jumpGroup;
    using hc::moveColumn;
    using hc::changeValue;
    using hc::isEditable;
    using hc::field;
    using hc::group;
    using hc::focusGroup;
    using hc::focusField;

    State s;
    CHECK(s.focus == 0 && s.column == 0);
    CHECK(s.value[6] == 2 && s.value[9] == 2 && s.value[13] == 2);
    moveFocus(s, -1);
    CHECK(s.focus == 0);
    for (int i = 0; i < 100; ++i)
        moveFocus(s, 1);
    CHECK(s.focus == kFieldTotal - 1);
    s = State();
    jumpGroup(s, 1);
    CHECK(focusGroup(s) == 1 && focusField(s) == 0);
    jumpGroup(s, -1);
    jumpGroup(s, -1);
    CHECK(focusGroup(s) == 0);
    for (int i = 0; i < 20; ++i)
        jumpGroup(s, 1);
    CHECK(focusGroup(s) == kGroups - 1);

    s = State();
    moveColumn(s, -1);
    CHECK(s.column == 0);
    for (int i = 0; i < 40; ++i)
        moveColumn(s, 1);
    CHECK(s.column == kColumns - 1);

    s = State();
    s.focus = 5;
    CHECK(isEditable(0));                                  // Length is now editable
    CHECK(!isEditable(5) && !changeValue(s, 1));           // Scope is the one intentionally read-only field
    s.focus = 3;
    CHECK(isEditable(3));
    CHECK(changeValue(s, 1) && s.value[3] == 1);
    CHECK(changeValue(s, 50) && s.value[3] == field(3).count - 1);
    CHECK(!changeValue(s, 1));
    CHECK(changeValue(s, -100) && s.value[3] == 0);
    CHECK(!changeValue(s, -1));
    for (uint8_t g = 0; g < kGroups; ++g)
        CHECK(group(g).title != nullptr);
    CHECK(field(15).special == Special::SelectedChordName);
    CHECK(field(19).special == Special::SelectedNotePitch);
    CHECK(isEditable(15) && !isEditable(19));   // Chord is the anchor selector; Pitch stays read-only
    for (uint8_t i = 0; i < kFieldTotal; ++i)
    {
        const hc::Field& f = field(i);
        CHECK(f.name != nullptr);
        if (f.special == Special::None)
            CHECK(f.values != nullptr && f.count >= 2);
        if (f.special == Special::ReadOnly)
            CHECK(f.values != nullptr && f.values[0] != nullptr);
    }

    // --- Task: every editable Config field reaches the engine ---------------------------------------
    {
        using harmonyModel::Settings;
        harmonyModel::resetToDefaults();
        State c;
        // defaults map to the documented defaults
        Settings d = harmonyModel::settingsFromConfig(c);
        CHECK(d.length == 12 && d.source == 0 && !d.fixedSeed && d.optimizeProgression && d.scoring == 0);
        // every non-read-only, non-special field must exist and change what the model sends to the engine
        int editable = 0;
        for (uint8_t i = 0; i < kFieldTotal; ++i)
            if (isEditable(i)) ++editable;
        CHECK(editable == 16);   // Length Key Scale Adventure Source Variation Freedom Optimize Scoring Low High Chord(anchor) Voice Cadence Vocab Influence
        struct Probe { uint8_t idx; int delta; };
        const Probe probes[] = {{hc::kLength, -4}, {hc::kKey, 3}, {hc::kScale, 1}, {hc::kAdventure, 1}, {hc::kFreedom, -1},
                                {hc::kVariation, 1}, {hc::kOptimize, 1}, {hc::kScoring, 1}, {hc::kLow, 2}, {hc::kHigh, -1}};
        for (const Probe& p : probes)
        {
            State t;
            t.focus = p.idx;
            CHECK(changeValue(t, static_cast<int16_t>(p.delta)));
            Settings x = harmonyModel::settingsFromConfig(t);
            CHECK(!(x.length == d.length && x.key == d.key && x.scale == d.scale && x.adventurousness == d.adventurousness &&
                    x.voiceLeadingFreedom == d.voiceLeadingFreedom && x.fixedSeed == d.fixedSeed &&
                    x.optimizeProgression == d.optimizeProgression && x.scoring == d.scoring && x.low == d.low && x.high == d.high));
            CHECK(harmonyModel::setSettings(x));
            CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
        }
        // values actually consumed by the engine
        {   State t; t.focus = hc::kLength; changeValue(t, -6);      // 6 positions
            harmonyModel::setSettings(harmonyModel::settingsFromConfig(t));
            CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
            CHECK(harmonyModel::progressionLength() == 6);
            CHECK(harmonyModel::chordLabel(5)[0] != 0 && harmonyModel::chordLabel(6)[0] == 0);
            CHECK(harmonyModel::noteAt(6, 0) == 0);
            CHECK(!(harmonyModel::noteGrid().usedMask & (1u << 6)) && (harmonyModel::noteGrid().usedMask & (1u << 5)));
            CHECK(resolveNote(Mode::Harmony, 6, false, 60, harmonyModel::noteGrid()) != 0);      // unused column: stock note
        }
        {   // Optimize + Scoring really change the engine result
            State a, b;
            harmonyModel::setSettings(harmonyModel::settingsFromConfig(a));
            auto run = [&](State& st) {
                st.focus = hc::kVariation; if (st.value[hc::kVariation] == 0) changeValue(st, 1);
                harmonyModel::setSettings(harmonyModel::settingsFromConfig(st));
                harmonyModel::initializeProgression();
                harmonyModel::generate();
                int sum = 0; for (uint8_t c = 0; c < 12; ++c) for (uint8_t v = 0; v < 4; ++v) sum += harmonyModel::noteAt(c, v) * (c + 1) * (v + 3);
                return sum;
            };
            b.focus = hc::kScoring; changeValue(b, 1);
            CHECK(run(a) != run(b));
            State o; o.focus = hc::kOptimize; changeValue(o, 1);
            CHECK(run(a) != run(o));
        }
        {   // Fixed seed repeats; New seed advances
            State t; t.focus = hc::kVariation;
            harmonyModel::setSettings(harmonyModel::settingsFromConfig(t));
            harmonyModel::generate(); uint32_t s1 = harmonyModel::lastSeed(); harmonyModel::generate();
            CHECK(harmonyModel::lastSeed() == s1 + 1);
            changeValue(t, 1);
            harmonyModel::setSettings(harmonyModel::settingsFromConfig(t));
            harmonyModel::generate(); uint32_t s2 = harmonyModel::lastSeed(); harmonyModel::generate();
            CHECK(harmonyModel::lastSeed() == s2);
        }
        // Source names match the engine preset table; Source <-> Length coupling
        const hc::Field& src = field(hc::kSource);
        CHECK(src.count == 1 + harmonyEngine::presetCount());
        CHECK(strcmp(src.values[0], "Generated") == 0);
        for (uint8_t i = 0; i < harmonyEngine::presetCount(); ++i)
        {
            CHECK(strcmp(src.values[1 + i], harmonyEngine::preset(i).name) == 0);
            CHECK(strlen(harmonyEngine::preset(i).name) <= 13);
        }
        State t; t.focus = hc::kSource;
        CHECK(changeValue(t, 5));                                   // ii-V-I
        CHECK(hc::lengthValue(t) == 3 && t.value[hc::kLength] == 2);
        t.focus = hc::kLength;
        CHECK(changeValue(t, 4));                                   // editing Length leaves the preset
        CHECK(t.value[hc::kSource] == 0 && hc::lengthValue(t) == 7);
        t.focus = hc::kSource; changeValue(t, 100);                 // the last preset (Octatonic m3, 4 chords)
        CHECK(t.value[hc::kSource] == harmonyEngine::presetCount() && hc::lengthValue(t) == 4);
        t.value[hc::kSource] = 7; CHECK(hc::lengthValue(t) == 12);   // 12-bar blues
    }

    // --- Task: presets, Clear and Initialize ---------------------------------------------------------
    {
        using harmonyModel::ProgressionState;
        State t; t.focus = hc::kKey; changeValue(t, 7);              // G
        t.focus = hc::kFreedom; changeValue(t, 1);
        harmonyModel::setSettings(harmonyModel::settingsFromConfig(t));
        harmonyModel::clearProgression();
        CHECK(harmonyModel::progressionState() == ProgressionState::Empty && harmonyModel::progressionLength() == 0);
        CHECK(!harmonyModel::hasGenerated() && strcmp(harmonyModel::statusLabel(), "Empty") == 0);
        for (uint8_t c = 0; c < kColumns; ++c)
            CHECK(harmonyModel::chordLabel(c)[0] == 0 && harmonyModel::noteAt(c, 0) == 0);
        CHECK(!harmonyModel::noteGrid().valid);
        harmonyModel::initializeProgression();
        CHECK(harmonyModel::progressionState() == ProgressionState::Initialized && harmonyModel::progressionLength() == 12);
        CHECK(!harmonyModel::hasGenerated() && strcmp(harmonyModel::statusLabel(), "Initialized") == 0);
        CHECK(strcmp(harmonyModel::chordLabel(0), "--") == 0 && strcmp(harmonyModel::chordLabel(11), "--") == 0);
        CHECK(!harmonyModel::noteGrid().valid && harmonyModel::noteAt(0, 0) == 0);
        CHECK(harmonyModel::getSettings().key == 7 && harmonyModel::getSettings().voiceLeadingFreedom == 3);   // settings kept
        // initialise with a preset selected: preset length is reserved
        State p = t; p.focus = hc::kSource; changeValue(p, 4);       // I-IV-V
        harmonyModel::setSettings(harmonyModel::settingsFromConfig(p));
        harmonyModel::initializeProgression();
        CHECK(harmonyModel::progressionLength() == 3 && strcmp(harmonyModel::chordLabel(3), "") == 0);
        // generate -> Generated; clear again removes everything
        CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok && harmonyModel::progressionState() == ProgressionState::Generated);
        CHECK(strcmp(harmonyModel::chordLabel(0), "I") == 0 && strcmp(harmonyModel::chordLabel(1), "IV") == 0 && strcmp(harmonyModel::chordLabel(2), "V") == 0);
        harmonyModel::clearProgression();
        CHECK(!harmonyModel::hasGenerated() && harmonyModel::noteAt(0, 0) == 0 && !harmonyModel::noteGrid().valid);
        CHECK(harmonyModel::getSettings().source == 4 && harmonyModel::getSettings().key == 7);
        // failed generation keeps the previous complete result (no partial output)
        harmonyModel::setSettings(harmonyModel::settingsFromConfig(t));
        CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
        uint8_t before[12][4];
        for (uint8_t c = 0; c < 12; ++c) for (uint8_t v = 0; v < 4; ++v) before[c][v] = harmonyModel::noteAt(c, v);
        harmonyModel::Settings narrow = harmonyModel::getSettings(); narrow.low = 60; narrow.high = 63;
        CHECK(harmonyModel::setSettings(narrow));
        CHECK(harmonyModel::generate() != harmonyEngine::Status::Ok);
        for (uint8_t c = 0; c < 12; ++c) for (uint8_t v = 0; v < 4; ++v) CHECK(before[c][v] == harmonyModel::noteAt(c, v));
    }


    // --- Musicality pass: harmonic anchors through Config -> model -> engine ---------------------------------------
    {
        using harmonyModel::Settings;
        harmonyModel::resetToDefaults();
        State c; c.value[hc::kLength] = 7;                  // 8 positions
        c.value[hc::kKey] = 0; c.value[hc::kScale] = 0;
        // no anchors: normal generation, settings carry no anchors
        Settings s0 = harmonyModel::settingsFromConfig(c);
        for (uint8_t i = 0; i < 12; ++i) CHECK(s0.anchor[i] == 0);
        CHECK(harmonyModel::setSettings(s0) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        // Chord field: Auto -> Lock -> I -> I7 -> ii ... and back; stored per column
        c.focus = hc::kChord; c.column = 0;
        CHECK(changeValue(c, 1) && c.anchor[0] == hc::kAnchorLock);
        CHECK(changeValue(c, 1) && c.anchor[0] == hc::kAnchorLockVoicing);
        CHECK(changeValue(c, 1) && c.anchor[0] == hc::kAnchorFirstDegree);
        CHECK(changeValue(c, 100) && c.anchor[0] == hc::kAnchorOptions - 1);
        CHECK(!changeValue(c, 1) && changeValue(c, -100) && c.anchor[0] == 0 && c.anchor[1] == 0);
        // explicit anchors: first = vi7 (option 2 + 2*5 + 1), column 5 = IV, last (7) = V7
        c.column = 0; c.anchor[0] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 5 + 1);
        c.anchor[5] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 3);
        c.anchor[7] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 4 + 1);
        c.anchor[10] = static_cast<uint8_t>(hc::kAnchorFirstDegree);            // beyond length 8: ignored
        Settings s1 = harmonyModel::settingsFromConfig(c);
        CHECK(s1.anchor[0] == c.anchor[0] && s1.anchor[10] == c.anchor[10]);
        CHECK(harmonyModel::setSettings(s1));
        CHECK(strcmp(harmonyModel::chordFieldLabel(0), "*vi7") == 0 && strcmp(harmonyModel::chordFieldLabel(7), "*V7") == 0);
        CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
        CHECK(strcmp(harmonyModel::chordLabel(0), "vi7") == 0 && strcmp(harmonyModel::chordLabel(5), "IV") == 0 && strcmp(harmonyModel::chordLabel(7), "V7") == 0);
        CHECK(strcmp(harmonyModel::chordFieldLabel(3), harmonyModel::chordLabel(3)) == 0);   // un-anchored column shows the generated chord
        CHECK(harmonyModel::noteAt(0, 0) != 0 && harmonyModel::noteAt(7, 3) != 0 && harmonyModel::noteAt(10, 0) == 0);
        // other positions follow the seed; anchors stay put across new seeds
        bool varied = false; char first[24];
        snprintf(first, sizeof first, "%s", harmonyModel::chordLabel(2));
        for (int k = 0; k < 8; ++k) {
            CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
            CHECK(strcmp(harmonyModel::chordLabel(0), "vi7") == 0 && strcmp(harmonyModel::chordLabel(5), "IV") == 0 && strcmp(harmonyModel::chordLabel(7), "V7") == 0);
            if (strcmp(first, harmonyModel::chordLabel(2)) != 0) varied = true;
        }
        CHECK(varied);
        // Lock: captures the generated chord's identity at that column; with nothing generated there it is refused
        CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
        char lockedName[24]; snprintf(lockedName, sizeof lockedName, "%s", harmonyModel::chordLabel(3));
        CHECK(harmonyModel::lockColumn(3) && !harmonyModel::lockColumn(11));
        c.anchor[3] = hc::kAnchorLock;
        CHECK(harmonyModel::setSettings(harmonyModel::settingsFromConfig(c)));
        for (int k = 0; k < 6; ++k) { CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok); CHECK(strcmp(harmonyModel::chordLabel(3), lockedName) == 0); }
        char want[28]; snprintf(want, sizeof want, "*%s", lockedName);
        CHECK(strcmp(harmonyModel::chordFieldLabel(3), want) == 0);
        // a preset's harmony is fixed: anchors do not apply to it
        State p = c; p.focus = hc::kSource; changeValue(p, 1);      // I-V-vi-IV
        CHECK(harmonyModel::setSettings(harmonyModel::settingsFromConfig(p)) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        CHECK(strcmp(harmonyModel::chordLabel(0), "I") == 0 && strcmp(harmonyModel::chordLabel(1), "V") == 0);
        // an anchor that cannot be voiced inside the pitch range fails cleanly and keeps the previous result
        CHECK(harmonyModel::setSettings(harmonyModel::settingsFromConfig(c)) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        uint8_t keep[12][4]; char keepName[12][24];
        for (uint8_t col = 0; col < 12; ++col) { snprintf(keepName[col], 24, "%s", harmonyModel::chordLabel(col)); for (uint8_t v = 0; v < 4; ++v) keep[col][v] = harmonyModel::noteAt(col, v); }
        Settings bad = harmonyModel::getSettings(); bad.low = 60; bad.high = 63;
        CHECK(harmonyModel::setSettings(bad) && harmonyModel::generate() == harmonyEngine::Status::ImpossiblePosition);
        CHECK(strcmp(harmonyModel::statusLabel(), "Failed; previous kept") == 0);
        for (uint8_t col = 0; col < 12; ++col) { CHECK(strcmp(keepName[col], harmonyModel::chordLabel(col)) == 0); for (uint8_t v = 0; v < 4; ++v) CHECK(keep[col][v] == harmonyModel::noteAt(col, v)); }
        // invalid anchor option rejected by the model
        Settings inv = harmonyModel::getSettings(); inv.low = 36; inv.high = 84; inv.anchor[2] = hc::kAnchorOptions;
        CHECK(!harmonyModel::setSettings(inv));
        // regeneration still replaces everything un-anchored (no silent preservation of generated data)
        Settings ok = harmonyModel::settingsFromConfig(c); for (uint8_t i = 0; i < 12; ++i) ok.anchor[i] = 0;
        CHECK(harmonyModel::setSettings(ok) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        CHECK(strcmp(harmonyModel::chordLabel(0), "I") == 0 || strcmp(harmonyModel::chordLabel(0), "Imaj7") == 0 || strcmp(harmonyModel::chordLabel(0), "I7") == 0);
    }

    // --- Scale generalization: the Config list, model and engine agree on the eight scales ------------------------
    {
        using harmonyModel::Settings;
        const hc::Field& sf = hc::field(hc::kScale);
        CHECK(sf.count == static_cast<uint8_t>(harmonyEngine::Scale::kCount) && sf.count == 8);
        for (uint8_t i = 0; i < sf.count; ++i) { CHECK(strlen(sf.values[i]) > 0 && strlen(sf.values[i]) <= 13); }
        CHECK(strcmp(sf.values[0], "Major") == 0 && strcmp(sf.values[1], "Natural minor") == 0 && strcmp(sf.values[2], "Dorian") == 0);
        harmonyModel::resetToDefaults();
        State c; c.value[hc::kLength] = 7;
        c.focus = hc::kScale;
        for (uint8_t i = 0; i < 8; ++i) {
            c.value[hc::kScale] = i;
            Settings st = harmonyModel::settingsFromConfig(c);
            CHECK(st.scale == i);
            CHECK(harmonyModel::setSettings(st) && harmonyModel::generate() == harmonyEngine::Status::Ok);
            // the opening chord is the tonic of the chosen scale and every column has four playable notes
            const char* first = harmonyModel::chordLabel(0);
            CHECK(first[0] == 'I' || first[0] == 'i');
            for (uint8_t col = 0; col < 8; ++col) for (uint8_t v = 0; v < 4; ++v) CHECK(harmonyModel::noteAt(col, v) != 0);
        }
        // the Scale field steps through all eight values and stops at the ends
        c.value[hc::kScale] = 0;
        for (uint8_t i = 1; i < 8; ++i) CHECK(changeValue(c, 1) && c.value[hc::kScale] == i);
        CHECK(!changeValue(c, 1) && c.value[hc::kScale] == 7);
        // anchors resolve against the chosen scale (harmonic minor V is the real dominant)
        c.value[hc::kScale] = 6; c.focus = hc::kChord; c.column = 3; c.value[hc::kLength] = 7;
        c.anchor[3] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 4 + 1);   // V7
        Settings sa = harmonyModel::settingsFromConfig(c);
        CHECK(harmonyModel::setSettings(sa) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        CHECK(strncmp(harmonyModel::chordLabel(3), "V7", 2) == 0);
        CHECK(strcmp(harmonyModel::qualityLabel(3), "Dom7") == 0);
    }

    // --- Cadence field and Revoice ---------------------------------------------------------------------------
    {
        const hc::Field& cf = hc::field(hc::kCadence);
        CHECK(hc::kGroups == 8 && hc::kFieldTotal == 24 && hc::kCadence == 21);
        CHECK(strcmp(hc::group(7).title, "ENDING") == 0 && strcmp(cf.name, "Cadence") == 0 && cf.count == 10);
        CHECK(strcmp(cf.values[0], "Auto") == 0 && strcmp(cf.values[1], "Authentic") == 0 && strcmp(cf.values[6], "Soft") == 0);
        CHECK(hc::isEditable(hc::kCadence) && hc::isEditable(hc::kVocab) && hc::kVocab == 22 && hc::isEditable(hc::kInfluence) && hc::kInfluence == 23);
        { const hc::Field& nf = hc::field(hc::kInfluence);
          CHECK(strcmp(nf.name, "Influence") == 0 && nf.count == 3 && strcmp(nf.values[0], "None") == 0 && strcmp(nf.values[1], "Evans") == 0 && strcmp(nf.values[2], "Debussy") == 0);
          State v; CHECK(harmonyModel::settingsFromConfig(v).influence == 0);
          v.focus = hc::kInfluence; CHECK(changeValue(v, 2) && v.value[hc::kInfluence] == 2 && !changeValue(v, 1));
          harmonyModel::Settings sv = harmonyModel::settingsFromConfig(v); CHECK(sv.influence == 2 && harmonyModel::setSettings(sv) && harmonyModel::generate() == harmonyEngine::Status::Ok);
          State back; harmonyModel::configFromSettings(sv, back); CHECK(back.value[hc::kInfluence] == 2);
          harmonyModel::resetToDefaults(); }
        { const hc::Field& vf = hc::field(hc::kVocab);
          CHECK(strcmp(vf.name, "Vocab") == 0 && vf.count == 4 && strcmp(vf.values[0], "Diatonic") == 0 && strcmp(vf.values[1], "Expanded") == 0 && strcmp(vf.values[2], "Exp Light") == 0 && strcmp(vf.values[3], "Exp Rich") == 0);
          State v; CHECK(v.value[hc::kVocab] == 0 && harmonyModel::settingsFromConfig(v).vocabulary == 0);
          v.focus = hc::kVocab; CHECK(changeValue(v, 1) && v.value[hc::kVocab] == 1 && changeValue(v, 1) && changeValue(v, 1) && v.value[hc::kVocab] == 3 && !changeValue(v, 1)); v.value[hc::kVocab] = 1;
          harmonyModel::Settings sv = harmonyModel::settingsFromConfig(v); CHECK(sv.vocabulary == 1 && harmonyModel::setSettings(sv));
          CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
          State back; harmonyModel::configFromSettings(sv, back); CHECK(back.value[hc::kVocab] == 1);
          harmonyModel::resetToDefaults(); }
        State c; c.focus = hc::kCadence;
        CHECK(c.value[hc::kCadence] == 0);
        for (uint8_t i = 1; i < 10; ++i) CHECK(changeValue(c, 1) && c.value[hc::kCadence] == i);
        CHECK(!changeValue(c, 1) && c.value[hc::kCadence] == 9);
        // every cadence reaches the engine as the matching ending; Auto leaves the choice to the generator
        harmonyModel::resetToDefaults();
        for (uint8_t cad = 0; cad < 10; ++cad) {
            State cs; cs.value[hc::kLength] = 5; cs.value[hc::kAdventure] = 0; cs.value[hc::kCadence] = cad;
            harmonyModel::Settings st = harmonyModel::settingsFromConfig(cs);
            CHECK(st.cadence == cad);
            CHECK(harmonyModel::setSettings(st) && harmonyModel::generate() == harmonyEngine::Status::Ok);
        }
        { harmonyModel::Settings bad = harmonyModel::getSettings(); bad.cadence = 10; CHECK(!harmonyModel::setSettings(bad)); }
        // a different cadence changes the ending of the same progression start (level 1, fixed seed)
        State a; a.value[hc::kLength] = 5; a.value[hc::kAdventure] = 0; a.value[hc::kVariation] = 1;      // 6 chords
        char pen[7][24], last[7][24];
        for (uint8_t cad = 1; cad <= 2; ++cad) {
            a.value[hc::kCadence] = cad; harmonyModel::setSettings(harmonyModel::settingsFromConfig(a));
            CHECK(harmonyModel::generate() == harmonyEngine::Status::Ok);
            snprintf(pen[cad], 24, "%s", harmonyModel::chordLabel(4)); snprintf(last[cad], 24, "%s", harmonyModel::chordLabel(5));
        }
        CHECK(strncmp(pen[1], "V", 1) == 0 && strncmp(pen[2], "IV", 2) == 0);       // Authentic V-I, Plagal IV-I
        CHECK(last[1][0] == 'I' && last[2][0] == 'I');
    }
    {
        using namespace harmonyModel;
        resetToDefaults();
        CHECK(revoice() == harmonyEngine::Status::InvalidParam && revoiceCount() == 0);       // nothing to revoice yet
        State c; c.value[hc::kLength] = 8; c.value[hc::kAdventure] = 3;
        setSettings(settingsFromConfig(c));
        CHECK(generate() == harmonyEngine::Status::Ok);
        char labels[8][24]; uint8_t notes[8][4]; harmonyEngine::Chord chords[8];
        auto snap = [&]() { for (uint8_t i = 0; i < 8; ++i) { snprintf(labels[i], 24, "%s", chordLabel(i)); for (uint8_t v = 0; v < 4; ++v) notes[i][v] = noteAt(i, v); } };
        snap();
        int changed = 0;
        for (int n = 1; n <= 6; ++n) {
            uint8_t before[8][4]; for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) before[i][v] = noteAt(i, v);
            CHECK(revoice() == harmonyEngine::Status::Ok && revoiceCount() == static_cast<uint32_t>(n) && lastRevoiceStatus() == harmonyEngine::Status::Ok);
            bool d = false;
            for (uint8_t i = 0; i < 8; ++i) {
                CHECK(strcmp(chordLabel(i), labels[i]) == 0);                              // harmony untouched
                for (uint8_t v = 0; v < 4; ++v) d |= noteAt(i, v) != before[i][v];
                for (uint8_t v = 0; v < 4; ++v) CHECK(noteAt(i, v) == noteGrid().notes[i][v] && noteAt(i, v) != 0);
            }
            changed += d;
        }
        CHECK(changed >= 5);
        (void)chords; (void)notes;
        // a new Generate restarts the revoice count; Clear and Init remove the progression and the option
        CHECK(generate() == harmonyEngine::Status::Ok && revoiceCount() == 0);
        CHECK(revoice() == harmonyEngine::Status::Ok && revoiceCount() == 1);
        // an impossible range fails cleanly and keeps the previous voicing
        uint8_t keep[8][4]; for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) keep[i][v] = noteAt(i, v);
        Settings s = getSettings(); s.low = 60; s.high = 62; CHECK(setSettings(s));
        CHECK(revoice() != harmonyEngine::Status::Ok && lastRevoiceStatus() != harmonyEngine::Status::Ok && revoiceCount() == 1);
        for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(noteAt(i, v) == keep[i][v]);
        s.low = 36; s.high = 84; CHECK(setSettings(s) && revoice() == harmonyEngine::Status::Ok && lastRevoiceStatus() == harmonyEngine::Status::Ok);
        // presets can be revoiced and keep their chords
        State pc; pc.value[hc::kSource] = 1; setSettings(settingsFromConfig(pc)); CHECK(generate() == harmonyEngine::Status::Ok);
        char pl[4][24]; for (uint8_t i = 0; i < 4; ++i) snprintf(pl[i], 24, "%s", chordLabel(i));
        CHECK(revoice() == harmonyEngine::Status::Ok);
        for (uint8_t i = 0; i < 4; ++i) CHECK(strcmp(chordLabel(i), pl[i]) == 0);
        clearProgression(); CHECK(revoice() == harmonyEngine::Status::InvalidParam);
        initializeProgression(); CHECK(revoice() == harmonyEngine::Status::InvalidParam);
    }

    // --- Workstream G: slash-bass-preserving Lock, exact-voicing Lock, preset-inactive Chord field --------------------
    {
        using namespace harmonyModel;
        resetToDefaults();
        // option layout
        CHECK(hc::isLockOption(hc::kAnchorLock) && hc::isLockOption(hc::kAnchorLockVoicing) && !hc::isLockOption(hc::kAnchorAuto) && !hc::isLockOption(hc::kAnchorFirstDegree));
        uint8_t dg, fl; CHECK(!hc::anchorStep(hc::kAnchorLockVoicing, dg, fl) && hc::anchorStep(hc::kAnchorFirstDegree, dg, fl) && dg == 0 && fl == 0);
        CHECK(hc::anchorStep(hc::kAnchorStructural - 1, dg, fl) && dg == 6 && (fl & harmonyEngine::kStepSeventh));
        CHECK(hc::kAnchorOptions == 32 && hc::kAnchorStructDegree == 18 && hc::anchorStep(18, dg, fl) && dg == 0 && !(fl & harmonyEngine::kStepSeventh) && hc::anchorStep(31, dg, fl) && dg == 6 && (fl & harmonyEngine::kStepSeventh));
        for (uint8_t o = 18; o < 32; ++o) CHECK(hc::isStructuralOption(o) && !hc::capturesChord(o) && !hc::isLockOption(o));
        CHECK(hc::kAnchorOptions == 32 && hc::kAnchorStructural == 17 && !hc::anchorStep(hc::kAnchorStructural, dg, fl) && hc::isStructuralOption(hc::kAnchorStructural));
        CHECK(!hc::isLockOption(hc::kAnchorStructural) && hc::capturesChord(hc::kAnchorStructural) && hc::capturesChord(hc::kAnchorLock) && !hc::capturesChord(hc::kAnchorAuto));
        // Task 11: Structural option and four-chord expansion
        { resetToDefaults();
          State sc; sc.value[hc::kLength] = 3; sc.value[hc::kVocab] = 1;          // Length index 3 = 4 chords
          setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(!expandSkeleton(4) && !expandSkeleton(13) && !expandSkeleton(3));            // must grow, and stay within 12
          char before[4][24]; for (int i = 0; i < 4; ++i) snprintf(before[i], sizeof before[i], "%s", chordLabel(static_cast<uint8_t>(i)));
          CHECK(lockColumn(1)); State pick = sc; pick.anchor[1] = hc::kAnchorStructural; setSettings(settingsFromConfig(pick));
          CHECK(chordFieldLabel(1)[0] == '#' && chordFieldLabel(1)[1] != 0);
          CHECK(expandSkeleton(12));
          CHECK(getSettings().length == 12);
          for (uint8_t c = 0; c < 12; ++c) CHECK((getSettings().anchor[c] == hc::kAnchorStructural) == (c == 0 || c == 3 || c == 6 || c == 9));
          CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(progressionLength() == 12);
          for (int i = 0; i < 4; ++i) CHECK(strcmp(chordLabel(static_cast<uint8_t>(i * 3)), before[i]) == 0);        // the skeleton survives as written
          CHECK(regenerateSection(4) == EditResult::Ok || lastEditResult() == EditResult::NoAlternative);
          for (int i = 0; i < 4; ++i) CHECK(strcmp(chordLabel(static_cast<uint8_t>(i * 3)), before[i]) == 0);
          PersistentState ps; exportState(ps);
          resetToDefaults(); CHECK(importState(ps)); PersistentState ps2; exportState(ps2);
          CHECK(getSettings().anchor[3] == hc::kAnchorStructural && strcmp(chordLabel(3), before[1]) == 0);
          resetToDefaults(); }
        // Task 13: structural degree anchors and Clear anchors
        { resetToDefaults();
          State sc; sc.value[hc::kLength] = 7; sc.value[hc::kVocab] = 1;           // 8 chords, Expanded
          sc.anchor[0] = hc::kAnchorStructDegree;                                  // I
          sc.anchor[3] = static_cast<uint8_t>(hc::kAnchorStructDegree + 2 * 5 + 1);// vi7
          sc.anchor[6] = static_cast<uint8_t>(hc::kAnchorStructDegree + 2 * 3);    // IV
          setSettings(settingsFromConfig(sc));
          CHECK(chordFieldLabel(3)[0] == '#' && chordFieldLabel(3)[1] != 0);
          for (uint32_t k = 0; k < 20; ++k) {
              CHECK(generate() == harmonyEngine::Status::Ok);
              CHECK(chordFieldLabel(3)[0] == '#');
              State plain = sc; plain.anchor[3] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 5 + 1);
              CHECK(strcmp(chordFieldLabel(3) + 1, [&]{ static char b[24]; setSettings(settingsFromConfig(plain)); snprintf(b, sizeof b, "%s", chordFieldLabel(3) + 1); setSettings(settingsFromConfig(sc)); return b; }()) == 0);
          }
          // persistence round trip keeps structural degree anchors
          PersistentState ps; exportState(ps); resetToDefaults(); CHECK(importState(ps));
          CHECK(getSettings().anchor[0] == hc::kAnchorStructDegree && getSettings().anchor[3] == hc::kAnchorStructDegree + 11 && getSettings().anchor[6] == hc::kAnchorStructDegree + 6);
          // Clear anchors: positions return to Auto, the progression and the other settings stay
          char lab[8][24]; const uint8_t len = progressionLength(); for (uint8_t i = 0; i < len; ++i) snprintf(lab[i], sizeof lab[i], "%s", chordLabel(i));
          const uint8_t keyBefore = getSettings().key;
          clearAnchors();
          for (uint8_t i = 0; i < 12; ++i) CHECK(getSettings().anchor[i] == hc::kAnchorAuto);
          CHECK(progressionLength() == len && getSettings().key == keyBefore && getSettings().vocabulary == 1);
          for (uint8_t i = 0; i < len; ++i) CHECK(strcmp(chordLabel(i), lab[i]) == 0);
          CHECK(chordFieldLabel(3)[0] != '#' && chordFieldLabel(3)[0] != '*');
          CHECK(generate() == harmonyEngine::Status::Ok);
          resetToDefaults(); }
        // Shift + Generate: all-or-nothing expansion to 12 columns
        { resetToDefaults(); CHECK(!expandGenerate());                                  // nothing generated: refused, nothing changed
          State sc; sc.value[hc::kLength] = 3; sc.value[hc::kVocab] = 1; setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
          char b4[4][24]; for (int i = 0; i < 4; ++i) snprintf(b4[i], sizeof b4[i], "%s", chordLabel(static_cast<uint8_t>(i)));
          const Settings before = getSettings();
          CHECK(expandGenerate() && progressionLength() == 12 && getSettings().length == 12);
          for (int i = 0; i < 4; ++i) CHECK(strcmp(chordLabel(static_cast<uint8_t>(i * 3)), b4[i]) == 0 && getSettings().anchor[i * 3] == hc::kAnchorStructural);
          State synced; configFromSettings(getSettings(), synced); CHECK(synced.value[hc::kLength] == 11 && synced.anchor[3] == hc::kAnchorStructural);
          const Settings full = getSettings();
          CHECK(!expandGenerate());                                                     // already 12 long: refused
          CHECK(getSettings().length == full.length && getSettings().anchor[3] == full.anchor[3] && progressionLength() == 12);
          (void)before; resetToDefaults(); }
        const uint8_t expTargets[4] = {5, 6, 8, 11};
        // Task 19: the Length setting is the expansion target when it exceeds the progression on screen
        for (uint8_t target : expTargets) {
            resetToDefaults();
            State sc; sc.value[hc::kLength] = 3; sc.value[hc::kVocab] = 1; setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
            char b4[4][24]; for (int i = 0; i < 4; ++i) snprintf(b4[i], sizeof b4[i], "%s", chordLabel(static_cast<uint8_t>(i)));
            sc.value[hc::kLength] = static_cast<uint8_t>(target - 1); setSettings(settingsFromConfig(sc));       // edit Length in Config
            CHECK(expandGenerate() && progressionLength() == target && getSettings().length == target);
            for (int i = 0; i < 4; ++i) CHECK(strcmp(chordLabel(static_cast<uint8_t>(i * target / 4)), b4[i]) == 0 && getSettings().anchor[i * target / 4] == hc::kAnchorStructural);
            State synced; configFromSettings(getSettings(), synced); CHECK(synced.value[hc::kLength] == target - 1);
        }
        { resetToDefaults(); State sc; sc.value[hc::kLength] = 3; setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(expandGenerate() && progressionLength() == 12);                          // Length not longer than the progression: 12 as before
          resetToDefaults(); }
        // Task 15: a preset's chords seed the expansion (Mixolydian, source 10, 4 chords) and the source becomes Generated
        const uint8_t expSrc[3] = {10, 5, 13};
        for (uint8_t src : expSrc) {
            resetToDefaults();
            State sc; sc.value[hc::kSource] = src; sc.value[hc::kVocab] = 1; setSettings(settingsFromConfig(sc));
            CHECK(generate() == harmonyEngine::Status::Ok && getSettings().source == src);
            const uint8_t n = progressionLength();
            char pl[4][24]; for (int i = 0; i < n; ++i) snprintf(pl[i], sizeof pl[i], "%s", chordLabel(static_cast<uint8_t>(i)));
            CHECK(expandGenerate() && getSettings().source == 0 && progressionLength() == 12);
            for (int i = 0; i < n; ++i) CHECK(strcmp(chordLabel(static_cast<uint8_t>(i * 12 / n)), pl[i]) == 0 && getSettings().anchor[i * 12 / n] == hc::kAnchorStructural);
            State synced; configFromSettings(getSettings(), synced); CHECK(synced.value[hc::kSource] == 0 && synced.value[hc::kLength] == 11);
        }
        { resetToDefaults(); State sc; sc.value[hc::kSource] = 7; setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
          const Settings before = getSettings(); CHECK(!expandGenerate());                // the 12-bar blues is already 12 long: refused, preset kept
          CHECK(getSettings().source == before.source && progressionLength() == 12); resetToDefaults(); }
        // Task 17: Substitute chord (Shift + Regenerate chord)
        { resetToDefaults(); State sc; sc.value[hc::kLength] = 7; setSettings(settingsFromConfig(sc)); CHECK(generate() == harmonyEngine::Status::Ok);
          long ok = 0, tried = 0;
          for (uint8_t col = 0; col < 8; ++col) for (int rep = 0; rep < 3; ++rep) {
              char before[8][24]; for (int i = 0; i < 8; ++i) snprintf(before[i], sizeof before[i], "%s", chordLabel(static_cast<uint8_t>(i)));
              const EditResult er = substituteChord(col); ++tried;
              if (er == EditResult::Ok) { ++ok; CHECK(strcmp(chordLabel(col), before[col]) != 0); }
              else CHECK(er == EditResult::NoAlternative);
              CHECK(progressionLength() == 8);
          }
          printf("task17 substitute: %ld of %ld succeeded\n", ok, tried); CHECK(ok * 100 >= tried * 90);
          // an anchored column is protected, and a preset refuses
          State an = sc; an.anchor[2] = hc::kAnchorLock; setSettings(settingsFromConfig(an)); CHECK(substituteChord(2) == EditResult::Protected);
          CHECK(substituteChord(20) == EditResult::NotGenerated);
          resetToDefaults(); State ps; ps.value[hc::kSource] = 1; setSettings(settingsFromConfig(ps)); CHECK(generate() == harmonyEngine::Status::Ok && substituteChord(1) == EditResult::Preset);
          resetToDefaults(); CHECK(substituteChord(0) == EditResult::NotGenerated); }
        // Task 10 fix: the influence reaches the voicing stage through the model (it was once reset before use)
        { long differ = 0;
          for (uint32_t seedStep = 0; seedStep < 12; ++seedStep) {
              resetToDefaults(); State a; a.value[hc::kLength] = 5; for (uint32_t k = 0; k < seedStep; ++k) { setSettings(settingsFromConfig(a)); generate(); }
              setSettings(settingsFromConfig(a)); CHECK(generate() == harmonyEngine::Status::Ok);
              uint8_t na[8][4]; for (int c = 0; c < 6; ++c) for (int v = 0; v < 4; ++v) na[c][v] = noteAt(static_cast<uint8_t>(c), static_cast<uint8_t>(v));
              resetToDefaults(); State b = a; b.value[hc::kInfluence] = 1; for (uint32_t k = 0; k < seedStep; ++k) { setSettings(settingsFromConfig(b)); generate(); }
              setSettings(settingsFromConfig(b)); CHECK(generate() == harmonyEngine::Status::Ok);
              for (int c = 0; c < 6; ++c) for (int v = 0; v < 4; ++v) differ += na[c][v] != noteAt(static_cast<uint8_t>(c), static_cast<uint8_t>(v));
          }
          CHECK(differ > 0); resetToDefaults(); }
        // find a generated progression with a planned slash bass
        State c; c.value[hc::kLength] = 7; c.value[hc::kAdventure] = 4;
        int slashCol = -1;
        for (int k = 0; k < 200 && slashCol < 0; ++k) {
            setSettings(settingsFromConfig(c)); CHECK(generate() == harmonyEngine::Status::Ok);
            for (uint8_t i = 0; i < 8 && slashCol < 0; ++i) if (strchr(chordLabel(i), '/')) slashCol = i;
        }
        CHECK(slashCol >= 0);
        if (slashCol >= 0) {
            const uint8_t col = static_cast<uint8_t>(slashCol);
            char name[24]; snprintf(name, 24, "%s", chordLabel(col)); uint8_t notes[4]; for (uint8_t v = 0; v < 4; ++v) notes[v] = noteAt(col, v);
            // chord Lock keeps the slash bass through new seeds; the voicing is free
            CHECK(lockColumn(col)); c.anchor[col] = hc::kAnchorLock; CHECK(setSettings(settingsFromConfig(c)));
            for (int k = 0; k < 10; ++k) { CHECK(generate() == harmonyEngine::Status::Ok); CHECK(strcmp(chordLabel(col), name) == 0 && strchr(chordLabel(col), '/')); }
            // voicing Lock keeps the exact notes through Generate and Revoice, and shows "+v"
            CHECK(generate() == harmonyEngine::Status::Ok);
            CHECK(lockColumnVoicing(col)); for (uint8_t v = 0; v < 4; ++v) notes[v] = noteAt(col, v);
            c.anchor[col] = hc::kAnchorLockVoicing; CHECK(setSettings(settingsFromConfig(c)));
            char want[28]; snprintf(want, 28, "*%s+v", name); CHECK(strcmp(chordFieldLabel(col), want) == 0);
            for (int k = 0; k < 10; ++k) {
                CHECK(generate() == harmonyEngine::Status::Ok);
                for (uint8_t v = 0; v < 4; ++v) CHECK(noteAt(col, v) == notes[v]);
                CHECK(strcmp(chordLabel(col), name) == 0);
                CHECK(revoice() == harmonyEngine::Status::Ok);
                for (uint8_t v = 0; v < 4; ++v) CHECK(noteAt(col, v) == notes[v]);
            }
            // other columns do change on Revoice
            bool moved = false; uint8_t before[8][4]; for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) before[i][v] = noteAt(i, v);
            for (int k = 0; k < 6 && !moved; ++k) { CHECK(revoice() == harmonyEngine::Status::Ok); for (uint8_t i = 0; i < 8; ++i) if (i != col) for (uint8_t v = 0; v < 4; ++v) if (noteAt(i, v) != before[i][v]) moved = true; }
            CHECK(moved);
            // a chord Lock (not voicing) lets the voicing move again on Revoice
            c.anchor[col] = hc::kAnchorLock; CHECK(setSettings(settingsFromConfig(c)));
            bool voicingMoved = false;
            for (int k = 0; k < 12 && !voicingMoved; ++k) { CHECK(revoice() == harmonyEngine::Status::Ok); for (uint8_t v = 0; v < 4; ++v) if (noteAt(col, v) != notes[v]) voicingMoved = true; }
            CHECK(voicingMoved);
            // a pinned voicing that no longer fits the range fails cleanly and keeps the previous result
            c.anchor[col] = hc::kAnchorLockVoicing; CHECK(setSettings(settingsFromConfig(c)));
            CHECK(generate() == harmonyEngine::Status::Ok);
            uint8_t keep[8][4]; for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) keep[i][v] = noteAt(i, v);
            Settings narrow = getSettings(); narrow.low = 72; narrow.high = 100;
            CHECK(setSettings(narrow) && generate() == harmonyEngine::Status::ImpossiblePosition);
            CHECK(revoice() == harmonyEngine::Status::ImpossiblePosition && lastRevoiceStatus() == harmonyEngine::Status::ImpossiblePosition);
            for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(noteAt(i, v) == keep[i][v]);
            // Project change forgets locks
            resetToDefaults(); CHECK(!lockColumnVoicing(0));
        }
        // an option with nothing captured behaves like Auto
        { resetToDefaults(); State d; d.anchor[2] = hc::kAnchorLockVoicing; setSettings(settingsFromConfig(d));
          CHECK(generate() == harmonyEngine::Status::Ok); CHECK(strcmp(chordFieldLabel(2), "*(none)") == 0); }
        // preset source: the Chord field is inactive (read-only, shows the generated chord, no "*")
        { resetToDefaults(); State d; d.anchor[1] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 5);
          d.value[hc::kSource] = 1; d.focus = hc::kChord; d.column = 1;
          CHECK(!hc::anchorsActive(d));
          const uint8_t before = d.anchor[1];
          CHECK(!changeValue(d, 1) && !changeValue(d, -1) && d.anchor[1] == before);
          setSettings(settingsFromConfig(d)); CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(strcmp(chordFieldLabel(1), chordLabel(1)) == 0 && chordFieldLabel(1)[0] != '*');
          d.value[hc::kSource] = 0; CHECK(hc::anchorsActive(d) && changeValue(d, 1) && d.anchor[1] == before + 1); }
    }

    // --- Regenerate chord / section and New Progression ----------------------------------------------------------
    {
        using namespace harmonyModel;
        using harmonyModel::EditResult;
        resetToDefaults();
        CHECK(regenerateChord(0) == EditResult::NotGenerated && regenerateSection(0) == EditResult::NotGenerated);
        State c; c.value[hc::kLength] = 7; c.value[hc::kAdventure] = 3;       // 8 chords: two phrases
        setSettings(settingsFromConfig(c)); CHECK(generate() == harmonyEngine::Status::Ok);
        CHECK(sectionStart(5) == 4 && sectionEnd(5) == 8 && sectionStart(2) == 0 && sectionEnd(2) == 4);
        char lab[8][24]; uint8_t nt[8][4];
        auto snap = [&]() { for (uint8_t i = 0; i < 8; ++i) { snprintf(lab[i], 24, "%s", chordLabel(i)); for (uint8_t v = 0; v < 4; ++v) nt[i][v] = noteAt(i, v); } };
        auto sameAt = [&](uint8_t i) { bool s2 = strcmp(lab[i], chordLabel(i)) == 0; for (uint8_t v = 0; v < 4; ++v) s2 &= nt[i][v] == noteAt(i, v); return s2; };
        // one chord: only that column may change
        int changed = 0, tries = 0;
        for (int k = 0; k < 24; ++k) {
            const uint8_t col = static_cast<uint8_t>(1 + k % 6);
            snap(); const EditResult r = regenerateChord(col); ++tries;
            CHECK(r == EditResult::Ok || r == EditResult::NoAlternative);
            for (uint8_t i = 0; i < 8; ++i) if (i != col) CHECK(sameAt(i));
            if (r == EditResult::Ok) ++changed;
            else CHECK(sameAt(col));
        }
        CHECK(changed * 10 >= tries * 8 && editCount() == static_cast<uint32_t>(changed));
        // a section: only its four positions may change
        snap(); CHECK(regenerateSection(2) == EditResult::Ok);
        for (uint8_t i = 4; i < 8; ++i) CHECK(sameAt(i));
        int secChanged = 0; for (uint8_t i = 0; i < 4; ++i) if (!sameAt(i)) ++secChanged;
        CHECK(secChanged >= 1);
        snap(); CHECK(regenerateSection(6) == EditResult::Ok);
        for (uint8_t i = 0; i < 4; ++i) CHECK(sameAt(i));
        // settings, seed and the Generated status are untouched; Generate resets the edit count
        const uint32_t seedBefore = lastSeed(); CHECK(regenerateChord(3) == EditResult::Ok || lastEditResult() == EditResult::NoAlternative);
        CHECK(lastSeed() == seedBefore && strcmp(statusLabel(), "Ready") == 0);
        CHECK(generate() == harmonyEngine::Status::Ok && editCount() == 0 && lastEditResult() == EditResult::Ok);
        // protected columns: any anchor option or lock
        { State a = c; a.anchor[3] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 3); setSettings(settingsFromConfig(a)); CHECK(generate() == harmonyEngine::Status::Ok);
          snap(); CHECK(regenerateChord(3) == EditResult::Protected); for (uint8_t i = 0; i < 8; ++i) CHECK(sameAt(i));
          CHECK(regenerateSection(3) == EditResult::Ok); CHECK(sameAt(3));       // the anchored column stays inside a section
          for (uint8_t i = 4; i < 8; ++i) CHECK(sameAt(i));
          CHECK(lockColumnVoicing(2)); a.anchor[2] = hc::kAnchorLockVoicing; setSettings(settingsFromConfig(a));
          snap(); CHECK(regenerateChord(2) == EditResult::Protected);
          CHECK(regenerateSection(0) == EditResult::Ok); CHECK(sameAt(2) && sameAt(3));
          a.anchor[0] = a.anchor[1] = a.anchor[2] = a.anchor[3] = static_cast<uint8_t>(hc::kAnchorFirstDegree);
          setSettings(settingsFromConfig(a)); CHECK(regenerateSection(1) == EditResult::Protected); }
        // an impossible range: Failed, nothing changes
        { State a = c; setSettings(settingsFromConfig(a)); CHECK(generate() == harmonyEngine::Status::Ok); snap();
          Settings n = getSettings(); n.low = 60; n.high = 62; setSettings(n);
          CHECK(regenerateChord(2) == EditResult::Failed && lastEditStatus() != harmonyEngine::Status::Ok);
          for (uint8_t i = 0; i < 8; ++i) CHECK(sameAt(i));
          setSettings(settingsFromConfig(a)); CHECK(revoice() == harmonyEngine::Status::Ok && lastEditResult() == EditResult::Ok); }
        // a preset source is refused
        { State p; p.value[hc::kSource] = 1; setSettings(settingsFromConfig(p)); CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(regenerateChord(1) == EditResult::Preset && regenerateSection(1) == EditResult::Preset); }
        // New Progression: removes everything, including anchors and locks, and resets the seed counter
        { State a = c; a.anchor[1] = hc::kAnchorLock; setSettings(settingsFromConfig(a)); CHECK(generate() == harmonyEngine::Status::Ok);
          CHECK(lockColumn(1)); a.anchor[1] = hc::kAnchorLock; a.anchor[2] = hc::kAnchorLockVoicing; setSettings(settingsFromConfig(a));
          newProgression();
          CHECK(progressionState() == ProgressionState::Initialized && !hasGenerated() && progressionLength() == 8);
          for (uint8_t i = 0; i < 12; ++i) CHECK(getSettings().anchor[i] == 0);
          CHECK(!lockColumnVoicing(1) && regenerateChord(1) == EditResult::NotGenerated && revoice() == harmonyEngine::Status::InvalidParam);
          CHECK(getSettings().length == 8 && getSettings().adventurousness == 3);       // other settings kept
          CHECK(generate() == harmonyEngine::Status::Ok && lastSeed() == 1);              // seed counter restarted
          CHECK(strcmp(chordFieldLabel(1), chordLabel(1)) == 0); }
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
