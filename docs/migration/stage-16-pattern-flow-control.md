# Stage 16 — Pattern Flow Control

**Status:** Implemented; automated validation passed — owner Tracker Plus hardware validation confirmed  
**Prerequisites:** FND-02 Shift + Pattern framework; FND-05 Pattern FX Registry; FND-06 Pattern-Format Migration Chain  
**Working implementation reference:** [Fischticks/tracker_ce_CleanEdits PR #25](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/25)

## Scope

Migrate the complete Stage 16 Pattern Flow Control package, not just the two FX runtime cases:

- Master Length multiplier, 1×–8×.
- Condition Reset cycle handling and per-track Condition phase reset.
- Pattern Change timing modes Normal and Cond.Reset.
- Step Jump Pattern FX.
- Condition Pattern FX with independent phase evaluation and deferred Step Jump behavior.
- Muted-track Chance handling that does not mutate stock Chance grouping state.
- Pattern preload and queued-destination reliability, including active-length restart synchronization.
- Shift + Pattern controls and reset behavior.
- FX value ranges, defaults, labels, and registry integration.

Song Slot Repeat, a new Master Multiplier feature, Retrigger Pattern FX, and unrelated performance/sampler changes are excluded. Retrigger remains Stage 17.

## Source lineage and migration adaptation

CleanEdits PR #25 is the working implementation guide. Its runtime model and UI layout are ported selectively. The migration target is newer than the historical CleanEdits base and contains:
- The cumulative FND-01 through FND-05 migration stack.
- A newer PatternFileValidation / legacy pattern translation path, now promoted to v10 in FND-06.
- Track-scoped Performance Pattern Length and the performancePatternTimeline boundary helper.
- A queued pattern-switch state machine with sequencialSwitch_pendingPattern, current-pattern reuse, and a newer File Manager load-request queue.
- Quantize controls in the Shift + Pattern screen.

Accordingly, the port retains those migration-side systems and adapts the CleanEdits logic around them. No CleanEdits file is copied wholesale.

## Runtime behavior

### Master Length and Condition Reset

- Master Length is read from rezerwa1 as raw 0–7 → 1×–8×.
- A physical pattern cycle is measured by the actual pattern timeline, not by each track's local loop or Performance track length.
- Playback started at a nonzero position treats the first partial cycle as phase establishment; it does not count toward the Master Length multiplier.
- At each completed physical cycle, the master cycle counter advances. Reaching the selected multiplier emits Condition Reset.
- Condition Reset synchronizes track positions and resets each track's independent Condition phase and pending Step Jump state.
- Selection mode bypasses Pattern Flow Control. Performance mode retains its existing performance-specific boundaries and continues to bypass Condition FX / Master Length / Condition Reset timing; Step Jump remains active during Perform playback.

### Step Jump and Condition

- Step Jump values 1–128 schedule zero-based destinations 0–127. The destination is applied after the current step completes and is clamped to the active track length, including the active Performance track length while in Perform mode. Selection mode continues to bypass Step Jump.
- Condition values 0–100 are probability percentages.
- Values 101–136 encode Play N / Skip M, with N and M each 1–6.
- Values 137–172 encode Skip N / Play M, with N and M each 1–6.
- Condition phase is per track and increments once per step containing Condition.
- When both FX slots contain the same control FX, the reverse slot scan gives FX column 1 precedence.
- Condition gates audible step content. Step Jump is deferred until step completion and does not reach the instrument FX engine.
- Muted tracks execute only the bounded control pass needed for Condition phase and Step Jump. Step Jump remains available on muted tracks in Perform mode; Condition remains bypassed there. Muted Chance gating is read-only and does not modify the stock lastCondFired state.

### Pattern Change and queued destinations

- Normal timing allows a ready queued destination to commit at the next physical pattern boundary.
- Cond.Reset timing holds a queued destination until the Master Length Condition Reset boundary.
- Pattern Break remains a forced transition and is not treated as a natural Condition Reset.
- A destination change invalidates readiness for the previous target; only a preload matching the current target can authorize the switch.
- If the latest destination is still loading at a normal boundary, playback continues and retries rather than switching to unrelated buffer contents.
- File Manager requests remain queued while another SD operation prevents a load from starting.
- Active Pattern Length edits request a safe clock restart after the current step completes, resetting physical timeline and Pattern Flow phase without emitting Condition Reset.

## Files

| Area | Files |
|---|---|
| Sequencer state / API | core/source/mtSequencer.h |
| Runtime FX, cycle handling, reset, queue behavior | core/source/mtSequencer.cpp |
| FX ranges, defaults, and value labels | core/source/mtSequencer_patternEdit.cpp |
| Deferred SD pattern-load request consumption | core/FileManager/fileManager.cpp |
| Shift + Pattern settings access / editing | core/interface/shiftPattern/shiftPattern.h, fShiftPattern.cpp |
| Shift + Pattern display | core/interface/shiftPattern/gShiftPattern.cpp |
| Host contract / helper tests | tests/host/test_patternFlowControl.py |
| Host workflow | .github/workflows/stage-16-pattern-flow-host-tests.yml |

The FX registry IDs, visible indexes, names, descriptions, and random-FX exclusion are inherited from FND-05. Pattern metadata and v10 translation are inherited from FND-06.

## Verification

The Stage 16 host test compiles the actual Condition and read-only Chance helper bodies and checks the source contracts for sequencer integration, FX value ranges/defaults, Shift + Pattern controls, and queued-preload handling. It does not prove full sequencer timing or SD behavior.

Acceptance requires:
- Stage 16 host tests.
- FND-06 and inherited Quantize / Lazy Chop host regression tests.
- Full Original Tracker, Tracker+, and Tracker Mini firmware builds.
- Feature-flag matrix where applicable.
- Source review of the queued-pattern/preloader interactions.
- Owner hardware validation of Master Length, Condition Reset, both Pattern Change modes, Step Jump, Condition, muted-track behavior, and queued destination changes.

Build success and host tests are not hardware validation.


## Validation checkpoint — 2026-12-12

On code head `b724db4dda0cf1c5d74ae6e651f1e7b336e6fa7c`:
- Stage 16 Pattern Flow Control host tests passed (#49040664408).
- Quantize, Lazy Chop, and Sample Boundary Capture inherited host tests passed.
- MIDI Slot Select mapping and Performance Pattern Timeline host tests passed within the standard build workflow.
- The feature-flag matrix (seven valid configurations plus the expected invalid-dependency check) passed (#49040664399); the separate Sample Boundary Capture host-logic job passed as well.
- Original Tracker, Tracker+, and Tracker Mini firmware builds passed (#49040664387), as did PTFX/PSYN packaging and SD System assembly.
- [Firmware ZIP](https://nightly.link/Fischticks/tracker-ce_Migration/actions/runs/49040664387/polyend-tracker-ce-firmware.zip) and [matching SD System ZIP](https://nightly.link/Fischticks/tracker-ce_Migration/actions/runs/49040664387/polyend-tracker-ce-sd-card.zip) are available. Tracker+ image: `TrackerPlus_CE_b724db4.ptf`.

Automated validation does not establish hardware behavior. Owner hardware testing remains required before Stage 16 can be marked hardware-validated or the PR merged.


## Source-file lineage audit

CleanEdits PR #25 changed 13 files. Six of those changes are already present on the FND-06 parent and are intentionally inherited unchanged by Stage 16:

- `core/interface/core/interfaceDefs.h` and `core/interface/core/interfaceFxDesc.h`: FND-05 registry entries and effect descriptions.
- `core/interface/patternEditor/fPatternEdit.cpp` and `core/interface/patternEditor/gPatternEdit.cpp`: FND-05 visible FX-index / count guards.
- `core/FileManager/fileManagerPattern.cpp` and `core/source/mtStructs.h`: the newer FND-06 v10 pattern validation, legacy translation, and shared pattern-format version.

All six files have identical blob SHAs on the FND-06 parent and Stage 16 branch. The historical CleanEdits pattern-file-manager implementation was not copied over the newer v10 migration. Stage 16 ports the separate `core/FileManager/fileManager.cpp` queued-request handling change and adapts the sequencer / Shift + Pattern changes to the migration-side APIs.


## Perform-mode Step Jump regression correction — 2026-12-12

Owner hardware testing of the Stage 16 build identified that Step Jump destinations were not respected after entering Perform mode. Source review found two independent Performance-mode exclusions: one prevented Step Jump scheduling in `play_microStep`, and another discarded the pending destination in `switchRowStep`.

The correction separates the runtime gates:
- Step Jump is enabled whenever Selection mode is off, including Perform mode.
- Condition FX remains enabled only outside Selection and Performance modes.
- Muted-track control processing follows the same split: Step Jump may schedule in Perform mode, while Condition evaluation remains bypassed.
- Deferred destination application continues to occur after the current step and respects the active track length, including the Performance track length.
- Pattern Break and committed pattern-transition precedence are preserved.

The host regression test asserts these independent gates and the Perform-mode deferred application contract. The corrected build from source head `2f11317d504dea7548d1b18f5168a15076be2228` was built as `TrackerPlus_CE_713778c.ptf`. The owner has since hardware-tested that build and confirmed that everything works as intended.
