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

// Regenerate part of an existing progression. Positions in `freeMask` get new harmony (generated from the whole
// progression's context: every other chord, including a planned slash bass, is held as an anchor, so the free chords
// connect to both neighbours, the scale and the ending logic); every other position keeps its chord AND its exact
// notes (they are pinned), so only the free positions change. `gp` supplies adventurousness, seed and ending; key
// and length come from `cur`. Up to 16 seeds derived from gp.seed are tried until at least half of the free positions
// (at least one) differ from the current chords; the voicing of the free positions uses `vp` (key range, freedom,
// scoring, voicingSeed; any pins in `vp` are replaced). Failures leave `out` cleared with the status set:
// InvalidParam (bad arguments), NoAlternative (nothing different found), or a voicing failure such as
// ImpossiblePosition (for instance a range that cannot hold the new chord).
Status regenerate(const Result& cur, uint16_t freeMask, const GeneratorParams& gp, const VoicingParams& vp,
                  Workspace& ws, Result& out);

} // namespace harmonyEngine
