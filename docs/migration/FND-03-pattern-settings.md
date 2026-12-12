# FND-03 — Pattern Settings + Pattern BPM

**Status:** Implementation specification approved for execution by project owner  
**Implementation branch:** `migration/fnd-03-pattern-settings`  
**Parent:** `migration/fnd-02-shift-pattern-framework` at `9bcf14a8065fec5864d2aae1b94ba35faad90259`  
**Scope:** Pattern Length, Pattern Divider, Pattern BPM, and safe intermediate pattern-file version handling.

## 1. Purpose

Implement the first functional Pattern Settings category in the Shift + Pattern screen. The screen is a second interface to existing Pattern Length and Pattern Divider state, plus a new per-pattern Pattern BPM setting. It must preserve compatibility with patterns created by the existing custom firmware, including known format versions 9 and 10, without implementing their later runtime features.

## 2. Accepted behavior

### 2.1 Pattern Length

- User-facing range: 1–128 steps; stored value remains zero-based (0–127).
- Apply to pattern tracks 0–7, matching the existing Pattern Editor control.
- Update the Pattern Editor cached length and clamp its edit cursor if it exceeds the new final step.
- Mark the active pattern structure changed.
- Do not invoke Pattern Editor-only drawing while Shift + Pattern is active.
- **Do not request a sequencer restart.** Match stock Pattern Editor live-boundary behavior: the sequencer reads the current pattern length at subsequent step transitions. A shortening or lengthening affects the active pass according to the live boundary; the playhead is not explicitly reset.
- Pattern Editor and Shift + Pattern must remain two interfaces to the same backing state.

### 2.2 Pattern Divider

- User-facing range: 1–16; stored value remains zero-based (0–15).
- Default remains stored 3 / displayed 4.
- Read and write `mtProject.values.patternDiv`.
- Mark the project structure changed.
- Existing Config and Pattern Editor behavior must remain unchanged; no new project field or serialization change is introduced.

### 2.3 Pattern BPM

- Compile-time engine/storage gate: `MOD_PATTERN_BPM`.
- UI screen gate: `MOD_PATTERN_SETTINGS`; show BPM only when `MOD_PATTERN_BPM` is enabled.
- Store as little-endian 16-bit integer: `rezerwa2` low byte, `rezerwa3` high byte.
- 0 = OFF; nonzero range = 10–400 BPM.
- OFF falls back to Project BPM under internal clock, render, and selection playback.
- Under external clock, use external tempo (unless Tempo FX is active); Pattern BPM and Project BPM do not override external tempo.
- Active Tempo FX has precedence. FX Off clears the active Tempo FX state so tempo resolution falls back to Pattern BPM or Project BPM without modifying either saved value.
- A pattern switch uses the existing FX cancellation/reset path.
- BPM edits mark the active pattern structure changed.
- BPM OFF → increment starts at rounded Project BPM; decrement from 10 returns to OFF. Clamp nonzero values to 10–400.

## 3. Pattern-file compatibility policy

### 3.1 Stage milestone and known versions

- Stage 03 introduces the v8 Pattern BPM format milestone.
- Set the active migration format constant to v8.
- Accept and preserve known versions 6, 7, 8, 9, and 10 using the current pattern structure sizes. Legacy versions 0–5 retain their legacy-size validation rules.
- Reject versions above 10. Do not assume arbitrary future versions use the current layout.
- Keep the pattern structure size and offsets unchanged.

### 3.2 Version-based reserved-byte initialization

Capture the source version before any header update. Apply the following unconditional format migration, independent of feature defines:

| Source version | Migration |
|---|---|
| below 7 | Initialize `rezerwa1 = 0` |
| below 8 | Initialize `rezerwa2 = 0`, `rezerwa3 = 0` |
| below 10 | Initialize `rezerwa4 = 0` |

Retain the existing legacy v1–v6 translation chain and track-length limiting. Do not clear metadata whose meaning is already defined by the source version.

### 3.3 Header write policy

- Newly created or migrated patterns below v8 must be written as v8.
- A loaded v9 pattern must retain its v9 header when saved by this intermediate v8-stage firmware.
- A loaded v10 pattern must retain its v10 header when saved by this intermediate v8-stage firmware.
- Do not rewrite a known v9/v10 header down to v8.
- Preserve reserved bytes through feature-on and feature-off builds. File migration is based on source format version, not whether `MOD_PATTERN_BPM` is compiled.
- This stage does not implement Master Length, Pattern Change, or any other v9/v10 runtime behavior. It only preserves their already-defined metadata and version identity.

## 4. Shift + Pattern screen

- Keep the FND-02 category selector and screen framework.
- Pattern Settings is the only category in this stage.
- Column 0: Category selector.
- Column 1: Length.
- Column 2: Divider.
- Column 7: BPM, only when `MOD_PATTERN_BPM` is enabled.
- Leave other columns as the existing blank-space cover.
- Preserve the FND-02 blank-space-cover construction and theme convention.
- Navigation: Left/Right selects available controls; Up/Down and encoder change the selected value; selecting column 0 allows category selection (currently only Pattern).
- Delete resets the selected control to its defined default: Length 32, Divider 4, BPM OFF.
- The screen follows external changes to the current pattern/project values while open.
- Do not add Master Length, Pattern Change, Quantize, or Pattern Flow Control controls.

## 5. Compile-time feature gates

- `MOD_PATTERN_SETTINGS`: Shift + Pattern screen and Length/Divider controls.
- `MOD_PATTERN_BPM`: Pattern BPM storage accessors, tempo engine behavior, and BPM UI control.
- The Pattern BPM data migration and preservation policy is unconditional and must work in builds with `MOD_PATTERN_BPM` disabled.
- Do not add a new feature define for FND-03.

## 6. Implementation files and responsibilities

| File | Planned change |
|---|---|
| `core/source/mtStructs.h` | Set pattern format milestone to v8; do not change structure layout. |
| `core/include/patternFileValidation.h` | Restrict accepted current-layout versions to the known range through v10; preserve legacy v0–v5 size handling. |
| `core/FileManager/fileManagerPattern.cpp` | Preserve existing legacy conversion; apply unconditional source-version reserved-byte initialization; preserve v9/v10 header identity. |
| `core/source/mtSequencer.h` | Add Pattern BPM constants and accessor declarations under the engine gate; preserve structure layout. |
| `core/source/mtSequencer.cpp` | Add BPM accessors and centralized tempo precedence / FX Off behavior under `MOD_PATTERN_BPM`. |
| `core/interface/patternEditor/patternEditor.h` | Declare the data-only Pattern Length helper. |
| `core/interface/patternEditor/fPatternEdit.cpp` | Split data/cache/cursor/dirty-flag mutation from Pattern Editor redraw; keep stock setter as a wrapper. |
| `core/interface/shiftPattern/shiftPattern.h` | Declare Stage 03 control columns, state, and settings methods; omit later-stage controls. |
| `core/interface/shiftPattern/fShiftPattern.cpp` | Implement Length, Divider, BPM getters/setters, editing, reset, and input behavior. |
| `core/interface/shiftPattern/gShiftPattern.cpp` | Build and refresh only the Stage 03 controls and their labels/bars. |
| Build configuration | Keep existing `MOD_PATTERN_SETTINGS` gate; enable `MOD_PATTERN_BPM` as the accepted default feature configuration if the branch's current defaults do not already do so. |

## 7. Explicit exclusions

- No Master Length UI or runtime behavior.
- No Pattern Change UI or runtime behavior.
- No Quantize category or quantize engine changes.
- No synchronized pattern-length restart.
- No new project fields or project-format migration.
- No pattern structure size/offset changes.
- No FND-03 changes to Sample Recorder, sample preview, Pattern Flow Control, or unrelated sequencer behavior.
- No upstream Polyend repository changes.

## 8. Source lineage and overlap

Primary source audit: [Pattern Settings + Pattern BPM — Source Audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/01_Research/Source_Audits/Pattern_Settings_Pattern_BPM.md).

Pinned target baseline: `Fischticks/tracker-ce_Migration`, FND-02 branch HEAD `9bcf14a8065fec5864d2aae1b94ba35faad90259`.

Pinned custom behavior reference: `Fischticks/tracker_ce_CleanEdits` commit `7bda800bdf0ce1c0b04f0b6a8b0c12dc4c8c4a7b`.

High-overlap areas:
- `mtStructs.h`, `mtSequencer.h/.cpp`, and `fileManagerPattern.cpp` are shared with the later FND-06 v8→v9→v10 pattern-format migration.
- `fPatternEdit.cpp` and `patternEditor.h` are shared with later Pattern Flow Control work.
- `shiftPattern.h`, `fShiftPattern.cpp`, and `gShiftPattern.cpp` are the shared screen foundation for later Quantize and Pattern Flow Control stages.

Implementation must keep each later feature's metadata intact and avoid copying later-stage runtime logic into FND-03.

## 9. Verification plan

### Source/build checks
- Compile with `MOD_PATTERN_SETTINGS` and `MOD_PATTERN_BPM` enabled.
- Compile with `MOD_PATTERN_SETTINGS` enabled and `MOD_PATTERN_BPM` disabled.
- Compile with `MOD_PATTERN_SETTINGS` disabled.
- Confirm pattern structure size and reserved-byte offsets are unchanged.
- Confirm no Pattern Editor drawing functions are called from the Shift + Pattern setter.
- Confirm no pattern-length restart request is introduced.

### File-format checks (non-gating)
- The owner has clarified that backward/forward project-file compatibility is not a concern for this stage.
- The host checks in Section 11 remain useful regression coverage for the implemented version/metadata policy, but additional legacy-file hardware testing, end-to-end FileSystem I/O testing, and v6/v8/v9/v10 round-trip testing are **not FND-03 completion requirements**.
- Do not delay FND-03 on those compatibility tests.

### Runtime/hardware checks
- Length 1 and 128; cursor clamping.
- Shorten and lengthen while playing; confirm stock live-boundary behavior.
- Divider 1 and 16; verify Config and Shift + Pattern show the same value.
- BPM OFF and 10–400; verify internal clock, external clock, Tempo FX precedence, FX Off fallback, and pattern switching.
- Save/reload patterns with BPM OFF and representative BPM values.

No hardware verification is implied by source review or CI success. Record each verification layer separately.

## 10. Completion criteria

FND-03 is ready for review when:
1. Only the scoped controls and required compatibility changes are implemented.
2. All three feature-flag configurations compile.
3. Automated/source-level checks cover the implemented behavior; project-file compatibility testing is not a completion gate.
4. CI passes on this branch.
5. The PR remains unmerged pending explicit owner approval and hardware testing.


## Hardware validation update

**Status: Functional hardware validation passed.** The project owner tested the Stage 03 Pattern Settings + Pattern BPM functions on the target hardware and reported that all controls and functions behave as expected. This includes Pattern Length, Pattern Divider, Pattern BPM, their editing behavior, and Delete-to-reset behavior (Length 32, Divider 4, BPM OFF).

This establishes functional hardware behavior for the Stage 03 controls.

**Combined CI/build update:** FND-03 source was included in the combined FND-03 + FND-04 migration build, which passed on commit `3434355b125eea2746c0284270a3709c931a214e` ([Build Tracker CE Firmware run #20](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48839814303)). Original Tracker, Tracker+, and Tracker Mini compiled with the default feature configuration. This is combined-branch evidence, not a standalone FND-03 branch run. Feature-off combinations and pattern-file compatibility/round-trip coverage for v6/v8/v9/v10 remain separate validation items.


## 11. Automated pattern-file compatibility host checks

A host-testable policy layer now backs the versioned reserved-byte initialization and output-header selection used by `cFileManager::checkVersionAndTranslate()`. The production path calls the same helper that the host tests exercise; the policy remains independent of `MOD_PATTERN_BPM`.

- [FND-03 Pattern-File Compatibility Host Tests run #2](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48849503471) passed: **72 checks, 0 failures**.
- Covered current-layout validation for v6, v8, v9, and v10; accepted 8/12/16-track sizes; legacy v0–v5 CRC-present and CRC-absent size handling; rejection of v11 and invalid size/version combinations.
- Covered v6→v8 reserved-byte initialization, v8 metadata preservation, v9 header identity and defined metadata preservation, and v10 header/metadata preservation.
- A serialized fixture copy confirms the tested header and reserved metadata survive a byte-for-byte buffer round trip.

**Scope limitation:** this is host coverage of the production layout validator and extracted metadata-migration policy. It is not an end-to-end test of the device FileSystem read/write path or a complete real pattern-file binary round trip through `readPatternFile()` and `writePatternFile()`. Those I/O-path checks remain outstanding and must not be represented as passed.


## 12. Owner scope clarification and final build validation

The project owner has clarified that backward/forward project-file compatibility is not a concern for this stage. Accordingly, the additional legacy pattern-file hardware tests and end-to-end FileSystem read/write round-trip work previously listed as outstanding are **out of scope and non-blocking** for FND-03. The existing host checks remain as regression coverage only; their limited scope is unchanged and they are not represented as end-to-end file I/O validation.

The standalone FND-03 branch passed the full firmware workflow on commit `043146130628853b43ece52d88ee48ad5baca5df`: [Build Tracker CE Firmware run #32](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48849648596). Original Tracker, Tracker+, and Tracker Mini firmware builds, PTFX plugin builds, PSYN bundling, size/memory summary, SD-card assembly, and firmware/SD-card artifact uploads all succeeded.

Temporary validation PR #7 was closed without merging after this successful build. No implementation PR was merged.
