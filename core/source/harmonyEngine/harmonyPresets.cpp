#include "harmonyPresets.h"
#include "harmonyTheory.h"

namespace harmonyEngine {

namespace {
constexpr uint8_t S = kStepSeventh, D = kStepDominant, X = kStepDom7;
const Preset kPresets[] = {
    {"I-V-vi-IV", "Pop I-V-vi-IV", 4, {{0, 0}, {4, D}, {5, 0}, {3, 0}}},
    {"vi-IV-I-V", "Pop vi-IV-I-V", 4, {{5, 0}, {3, 0}, {0, 0}, {4, D}}},
    {"I-vi-IV-V", "Classic I-vi-IV-V", 4, {{0, 0}, {5, 0}, {3, 0}, {4, D}}},
    {"I-IV-V", "Basic I-IV-V", 3, {{0, 0}, {3, 0}, {4, D}}},
    {"ii-V-I", "ii-V-I (sevenths)", 3, {{1, S}, {4, static_cast<uint8_t>(S | D)}, {0, S}}},
    {"I-IV-vi-V", "Variation I-IV-vi-V", 4, {{0, 0}, {3, 0}, {5, 0}, {4, D}}},
    {"12-bar blues", "12-bar blues", 12,
     {{0, X}, {0, X}, {0, X}, {0, X}, {3, X}, {3, X}, {0, X}, {0, X}, {4, X}, {3, X}, {0, X}, {4, X}}},
};
constexpr uint8_t kCount = sizeof(kPresets) / sizeof(kPresets[0]);
}

Chord chordForStep(const Key& key, uint8_t degree, uint8_t flags) {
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
        r.chords[i] = chordForStep(key, p.steps[i].degree, p.steps[i].flags);
    }
    out = r;
    return Status::Ok;
}

} // namespace harmonyEngine
