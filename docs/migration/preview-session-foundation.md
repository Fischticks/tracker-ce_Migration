# Preview Session Foundation — Implementation Record

**Status:** Implemented. Earlier full firmware build and feature-flag matrix passed; latest post-reconciliation PR validation is pending.  
**Branch:** [migration/preview-session-foundation](https://github.com/Fischticks/tracker-ce_Migration/tree/migration/preview-session-foundation)  
**Base:** FND-04 branch head `e77f4d7089c33e9c377551609b3eea267bae9fb9`  
**Implementation commit:** `cd52a4260173aec37c24a02dbc78af3af6360202`  
**Source audit:** [Preview Session Lifecycle — Source Audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/01_Research/Source_Audits/Preview_Session_Lifecycle.md)

## 1. Scope

This change establishes only the shared, feature-neutral session binding helper required by Sample Playback Boundary Capture and Lazy Chop.

Included:
- `core/interface/samplePlayback/previewSession.h/.cpp`
- A read-only `Sequencer::getManualNoteBinding()` accessor using the existing per-track note fields.
- Read-only `playerEngine::isSamplePlaying()` and `isSampleReversed()` queries.
- A read-only `AudioPlayMemory::isReverse()` accessor for the existing reverse-override state.

All additions are guarded by the existing `MOD_SAMPLE_BOUNDARY_CAPTURE` and/or `MOD_LAZY_CHOP` defines. No new feature define or duplicate runtime state is introduced.

## 2. Explicit exclusions

This foundation does not port or implement:
- Boundary Capture capture/validation/commit behavior.
- Lazy Chop pending slice behavior or insertion.
- Sample Playback UI callbacks or changes to note dispatch.
- Streamed-sample cache refresh/deferred-request behavior.
- Instrument data, project/pattern formats, or serialization changes.

Each downstream feature will own its own `PreviewSession` instance and its own pending state/finalization policy.

## 3. Lifecycle contract

`PreviewSession::begin(source)` succeeds only when:
1. The selected instrument is a sample instrument.
2. `engine.getLastUsedVoice()` identifies a valid sample voice.
3. The sequencer reports an open manual-note binding for that voice.
4. The reported source and instrument match the requested source and currently selected instrument.
5. The corresponding `AudioPlayMemory` instance reports that it is playing.

`stillValid()` rechecks the selected instrument, the same sequencer source/instrument binding, and the sample voice's current playing state. `position()` reads the existing normalized playhead; consumers must validate the session before reading it. `isReversed()` exposes the existing explicit reverse override, not the instrument's play-mode selection.

## 4. Validation status

- Source audit: completed.
- Patch review against source helper: completed.
- Firmware build: pending.
- Feature-flag matrix (Boundary only / Lazy Chop only / both / neither): pending.
- Hardware validation: not requested for this stage and not performed.

## 5. Next work

Run the migration firmware build and feature-flag compile matrix. Only after the foundation passes should Boundary Capture and Lazy Chop be ported as separate dependent stages.

## 6. Migration status update — 2026-12-12

The original implementation-head firmware build and feature-flag matrix passed, as recorded in the migration master plan. The branch is now part of the reconciled PR stack and is represented by draft PR [#8](https://github.com/Fischticks/tracker-ce_Migration/pull/8). Its latest post-reconciliation PR checks were queued at the status date. Re-run/review those exact-head checks before treating the current reconciled branch as freshly validated. The stage remains infrastructure-only; no hardware test is required or claimed.
