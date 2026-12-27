#ifndef INTERFACE_HARMONY_CONFIGMODEL_H_
#define INTERFACE_HARMONY_CONFIGMODEL_H_
#include <stdint.h>
namespace harmonyConfig {
constexpr uint8_t kGroups = 8;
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
    // Low C2; High C6; the rest (including Cadence: Auto) at their first choice.
    uint8_t value[kFieldTotal] = {11,0,0,0,0,0,2,0,0,2,0,0,0,2,0,0,0,0,0,0,0};
    // Harmonic anchors, one option per progression position (0 = Auto: the engine chooses). Set from the
    // SELECTED CHORD > Chord field for the selected column. Not persisted.
    uint8_t anchor[kColumns] = {};
};
// Anchor options for the Chord field: 0 Auto, 1 Lock (keep the chord currently generated at that position, including
// a planned slash bass), 2 Lock + voicing (also keep its exact notes), 3..16 = scale degree I..vii as triad / seventh
// chord (in a minor key the fifth degree is the dominant).
constexpr uint8_t kAnchorOptions = 32;
// 3..16 are the degree anchors; 17 is Structural (Task 11): the chord currently generated there is captured like a Lock and
// kept as a skeleton point that the Expanded generator plans toward. It is a separate kind from Lock and Lock + voicing.
enum AnchorOption : uint8_t { kAnchorAuto = 0, kAnchorLock = 1, kAnchorLockVoicing = 2, kAnchorFirstDegree = 3, kAnchorStructural = 17, kAnchorStructDegree = 18 };   // 18..31: structural degree anchors (I, I7, ii, ii7 ... vii, vii7)
inline bool isLockOption(uint8_t option) { return option == kAnchorLock || option == kAnchorLockVoicing; }
inline bool isStructuralOption(uint8_t option) { return option == kAnchorStructural || (option >= kAnchorStructDegree && option < kAnchorOptions); }
inline bool capturesChord(uint8_t option) { return isLockOption(option) || option == kAnchorStructural; }   // chord taken from the generated progression
bool anchorStep(uint8_t option, uint8_t& degree, uint8_t& flags);   // false for Auto / Lock
inline uint8_t focusGroup(const State& s) { return s.focus / kFieldsPerGroup; }
inline uint8_t focusField(const State& s) { return s.focus % kFieldsPerGroup; }
const Field& field(uint8_t flatIndex);
bool isEditable(uint8_t flatIndex);
constexpr uint8_t kLowChoices = 4;    // entries in the Low note list
constexpr uint8_t kHighChoices = 3;   // entries in the High note list
uint8_t lowPitchValue(uint8_t choice);
uint8_t highPitchValue(uint8_t choice);
void moveFocus(State& s, int8_t direction);
void jumpGroup(State& s, int8_t direction);
void moveColumn(State& s, int8_t direction);
bool changeValue(State& s, int16_t delta);
// Flat field indices that the engine/model consume.
enum FieldIndex : uint8_t { kLength = 0, kKey = 3, kScale = 4, kAdventure = 6, kSource = 7, kVariation = 8,
                            kFreedom = 9, kOptimize = 10, kScoring = 11, kLow = 12, kHigh = 13, kChord = 15, kVoice = 18, kCadence = 21, kVocab = 22, kInfluence = 23 };
// Anchors constrain Generated progressions only: with a preset source the Chord field cannot be edited.
inline bool anchorsActive(const State& s) { return s.value[kSource] == 0; }
uint8_t lengthValue(const State& s);   // positions the current selection will generate (preset length if a preset is chosen)
}
#endif
