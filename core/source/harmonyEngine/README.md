# Harmony Engine core

**Status on `V005-harmony-integration`: wired to the Harmony UI through `core/interface/harmony/harmonyModel.*`.** The engine remains a firmware-independent module; the adapter supplies its workspace and exposes generated chord labels and four-note assignments to the Harmony screen and pad dispatcher.

Pure C++, no dynamic allocation, no floating point, no firmware dependencies. Caller supplies a `Workspace` (30,248 B). On Tracker Plus, the UI adapter placement-constructs this workspace in external SDRAM; host tests use static host storage.

| File | Role |
|---|---|
| `harmonyTypes.h` | Data model: `Chord`, `Progression` (up to 12 positions), params, `Result`, `CompactOutput`, `Workspace` |
| `harmonyTheory.*` | Major/natural-minor contexts, chord qualities, chord tones/roles, naming |
| `harmonyProgression.*` | Seeded progression generator (skeleton + expansion + substitution + extensions) |
| `harmonyVoicing.*` | Four-note voicing: enumerate, hard filter, integer scoring, retention, progression-wide DP, work bound |
| `harmonyEngine.*` | `generate()` = generate harmonic material, then voice it |
| `core/interface/harmony/harmonyModel.*` | Runtime adapter, external-SDRAM workspace, generated grid, settings and labels |

The first integration milestone now connects the following Config controls to the engine:
- Key (12 pitch classes) and Major / Natural minor scale context.
- Adventurousness (five levels, mapped to engine values 0–4).
- Voice-leading freedom (five levels, mapped to engine values 0–4).
- Low and high hard pitch bounds (discrete note choices).

Generate is an explicit action on both the Harmony and Config screens. Each successful generation fills all 12 positions with four ascending notes per position; the resulting grid drives both the screen and Harmony pad dispatch. Failed generation does not replace a previously valid result. The Config screen also shows status, seed, chord quality/function, selected note pitch/role, and selected chord span.

**Still not implemented:** user-authored source progressions and the accepted source-anchor expansion workflow; manual harmonic-requirement edits; direct pitch/octave overrides; selective regeneration and temporary snapshots; project persistence. The current engine generates its own 12-position progression rather than expanding a user-supplied progression. Generated data and settings are runtime-only. This is an integration milestone, not completion of the full feature specification.

Host tests/tools (not part of the firmware build):

```
E=core/source/harmonyEngine
g++ -std=c++17 -O2 -Wall -Wextra -I$E tests/host/test_harmonyEngine.cpp $E/*.cpp -o /tmp/he_test && /tmp/he_test
g++ -std=c++17 -O2 -Wall -Wextra -DMOD_CHORD_PAD_HARMONY -Icore/interface -I$E \
  tests/host/test_harmonyUi.cpp core/interface/harmony/harmonyPadContext.cpp \
  core/interface/harmony/harmonyConfigModel.cpp core/interface/harmony/harmonyModel.cpp \
  $E/*.cpp -o /tmp/test_harmonyUi && /tmp/test_harmonyUi
```

All scoring weights, the freedom/adventurousness mappings and limits remain **provisional** (see the Task 05 report in the docs repo). The engine is deterministic for a given request/seed; the UI adapter advances its runtime seed on each explicit Generate action.

## Musicality pass additions (musicality, bass, voicing character, anchors)

- **Phrase direction / endings:** six ending kinds (authentic, plagal, modal, half/open, deceptive, soft) chosen with the loop seam (last -> first chord) in mind; the closing phrase and every gap between anchors are filled by a small root-motion grammar sampler. Long progressions still use the conventional 4-chord phrase templates for the opening and middle phrases.
- **Loop-aware voicing:** Musical profile + progression-wide optimization also optimizes the last -> first transition (up to 6 restricted DP passes, budget-adaptive; `Diagnostics::seamPasses`, `VoicingParams::loop`). Classic is unchanged (bit-identical to the Python prototype).
- **Bass:** `Chord::bassPc` carries a planned slash bass (stepwise inversion lines, short tonic pedals) written only by the generator; the voicing makes it the lowest note. The Musical transition cost has a separate bass-motion term.
- **Voicing personality:** `Spacing` (Balanced/Close/Open/Split/Cluster) and `BassStyle` (Root/Linear) derive from `voicingSeed` (0 = canonical Balanced/Root).
- **Anchors:** `GeneratorParams::anchors` fixes chord identity at chosen positions; `Status::InvalidAnchor` for out-of-range/invalid anchors. In the UI: Config > SELECTED CHORD > Chord field (Auto / Lock / degree chords) per selected column; Generated source only; not persisted.
- `tests/host/harmonyMusic.cpp` prints examples (suite) with MIDI files and aggregate diagnostics (stats).
