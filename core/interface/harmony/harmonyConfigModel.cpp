#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyConfigModel.h"
namespace harmonyConfig {
namespace {
const char* const kLength[] = {"12"};
const char* const kKey[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
const char* const kScale[] = {"Major","Natural minor"};
const char* const kLevel[] = {"1","2","3","4","5"};
const char* const kFreedom[] = {"1","2","3","4","5"};
const char* const kScope[] = {"Global"};
const char* const kSource[] = {"Internal"};
const char* const kVariation[] = {"Seeded"};
const char* const kOptimization[] = {"Progression"};
const char* const kScoring[] = {"Heuristic"};
const char* const kLow[] = {"C2","G2","C3","E3"};
const char* const kHigh[] = {"C5","G5","C6"};
const char* const kRow[] = {"1","2","3","4"};
const uint8_t kLowMidi[] = {36,43,48,52};
const uint8_t kHighMidi[] = {72,79,84};
#define ED(n,v) {n,v,static_cast<uint8_t>(sizeof(v)/sizeof(v[0])),Special::None}
#define RO(n,v) {n,v,1,Special::ReadOnly}
const Group kGroupTable[kGroups] = {
    {"PROGRESSION",{RO("Length",kLength),{"Status",nullptr,0,Special::GenerationStatus},{"Seed",nullptr,0,Special::GenerationSeed}}},
    {"KEY / SCALE",{ED("Key",kKey),ED("Scale",kScale),RO("Scope",kScope)}},
    {"ADVENTURE",{ED("Level",kLevel),RO("Source",kSource),RO("Variation",kVariation)}},
    {"VOICE LEADING",{ED("Freedom",kFreedom),RO("Optimize",kOptimization),RO("Scoring",kScoring)}},
    {"PITCH RANGE",{ED("Low",kLow),ED("High",kHigh),{"Span",nullptr,0,Special::SelectedSpan}}},
    {"SELECTED CHORD",{{"Chord",nullptr,0,Special::SelectedChordName},{"Quality",nullptr,0,Special::SelectedChordQuality},{"Function",nullptr,0,Special::SelectedChordFunction}}},
    {"SELECTED NOTE",{ED("Voice",kRow),{"Pitch",nullptr,0,Special::SelectedNotePitch},{"Role",nullptr,0,Special::SelectedNoteRole}}}
};
#undef ED
#undef RO
}
const Group& group(uint8_t i) { return kGroupTable[i < kGroups ? i : kGroups - 1]; }
const Field& field(uint8_t i) { return group(i / kFieldsPerGroup).fields[i % kFieldsPerGroup]; }
bool isEditable(uint8_t i) { const Field& f = field(i); return f.special == Special::None && f.count > 1; }
uint8_t lowPitchValue(uint8_t i) { return kLowMidi[i < sizeof(kLowMidi) ? i : 0]; }
uint8_t highPitchValue(uint8_t i) { return kHighMidi[i < sizeof(kHighMidi) ? i : 0]; }
void moveFocus(State& s, int8_t d) {
    int16_t n = static_cast<int16_t>(s.focus) + d;
    if (n < 0) n = 0;
    if (n > kFieldTotal - 1) n = kFieldTotal - 1;
    s.focus = static_cast<uint8_t>(n);
}
void jumpGroup(State& s, int8_t d) {
    int16_t n = static_cast<int16_t>(focusGroup(s)) + d;
    if (n < 0) n = 0;
    if (n > kGroups - 1) n = kGroups - 1;
    s.focus = static_cast<uint8_t>(n * kFieldsPerGroup);
}
void moveColumn(State& s, int8_t d) {
    int16_t n = static_cast<int16_t>(s.column) + d;
    if (n < 0) n = 0;
    if (n > kColumns - 1) n = kColumns - 1;
    s.column = static_cast<uint8_t>(n);
}
bool changeValue(State& s, int16_t d) {
    if (!isEditable(s.focus)) return false;
    const Field& f = field(s.focus);
    int16_t n = static_cast<int16_t>(s.value[s.focus]) + d;
    if (n < 0) n = 0;
    if (n > f.count - 1) n = f.count - 1;
    const bool changed = n != s.value[s.focus];
    s.value[s.focus] = static_cast<uint8_t>(n);
    return changed;
}
}
#endif
