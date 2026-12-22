// Harmony Engine core -- progression generator (Milestone B). Isolated.
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

// Generates harmony only (chord identity + function). Deterministic in
// (key, length, adventurousness, seed). Writes `out` only on success.
Status generateProgression(const GeneratorParams& params, Progression& out);

} // namespace harmonyEngine
