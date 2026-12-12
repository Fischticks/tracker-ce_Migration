# Migration PR and Build Order

This document is the authoritative integration sequence for the staged Tracker CE migration. Order is dependency/integration order, not PR-number order.

## Ordered stack

The live implementation stack currently contains 16 open draft PRs. The dependency sequence is listed below; see the status record for current head SHAs and exact-head validation.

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
| 16 | [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19) | Stage 14 / FND-05 — Pattern FX Registry Foundation — `migration/fnd-05-pattern-fx-registry-foundation` | Track-Scoped Pattern Length (PR #18) |


Migration PRs #11–#19 have been opened as draft PRs. All migration PRs remain draft until reviewed and explicitly authorized for merge. Do not merge as part of sequencing work.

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

## Full-stack ancestry repair — 2026-12-12

The 16 implementation branches now form a verified cumulative ancestry chain across all 15 adjacent stage boundaries. Each child branch received a two-parent integration commit: first parent = the child's previous head (preserving its stage implementation), second parent = the current head of its immediately preceding stage. Each branch ref was advanced with a non-force, expected-SHA fast-forward update. No feature commit was rewritten, and no PR was merged.

The pre-repair parent-only differences across every adjacent pair were confined to `.github/workflows/`; no firmware-source files were parent-only. The integration commits deliberately retain each child's complete pre-repair tree, including stage-specific workflow evolution (for example, FND-04's tests replacing the earlier FND-03-only host workflow). The resulting GitHub comparisons now report **0 commits behind** at all 15 links.

| Parent → child | Integration commit |
|---|---|
| FND-01 → FND-02 | `e4512f6c57d7038c509283620d272152d9a1e910` |
| FND-02 → FND-03 | `3fce9b5906bf9fff1859de79f0344937d0a4da13` |
| FND-03 → FND-04 | `761ff7f500c52df4150532c46bed3eb63d882072` |
| FND-04 → Preview Session | `8d56a0d84879139d589e903710a21d3d2f0c20e1` |
| Preview Session → Boundary Capture | `3739874a0cf22d6ceea7150521ad86560e30feda` |
| Boundary Capture → Lazy Chop | `d384a75da16bfb68a3bc5cd74825a2f0af75d6b6` |
| Lazy Chop → Stage 08 | `434ba89d91100c6474dfc0735ee5e89f89685574` |
| Stage 08 → Stage 09 | `7d1f30cd8d9111dd4bcb0129896ac18678f8a0a6` |
| Stage 09 → Stage 10 | `de875c6a9fcc1ab8a59e5a365a44ab567e4e0257` |
| Stage 10 → Stage 11 | `5ffc0e27bd1c695e381f184dfe5135cdadb89eae` |
| Stage 11 → Stage 12 | `440de1e6428d01b51b98eb9f3dc842fef9b836f8` |
| Stage 12 → Stage 13 | `b0993686f18ae1c23d9ee9be1cc8ffe45f3e76e5` |
| Stage 13 → Shift + Perform Arming | `efd1f264a7420d36b707ef054d789d74af2f721f` |
| Arming → Track-Scoped Pattern Length | `31731b6227bfd9188ccfb0231e9c7b21bb1e337a` |
| Track-Scoped Pattern Length → FND-05 | `1777ad66851a1617cd711da10bd7972f88243758` |

The resulting endpoint is FND-05 PR #19. Its current branch head is `79682c0be0500faf6da1fea6fd4088cc37b7d38b` after the cumulative-regression workflow correction below. PR #19 remains based on PR #18; both remain open, draft, and unmerged.

The FND-05 standard build workflow now includes the FND-05 branch in the inherited Lazy Chop, MIDI Slot Select, and Performance Pattern Timeline regression-test conditions. This corrects the previous omission. Fresh exact-head CI is required after the ancestry and workflow changes; earlier build results do not validate this new head.

See [Stages 08–13 Integration Audit](stages-08-13-integration-audit) for historical source lineage, overlap, and validation details.


## Current migration status and next planned stages

See [Migration Status and Continuity Record](current-status) before resuming work. It is the current whole-migration checkpoint and records all 16 implementation branches, PR states, validation distinctions, exact-head CI state, and the post-PR #19 roadmap.

The pre-FND-05 stack ends at PR #18 — Shift + Perform Track-Scoped Pattern Length. PR #19 is the active Stage 14 / FND-05 descendant. The next planned stages from the migration master plan, after FND-05, are:
1. **Stage 15 / FND-06 — Pattern-Format Migration Chain** (re-audit and validate the v8/v9/v10 metadata/version path).
2. **Stage 16 — Pattern Flow Control** (historical CleanEdits PR #25).
3. **Stage 17 — Retrigger Pattern FX** (historical CleanEdits PR #27).
4. **Stage 18 — Final Integration and Regression**.

FND-05 is implemented on branch `migration/fnd-05-pattern-fx-registry-foundation` as draft PR #19. The owner reports successful builds and that the Step Jump / Condition entries appear in the expected FX selection surfaces; this confirms the registry/UI foundation, not runtime FX behavior. FND-06 is now in progress on branch `migration/fnd-06-pattern-format-migration` as draft PR #20, based on FND-05. Stage 16 will be a separate descendant of FND-06. Do not restart Quantize; FND-04 is already implemented and hardware-validated. Do not create a stage or feature not present in the master plan.

FND-05 ancestry has now been reconciled with the current PR #18 head. The owner reports successful builds and confirms that Step Jump / Condition appear in the expected FX selection surfaces; this is registry/UI confirmation, not runtime validation. Stage 16 supplies their runtime behavior. The unrelated Stage 12/13 evidence discrepancy and FND-02 hardware retest remain separate migration-wide closeout items.


## FND-05 decision and specification checkpoint — 2026-12-12

The FND-05 implementation contract is now recorded in:
- [Specification and host-test plan](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Pattern_FX_Registry_Foundation_Specification.md)
- [Design decisions](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Design_Decisions.md)
- [Numbered Claude implementation task 08](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/05_Claude_Tasks/08_FND-05_Pattern_FX_Registry_Foundation.md)

The registry is 48 entries in FND-05 regardless of `MOD_RETRIGGER_FX`: Step Jump and Condition are appended at visible indexes 45 and 46; Break Pattern remains the hidden final entry at 47. Retrigger ID 53 is reserved but not visible until Stage 17. The new Step Jump and Condition SD help sections require a coordinated version bump to `20261212`. Retrigger help in Stage 17 will follow PR #27's Sample/Synth/MIDI destination semantics.

This was the pre-implementation checkpoint and is retained as design history. Its statement about PR #19 being behind PR #18 was accurate at that checkpoint but was superseded by the ancestry reconciliation recorded in the live implementation checkpoint below.


## FND-05 live implementation checkpoint — 2026-12-12

- Branch: `migration/fnd-05-pattern-fx-registry-foundation`
- Draft PR: [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19), based on PR #18's `migration/shift-perform-track-scoped-pattern-length` branch.
- FND-05 source implementation commit: `ee37ddb752d16198f5cb2aeb27d7fa1c9ca3c8f2`; subsequent commits on the PR branch update migration documentation. Use the live PR link for its current branch head.
- Current PR #18 head integrated: `3b7354277ba7858fab2c503597bf33d857e7de8e`.
- Ancestry reconciliation commit: `572035727f480a05ffc9a5aa04ca933f496d66df`, with prior PR #19 head `f145004ddcd7974959ebec66d759dc136b7d9527` as first parent and PR #18 head as second parent. The merge commit retains PR #19's tree and its versions of the five workflow files, as owner-approved.
- Current branch comparison: PR #19 is 55 commits ahead and 0 behind PR #18; GitHub reports `mergeable: true`. No force update was used.
- Source changes cover the accepted 48-entry registry, custom IDs, conversion sentinels, registry-driven Random FX selection, count-derived selection/persistence bounds, ordered help keys, two SD help sections, and synchronized System version `20261212`.
- Host source-contract tests parse the actual firmware declarations and compile/run the extracted numeric mapping under both Retrigger flag configurations. This is not a full firmware translation-unit build.
- The source/test commit named in the PR description (`5e2f0650ddb02bd5043d6228730d79019077f3a0`) had cancelled FND-05 host, Quantize/Lazy Chop regression, firmware, and feature-matrix runs. No workflow runs were returned for the reconciled head `572035727f480a05ffc9a5aa04ca933f496d66df` at the immediate post-update poll; recheck for fresh exact-head runs.
- Hardware validation remains outstanding. PR #19 remains draft and unmerged.

FND-05 is registry infrastructure only. Step Jump/Condition execution remains Stage 16; Retrigger remains hidden until Stage 17.

## FND-05 exact-head validation checkpoint — 2026-12-12

This checkpoint supersedes the earlier pre-validation statements in this document. On PR #19 head `e7afa1bdd42a3924d8f549cc9e491460eefdd958`:

- FND-05 FX Registry Host Tests #47: passed.
- FND-04 Quantize Host Tests #226: passed.
- Lazy Chop Batch Insertion Host Tests #188: passed.
- Build Tracker CE Firmware #379: passed for Original Tracker, Tracker+, and Tracker Mini; PTFX/PSYN packaging and SD-card assembly succeeded; firmware and SD artifacts were uploaded and PR download links posted.
- Migration Feature-Flag Matrix #171: skipped because it is configured for manual dispatch.

The branch compares as 61 commits ahead and 0 behind PR #18's `migration/shift-perform-track-scoped-pattern-length` head. GitHub reports mergeable. PR #19 remains draft and unmerged.

The successful default-configuration three-target build does not satisfy the separate full-firmware feature-flag matrix requirement. The FND-05 host test does compile/run extracted registry conversion/count methods under both Retrigger flag states, but it does not build the firmware targets under both states. Also, the current host test is a source-contract test; the specification's proposed UI boundary-behavior exercises and Synth/missing-SD help-fallback checks are not established by that test. Hardware validation remains outstanding. Keep these evidence categories separate and do not mark FND-05 complete until the remaining acceptance work is resolved.


## FND-06 implementation branch

Stage 15 / FND-06 is implemented in progress on `migration/fnd-06-pattern-format-migration` (draft PR #20, based on PR #19). It promotes the shared pattern format from v8 to v10 while preserving the v7 Master Multiplier / v9 Master Length byte lineage, v8 Pattern BPM bytes, and v10 Pattern Change byte. See [fnd-06-pattern-format-migration](fnd-06-pattern-format-migration) for the source audit, byte ownership, and validation scope. Stage 16 remains dependent on this branch and will use CleanEdits PR #25 as the implementation reference.


## Stage 16 — Pattern Flow Control

Stage 16 is being migrated on `migration/stage-16-pattern-flow-control` as draft PR #21, based on FND-06 PR #20. Its working implementation reference is [CleanEdits PR #25](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/25). The port retains the migration target's Performance Pattern Timeline, queued pattern-switch state, current-pattern reuse, and Quantize-aware Shift + Pattern screen. See [stage-16-pattern-flow-control](stage-16-pattern-flow-control) for behavior, source lineage, changed files, and verification requirements. Do not merge without explicit authorization.


Stage 16 exact-head CI passed on code head `b724db4dda0cf1c5d74ae6e651f1e7b336e6fa7c`: Stage 16 host tests, Quantize, Lazy Chop, Sample Boundary Capture, MIDI Slot Select, Performance Pattern Timeline, all eight feature configurations plus the expected invalid-dependency check, and the Original / Tracker+ / Mini firmware build. The firmware and matching SD System artifacts are linked in [PR #21](https://github.com/Fischticks/tracker-ce_Migration/pull/21). Do not mark Stage 16 hardware-validated until the owner tests the generated build on hardware.
