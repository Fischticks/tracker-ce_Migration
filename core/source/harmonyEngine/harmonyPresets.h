// Harmony Engine core -- preset progressions (harmony only; voicing is always done by the engine).
// A preset is a table of scale-degree steps. Adding a preset = adding one entry to kPresets.
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

enum PresetStepFlag : uint8_t {
    kStepSeventh = 1,   // diatonic seventh chord instead of the triad
    kStepDominant = 2,  // major (V) / dominant-seventh chord on degree 5 even in natural minor
    kStepDom7 = 4,      // force a dominant seventh on this degree (blues)
    kStepChromatic = 8, // `degree` is a semitone offset from the tonic (0..11) instead of a scale degree; needs kStepQuality
    kStepQuality = 16,  // `quality` gives the chord identity explicitly (any Quality)
};

struct PresetStep { uint8_t degree; uint8_t flags; Quality quality = Quality::Major; };   // degree 0..6 (I..vii), or 0..11 semitones with kStepChromatic

struct Preset {
    const char* name;       // short UI name (<= 13 characters)
    const char* longName;   // descriptive name for documentation
    uint8_t length;         // 1..12
    PresetStep steps[kMaxPositions];
};

// The chord a preset step (or a user anchor option) stands for: diatonic triad/seventh on `degree`, with the
// minor-key dominant and forced-dominant-seventh flags of PresetStepFlag applied.
Chord chordForStep(const Key& key, uint8_t degree, uint8_t flags);
Chord chordForStepQ(const Key& key, uint8_t degree, uint8_t flags, Quality quality);   // the form that honours kStepChromatic / kStepQuality

uint8_t presetCount();
const Preset& preset(uint8_t index);                       // index clamped to a valid preset

// Realise preset `index` in `key`. Fails with InvalidParam for an unknown index and
// InvalidKey for a bad key; `out` is only written on success.
Status buildPreset(uint8_t index, const Key& key, Progression& out);

} // namespace harmonyEngine
