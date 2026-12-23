#ifndef INTERFACE_HARMONY_PADCONTEXT_H_
#define INTERFACE_HARMONY_PADCONTEXT_H_

// Pad-context selection and the single note-dispatch seam for Chord Pad Harmony.
// This header deliberately has no firmware or engine dependency so it can be host-tested.

#include <stdint.h>

namespace harmonyPad
{
enum class Mode : uint8_t
{
    Default = 0,
    Harmony = 1,
};

constexpr uint8_t kColumns = 12;
constexpr uint8_t kRows = 4;
constexpr uint8_t kPads = kColumns * kRows;

struct NoteGrid
{
    uint8_t notes[kColumns][kRows] = {};
    bool valid = false;
    uint16_t usedMask = 0x0FFF; // bit c set = column c holds a chord; other columns keep the stock note
};

// Physical pad index = row * 12 + column. The top physical row plays the
// highest voice; voice index 0 is the lowest note in the chord.
inline bool padToCell(uint8_t pad, uint8_t& column, uint8_t& voice)
{
    if (pad >= kPads)
    {
        return false;
    }
    column = pad % kColumns;
    voice = static_cast<uint8_t>(kRows - 1 - pad / kColumns);
    return true;
}

// Default mode, Beat Slice, invalid pads, and an ungenerated Harmony grid all
// preserve the stock Tracker note. Valid Harmony pads use the generated grid.
inline uint8_t resolveNote(Mode mode,
                           uint8_t pad,
                           bool isBeatSlice,
                           uint8_t defaultNote,
                           const NoteGrid& grid)
{
    if (mode != Mode::Harmony || isBeatSlice || !grid.valid)
    {
        return defaultNote;
    }

    uint8_t column = 0;
    uint8_t voice = 0;
    if (!padToCell(pad, column, voice))
    {
        return defaultNote;
    }
    if (!(grid.usedMask & (1u << column)))
    {
        return defaultNote;
    }
    return grid.notes[column][voice];
}

// Runtime-only pad-context state. It is not project-persisted in this milestone.
Mode mode();
void setMode(Mode m);
} // namespace harmonyPad

#endif // INTERFACE_HARMONY_PADCONTEXT_H_
