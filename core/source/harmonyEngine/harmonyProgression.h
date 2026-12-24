// Harmony Engine core -- progression generator (Milestone B). Isolated.
#pragma once
#include "harmonyTypes.h"

namespace harmonyEngine {

// Generates harmony only (chord identity + function). Deterministic in
// (key, length, adventurousness, seed). Writes `out` only on success.
// Anchors (params.anchors) fix chord identities; InvalidAnchor reports an out-of-range or invalid anchor
// (failedPosition, if given, names the position).
Status generateProgression(const GeneratorParams& params, Progression& out, uint8_t* failedPosition = nullptr);

} // namespace harmonyEngine
