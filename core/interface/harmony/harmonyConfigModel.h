#ifndef INTERFACE_HARMONY_CONFIGMODEL_H_
#define INTERFACE_HARMONY_CONFIGMODEL_H_

// Placeholder field model for the Harmony Config screen (V005 UI milestone). Dependency-free so the
// navigation rules can be host-tested.
//
// Every value here is a demonstration value: it can be focused and changed so the navigation can be
// exercised, but it has NO effect on playback, generation or any saved data. Final data models,
// ranges and semantics are deferred.

#include <stdint.h>

namespace harmonyConfig
{
constexpr uint8_t kGroups = 7;
constexpr uint8_t kFieldsPerGroup = 3;
constexpr uint8_t kFieldTotal = kGroups * kFieldsPerGroup;
constexpr uint8_t kColumns = 12;

enum class Special : uint8_t
{
    None = 0,
    ReadOnly,          // fixed text (values[0]), cannot change
    SelectedChordName, // read-only, shows the focused progression column's chord label
    SelectedNotePitch, // read-only, shows the demonstration note for the focused column and row
};

struct Field
{
    const char* name;
    const char* const* values; // choices; read-only fields hold their one fixed text; nullptr when derived
    uint8_t count;
    Special special;
};

struct Group
{
    const char* title;
    Field fields[kFieldsPerGroup];
};

const Group& group(uint8_t index);

struct State
{
    uint8_t focus = 0;  // 0..kFieldTotal-1, group-major (group = focus / 3, field = focus % 3)
    uint8_t column = 0; // focused progression column, shared with the Harmony screen
    uint8_t value[kFieldTotal] = {};
};

inline uint8_t focusGroup(const State& s) { return s.focus / kFieldsPerGroup; }
inline uint8_t focusField(const State& s) { return s.focus % kFieldsPerGroup; }

const Field& field(uint8_t flatIndex);
bool isEditable(uint8_t flatIndex);

// Left/Right: field focus moves one step and stops at the ends.
void moveFocus(State& s, int8_t direction);
// Group -/+: jumps to the first field of the previous/next group, stopping at the ends.
void jumpGroup(State& s, int8_t direction);
// Chord -/+: moves the focused progression column, stopping at the ends.
void moveColumn(State& s, int8_t direction);
// Up/Down/encoder: changes the focused demonstration value (clamped; no-op on read-only fields).
// Returns true when the value changed.
bool changeValue(State& s, int16_t delta);
} // namespace harmonyConfig

#endif /* INTERFACE_HARMONY_CONFIGMODEL_H_ */
