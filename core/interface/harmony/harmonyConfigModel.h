#ifndef INTERFACE_HARMONY_CONFIGMODEL_H_
#define INTERFACE_HARMONY_CONFIGMODEL_H_
#include <stdint.h>
namespace harmonyConfig {
constexpr uint8_t kGroups = 7;
constexpr uint8_t kFieldsPerGroup = 3;
constexpr uint8_t kFieldTotal = kGroups * kFieldsPerGroup;
constexpr uint8_t kColumns = 12;
enum class Special : uint8_t {
    None = 0, ReadOnly, SelectedChordName, SelectedNotePitch, GenerationStatus, GenerationSeed,
    SelectedChordQuality, SelectedChordFunction, SelectedSpan, SelectedNoteRole
};
struct Field { const char* name; const char* const* values; uint8_t count; Special special; };
struct Group { const char* title; Field fields[kFieldsPerGroup]; };
const Group& group(uint8_t index);
struct State {
    uint8_t focus = 0;
    uint8_t column = 0;
    // Defaults: Length 12; Key C; Scale Major; Adventure 3 of 5; Source Generated; Freedom 3 of 5;
    // Low C2; High C6; the rest at their first choice.
    uint8_t value[kFieldTotal] = {11,0,0,0,0,0,2,0,0,2,0,0,0,2,0,0,0,0,0,0,0};
};
inline uint8_t focusGroup(const State& s) { return s.focus / kFieldsPerGroup; }
inline uint8_t focusField(const State& s) { return s.focus % kFieldsPerGroup; }
const Field& field(uint8_t flatIndex);
bool isEditable(uint8_t flatIndex);
uint8_t lowPitchValue(uint8_t choice);
uint8_t highPitchValue(uint8_t choice);
void moveFocus(State& s, int8_t direction);
void jumpGroup(State& s, int8_t direction);
void moveColumn(State& s, int8_t direction);
bool changeValue(State& s, int16_t delta);
// Flat field indices that the engine/model consume.
enum FieldIndex : uint8_t { kLength = 0, kKey = 3, kScale = 4, kAdventure = 6, kSource = 7, kVariation = 8,
                            kFreedom = 9, kOptimize = 10, kScoring = 11, kLow = 12, kHigh = 13, kVoice = 18 };
uint8_t lengthValue(const State& s);   // positions the current selection will generate (preset length if a preset is chosen)
}
#endif
