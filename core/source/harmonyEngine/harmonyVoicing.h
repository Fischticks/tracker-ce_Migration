// Harmony Engine core -- four-note voicing and progression-wide optimization
// (Milestones C and D). Isolated.
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

// Voice an arbitrary progression (positions may be sparse via usedMask).
// `out.progression` is copied from `prog`. On any non-Ok status the voicing
// array is cleared (never a partial progression).
Status voiceProgression(const Progression& prog, const VoicingParams& params,
                        Workspace& ws, Result& out);

// Own-cost of one ascending candidate (exposed for tests/diagnostics).
int16_t ownCostTerms(const uint8_t cand[kVoices], const Chord& chord,
                     uint8_t low, uint8_t high, const ScoreWeights& w,
                     int16_t terms[kTermCount],
                     ScoreProfile profile = ScoreProfile::Classic, uint32_t voicingSeed = 0, uint8_t position = 0,
                     uint8_t spacing = 0, uint8_t bassStyle = 0, bool endpoint = false);

// Personality used for a voicing request (deterministic from voicingSeed unless overridden). Classic is always
// Balanced / Root.
struct Persona { Spacing spacing; BassStyle bass; };
Persona personaFor(const VoicingParams& vp);

struct FreedomProfile { int16_t ownMul, moveMul, commonTone, convexW, staticMul; };
FreedomProfile freedomProfile(uint8_t freedom);          // Classic
FreedomProfile freedomProfileMusical(uint8_t freedom);   // Musical

} // namespace harmonyEngine
