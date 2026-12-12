# Lazy Chop — Migration Implementation

**Status:** Implemented; the user reports successful Tracker Plus hardware testing. Host test, three-target firmware build, and feature-flag matrix passed on the feature implementation head before the build-trigger-only update recorded below. Re-run CI on the current PR head before treating the updated branch as fully validated.
**Branch:** [`migration/lazy-chop`](https://github.com/Fischticks/tracker-ce_Migration/tree/migration/lazy-chop)
**Stack parent:** [Sample Playback: Boundary Capture, PR #9](https://github.com/Fischticks/tracker-ce_Migration/pull/9)
**Shared prerequisite:** [Preview Session foundation, PR #8](https://github.com/Fischticks/tracker-ce_Migration/pull/8)
**Feature gate:** `MOD_LAZY_CHOP`, enabled in the default `CUSTOM_DEFINES` list.

## Behavior

Lazy Chop captures slice positions during an active pad audition of a forward-played Slice or Beat Slice instrument. Pressing the existing Add Slice action records a pending position rather than immediately inserting a midpoint. Pending positions are committed together when the audition session ends.

The implementation:
- Uses the shared `PreviewSession` binding/lifecycle contract.
- Does not silently replace an already-active session.
- Restricts capture to the supported sliced playback modes and the layout where Add Slice is available.
- Ignores exact duplicate positions and stops collecting when the instrument's slice capacity would be exceeded.
- Commits the batch against the instrument bound to the session.
- Requests a deferred slice-cache refresh for streamed samples rather than rebuilding shared buffers while a voice may still be reading them.
- Refreshes the relevant Sample Playback slice UI after a successful insertion when the editor is showing that instrument.

## Implementation map

- `core/interface/samplePlayback/lazyChop.cpp/.h` — session ownership, capture, finalization, and UI refresh.
- `core/interface/samplePlayback/sampleMarkers.h` — shared Sample Playback hook facade used by the sister features.
- `core/interface/samplePlayback/fSamplePlay.cpp` — connects the existing Add Slice action and audition lifecycle to Lazy Chop.
- `core/source/mtSliceManager.cpp/.h` — batch insertion of sorted slice positions.
- `core/AudioEngine/VoiceStreamManager.cpp/.h` — deferred streamed-sample slice-cache refresh behavior.
- `tests/host/test_lazyChopBatchInsert.py` — compiles and tests the actual `insertSlicesAtPositions()` implementation extracted from the source file.
- `.github/workflows/lazy-chop-host-tests.yml` and `.github/workflows/lazy-chop-feature-matrix.yml` — dedicated host test and four-way sister-feature compatibility matrix.
- `.github/workflows/build.yml` — full firmware build and Lazy Chop host test integration.

## Dependencies and relationship to Boundary Capture

Lazy Chop is a separate sister feature, not part of Boundary Capture's feature scope. It follows PR #9 because the two features share Sample Playback integration points and the `sampleMarkers.h` facade. Lazy Chop additionally depends on the Preview Session foundation introduced by PR #8.

The stacked branch is a direct descendant of the Boundary Capture head. Its feature implementation begins at commit `6c65e82fb0e33c3064d90601080900b9b216574a` (`Implement Lazy Chop sister feature integration`). Later commits preserve the streamed-cache refresh API, retain deferred refresh requests when linear cache restoration fails, and keep refresh behavior scoped to sliced-cache rebuilds.

## Validation evidence

On implementation head `7bcf438e6a084d7ea14b02b3e0ed1ea1aee5c541`:
- Full Original Tracker / Tracker+ / Tracker Mini firmware build passed: [run #50](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48899760165).
- Lazy Chop batch-insertion host test passed: [run #8](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48899760143).
- Four-way Lazy Chop / Boundary Capture feature matrix passed: [run #8](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48899760252).
- Tracker Plus hardware test: passed per the user's report.

The later current-head changes broaden only the main workflow's branch triggers. They do not change Lazy Chop source behavior. The current PR head must nevertheless receive fresh CI runs after those workflow changes.

## Current integration status

Lazy Chop is implemented and hardware-tested; it was missing from the staged PR/build sequence, not awaiting implementation. The intended next PR is stacked on PR #9 with base `migration/sample-boundary-capture`. Keep it draft and unmerged until the owner reviews and authorizes merging.
