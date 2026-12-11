# FND-04 — Shift + Pattern Quantize

**Status:** Implementation and validation complete; awaiting owner review and integration authorization.  
**Implementation branch:** `migration/fnd-04-quantize`  
**Parent:** `migration/fnd-03-pattern-settings` (FND-03 PR #3); initial fork point `bdac8353fcac06843f86c69bcd6a0e981dedbfaa`.  
**Feature gate:** `MOD_SHIFT_PATTERN_QUANTIZE`; requires `MOD_PATTERN_SETTINGS`.  
**Source audit:** [FND-04 — Shift + Pattern Quantize Source Audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/01_Research/Source_Audits/FND-04_Shift_Pattern_Quantize.md).

## 1. Purpose

Port the final integrated Shift + Pattern Quantize implementation into the staged migration baseline. The port adds Live Record Quantize, Note Off marker control, manual Step Quantize, grid-aware cursor advancement, and Step Quantize instrument-slot placement while preserving the Stage 03 Pattern Settings + Pattern BPM behavior and the target baseline's newer upstream sequencer logic.

The migration is a behavior-preserving integration, not a redesign. The final merged source lineage is PRs #7, #17, #22, and #23 in `tracker_ce_CleanEdits`; earlier intermediate PR behavior must not override later accepted corrections.

## 2. Accepted behavior and defaults

| Setting | Type | Range | Default |
|---|---|---|---|
| Note Off | Toggle | On / Off | On |
| Live Record Quantize | Toggle | On / Off | **Off** |
| Step Quantize | Toggle | On / Off | Off |
| Division | List | 1/4D, 1/4, 1/8D, 1/4T, 1/8, 1/16D, 1/8T, 1/16 | 1/16 |
| Strength | Bar | 0–100 | 100 |
| Quarter Note Length | Bar | 4–16 | 4 |
| Bypass | Toggle | On / Off | Off |

The Live Record Quantize default is Off. This follows the later accepted PR #17 change and current source implementation; the older feature document's On value is superseded.

Settings are runtime-only. They reset on power-up and after a project load/reload. Do not serialize them or change any project, pattern, or instrument format.

## 3. UI requirements

- Add Quantize as the first Shift + Pattern category; Pattern Settings remains available as the second category.
- Keep the Stage 03 Shift + Pattern framework, screen construction conventions, and Pattern Settings controls intact.
- Use the existing eight-column Sample Recorder-style screen.
- Columns 1–7 expose the controls in the table above.
- Use compact labels that fit the column width: `Step Quant`, `Division`, `Strength`, and the source implementation's `Qtr.N Len` (the older prose documentation calls this `Quarter Len`).
- Bypass dims and locks Step Quantize, Division, Strength, and Quarter Note Length; stored values remain visible and unchanged.
- Note Off and Live Record Quantize remain editable during Bypass.
- Up/Down and encoder edit the selected control; toggle direction follows the existing Quantize behavior.
- Category selection wraps through the available categories; Up/Down clamp at the list ends.
- Preserve Pattern Settings live refresh, Length/Divider/BPM control behavior, Delete resets, and transport/navigation behavior.

## 4. Grid and recording behavior

### 4.1 Grid

- 48 ticks per Tracker step; position zero is the pattern start.
- Grid restarts at the pattern start after each pattern loop.
- Use the existing integer interval table and formulas recorded in the source audit.
- Nearest-grid ties go forward.
- The pattern end is a candidate when the next grid interval does not fit; it wraps to step zero.
- Store nonzero tick offsets as micromove; all offsets 1–47 must be exactly representable.
- Keep grid math in a pure, host-testable helper with no firmware dependencies.

### 4.2 Live Record Quantize

- Apply only when the Live Record Quantize toggle is enabled.
- Compute incoming position from the player's actual step and microstep.
- Move toward the nearest grid point by Strength percent.
- Store the result as step plus micromove, independent of the Microtiming Detection setting.
- If disabled, leave the existing legacy `recMicrotiming()` path untouched.
- Do not quantize Beat-1 anticipation.
- Preserve the existing recording occupied-destination discard behavior.
- Keep the forward-quantized Note Off guard so a marker cannot be placed before its moved note-on.

### 4.3 Note Off

- The toggle gates creation of Note Off markers only.
- Always perform note release and recording-state cleanup.
- Do not quantize Note Off markers.

## 5. Step Quantize behavior

### 5.1 Manual note entry

When Step Quantize is effective:

- Snap supported single-step manual note entry to the nearest grid position at full strength; Strength applies only to Live Record Quantize.
- Represent the target as destination step plus micromove.
- Use ordinary manual note-entry overwrite behavior at an occupied destination.
- Cover Pattern Editor pad/keyboard entry, note-popup commit, and MIDI edit-mode note entry; chords use the same destination on each track.
- Remember the exact next grid position between entries while grid interval, pattern length, and cursor continuity remain valid.

### 5.2 Cursor advancement and Step Jump

- For editor actions that ordinarily advance by Step Jump, effective Step Quantize determines the next cursor position.
- Consume an existing pending grid advance only while Step Quantize remains effective and its stored interval, pattern length, and destination are still valid; discard stale pending advances.
- Invalidate pending and remembered grid state when Step Quantize, Division, Quarter Note Length, or Bypass changes; after project load; on pattern or Pattern Length changes through any editor path; and on cursor discontinuities such as explicit navigation, Home, edit/record/play transitions, or playhead-follow movement.
- Preserve the integrated coverage for Delete (all edit parameters), Mini Middle, pad-based note/instrument/FX/volume/micromove edits, one-line parallel-selection advancement, and incoming USB/JACK MIDI note-off cursor advancement.
- Paste is explicitly excluded: preserve stock Step Jump plus selection-height cursor advancement and do not quantize pasted content.
- Preserve ordinary Step Jump when Step Quantize is Off or Bypassed.
- Preserve explicit navigation, Backspace, selection movement, and other documented exclusions from the integrated implementation.

### 5.3 Instrument-slot placement

- In step entry, Instrument-pad assignment and Instrument-popup confirmation use the Step Quantize destination.
- Preserve unrelated note/FX data and an existing note's micromove.
- If sample instrument selection creates a default note on an empty step, apply the grid micromove to that new note.
- Pad entry retains the pending grid advance; popup confirmation quantizes placement but does not advance the cursor.
- In realtime recording, when Step Quantize is effective, Instrument-pad events use the full-strength grid derived from each eligible track's incoming physical position. This takes precedence over Live Record Quantize for that Instrument-pad event only.
- With Step Quantize Off or Bypassed, the existing Live Record Quantize path remains unchanged.
- In multi-track recording, each eligible armed track uses its own incoming physical position; the first eligible armed track supplies the pending cursor advance.

## 6. Bypass

Bypass is an effective-value override only. It must not rewrite stored values.

While Bypass is On:
- Step Quantize is ineffective.
- Division behaves as default 1/16.
- Strength behaves as default 100.
- Quarter Note Length behaves as default 4.
- Note Off and Live Record Quantize retain their stored states and remain editable.

## 7. Compile-time gates and build configuration

- `MOD_SHIFT_PATTERN_QUANTIZE` compiles the Quantize category and sequencer/editor integrations.
- `MOD_SHIFT_PATTERN_QUANTIZE` requires `MOD_PATTERN_SETTINGS`; emit a clear compile-time error for an invalid combination.
- Quantize must work with `MOD_PATTERN_BPM` enabled or disabled.
- The Stage 03 branch already lists `MOD_SHIFT_PATTERN_QUANTIZE` in default `CUSTOM_DEFINES`; retain it as the default feature configuration.
- Do not add a new flag or modify upstream Polyend repositories.

## 8. Files and integration plan

New:
- `core/source/quantizeGrid.h` — pure integer grid and micromove helpers.
- `core/source/quantizeSettings.h` — runtime settings, reset, and effective Bypass getters.
- `core/interface/shiftPattern/gShiftPatternQuantize.cpp` — Quantize category controls, rendering, editing, dimming, and invalidation when grid-affecting settings change.
- `tests/host/test_quantizeGrid.cpp` — grid and micromove tests.
- `tests/host/test_stepQuantize.cpp` — cursor chain, pending-advance validity, strength projection, and realtime instrument-pad mapping tests.
- `tests/host/test_quantizeSettings.cpp` — defaults, Bypass effective values, and runtime reset tests.

Modified:
- `core/source/mtSequencer.h` — Quantize state and APIs.
- `core/source/mtSequencer.cpp` — Live Record Quantize, Note Off gating/guard, Step Quantize engine, MIDI edit-mode entry, and validation of pending grid advances.
- `core/source/mtSequencer_patternEdit.cpp` — Step Quantize note destination.
- `core/interface/patternEditor/fPatternEdit.cpp` — grid-aware cursor advance, pending-state validation/invalidation across navigation, Home, playhead/mode transitions and all Pattern Length edit paths, plus paste exclusion.
- `core/interface/shiftPattern/shiftPattern.h` — category and control declarations.
- `core/interface/shiftPattern/fShiftPattern.cpp` — category dispatch and Quantize input handling.
- `core/interface/shiftPattern/gShiftPattern.cpp` — category names, screen routing, and display integration.
- `core/FileManager/WorkspaceProjectLoad.cpp` — reset runtime settings and invalidate pending grid state after project load.
- `custom-firmware.mk` — retain the already-present default feature flag; no additional define should be introduced.

The migration-specific specification and source audit are the documentation deliverables; the Stage 03 migration baseline does not contain an existing `docs/custom-firmware/README.md` to update. All shared-file changes must be reconciled against the Stage 03 branch, not copied wholesale from `tracker_ce_CleanEdits`.

## 9. Stage 03 preservation requirements

The port must preserve:
- Pattern Length's data-only `applyActualPatternLength()` helper and live-boundary behavior; do not add a sequencer restart.
- Pattern Divider state and project dirty marking.
- Pattern BPM storage in `rezerwa2/rezerwa3`, tempo precedence, external-clock behavior, and Tempo FX Off fallback.
- Pattern format v8 milestone, preservation of known v9/v10 headers and reserved metadata, rejection of versions above v10, and feature-flag-independent migration.
- The Stage 03 Delete reset values: Length 32, Divider 4, BPM OFF.
- FND-02 blank-space-cover screen construction and Pattern-view-only activation.

## 10. Validation requirements

### Host tests
- Run `test_quantizeGrid` and `test_stepQuantize` on the exact migration revision.
- Verify interval calculations for all eight divisions and Quarter Note Length 4–16.
- Verify nearest-grid tie-forward, pattern-end wrap, Strength 0/50/100, and every micromove offset 1–47.
- Verify Step Quantize cursor chains, stale remembered-position invalidation, pattern wrap, and Step Jump precedence.
- Verify settings defaults, Bypass overrides, stored-value preservation, and `resetToDefaults()`.
- Verify paste exclusion.
- Verify step-entry Instrument placement and realtime Instrument-pad precedence/track mapping.

### Firmware builds
- Original, Tracker+, and Tracker Mini with Pattern Settings + Quantize + Pattern BPM.
- All three targets with Pattern Settings + Quantize and Pattern BPM disabled.
- Pattern Settings enabled without Quantize.
- Pattern Settings and Quantize disabled.
- Confirm invalid Quantize-without-Pattern-Settings fails at compile time.
- Confirm the default feature set builds and packaging succeeds.

### Runtime and hardware
- Verify UI category order, redraw, control rendering, Division list order, labels, and Bypass dimming.
- Verify Note Off marker toggle while note release/cleanup still works.
- Verify Live Record Quantize Off preserves legacy recording; On applies Strength and grid.
- Verify Step Quantize note entry, cursor advancement, Step Jump precedence, and paste exception.
- Verify Instrument-pad and popup placement, including realtime recording and multi-track behavior.
- Verify settings reset on project load/reload and are not persisted.
- Record hardware validation separately from CI and host-test results.

## 11. Explicit exclusions

- No Pattern BPM or Pattern Settings redesign.
- No pattern, project, or instrument format changes.
- No persistence for Quantize settings.
- No quantization of FX/volume content placement or pasted content.
- No change to ordinary playback timing or Pattern BPM.
- No upstream Polyend changes.
- No merge without explicit authorization.

## 12. Validation update

- **Host tests passed** in [FND-04 Quantize Host Tests run #29](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48843704366), on sequencer/test commit `6c9eb57baa34fedbd069841a19f7597ce500bb72`. Results: `test_quantizeGrid` **11,136,628 checks, 0 failures**; `test_stepQuantize` **67,039,253 checks, 0 failures** (including pending-advance validity); `test_quantizeSettings` **27 checks, 0 failures**. Subsequent changes were confined to Pattern Editor cursor invalidation and are covered by the firmware build.
- **Current firmware-code head default build passed** on `841f88c401d666068d61c62fac123bc8469034e2` via [Build Tracker CE Firmware run #31](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48843826598). Original Tracker, Tracker+, and Tracker Mini compiled; PTFX builds, PSYN bundling, size/memory summary, SD-card assembly, and firmware/SD-card artifact uploads all succeeded.
- **Current-head feature-flag matrix passed** in [FND-04 Quantize Feature-Flag Matrix run #16](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48843804403). All six configurations succeeded, including the expected compile-time failure for Quantize without Pattern Settings.
- **Tracker Plus hardware validation passed:** the project owner tested the feature and confirmed that all tested behavior matches expectations. This is recorded separately from automated tests and firmware CI.

## 13. Completion criteria

FND-04 implementation and validation are complete: the scoped behavior is integrated without regressing Stage 03, host tests pass, the default firmware build and six-configuration feature-flag matrix pass, and the project owner has confirmed the behavior on Tracker Plus hardware. The PR remains unmerged pending explicit owner review and integration authorization.
