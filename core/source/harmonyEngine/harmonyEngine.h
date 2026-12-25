// Harmony Engine core -- top-level API (isolated, standalone).
//
// STATUS: engine only. NOT wired into the Harmony screen, Config screen, pad
// dispatch or persistence.
#pragma once
#include "harmonyPresets.h"
#include "harmonyProgression.h"
#include "harmonyTheory.h"
#include "harmonyTypes.h"
#include "harmonyVoicing.h"

namespace harmonyEngine {

// generate harmony, then voice it. `ws` is caller-owned scratch (~30 KB).
Status generate(const Request& req, Workspace& ws, Result& out);

// Voice a preset progression (harmony from the preset table, voicing from the engine).
// preset index: see harmonyPresets.h. Generator params contribute only the key.
Status generatePreset(uint8_t presetIndex, const Request& req, Workspace& ws, Result& out);

// Re-voice an existing progression. Chord identities, including a planned slash bass, are kept exactly; only the
// voicing (spacing, inversions, bass line, register placement) changes with `vp` (typically a new voicingSeed).
// No partial result: on failure `out` is cleared (status set) and the caller keeps its previous voicing.
Status revoice(const Progression& prog, const VoicingParams& vp, Workspace& ws, Result& out);

} // namespace harmonyEngine
