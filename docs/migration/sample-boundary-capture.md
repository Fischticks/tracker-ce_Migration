# Sample Playback Boundary Capture — Migration Implementation

**Status:** Port implemented; host test, three-target firmware build, feature-flag matrix, and Tracker Plus hardware validation passed (hardware result reported by the user).  
**Branch:** [`migration/sample-boundary-capture`](https://github.com/Fischticks/tracker-ce_Migration/tree/migration/sample-boundary-capture)  
**Parent:** [Preview Session foundation](https://github.com/Fischticks/tracker-ce_Migration/pull/8), based on `migration/fnd-04-quantize`.  
**Feature gate:** `MOD_SAMPLE_BOUNDARY_CAPTURE` (already enabled in the default `CUSTOM_DEFINES` list).  
**Reference behavior:** [CleanEdits implementation documentation](https://github.com/Fischticks/tracker_ce_CleanEdits/blob/7bda800bdf0ce1c0b04f0b6a8b0c12dc4c8c4a7b/docs/custom-firmware/sample-boundary-capture.md), source snapshot `7bda800bdf0ce1c0b04f0b6a8b0c12dc4c8c4a7b`.

## Scope

Ports Sample Playback Boundary Capture only. The shared Preview Session foundation is inherited from PR #8.

Included:
- Pending capture of Start, Loop Start, Loop End, and End from the existing Sample Playback function keys.
- Deterministic, frame-aware boundary resolution with last-capture-wins ordering.
- Finalization on initiating pad release, natural end / voice invalidation, screen exit, transport start, layout toggle, and play-mode change.
- Atomic instrument-boundary update and exact-frame live loop update where safe.
- Host test of the pure boundary-resolution logic.

Explicitly excluded:
- Lazy Chop implementation and slice insertion.
- Streamed-sample slice-cache changes.
- New instrument/project parameters or file-format changes.
- Zero-crossing snapping changes to ordinary note-on behavior.
- External MIDI notes that bypass `cSamplePlayback::noteOnHandle()`.

## Accepted behavior

- Supported modes: One-Shot, Forward Loop, Backward Loop, Pingpong. Slice, Beat Slice, Wavetable, and Granular do not start sessions.
- In One-Shot, only Start and End are captured; Loop Start/End keys retain their existing UI behavior but add no capture.
- Capture is pending while the audition is held; repeated key presses replace that boundary's value and submission order.
- On finalization, captures are applied chronologically. The captured boundary retains its value; neighbours move outward only as required. An impossible capture is rejected independently.
- Validation uses the exact sample-frame conversion used by the engine with snap-to-zero disabled. Minimum gaps are: One-Shot Start→End 1 frame; Start→Loop Start 0; Backward Loop Start→Loop End 1; Pingpong 2; Forward 33 (derived from the current note table); Loop End→End 1.
- No new parameters, instrument/project format change, or migration.

## Implementation map

New:
- `core/source/sampleBoundaryLogic.h/.cpp`
- `core/interface/samplePlayback/boundaryCapture.h/.cpp`
- `core/interface/samplePlayback/sampleMarkers.h` (Boundary Capture hook facade; Lazy Chop intentionally deferred)
- `core/libs/Audio/play_memory_boundary_capture.cpp`
- `tests/host/test_sampleBoundaryLogic.cpp`

Modified:
- `core/interface/samplePlayback/fSamplePlay.cpp` — additive hooks only; existing key actions are preserved.
- `core/libs/Audio/play_memory.h` — guarded audio-side declarations.
- `core/AudioEngine/mtAudioEngine.h/.cpp` — guarded player-engine forwarding methods.
- `.github/workflows/build.yml` and `.github/workflows/fnd-04-quantize-feature-matrix.yml` — branch/PR triggers and host-test execution.

The new audio translation unit is included by the existing recursive `find ./libs/ -name *.cpp` source collection. No makefile source-list edit is required.

## Known limitations retained from the reference implementation

- Existing snap-to-zero behavior still applies at the next note-on and may move a stored boundary by up to roughly 128 frames; near-minimum loops can therefore lose the spacing guarantee on a later note-on. Changing note-on snapping is outside this feature.
- External MIDI keyboard notes that do not pass through the Sample Playback module's `noteOnHandle()` do not start a capture session.
- Pending captures are not drawn before commit.
- Streamed sample voices are not live-updated because their look-ahead was prepared at note-on; the next note uses the new instrument boundaries.
- The inherited Preview Session uses the source/instrument/voice binding contract established in PR #8.

## Validation status

- Source comparison against the pinned CleanEdits implementation: completed.
- Pure boundary-resolution host test: passed — 49 checks, 0 failures (Actions matrix run [#21](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48881913583)).
- Original / Tracker+ / Mini firmware build: passed (Actions run [#38](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48881912260)).
- Feature-flag matrix: passed (Actions run [#21](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48881913583)).
- Tracker Plus hardware validation: **passed per user report**; the user reports that the shortcuts and resulting boundary behavior perform as intended.
- PR is intended to remain draft and unmerged pending owner review.
