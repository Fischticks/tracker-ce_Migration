#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmonyConfigModel.h"

namespace harmonyConfig
{
namespace
{
const char* const kStyle[] = { "Pop", "Jazz", "Modal" };
const char* const kCadence[] = { "Open", "Closed" };
const char* const kKey[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* const kScale[] = { "Major", "Minor", "Dorian" };
const char* const kOffOn[] = { "Off", "On" };
const char* const kLevel5[] = { "1", "2", "3", "4", "5" };
const char* const kExt[] = { "Few", "Some", "Many" };
const char* const kLowHigh[] = { "Low", "High" };
const char* const kDoubling[] = { "Root", "Free" };
const char* const kLow[] = { "C2", "G2", "C3", "E3" };
const char* const kHigh[] = { "C5", "G5", "C6" };
const char* const kQuality[] = { "maj7", "min7", "dom7" };
const char* const kVoicing[] = { "Auto", "Close", "Open" };
const char* const kRow[] = { "1", "2", "3", "4" };
const char* const kRole[] = { "Chord tone", "Optional" };
const char* const kLength[] = { "12" };
const char* const kSpan[] = { "Soft" };

#define ED(n, v) { n, v, static_cast<uint8_t>(sizeof(v) / sizeof(v[0])), Special::None }
#define RO(n, v) { n, v, 1, Special::ReadOnly } // fixed text, shown but never changed

const Group kGroupTable[kGroups] = {
    { "PROGRESSION", { ED("Style", kStyle), RO("Length", kLength), ED("Cadence", kCadence) } },
    { "KEY / SCALE", { ED("Key", kKey), ED("Scale", kScale), ED("Borrowing", kOffOn) } },
    { "ADVENTURE", { ED("Level", kLevel5), ED("Substitute", kOffOn), ED("Extensions", kExt) } },
    { "VOICE LEADING", { ED("Freedom", kLevel5), ED("Common tn", kLowHigh), ED("Doubling", kDoubling) } },
    { "PITCH RANGE", { ED("Low", kLow), ED("High", kHigh), RO("Span", kSpan) } },
    { "SELECTED CHORD",
      { { "Chord", nullptr, 0, Special::SelectedChordName }, ED("Quality", kQuality), ED("Voicing", kVoicing) } },
    { "SELECTED NOTE",
      { ED("Row", kRow), { "Pitch", nullptr, 0, Special::SelectedNotePitch }, ED("Role", kRole) } },
};
#undef ED
#undef RO
} // namespace

const Group& group(uint8_t index)
{
    return kGroupTable[index < kGroups ? index : kGroups - 1];
}

const Field& field(uint8_t flatIndex)
{
    return group(flatIndex / kFieldsPerGroup).fields[flatIndex % kFieldsPerGroup];
}

bool isEditable(uint8_t flatIndex)
{
    const Field& f = field(flatIndex);
    return f.special == Special::None && f.count > 1;
}

void moveFocus(State& s, int8_t direction)
{
    int16_t next = static_cast<int16_t>(s.focus) + direction;
    if (next < 0)
        next = 0;
    if (next > kFieldTotal - 1)
        next = kFieldTotal - 1;
    s.focus = static_cast<uint8_t>(next);
}

void jumpGroup(State& s, int8_t direction)
{
    int16_t g = static_cast<int16_t>(focusGroup(s)) + direction;
    if (g < 0)
        g = 0;
    if (g > kGroups - 1)
        g = kGroups - 1;
    s.focus = static_cast<uint8_t>(g * kFieldsPerGroup);
}

void moveColumn(State& s, int8_t direction)
{
    int16_t next = static_cast<int16_t>(s.column) + direction;
    if (next < 0)
        next = 0;
    if (next > kColumns - 1)
        next = kColumns - 1;
    s.column = static_cast<uint8_t>(next);
}

bool changeValue(State& s, int16_t delta)
{
    if (!isEditable(s.focus))
        return false;
    const Field& f = field(s.focus);
    int16_t next = static_cast<int16_t>(s.value[s.focus]) + delta;
    if (next < 0)
        next = 0;
    if (next > f.count - 1)
        next = f.count - 1;
    const bool changed = next != s.value[s.focus];
    s.value[s.focus] = static_cast<uint8_t>(next);
    return changed;
}
} // namespace harmonyConfig

#endif // MOD_CHORD_PAD_HARMONY
