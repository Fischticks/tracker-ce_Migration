// Host test for the dependency-free parts of the Harmony UI milestone: the pad-context dispatch seam,
// the placeholder demonstration grid and the Config navigation model.
// Build:
//   g++ -std=c++17 -Wall -Wextra -DMOD_CHORD_PAD_HARMONY -Icore/interface tests/host/test_harmonyUi.cpp core/interface/harmony/harmonyPadContext.cpp
//       core/interface/harmony/harmonyConfigModel.cpp -o /tmp/test_harmonyUi && /tmp/test_harmonyUi
#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyPadContext.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;
#define CHECK(c)                                                  \
    do                                                            \
    {                                                             \
        checks++;                                                 \
        if (!(c))                                                 \
        {                                                         \
            failures++;                                           \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);   \
        }                                                         \
    } while (0)

using namespace harmonyPad;

int main()
{
    // --- mode state ---------------------------------------------------------------------------
    CHECK(mode() == Mode::Default); // initial mode is Default
    setMode(Mode::Harmony);
    CHECK(mode() == Mode::Harmony);
    setMode(Mode::Default);
    CHECK(mode() == Mode::Default);

    // --- placeholder grid is well formed: 12 columns, 4 strictly ascending notes, labels ---------
    for (uint8_t c = 0; c < kColumns; ++c)
    {
        const DemoColumn& d = demoColumn(c);
        CHECK(d.label != nullptr && d.label[0] != 0 && strlen(d.label) <= 7);
        for (uint8_t v = 1; v < kRows; ++v)
            CHECK(d.notes[v] > d.notes[v - 1]);
        CHECK(d.notes[kRows - 1] < 128);
    }

    // --- pad -> cell mapping covers all 48 pads exactly once, top row = highest voice ------------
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
    uint8_t col, voice;
    CHECK(!padToCell(kPads, col, voice));
    CHECK(padToCell(0, col, voice) && col == 0 && voice == 3);   // first pad: top row, highest voice
    CHECK(padToCell(47, col, voice) && col == 11 && voice == 0); // last pad: bottom row, lowest voice

    // --- the dispatch seam -----------------------------------------------------------------------
    for (uint8_t pad = 0; pad < kPads; ++pad)
    {
        const uint8_t stock = static_cast<uint8_t>(10 + pad); // arbitrary distinct "stock" notes
        // Default mode never changes the stock note, for every pad, either Beat Slice setting.
        CHECK(resolveNote(Mode::Default, pad, false, stock) == stock);
        CHECK(resolveNote(Mode::Default, pad, true, stock) == stock);
        // Harmony leaves Beat Slice alone.
        CHECK(resolveNote(Mode::Harmony, pad, true, stock) == stock);
        // Harmony replaces the note with the deterministic demonstration note.
        uint8_t c2, v2;
        padToCell(pad, c2, v2);
        CHECK(resolveNote(Mode::Harmony, pad, false, stock) == demoNote(c2, v2));
        // Determinism.
        CHECK(resolveNote(Mode::Harmony, pad, false, stock) == resolveNote(Mode::Harmony, pad, false, stock));
    }
    // Out-of-range pads fall back to the stock note in every mode.
    CHECK(resolveNote(Mode::Harmony, 48, false, 77) == 77);
    CHECK(resolveNote(Mode::Harmony, 255, false, 77) == 77);

    // A column's four pads form its chord (strictly ascending from bottom row to top row).
    for (uint8_t c = 0; c < kColumns; ++c)
    {
        uint8_t prev = 0;
        for (int row = kRows - 1; row >= 0; --row) // bottom row first
        {
            const uint8_t n = demoNoteFromPad(static_cast<uint8_t>(row * kColumns + c), 0);
            CHECK(n > prev);
            prev = n;
        }
    }

    // --- Config model ----------------------------------------------------------------------------
    namespace hc = harmonyConfig;
    using hc::State; using hc::Field; using hc::Special; using hc::kFieldTotal; using hc::kGroups;
    using hc::moveFocus; using hc::jumpGroup; using hc::moveColumn; using hc::changeValue; using hc::isEditable;
    using hc::field; using hc::group; using hc::focusGroup; using hc::focusField;
    State s;
    CHECK(s.focus == 0 && s.column == 0);
    moveFocus(s, -1);
    CHECK(s.focus == 0); // stops at the start
    for (int i = 0; i < 100; ++i)
        moveFocus(s, 1);
    CHECK(s.focus == kFieldTotal - 1); // stops at the end
    s = State();
    jumpGroup(s, 1);
    CHECK(focusGroup(s) == 1 && focusField(s) == 0);
    jumpGroup(s, -1);
    jumpGroup(s, -1);
    CHECK(focusGroup(s) == 0);
    for (int i = 0; i < 20; ++i)
        jumpGroup(s, 1);
    CHECK(focusGroup(s) == kGroups - 1);

    // Columns clamp at both ends.
    s = State();
    moveColumn(s, -1);
    CHECK(s.column == 0);
    for (int i = 0; i < 40; ++i)
        moveColumn(s, 1);
    CHECK(s.column == harmonyPad::kColumns - 1);

    // Read-only and derived fields never change; editable fields clamp.
    s = State();
    s.focus = 1; // Progression/Length: read-only
    CHECK(!isEditable(1));
    CHECK(!changeValue(s, 1) && s.value[1] == 0);
    s.focus = 0; // Progression/Style
    CHECK(isEditable(0));
    CHECK(changeValue(s, 1) && s.value[0] == 1);
    CHECK(changeValue(s, 50) && s.value[0] == field(0).count - 1);
    CHECK(!changeValue(s, 1)); // already at the top
    CHECK(changeValue(s, -100) && s.value[0] == 0);
    CHECK(!changeValue(s, -1));
    for (uint8_t g = 0; g < kGroups; ++g)
        CHECK(group(g).title != nullptr);
    CHECK(field(15).special == Special::SelectedChordName); // group 5, field 0
    CHECK(field(19).special == Special::SelectedNotePitch); // group 6, field 1
    CHECK(!isEditable(15) && !isEditable(19));
    for (uint8_t i = 0; i < kFieldTotal; ++i)
    {
        const Field& f = field(i);
        CHECK(f.name != nullptr);
        if (f.special == Special::None)
            CHECK(f.values != nullptr && f.count >= 2);
        if (f.special == Special::ReadOnly)
            CHECK(f.values != nullptr && f.values[0] != nullptr);
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
