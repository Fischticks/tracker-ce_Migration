#include "harmonyInfluence.h"

namespace harmonyEngine {

namespace {
const InfluenceProfile kProfiles[kInfluenceCount] = {
    // None: every field neutral. Nothing in the engine reads another field when influence == None.
    {"None", 0, 0, 0, 0, 0, {100, 0, 0, 0, 0, 0, 0}, 0, false, false, 0, 0, 0, {4, 4, 4}},
    // Bill Evans (Proposed in the Task 07 report, section 10.1): a voicing and optimizer influence with a thin identity part.
    // Drop 2 inner voicings, guide-tone (3rd/7th) lines, audible 9ths and 13ths, cheap rootless forms, a free bass line,
    // and ii-V approach chords.
    {"Evans", 55, 1, 22, 0, 0, {10, 5, 5, 5, 0, 55, 20}, 60, true, false, 6, 0, 1, {6, 3, 4}},
    // Debussy (section 10.2): planing, colour (add9 / maj9), open spacing, weak functional closure.
    {"Debussy", 50, 0, 0, 60, 1, {20, 12, 33, 5, 10, 10, 10}, 40, true, true, 0, 12, 0, {2, 5, 5}},
};
} // namespace

const InfluenceProfile& influenceProfile(uint8_t influence) { return kProfiles[influence < kInfluenceCount ? influence : 0]; }
const char* influenceName(uint8_t influence) { return influenceProfile(influence).name; }

} // namespace harmonyEngine
