#include "harmonyPresets.h"
#include "harmonyTheory.h"

namespace harmonyEngine {

namespace {
constexpr uint8_t S = kStepSeventh, D = kStepDominant, X = kStepDom7, C = kStepChromatic | kStepQuality, Q = kStepQuality;
constexpr Quality M7 = Quality::Maj7, m7 = Quality::Min7, Mj = Quality::Major, Mn = Quality::Minor, S2 = Quality::Sus2, S4 = Quality::Sus4,
                  DS = Quality::Dom7Sus4, Au = Quality::Augmented, Q3 = Quality::Quartal3, Q4 = Quality::Quartal4, D7 = Quality::Dom7;
const Preset kPresets[] = {
    {"I-V-vi-IV", "Pop I-V-vi-IV", 4, {{0, 0}, {4, D}, {5, 0}, {3, 0}}},
    {"vi-IV-I-V", "Pop vi-IV-I-V", 4, {{5, 0}, {3, 0}, {0, 0}, {4, D}}},
    {"I-vi-IV-V", "Classic I-vi-IV-V", 4, {{0, 0}, {5, 0}, {3, 0}, {4, D}}},
    {"I-IV-V", "Basic I-IV-V", 3, {{0, 0}, {3, 0}, {4, D}}},
    {"ii-V-I", "ii-V-I (sevenths)", 3, {{1, S}, {4, static_cast<uint8_t>(S | D)}, {0, S}}},
    {"I-IV-vi-V", "Variation I-IV-vi-V", 4, {{0, 0}, {3, 0}, {5, 0}, {4, D}}},
    {"12-bar blues", "12-bar blues", 12,
     {{0, X}, {0, X}, {0, X}, {0, X}, {3, X}, {3, X}, {0, X}, {0, X}, {4, X}, {3, X}, {0, X}, {4, X}}},
    // Task 14 starting points. Appended only: preset indices (and their persistence ids) are frozen.
    {"ii-V-I-vi", "Jazz ii7-V7-Imaj7-vi7", 4, {{1, S}, {4, static_cast<uint8_t>(S | D)}, {0, S}, {5, S}}},
    {"Turnaround", "Turnaround Imaj7-vi7-ii7-V7", 4, {{0, S}, {5, S}, {1, S}, {4, static_cast<uint8_t>(S | D)}}},
    {"Mixolydian", "Mixolydian I-bVII-IV-I", 4, {{0, 0}, {10, C, Mj}, {3, 0}, {0, 0}}},
    {"Aeolian", "Aeolian i-bVI-bIII-bVII", 4, {{0, C, Mn}, {8, C, Mj}, {3, C, Mj}, {10, C, Mj}}},
    {"Debussy Maj7", "Debussy-inspired Imaj7-bVIImaj7-bVImaj7-V7sus4", 4, {{0, C, M7}, {10, C, M7}, {8, C, M7}, {7, C, DS}}},
    {"Quartal 4ths", "Quartal stacks on the cycle of fourths", 4, {{0, C, Q4}, {5, C, Q4}, {10, C, Q4}, {3, C, Q4}}},
    {"Sus Drift", "Suspended drift Isus2-IVsus4-V7sus4-Isus4", 4, {{0, C, S2}, {5, C, S4}, {7, C, DS}, {0, C, S4}}},
    {"Octatonic m3", "Bartok-inspired minor-third octatonic alternation", 4, {{0, C, Mn}, {3, C, Mj}, {6, C, Mn}, {9, C, Mj}}},
    // Task 16: jazz + blues, modal + quartal families (tonic-relative where chromatic)
    {"Rhythm A", "Rhythm-changes A section I-vi-ii-V-iii-VI7-ii-V", 8,
     {{0, S}, {5, S}, {1, S}, {4, static_cast<uint8_t>(S | D)}, {2, S}, {9, C, D7}, {1, S}, {4, static_cast<uint8_t>(S | D)}}},
    {"Minor blues", "12-bar minor blues i7-iv7-bVI7-V7", 12,
     {{0, C, m7}, {0, C, m7}, {0, C, m7}, {0, C, m7}, {5, C, m7}, {5, C, m7}, {0, C, m7}, {0, C, m7}, {8, C, D7}, {7, C, D7}, {0, C, m7}, {7, C, D7}}},
    {"Fifths cycle", "Cycle of fifths iii7-VI7-ii7-V7-Imaj7", 5, {{2, S}, {9, C, D7}, {1, S}, {4, static_cast<uint8_t>(S | D)}, {0, S}}},
    {"Coltrane", "Coltrane-style major-third cycle", 5, {{0, C, M7}, {3, C, D7}, {8, C, M7}, {11, C, D7}, {4, C, M7}}},
    {"Dorian vamp", "Dorian vamp i7-IV7-i7-bVIImaj7", 4, {{0, C, m7}, {5, C, D7}, {0, C, m7}, {10, C, M7}}},
    {"Lydian", "Lydian lift Imaj7-II-Imaj7-V", 4, {{0, C, M7}, {2, C, Mj}, {0, C, M7}, {7, C, Mj}}},
    {"Phrygian", "Phrygian i-bII-i-bvii", 4, {{0, C, Mn}, {1, C, Mj}, {0, C, Mn}, {10, C, Mn}}},
    {"Quartal Vamp", "Quartal vamp on I, bIII, IV", 4, {{0, C, Q4}, {3, C, Q3}, {5, C, Q4}, {3, C, Q3}}},
    {"Sus Lift", "Suspended lift Isus2-bVIIsus2-IVsus4-Isus2", 4, {{0, C, S2}, {10, C, S2}, {5, C, S4}, {0, C, S2}}},
    // Task 18: impressionist / Bartok-inspired and pop / soul families
    {"Whole-tone", "Whole-tone augmented triads on the tonic whole-tone collection", 4, {{0, C, Au}, {2, C, Au}, {4, C, Au}, {6, C, Au}}},
    {"Planing m7", "Parallel minor sevenths stepping down I-bVII-bVI-V", 4, {{0, C, m7}, {10, C, m7}, {8, C, m7}, {7, C, m7}}},
    {"Lydian II7", "Lydian colour Imaj7-II7-Imaj7-bVIImaj7", 4, {{0, C, M7}, {2, C, D7}, {0, C, M7}, {10, C, M7}}},
    {"Bartok Axis", "Bartok-inspired axis of major triads on I, bIII, bV, VI", 4, {{0, C, Mj}, {3, C, Mj}, {6, C, Mj}, {9, C, Mj}}},
    {"Tritone Poles", "Tritone poles Imaj7-bVmaj7 alternation", 4, {{0, C, M7}, {6, C, M7}, {0, C, M7}, {6, C, M7}}},
    {"Andalusian", "Andalusian descent i-bVII-bVI-V", 4, {{0, C, Mn}, {10, C, Mj}, {8, C, Mj}, {7, C, Mj}}},
    {"Backdoor", "Backdoor cadence iv7-bVII7-Imaj7", 3, {{5, C, m7}, {10, C, D7}, {0, C, M7}}},
    {"Soul Climb", "Soul climb Imaj7-iii7-IVmaj7-V7", 4, {{0, S}, {2, S}, {3, S}, {4, static_cast<uint8_t>(S | D)}}},
    {"Minor Loop", "Minor loop i-iv-bVII-bIII", 4, {{0, C, Mn}, {5, C, Mn}, {10, C, Mj}, {3, C, Mj}}},
    {"Dominant Funk", "Dominant funk I7-IV7-I7-bVII7", 4, {{0, X}, {3, X}, {0, X}, {10, C, D7}}},
};
constexpr uint8_t kCount = sizeof(kPresets) / sizeof(kPresets[0]);
}

Chord chordForStep(const Key& key, uint8_t degree, uint8_t flags) {
    return chordForStepQ(key, degree, flags, Quality::Major);
}

Chord chordForStepQ(const Key& key, uint8_t degree, uint8_t flags, Quality quality) {
    if (flags & kStepChromatic) {                    // an explicit chord on a chromatic root (borrowed / modal / non-functional)
        const uint8_t root = static_cast<uint8_t>((key.tonic + degree) % 12);
        return makeChord(key, root, quality, 0, Function::Borrowed);
    }
    if (flags & kStepQuality) {
        return makeChord(key, scaleDegreeRoot(key, degree), quality, 0, functionOfDegree(degree));
    }
    const bool seventh = (flags & kStepSeventh) != 0;
    Chord c = makeDiatonic(key, degree, seventh);
    if (flags & kStepDom7) {
        c = makeChord(key, scaleDegreeRoot(key, degree), Quality::Dom7, 0, functionOfDegree(degree));
    } else if ((flags & kStepDominant) && key.scale == Scale::NaturalMinor) {
        c = makeChord(key, scaleDegreeRoot(key, degree), seventh ? Quality::Dom7 : Quality::Major, 0, Function::Dominant);
    }
    return c;
}

uint8_t presetCount() { return kCount; }
const Preset& preset(uint8_t index) { return kPresets[index < kCount ? index : 0]; }

Status buildPreset(uint8_t index, const Key& key, Progression& out) {
    if (!validateKey(key)) return Status::InvalidKey;
    if (index >= kCount) return Status::InvalidParam;
    const Preset& p = kPresets[index];
    if (p.length < 1 || p.length > kMaxPositions) return Status::InvalidLength;
    Progression r;
    r.key = key;
    r.length = p.length;
    r.usedMask = static_cast<uint16_t>((1u << p.length) - 1u);
    for (uint8_t i = 0; i < p.length; ++i) {
        r.chords[i] = chordForStepQ(key, p.steps[i].degree, p.steps[i].flags, p.steps[i].quality);
    }
    out = r;
    return Status::Ok;
}

} // namespace harmonyEngine
