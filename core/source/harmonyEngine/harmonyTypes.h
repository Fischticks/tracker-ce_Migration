// Harmony Engine core -- data model (Task 05, Milestones A and E).
//
// ISOLATED: this directory has no dependency on any firmware UI, pad, audio,
// persistence or file-system code. It is not called from the Harmony screen,
// the Config screen or pad dispatch. Pure C++17/20, no exceptions, no RTTI,
// no dynamic allocation, no floating point, deterministic integer arithmetic.
//
// Concept separation (see Task 05 / architecture decisions):
//   Progression  - positions, chord identity + function, key/scale context
//   Voicing      - four rendered pitches per position (separate from identity)
//   Scoring      - candidate costs and diagnostics
//   Params       - configuration, kept apart from the algorithms
#pragma once

#include <cstddef>
#include <cstdint>

namespace harmonyEngine {

constexpr uint8_t kMaxPositions = 12;
constexpr uint8_t kVoices = 4;
constexpr uint8_t kNoDegree = 0xFF;
constexpr uint8_t kNoBass = 0xFF;      // Chord::bassPc value meaning "bass is whatever the voicing chooses"

// Tonal collections. Values 0 and 1 are the original Major / Natural minor and must not change.
// Order here is the order of the Config scale list. Every scale is a 7-note collection described by
// harmonyTheory.cpp (intervals, display, spelling) and harmonyProgression.cpp (generation data).
enum class Scale : uint8_t {
    Major = 0, NaturalMinor = 1, Dorian, Mixolydian, Lydian, Phrygian, HarmonicMinor, MelodicMinor, kCount
};

enum class Quality : uint8_t {
    Major = 0, Minor, Diminished, Augmented, Sus4,
    Maj7, Dom7, Min7, HalfDim7, Dim7, MinMaj7,
    Maj7Sharp5,                        // major seventh with a raised fifth (Lydian augmented / III+ of harmonic and melodic minor)
    // Expanded-vocabulary identities (Task 08). Root-at-bottom constructions: the root is the lowest chord tone.
    // Chord identity is kept apart from voicing: these say WHICH pitch classes the chord is, not how they are spread.
    Sus2,                              // 1 2 5
    Dom7Sus4,                          // 1 4 5 b7
    Quartal3,                          // 1 4 b7      (root + two stacked fourths)
    Quartal4,                          // 1 4 b7 b3   (root + three stacked fourths)
    kCount
};

// Extension / alteration flags (bit set in Chord::ext). Intervals above root:
//   9=2, 11=5, 13=9 (natural);  b9=1, #9=3, #11=6, b13=8 (altered).
enum ExtFlag : uint8_t {
    kExt9 = 1, kExt11 = 2, kExt13 = 4,
    kFlat9 = 8, kSharp9 = 16, kSharp11 = 32, kFlat13 = 64,
    kExtAll = 127
};

// Harmonic function label (analysis/diagnostics; does not drive voicing).
enum class Function : uint8_t {
    Tonic = 0, Predominant, Dominant,
    SecondaryDominant, SecondaryPredominant,
    Borrowed, TritoneSub, Passing,
    // Expanded-vocabulary roles (Task 08): WHY a chord is there, not what it is.
    Approach,                          // leads into the next chord (ii of a ii-V, diminished/chromatic approach)
    Prolongation,                      // suspends / delays an arrival (V7sus4 before V7)
    Sustain,                           // colour held over a static harmony (modal sus / quartal stack)
    Planing,                           // member of a parallel run: same quality on roots stepping by a fixed interval (Task 10)
    kCount
};

struct Key {
    uint8_t tonic = 0;                 // pitch class 0..11 (0 = C)
    Scale scale = Scale::Major;
};

// Harmonic identity of one position. No voicing information.
struct Chord {
    uint8_t rootPc = 0;                // absolute pitch class 0..11
    Quality quality = Quality::Major;
    uint8_t ext = 0;                   // ExtFlag bits
    Function function = Function::Tonic;
    uint8_t scaleDegree = kNoDegree;   // 0..6 if root lies in the key's scale
    uint8_t relRoot = 0;               // semitones above the tonic
    // Slash-chord bass. kNoBass = unconstrained (the voicing layer prefers the root but may invert).
    // Otherwise a pitch class that MUST be the lowest sounding note and must be a chord tone. Written only by
    // the harmony generator (planned bass lines / pedals); presets and user anchors never set it.
    uint8_t bassPc = kNoBass;
};

struct Progression {
    Key key;
    uint8_t length = 0;                // number of used positions
    uint16_t usedMask = 0;             // bit p set => position p is populated
    Chord chords[kMaxPositions];
};

enum class Status : uint8_t {
    Ok = 0,
    InvalidKey,
    InvalidLength,
    InvalidParam,
    InvalidChord,
    ImpossiblePosition,   // static conflict or no valid candidate (see failedPosition)
    WorkLimit,            // bounded execution stopped the search; no partial result
    InvalidAnchor,        // an anchor lies outside the progression or is not a valid chord (see failedPosition)
    NoAlternative,        // regenerate: no different harmony was found for the free positions (nothing is changed)
    kCount
};

const char* statusName(Status s);

// ------------------------------------------------------------------ params
// Everything below is configuration. Defaults are PROVISIONAL (Task 05).
// User harmonic anchors: fix the chord IDENTITY (root, quality, extensions, and an optional slash bass) at chosen
// positions. They say nothing about voicing; the engine still voices anchored positions. Positions without an
// anchor are generated.
struct Anchors {
    uint16_t mask = 0;                 // bit p set => position p is anchored
    Chord chord[kMaxPositions];        // identity for each set bit. bassPc is honoured: kNoBass or a chord tone (else InvalidAnchor)
    // Structural chords (Task 11): a subset of `mask`. A structural chord is fixed exactly like an anchor; in addition the
    // Expanded generator plans the free slots before it as a way TO it (approach chords, ii-V). Bits outside `mask` are
    // ignored. Diatonic generation treats a structural chord as a plain anchor.
    uint16_t structMask = 0;
};

// Chord vocabulary the generator may draw from. Orthogonal to adventurousness: the vocabulary decides WHAT material
// is allowed, adventurousness decides how readily the less conventional candidates are chosen.
// Influence profile (Task 10): a table of permissions and weights read by the shared stages (harmonyInfluence.cpp).
// None (default) leaves every stage unchanged. Independent of scale, vocabulary and adventurousness.
enum Influence : uint8_t { InfluenceNone = 0, InfluenceEvans, InfluenceDebussy, kInfluenceCount };

// VocabExpandedLight / VocabExpandedRich (Task 17) are Expanded with fewer / more added chords (harmonic density).
enum Vocabulary : uint8_t { VocabDiatonic = 0, VocabExpanded = 1, VocabExpandedLight = 2, VocabExpandedRich = 3, kVocabCount };

struct GeneratorParams {
    Key key;
    uint8_t length = 4;                // 1..12
    uint8_t adventurousness = 2;       // 0..4 (harmonic choices only)
    uint32_t seed = 1;                 // deterministic
    Anchors anchors;                   // none by default: unchanged generation
    // Closing cadence. kEndingAuto (default) lets the generator choose from the scale, level and loop seam,
    // exactly as before. A specific value forces that kind of ending; it is ignored when the final position
    // is anchored or the progression has a single chord. A forced cadence may repeat the previous chord's
    // root when no other tail of that kind is available (it avoids the repeat when it can).
    uint8_t ending = 0xFF;
    // Chord vocabulary (Vocabulary). Diatonic (default) reproduces the pre-Task-08 output exactly.
    uint8_t vocabulary = VocabDiatonic;
    uint8_t influence = InfluenceNone;  // Influence; None reproduces the earlier output exactly
};
// Closing cadence kinds (GeneratorParams::ending). The meaning is per scale (see GenScale in harmonyProgression.cpp):
// Authentic V-I (or the scale's strongest closing chord), Plagal IV-I, Modal (bVII-I, bII-i ... the scale's own
// signature), Half (open on the dominant-side chord), Deceptive (V-vi style), Soft (a continuation, not a close).
enum Ending : uint8_t { EndingAuthentic = 0, EndingPlagal, EndingModal, EndingHalf, EndingDeceptive, EndingSoft,
                    // Task 17 cadence flavours: an authentic close whose penultimate chord is replaced (Expanded or not)
                    EndingTritone,      // bII7 -> I
                    EndingBackdoor,     // bVII7 -> I
                    EndingMinorPlagal,  // iv -> I (borrowed minor subdominant)
                    kEndingCount };
constexpr uint8_t kEndingAuto = 0xFF;

// Scoring profile. Classic = the Task 05 weights (kept for before/after comparison and the
// Python cross-check). Musical = conventional-voicing profile added after hands-on testing:
// root-in-bass preference, per-row static-voice penalty, leap limits and tendency-tone resolution.
enum class ScoreProfile : uint8_t { Musical = 0, Classic = 1 };

// Voicing personality (Musical profile only). Derived deterministically from VoicingParams::voicingSeed so one
// progression has one consistent character; voicingSeed 0 is the canonical Balanced / Root personality.
//   Spacing:   Balanced = the Task 05/06 spacing; Close = tight (<= ~10 st); Open = wide (15..24 st);
//              Split = bass note + close upper structure (drop-2/4 flavour); Cluster = tight with tolerated seconds.
//   BassStyle: Root = root-position bass is strongly preferred; Linear = inversions are cheaper and stepwise
//              bass motion is rewarded more, so the optimizer is willing to shape a bass line.
//   Drop2 / Drop3 (Task 09): a close voicing with the 2nd / 3rd note from the top dropped an octave. Only reachable
//              from a seed when VoicingParams::extendedPersonas is set (otherwise the original five-way draw is unchanged).
enum class Spacing : uint8_t { Balanced = 0, Close, Open, Split, Cluster, Drop2, Drop3, kCount };
enum class BassStyle : uint8_t { Root = 0, Linear, kCount };
constexpr uint8_t kAuto = 0xFF;

struct ScoreWeights {                  // own-cost weights (ported from Subtask A)
    int16_t spanFree = 12, wSpan = 1;
    int16_t gapFree = 12, wGap = 2;
    int16_t wClash = 2;
    int16_t mudBelow = 48, mudGap = 4, wMud = 3;
    int16_t wReg = 1;
    int16_t wPref = 4;
    int16_t dblRoot = 0, dblFifth = 1, dblOther = 3;
    bool dblFifthIsPerfectFifth = false; // true => always root+7 (prototype compat)
    // Musical profile only (PROVISIONAL):
    int16_t wRoot = 14;                // cost when the chord root is absent
    int16_t wBassThird = 8, wBassFifth = 11, wBassSeventh = 18, wBassOther = 20; // lowest note not the root
    int16_t variationRange = 3;        // jitter 0..range-1 added per candidate when voicingSeed != 0
    int16_t wClashMusical = 24;        // adjacent semitone (minor second) between two voices; Cluster personality uses wClashCluster
    int16_t wClashCluster = 4;
    int16_t wRootExt = 3;              // cost of omitting the root on an extended seventh chord (rootless voicing is justified there)
    int16_t wStepBass = 2;             // reward (cost -= ) when the bass moves by a semitone/tone between positions
    int16_t wBassTritone = 4, wBassSixth = 2, wBassSeventh2 = 3;   // bass leap costs by interval class
    int16_t wEndpointBass = 2;         // inversion-cost multiplier for the first and last position
    // Task 09 (Musical profile). wShape: per-position cost of not matching a Drop 2 / Drop 3 persona's shape.
    // wStack: cost per missing stacked step in a quartal chord (identity-driven: only qualities with a stack step).
    // wPlane: transition reward when every voice moves by the same interval between two chords of one planable quality.
    int16_t wShape = 10, wStack = 6, wPlane = 8;
    int16_t wGuide = 0;                // Task 10: reward when a 3rd/7th guide tone moves stepwise into the 7th/3rd of the next chord (0 = off)
};

struct VoicingParams {
    uint8_t low = 36, high = 84;       // HARD global pitch bounds (MIDI), inclusive
    uint8_t voiceLeadingFreedom = 2;   // 0 (tight) .. 4 (free); independent of adventurousness
    uint8_t retainPerBucket = 3;       // 1..4 candidates kept per (lowest pc, highest pc)
    bool optimizeProgression = true;   // false => best own-cost per position (baseline)
    ScoreProfile profile = ScoreProfile::Musical;
    uint32_t voicingSeed = 0;          // 0 = canonical voicing; non-zero = seeded personality + near-optimal variation
    // Voicing pins ("exact voicing lock"): bit p set => position p is voiced with exactly pinNotes[p] (ascending
    // MIDI notes) instead of being searched; the optimizer still plans the neighbours around it. A pin must satisfy
    // the same hard rules as any candidate (range, chord tones only, required tones present, planned slash bass
    // lowest); otherwise the call fails with ImpossiblePosition at that position. Pins at unused positions are ignored.
    uint16_t pinMask = 0;
    uint8_t pinNotes[kMaxPositions][kVoices] = {};
    uint8_t spacing = kAuto;           // kAuto: derived from voicingSeed; otherwise a Spacing value (tests / diagnostics)
    uint8_t bassStyle = kAuto;         // kAuto: derived from voicingSeed; otherwise a BassStyle value
    // Task 09: false (default) keeps the original persona draw and planing rules exactly. True enables Drop 2 / Drop 3 in
    // the seeded persona draw and parallel-shape preservation between any two consecutive chords of the same quality
    // (qualities flagged as planable are always preserved). The Harmony model sets it for the Expanded vocabulary.
    bool extendedPersonas = false;
    uint8_t influence = InfluenceNone; // Influence: persona mix, guide tones, audible extensions, planing (None = unchanged)
    bool loop = true;                  // Musical + optimizeProgression: also optimize the last->first transition
    uint32_t maxWork = 4000000;        // bounded execution; 0 => default
    ScoreWeights weights;
};

struct Request {
    GeneratorParams generator;
    VoicingParams voicing;
};

// ------------------------------------------------------------------ output
constexpr uint8_t kTermCount = 10;     // span gap clash mud reg pref dbl bass root var
extern const char* const kTermNames[kTermCount];

struct VoicedPosition {
    uint8_t notes[kVoices] = {0, 0, 0, 0}; // ascending, MIDI numbers; row 0 = lowest
    int16_t ownCost = 0;                   // unscaled sum of terms
    int16_t terms[kTermCount] = {};
    int16_t transMove = 0;                 // transition from previous used position (raw L1)
    int16_t transCommon = 0;               //   Classic: common-tone bonus. Musical: static-row penalty + resolution bonus
    int16_t transConvex = 0;               //   Classic: convex term. Musical: leap penalty
    uint16_t retained = 0;                 // candidates retained for this position
    uint32_t validCandidates = 0;          // candidates passing hard constraints
};

struct Diagnostics {
    uint32_t workUsed = 0;
    uint32_t enumWork = 0;
    uint32_t dpWork = 0;
    uint32_t linearWork = 0;               // total work after the linear (non-loop) optimization pass
    uint32_t validTotal = 0;
    uint32_t retainedTotal = 0;
    uint16_t maxRetained = 0;
    int32_t objective = 0;                 // scaled objective of the chosen path (includes the loop seam when used)
    uint8_t failedPosition = 0xFF;
    uint8_t spacing = 0;                   // Spacing actually used
    uint8_t bassStyle = 0;                 // BassStyle actually used
    uint8_t seamPasses = 0;                // loop-aware optimization passes run (0 = not loop-optimized)
    int16_t seamMove = 0;                  // raw L1 movement of the last -> first transition (0 if not evaluated)
    int16_t seamCost = 0;                  // scalar cost of the last -> first transition
};

// Compact deterministic final output (Milestone E): what a pad layer would need.
struct CompactOutput {
    uint16_t usedMask = 0;
    uint8_t notes[kMaxPositions][kVoices] = {};
    // column = position, row = voice (0 lowest). 0 for unused positions.
    uint8_t pitchAt(uint8_t column, uint8_t row) const {
        return (column < kMaxPositions && row < kVoices) ? notes[column][row] : 0;
    }
};

struct Result {
    Status status = Status::InvalidParam;
    Progression progression;               // harmony: inspectable without voicing
    VoicedPosition voicing[kMaxPositions]; // voicing + per-position score diagnostics
    Diagnostics diag;
    CompactOutput compact() const;
};

// Caller-provided scratch memory; the engine never allocates.
struct Workspace {
    static constexpr uint16_t kMaxRetain = 256;   // >= 4 * 49 buckets used at most 7 pcs
    struct Cand { uint8_t n[kVoices]; int16_t own; };
    Cand cand[kMaxPositions][kMaxRetain];
    uint16_t count[kMaxPositions];
    uint16_t pred[kMaxPositions][kMaxRetain];
    int32_t dpPrev[kMaxRetain];
    int32_t dpCur[kMaxRetain];
    Cand bucket[144][4];
    uint8_t bucketCount[144];
};

} // namespace harmonyEngine
