# Synth Parameters — second layer (More), Bus Select and Send 1

Branch `V003-SynthMoreLayer`, based on V003 commit `7c45ecd` (before any Instrument Kit work, which is not on this branch).
Built only when `MOD_EFFECT_BUS` is on (`EFFECT_BUS`); without it the screen is unchanged. No new feature flag, no project-format change.

## Layout (Implemented, compiled; **not tested on hardware or emulator, display never viewed**)

| Column | Layer 1 | Layer 2 |
|---|---|---|
| 1 | Model | Model |
| 2 | Polyphony | Polyphony |
| 3 | Gain | Gain |
| 4 | Panning | Send 1 |
| 5 | Bus Select | Send 2 (existing reverb send) |
| 6 | empty | Send 3 (existing delay send) |
| 7 | Edit Patch | Load Patch |
| 8 | More | Back |

- Button 8 toggles the layer. Entering the screen always starts on layer 1. The layer is runtime-only.
- **Bus Select** (layer 1, column 5) uses the stored per-part synth bus (`effectBus::synthBus/setSynthBus`), Master → Bus 1..3. Encoder/Up/Down
  change it (Up moves toward Master; Down moves toward the next bus), pressing the already-selected column steps through it (as the sample editor does), Delete resets to Master.
- **Send 1** (layer 2, column 4) uses the stored `effectBus::synthSend1/setSynthSend1`, 0–100, Delete resets to 0, dB label as the other sends.
- Layer 1 column 5 shows the same Bus Select list the sample editor uses (the shared `busSelectList` control, moved to column 5 and hidden/restored to column 1 when Synth Parameters is left), with the current bus also in the label.
- Both values were already stored and already applied by the Effect Bus routing (`applySynths`); this change only adds the controls.
  No stored data, serialisation or audio-engine code was changed.
- Column 6 on layer 1 is inert (no select, no frame). The existing blank-space cover is widened on layer 1 to start at column 5, so the bar areas above Bus Select and the empty column are covered (a first version left them as black rectangles). Switching layers clamps the selected column to the layer's range.

## Choices made without a specification (change on request)

Column 6 on layer 1 left empty; layer 2 button 8 labelled **Back**; Bus Select behaves like the sample editor's.

## Files

`core/interface/instrumentEditor/SynthEditor.cpp`, `instrumentEditor.h`, `fIinstrEdit.cpp` (layer reset on entry; all under `EFFECT_BUS`).

## Builds (Tracker+, default features) — no test beyond compiling

| Build | DTC | External RAM | Result |
|---|---|---|---|
| with `MOD_EFFECT_BUS` (default) | 359,656 B (baseline 359,652, +4) | 67,103,972 B (identical) | links |
| without `MOD_EFFECT_BUS` | 352,060 B | 67,082,172 B | links |
| Tracker Mini, with `MOD_EFFECT_BUS` | 360,040 B | 67,103,972 B | links |

Untested: layer switching, Bus Select and Send 1 audio effect, frame/highlight positions, Load Patch from layer 2, return from the patch editor.
