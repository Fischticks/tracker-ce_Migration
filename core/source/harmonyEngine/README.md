# Harmony Engine core

**Status on `V005-harmony-integration`: wired to the Harmony UI through `core/interface/harmony/harmonyModel.*`.** The engine remains a firmware-independent module; the adapter supplies its workspace and exposes generated chord labels and four-note assignments to the Harmony screen and pad dispatcher.

Pure C++, no dynamic allocation, no floating point, no firmware dependencies. Caller supplies a `Workspace` (30,248 B). On Tracker Plus, the UI adapter placement-constructs this workspace in external SDRAM; host tests use static host storage.

| File | Role |
|---|---|
| `harmonyTypes.h` | Data model: `Chord`, `Progression` (up to 12 positions), params, `Result`, `CompactOutput`, `Workspace` |
| `harmonyTheory.*` | Major/natural-minor contexts, chord qualities, chord tones/roles, naming |
| `harmonyProgression.*` | Seeded 12-position progression generation (skeleton + expansion + substitution + extensions) |
| `harmonyVoicing.*` | Four-note voicing: enumerate, hard filter, integer scoring, retention, progression-wide DP, work bound |
| `harmonyEngine.*` | `generate()` = generate harmonic material, then voice it |
| `core/interface/harmony/harmonyModel.*` | Runtime adapter, external-SDRAM workspace, generated grid and labels |

The first integration milestone uses a fixed C-major / adventurousness-2 / default-range configuration and exposes an explicit Generate action. It does **not** yet accept a user-authored source progression, implement the accepted source-anchor expansion workflow, connect Config controls to engine parameters, or persist the result/settings in the project. The generated progression is session-only. Do not interpret this milestone as completion of the full feature specification.

Host tests/tools (not part of the firmware build):

```
E=core/source/harmonyEngine
g++ -std=c++17 -O2 -Wall -Wextra -I$E tests/host/test_harmonyEngine.cpp $E/*.cpp -o /tmp/he_test && /tmp/he_test
g++ -std=c++17 -O2 -Wall -Wextra -DMOD_CHORD_PAD_HARMONY -Icore/interface -I$E \
  tests/host/test_harmonyUi.cpp core/interface/harmony/harmonyPadContext.cpp \
  core/interface/harmony/harmonyConfigModel.cpp core/interface/harmony/harmonyModel.cpp \
  $E/*.cpp -o /tmp/test_harmonyUi && /tmp/test_harmonyUi
```

All weights, the freedom/adventurousness mappings and limits are **provisional** (see the Task 05 report in the docs repo). The engine is deterministic for a given request/seed; the UI adapter advances its runtime seed on each explicit Generate action.
