#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyConfigModel.h"
#include "harmonyPresets.h"
namespace harmonyConfig {
namespace {
const char* const kTxtLength[] = {"1","2","3","4","5","6","7","8","9","10","11","12"};
const char* const kTxtKey[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
// Order must match harmonyEngine::Scale (host-tested). Names are kept to 13 characters or fewer.
const char* const kTxtScale[] = {"Major","Natural minor","Dorian","Mixolydian","Lydian","Phrygian","Harm. minor","Mel. minor"};
const char* const kLevel[] = {"1","2","3","4","5"};
const char* const kTxtFreedom[] = {"1","2","3","4","5"};
const char* const kScope[] = {"Global (fixed)"};
// Index 0 = engine-generated; 1.. = harmonyEngine::preset(index-1). Names must match the preset table (host-tested).
const char* const kTxtSource[] = {"Generated","I-V-vi-IV","vi-IV-I-V","I-vi-IV-V","I-IV-V","ii-V-I","I-IV-vi-V","12-bar blues","ii-V-I-vi","Turnaround","Mixolydian","Aeolian","Debussy Maj7","Quartal 4ths","Sus Drift","Octatonic m3","Rhythm A","Minor blues","Fifths cycle","Coltrane","Dorian vamp","Lydian","Phrygian","Quartal Vamp","Sus Lift","Whole-tone","Planing m7","Lydian II7","Bartok Axis","Tritone Poles","Andalusian","Backdoor","Soul Climb","Minor Loop","Dominant Funk"};
const char* const kTxtVariation[] = {"New seed","Fixed seed"};
const char* const kOptimization[] = {"Progression","Per chord"};
const char* const kTxtScoring[] = {"Musical","Classic"};
// Cadence 0 = Auto (the generator chooses); 1..6 = harmonyEngine::Ending 0..5 in this order (host-tested).
const char* const kTxtCadence[] = {"Auto","Authentic","Plagal","Modal","Half","Deceptive","Soft","Tritone","Backdoor","Minor plagal"};
const char* const kTxtVocab[] = {"Diatonic","Expanded","Exp Light","Exp Rich"};
const char* const kTxtInfluence[] = {"None","Evans","Debussy"};
const char* const kBlank[] = {""};
const char* const kTxtLow[] = {"C2","G2","C3","E3"};
const char* const kTxtHigh[] = {"C5","G5","C6"};
const char* const kRow[] = {"1","2","3","4"};
const uint8_t kLowMidi[] = {36,43,48,52};
const uint8_t kHighMidi[] = {72,79,84};
static_assert(sizeof(kLowMidi) == kLowChoices && sizeof(kHighMidi) == kHighChoices, "choice counts");
#define ED(n,v) {n,v,static_cast<uint8_t>(sizeof(v)/sizeof(v[0])),Special::None}
#define RO(n,v) {n,v,1,Special::ReadOnly}
const Group kGroupTable[kGroups] = {
    {"PROGRESSION",{ED("Length",kTxtLength),{"Status",nullptr,0,Special::GenerationStatus},{"Seed",nullptr,0,Special::GenerationSeed}}},
    {"KEY / SCALE",{ED("Key",kTxtKey),ED("Scale",kTxtScale),RO("Scope",kScope)}},
    {"ADVENTURE",{ED("Level",kLevel),ED("Source",kTxtSource),ED("Variation",kTxtVariation)}},
    {"VOICE LEADING",{ED("Freedom",kTxtFreedom),ED("Optimize",kOptimization),ED("Scoring",kTxtScoring)}},
    {"PITCH RANGE",{ED("Low",kTxtLow),ED("High",kTxtHigh),{"Span",nullptr,0,Special::SelectedSpan}}},
    {"SELECTED CHORD",{{"Chord",nullptr,0,Special::SelectedChordName},{"Quality",nullptr,0,Special::SelectedChordQuality},{"Function",nullptr,0,Special::SelectedChordFunction}}},
    {"SELECTED NOTE",{ED("Voice",kRow),{"Pitch",nullptr,0,Special::SelectedNotePitch},{"Role",nullptr,0,Special::SelectedNoteRole}}},
    {"ENDING",{ED("Cadence",kTxtCadence),ED("Vocab",kTxtVocab),ED("Influence",kTxtInfluence)}}
};
#undef ED
#undef RO
}
const Group& group(uint8_t i) { return kGroupTable[i < kGroups ? i : kGroups - 1]; }
const Field& field(uint8_t i) { return group(i / kFieldsPerGroup).fields[i % kFieldsPerGroup]; }
bool isEditable(uint8_t i) {
    if (i == kChord) return true;       // anchor selector for the selected column
    const Field& f = field(i); return f.special == Special::None && f.count > 1;
}
bool anchorStep(uint8_t option, uint8_t& degree, uint8_t& flags) {
    if (option < kAnchorFirstDegree || option == kAnchorStructural || option >= kAnchorOptions) return false;
    const uint8_t idx = static_cast<uint8_t>(option >= kAnchorStructDegree ? option - kAnchorStructDegree : option - kAnchorFirstDegree);
    degree = static_cast<uint8_t>(idx / 2);
    flags = static_cast<uint8_t>((idx & 1 ? harmonyEngine::kStepSeventh : 0) |
                                 (degree == 4 ? harmonyEngine::kStepDominant : 0));
    return true;
}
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
uint8_t lengthValue(const State& s) {
    if (s.value[kSource] > 0) return harmonyEngine::preset(static_cast<uint8_t>(s.value[kSource] - 1)).length;
    return static_cast<uint8_t>(s.value[kLength] + 1);
}
bool changeValue(State& s, int16_t d) {
    if (!isEditable(s.focus)) return false;
    if (s.focus == kChord) {
        if (!anchorsActive(s)) return false;     // a preset's harmony is fixed: anchors do not apply
        int16_t a = static_cast<int16_t>(s.anchor[s.column]) + d;
        if (a < 0) a = 0;
        if (a > kAnchorOptions - 1) a = kAnchorOptions - 1;
        const bool changedAnchor = a != s.anchor[s.column];
        s.anchor[s.column] = static_cast<uint8_t>(a);
        return changedAnchor;
    }
    const Field& f = field(s.focus);
    int16_t n = static_cast<int16_t>(s.value[s.focus]) + d;
    if (n < 0) n = 0;
    if (n > f.count - 1) n = f.count - 1;
    const bool changed = n != s.value[s.focus];
    s.value[s.focus] = static_cast<uint8_t>(n);
    if (changed) {
        // A preset owns the progression length: choosing one shows its length; editing Length afterwards
        // leaves the preset and returns to a generated progression of the chosen length.
        if (s.focus == kSource && n > 0)
            s.value[kLength] = static_cast<uint8_t>(harmonyEngine::preset(static_cast<uint8_t>(n - 1)).length - 1);
        else if (s.focus == kLength && s.value[kSource] != 0)
            s.value[kSource] = 0;
    }
    return changed;
}
}
#endif
