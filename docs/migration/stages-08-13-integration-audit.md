# Stages 08–13 and Shift + Perform — Integration Audit

## Purpose and evidence rules

This document records the existing migration implementations, historical source lineage, branch ancestry, source overlap, and validation evidence. It does not replace the original specifications or imply that any migration PR has merged.

The firmware branches remain unmerged. Historical CleanEdits PRs establish source lineage; the migration branches establish the current ported implementation. A successful firmware build is not hardware validation. Hardware results identified as user-reported are based on the user's explicit reports.

## Reconciled ancestry

The intended integration chain is:

`migration/lazy-chop`
→ `migration/stage-08-sample-instrument-effects`
→ `migration/stage-09-sample-instrument-modulation`
→ `migration/stage-10-midi-slot-select`
→ `migration/stage-11-performance-opt-in-snapshot`
→ `migration/stage-12-performance-snapshot-timeline`
→ `migration/stage-13-pattern-editor-playhead-filter-compat`
→ `migration/shift-perform-arming-only-buffer`
→ `migration/shift-perform-track-scoped-pattern-length`

Stage 08 originally shared an ancestor with Lazy Chop at `7bcf438e6a084d7ea14b02b3e0ed1ea1aee5c541`, while the current Lazy Chop head was `0ff87e631e62c45ef7472a2db76c6f340a3edd51`. The four commits after that ancestor were workflow and documentation updates. The Stage 08 reconciliation commit preserves its existing firmware tree while joining the current Lazy Chop head as a second parent and carrying forward the current workflow and migration documentation.

Stages 09–13 and both Shift + Perform branches already formed a direct ancestry chain. Their reconciliation commits preserve each existing branch tree and add the immediately preceding reconciled integration head as a parent. No feature implementation was rewritten or cherry-picked.

## Stage 08 — Sample Instrument Effects

- Historical lineage: [CleanEdits PR #8](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/8).
- Migration branch: `migration/stage-08-sample-instrument-effects`.
- Adds Sample-Rate Reduction and Tone Filter processing, editor controls, audio graph integration, and instrument format v10 handling.
- Changed source paths:
  - `core/AudioEngine/AudioVoice.cpp`, `AudioVoice.h`
  - `core/AudioEngine/mtAudioEngine.cpp`, `mtAudioEngine.h`
  - `core/AudioEngine/mtAudioNoteOnHandle.cpp`, `mtAudioUpdateHandle.cpp`
  - `core/FileManager/instrumentFileValidation.cpp`, `mtFileManagerOldVersionRecovery.cpp`
  - `core/interface/instrumentEditor/fIinstrEdit.cpp`, `gInstrEdit.cpp`, `instrumentEditor.h`
  - `core/libs/Audio/Audio.h`
  - `core/libs/Audio/effect_sampleRateReduction.cpp`, `effect_sampleRateReduction.h`
  - `core/libs/Audio/filter_tone.cpp`, `filter_tone.h`
  - `core/source/mtStructs.h`
- Depends on the preceding Sample Playback foundation, including Boundary Capture and Lazy Chop.
- Previous head firmware build #62 passed. No dedicated Stage 08 host test is present. Hardware validation is not recorded in the available evidence.

## Stage 09 — Sample Instrument Modulation

- Historical lineage: [CleanEdits PR #9](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/9).
- Migration branch: `migration/stage-09-sample-instrument-modulation`.
- Adds sample pitch modulation depth and LFO behavior, updates playback paths and envelope integration, and advances instrument format v10 to v11.
- Changed source paths:
  - `core/AudioEngine/mtAudioEngine.cpp`, `mtAudioEngine.h`, `mtAudioNoteOnHandle.cpp`, `mtAudioPerformanceMode.cpp`, `mtAudioSequencer.cpp`, `mtAudioUpdateHandle.cpp`
  - `core/FileManager/fileManagerInstrument.cpp`, `instrumentFileValidation.cpp`, `mtFileManagerOldVersionRecovery.cpp`
  - `core/interface/instrumentEditor/fIinstrEdit.cpp`, `gInstrEdit.cpp`, `instrumentEditor.h`
  - `core/libs/Audio/play_memory.cpp`, `play_memory.h`, `play_memory_granular.cpp`, `play_memory_loop_backward.cpp`, `play_memory_loop_forward.cpp`, `play_memory_loop_pingpong.cpp`, `play_memory_single_shot.cpp`, `play_memory_wavetable.cpp`
  - `core/source/mtEnvelopeGenerator.cpp`, `mtEnvelopeGenerator.h`, `mtStructs.h`
- Hard dependency: Stage 08's v10 instrument format. Preserve its fields and offsets when advancing to v11.
- The source delta also touches shared audio-performance and sequencer paths. Keep the branch after Stage 08; do not isolate these hunks without re-auditing the dependent behavior.
- Previous head firmware build #69 passed. No dedicated Stage 09 host test is present. Hardware validation is not recorded in the available evidence.

## Stage 10 — MIDI Slot Select

- Historical lineage: [CleanEdits PR #11](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/11).
- Migration branch: `migration/stage-10-midi-slot-select`.
- Adds MIDI Slot Select configuration, mapping, and routing.
- Changed source paths:
  - `core/interface/configEditor/configMenu.cpp`, `configMenuDefs.h`, `gConfigEdit.cpp`
  - `core/source/mtConfig.cpp`, `mtMidi.cpp`, `mtMidiSlotSelect.cpp`, `mtMidiSlotSelect.h`, `mtMidiSlotSelectMapping.h`, `mtSequencer.cpp`, `mtStructs.h`
  - `tests/host/test_midiSlotSelectMapping.cpp`
- The migration baseline has additional Program Change fields compared with the historical 20-byte MIDI structure. Preserve the migrated structure size and explicit field-offset assertions; do not restore the old layout.
- Previous head firmware build #73 passed. MIDI Slot Select mapping host test passed. Hardware validation is not recorded in the available evidence.

## Stage 11 — Performance FX Opt-In and Shift + Perform Recall

- Historical lineage: [CleanEdits PR #13](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/13), the authoritative historical implementation for this stage.
- Migration branch: `migration/stage-11-performance-opt-in-snapshot`.
- Preserves persistent per-track FX opt-in, suspend/recall shortcut, MIDI CC routing, and project lifecycle integration.
- Changed source paths:
  - `core/AudioEngine/mtAudioEngine.cpp`, `mtAudioEngine.h`, `mtAudioPerformanceMode.cpp`, `mtAudioUpdateHandle.cpp`
  - `core/FileManager/ProjectOpen.cpp`, `WorkspaceProjectLoad.cpp`, `fileManagerWorkspace.cpp`
  - `core/interface/core/interface.cpp`, `interfaceInputs.cpp`
  - `core/interface/performanceMode/fPerformance.cpp`, `performanceEngine.cpp`, `performanceEngine.h`, `performanceMode.h`
  - `core/interface/songEditor/fSongEdit.cpp`
  - `core/source/mtMidi.cpp`, `mtSequencer.cpp`, `mtSequencer.h`
- Preserve removal of the legacy title-bar `FX LATCH` indicator. It is part of the historical PR #13 behavior, not an optional redesign.
- Previous head firmware build #75 passed. No dedicated Stage 11 host test is present. Hardware validation is not recorded in the available evidence.

## Stage 12 — Performance Snapshot and Actual Pattern Timeline

- Historical lineage: [CleanEdits PR #14](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/14).
- Migration branch: `migration/stage-12-performance-snapshot-timeline`.
- Completes snapshot/restore of track opt-in and the 12 FX slots' selected rows and live values. Adds an actual-pattern position counter independent of the Performance Pattern Length repeat cycle.
- Changed source paths:
  - `core/interface/performanceMode/fPerformance.cpp`, `performanceEngine.cpp`, `performanceEngine.h`, `performanceMode.h`
  - `core/source/mtSequencer.cpp`, `mtSequencer.h`, `performancePatternTimeline.h`
  - `tests/host/test_performancePatternTimeline.cpp`
- Stage 12 extends Stage 11's Performance state model. Stage 13 consumes the actual-pattern timeline for Pattern Editor playhead behavior.
- Previous head firmware build #77 passed; Performance Pattern Timeline host test passed. User hardware validation was reported successful.

## Stage 13 — Pattern Editor Playhead and Filter Compatibility

- Historical lineage: [CleanEdits PR #16](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/16) and [PR #18](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/18).
- Migration branch: `migration/stage-13-pattern-editor-playhead-filter-compat`.
- Makes the Pattern Editor playhead follow the actual pattern timeline and restores stock-compatible Filter cutoff-envelope, cutoff-LFO, and resonance gating.
- Changed source paths:
  - `core/AudioEngine/mtAudioEngine.cpp`, `mtAudioUpdateHandle.cpp`
  - `core/interface/patternEditor/fPatternEdit.cpp`
  - `core/source/mtSequencer.h`
- Historical PR #18's merged diff contains the playhead/sequencer accessor changes as well as the Filter compatibility changes, despite its narrower description. Do not reapply the playhead work separately.
- Previous head firmware build #78 passed. User hardware validation was reported successful. No dedicated Stage 13 host test is present.

## Shift + Perform — Arming-Only Buffer Refinement

- Migration branch: `migration/shift-perform-arming-only-buffer`.
- Refines the Shift + Perform buffer to track arming/opt-in state rather than retaining the complete set of FX selections and values.
- Changed source paths: `core/interface/performanceMode/fPerformance.cpp`, `performanceEngine.cpp`, `performanceEngine.h`, `performanceMode.h`.
- This intermediate branch still retains Pattern Length as a special snapshot exception. It must remain distinct from the following track-scoped refinement.
- Previous head firmware build #90 passed; inherited Performance Pattern Timeline host test passed. Hardware validation is not recorded for this intermediate branch.

## Shift + Perform — Track-Scoped Pattern Length

- Migration branch: `migration/shift-perform-track-scoped-pattern-length`.
- Removes Pattern Length from the Shift + Perform snapshot exception and makes it an ordinary per-track FX.
- Changed source paths: `core/interface/performanceMode/fPerformance.cpp`, `performanceEngine.cpp`, `performanceEngine.h`, `performanceFx.cpp`, `performanceMode.h`, `core/source/mtSequencer.cpp`, `mtSequencer.h`.
- Restore buffers track arming state, then uses current per-track FX selections and values; truly global FX values are reapplied separately. Pattern Length is per-track and does not change the actual pattern/Song timeline.
- Previous head firmware build #93 passed; inherited Performance Pattern Timeline host test passed. User hardware validation was reported successful.

## Shared-source overlap and integration rationale

The branch order is essential because these stages intentionally touch shared implementation files:

- Stage 08 and Stage 09 overlap in the audio engine, sample playback, instrument editor, serialization/recovery, and `mtStructs.h`. Stage 09's format migration depends on Stage 08's v10 layout.
- Stage 09 and Stage 10 both touch `mtSequencer.cpp` and `mtStructs.h`; Stage 10 also extends MIDI configuration and its offsets.
- Stage 09 and Stage 11 overlap in audio-performance, MIDI, and sequencer code. The Stage 09 edits are part of the established ancestry before Performance opt-in/recall.
- Stage 11 and Stage 12 overlap in `fPerformance.cpp`, `performanceEngine.cpp/.h`, `performanceMode.h`, and `mtSequencer.cpp/.h`; Stage 12 deliberately extends the Stage 11 snapshot/timeline model.
- Stage 12 and Stage 13 overlap in `mtSequencer.h`; Stage 13 consumes the actual-pattern timeline accessor.
- The arming-buffer and track-scoped Pattern Length branches overlap heavily in Performance engine/UI and sequencer code. The latter is a refinement of the former, not a parallel alternative.

Do not split these into independent PRs solely because some individual source files appear unrelated. Their exact branch ancestry preserves the integration context.

## Build and test reconciliation

The prior branch workflow had two problems: the PR target filters did not include migration branches, and host-test conditions checked only `github.ref` for a branch push. On a pull request, `github.ref` is a PR merge ref, so feature tests could be skipped.

The reconciled workflows:
- The standard firmware build uses `main` and `migration/**` for both push and pull-request branch filters.
- The FND-04 Quantize host-test and feature-flag matrix workflows run on FND-04 and all descendant migration branches/PRs.
- The Lazy Chop batch-insertion host-test and sister-feature matrix workflows run on Lazy Chop and all descendant migration branches/PRs.
- Within the standard build, Lazy Chop host coverage runs on Lazy Chop and all descendants, MIDI Slot Select mapping coverage runs from Stage 10 onward, and Performance Pattern Timeline coverage runs from Stage 12 onward, including both Shift + Perform follow-ups.
- All relevant PR conditions use the PR head branch name rather than relying on the synthetic `github.ref` merge ref.

The previous CI results above apply to the pre-reconciliation heads. Each new reconciled head must receive a fresh firmware build and applicable host tests. A workflow edit is not validated by an earlier run.

## Merge and hardware status

All stages described here remain unmerged migration work. The user's hardware reports are preserved only where explicitly available above. Do not merge the draft stack without explicit user authorization.


## Reconciliation and evidence clarification — 2026-12-12

The branch ancestry described above has since been reconciled through the final Shift + Perform Track-Scoped Pattern Length branch. See [Migration Status and Continuity Record](current-status) for exact current heads, PR status, and latest CI run states. The older successful run numbers in this audit apply to the feature heads at the time they were run, not automatically to the later reconciled heads.

**Hardware evidence discrepancy to resolve:** this audit records user hardware validation as successful for Stage 12 and Stage 13. The execution history in the Tracker CE Migration Master Plan records those stages as not hardware-tested at the time of its updates. Until the underlying user report or later test record is reconciled, do not count Stage 12 or Stage 13 as conclusively hardware-validated. The Track-Scoped Pattern Length result is recorded here as user-reported and should remain labeled that way.
