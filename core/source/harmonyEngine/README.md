# Harmony Engine core (isolated)

**Status: standalone engine only. Not integrated** into the V005 Harmony screen, Config screen, pad dispatch or persistence. Nothing outside this directory (and the host tests/tool) references it; the linker discards it from firmware images.

Pure C++, no dynamic allocation, no floating point, no firmware dependencies. Caller supplies a `Workspace` (30,248 B).

| File | Role |
|---|---|
| `harmonyTypes.h` | Data model: `Chord`, `Progression` (<=12 positions, sparse via `usedMask`), params, `Result`, `CompactOutput`, `Workspace` |
| `harmonyTheory.*` | Scales, diatonic qualities, chord tones/roles, naming |
| `harmonyProgression.*` | Seeded progression generator (skeleton + expansion + substitution + extensions) |
| `harmonyVoicing.*` | Four-note voicing: enumerate, hard filter, integer scoring, retention, progression-wide DP, work bound |
| `harmonyEngine.*` | `generate()` = generate harmony, then voice it |

Host tests/tools (not part of the firmware build):

```
E=core/source/harmonyEngine
g++ -std=c++17 -O2 -Wall -Wextra -I$E tests/host/test_harmonyEngine.cpp $E/*.cpp -o /tmp/he_test && /tmp/he_test
g++ -std=c++17 -O2 -I$E tests/host/harmonyEngineTool.cpp $E/*.cpp -o /tmp/he_tool
/tmp/he_tool examples <outdir> | bench | dump <json>
```

All weights, the freedom/adventurousness mappings and limits are **provisional** (see the Task 05 report in the docs repo).
