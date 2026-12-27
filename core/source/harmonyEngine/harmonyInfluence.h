// Harmony Engine -- influence profiles (Task 10 / stage F).
//
// A profile is a TABLE of permissions and weights read by shared engine stages; it is not a progression preset and
// not a vocabulary. Scale, vocabulary, adventurousness, influence and voicing character stay separate settings:
//   * Influence None leaves every stage exactly as it was (the Diatonic golden baseline).
//   * Voicing-side entries (persona mix, guide tones, audible extensions, planing weight) apply for any vocabulary.
//   * Generation-side entries that need new material (approach chords, planing runs) take effect only in Expanded;
//     extension colouring and the closing-cadence bias apply for any vocabulary.
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

struct InfluenceProfile {
    const char* name;
    // ---- generation
    uint8_t colourPct;          // chance a plain triad / seventh chord receives a colour extension (second RNG stream)
    uint8_t colourDom13;        // 1: dominants take a 13th rather than a 9th
    uint8_t approachBonus;      // added to the Expanded approach-chord chance
    uint8_t planingPct;         // Expanded: chance that a progression of >= 5 chords contains a planed run
    uint8_t softEnding;         // 1: Cadence Auto becomes Modal or Soft (weak functional closure)
    // ---- voicing
    uint8_t persona[7];         // percent weights, Spacing order: Balanced Close Open Split Cluster Drop2 Drop3 (sum 100)
    uint8_t linearBassPct;      // chance of the Linear bass style
    bool audibleExt;            // chosen extensions become required voicing tones when the four voices allow
    bool planeAll;              // planing reward between ANY two consecutive chords of one quality
    int16_t wGuide;             // 3rd <-> 7th guide-tone continuity reward (0 = off)
    int16_t wPlane;             // overrides ScoreWeights::wPlane when non-zero
    int16_t wRootExt;           // overrides ScoreWeights::wRootExt when non-zero (cheaper rootless voicings)
    // ---- structural approach choice (Task 12): multipliers on the base weights of the three approach kinds before a
    // structural chord: [0] V7 of the target (enables ii-V), [1] leading-tone diminished seventh, [2] tritone substitute.
    uint8_t approachMul[3];
};

const InfluenceProfile& influenceProfile(uint8_t influence);     // out of range => None
const char* influenceName(uint8_t influence);

} // namespace harmonyEngine
