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
    CHECK(strcmp(harmonyModel::statusLabel(), "Not generated") == 0);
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
    CHECK(harmonyModel::setProjectIdentity("Projects", "Project A"));
    CHECK(!harmonyModel::hasGenerated());
    CHECK(strcmp(harmonyModel::statusLabel(), "Not generated") == 0);
    CHECK(!harmonyModel::setProjectIdentity("Projects", "Project A"));
    CHECK(harmonyModel::setProjectIdentity("Projects", "Project B"));
    for (uint8_t pad = 0; pad < kPads; ++pad)
    {
        uint8_t c = 0, v = 0;
        CHECK(padToCell(pad, c, v));
        CHECK(resolveNote(Mode::Harmony, pad, false, 60, harmonyModel::noteGrid()) == harmonyModel::noteAt(c, v));
    }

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
    s.focus = 0;
    CHECK(!isEditable(0) && !changeValue(s, 1));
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
    CHECK(!isEditable(15) && !isEditable(19));
    for (uint8_t i = 0; i < kFieldTotal; ++i)
    {
        const hc::Field& f = field(i);
        CHECK(f.name != nullptr);
        if (f.special == Special::None)
            CHECK(f.values != nullptr && f.count >= 2);
        if (f.special == Special::ReadOnly)
            CHECK(f.values != nullptr && f.values[0] != nullptr);
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
