# Migration PR and Build Order

This document is the authoritative integration sequence for the staged Tracker CE migration. Order is dependency/integration order, not PR-number order.

## Ordered stack

| Order | Migration PR | Feature / branch | PR base |
|---:|---:|---|---|
| 1 | #1 | FND-01 — `migration/fnd-01-build-config` | `main` |
| 2 | #2 | FND-02 — `migration/fnd-02-shift-pattern-framework` | FND-01 |
| 3 | #3 | FND-03 — `migration/fnd-03-pattern-settings` | FND-02 |
| 4 | #4 | FND-04 — `migration/fnd-04-quantize` | FND-03 |
| 5 | #8 | Preview Session foundation — `migration/preview-session-foundation` | FND-04 |
| 6 | #9 | Sample Playback Boundary Capture — `migration/sample-boundary-capture` | Preview Session |
| 7 | #10 | Lazy Chop — `migration/lazy-chop` | Boundary Capture |
| 8 | #11 | Stage 08 — Sample Instrument Effects — `migration/stage-08-sample-instrument-effects` | Lazy Chop |
| 9 | #12 | Stage 09 — Sample Instrument Modulation — `migration/stage-09-sample-instrument-modulation` | Stage 08 |
| 10 | #13 | Stage 10 — MIDI Slot Select — `migration/stage-10-midi-slot-select` | Stage 09 |
| 11 | #14 | Stage 11 — Performance FX Opt-In and Shift + Perform Recall — `migration/stage-11-performance-opt-in-snapshot` | Stage 10 |
| 12 | #15 | Stage 12 — Performance Snapshot and Actual Pattern Timeline — `migration/stage-12-performance-snapshot-timeline` | Stage 11 |
| 13 | #16 | Stage 13 — Pattern Editor Playhead and Filter Compatibility — `migration/stage-13-pattern-editor-playhead-filter-compat` | Stage 12 |
| 14 | #17 | Shift + Perform — Arming-Only Buffer Refinement — `migration/shift-perform-arming-only-buffer` | Stage 13 |
| 15 | #18 | Shift + Perform — Track-Scoped Pattern Length — `migration/shift-perform-track-scoped-pattern-length` | Arming Buffer |

Migration PRs #11–#18 have been opened as draft PRs. All migration PRs remain draft until reviewed and explicitly authorized for merge. Do not merge as part of sequencing work.

## Build-trigger and test policy

The standard firmware workflow must include `main` and `migration/**` under both `push` and `pull_request`. The FND-04 Quantize host tests and feature-flag matrix run on FND-04 and all descendant migration branches/PRs. The Lazy Chop batch-insertion host test and sister-feature matrix run on Lazy Chop and all descendant stages/PRs. Within the standard build, the Lazy Chop host test runs on Lazy Chop and every descendant stage, the MIDI Slot Select mapping test runs from Stage 10 onward, and the Performance Pattern Timeline host test runs from Stage 12 onward, including both Shift + Perform refinements. Conditions handle both push branch names and pull-request head branch names; PR merge refs must not silently skip feature tests.

The standard workflow builds Original Tracker, Tracker+, and Tracker Mini, bundles PTFX and PSYN components, assembles SD-card `System/` content, and publishes firmware/SD-card artifacts.

## Sequencing rules

1. Each feature branch descends from the immediately preceding integration branch unless explicitly independent.
2. Each PR targets that same preceding branch.
3. Preserve feature boundaries even where source files overlap.
4. Record historical source lineage, implementation paths, dependencies, and validation evidence.
5. Keep source review, compilation, automated tests, user testing, hardware validation, PR status, and merge status separate.
6. A successful earlier-head build does not validate a changed head.
7. Never force-update a branch as a routine restack operation. This reconciliation uses fast-forward ref updates and explicit two-parent integration commits.
8. Do not merge without explicit user authorization.

## Integration checkpoint

Lazy Chop is the integration base for Stage 08. Stage 08 originally forked from an earlier Lazy Chop ancestor; the reconciliation commit joins the current Lazy Chop head with the existing Stage 08 implementation. Stages 09–13 and both Shift + Perform branches are then joined in their existing ancestry order. See [Stages 08–13 Integration Audit](stages-08-13-integration-audit) for source lineage, overlap, and validation details.
