# Migration Status and Continuity Record

**Status date:** 2026-12-12 (live repository refresh)  
**Current migration repository:** [Fischticks/tracker-ce_Migration](https://github.com/Fischticks/tracker-ce_Migration)  
**Accepted clean baseline:** `main` at `95333a0870c2722c15795f7596425e8e882ec3e1`  
**Current PR #18 integration head:** `31731b6227bfd9188ccfb0231e9c7b21bb1e337a`  
**Current PR #18 head:** `31731b6227bfd9188ccfb0231e9c7b21bb1e337a`  
**FND-05 source implementation commit:** `ee37ddb752d16198f5cb2aeb27d7fa1c9ca3c8f2` (subsequent PR #19 commits update documentation; use the live PR link for the current branch head).  
**Current stack endpoint:** draft PR [#21](https://github.com/Fischticks/tracker-ce_Migration/pull/21), Stage 16 Pattern Flow Control, based on FND-06 PR #20. FND-06 PR #20 is based on FND-05 PR #19; the three branches form the next cumulative descendant chain. Use live PR metadata for exact heads and comparison counts.  
**Merge policy:** All implementation PRs remain draft and unmerged. Do not merge without explicit owner authorization.

This is the first document to consult when resuming migration work. It records the current state of the whole migration, not just the branch or feature discussed most recently. Update it whenever branch order, implementation status, validation, PR state, or the next planned stage changes.

## Latest full-stack repair checkpoint — 2026-12-12

The original 16-branch chain has now been ancestry-reconciled at every adjacent boundary. Each child branch received a two-parent integration commit, with the child's prior head as first parent and the current preceding-stage head as second parent. Each merge commit retained the child's exact pre-repair tree; branch refs were advanced with expected-SHA, non-force updates. No feature commit was rewritten and no PR was merged.

The parent-only diffs across the 15 adjacent comparisons were limited to workflow files under `.github/workflows/`; no firmware-source files were missing from a child branch. The resulting 15 parent-to-child comparisons all report **0 commits behind**. Full commit IDs are recorded in [build-order.md](build-order).

The current PR #18 head is `31731b6227bfd9188ccfb0231e9c7b21bb1e337a`. The current PR #19 head at the FND-06 base checkpoint is `f79faab2148bedb07ddb309ce1e21eae2ef56017`. PR #20 adds FND-06 and PR #21 adds Stage 16 as stacked descendants. All implementation PRs remain open, draft, and unmerged.

The owner reports that the FND-05 builds passed and confirms Step Jump and Condition appear in the expected FX selection surfaces. This confirms registry/UI presence, not runtime execution. Stage 16 below supplies the runtime implementation. The inherited Lazy Chop, MIDI Slot Select, and Performance Pattern Timeline regression checks are now also retained on the FND-06 and Stage 16 descendants.

`migration/main` remains untouched. No force-push, PR merge, CleanEdits change, or upstream Polyend change was made.

## 1. Executive status

The migration is **not at Quantize** and is **not at the beginning of the feature port**. The current staged implementation chain contains 18 migration branches and 18 open draft implementation PRs. PRs #1–18 form the earlier feature stack; PR #19 adds FND-05, PR #20 adds FND-06, and PR #21 adds Stage 16. All 18 implementation PRs are open, draft, and unmerged.

The latest prior integrated feature stage is **Shift + Perform — Track-Scoped Pattern Length (PR #18)**. **Stage 14 / FND-05 (PR #19) has its registry implementation and build/UI presence reported by the owner; runtime execution for Step Jump and Condition remains Stage 16.** Stage 15 / FND-06 is implemented on draft PR #20, based on PR #19. Stage 16 is now in progress on draft PR #21, based on PR #20.

1. **Stage 15 / FND-06 — Pattern-format migration chain** — implementation and host tests passed; standard firmware build passed on exact head; hardware / file round-trip validation remains outstanding. Draft PR [#20](https://github.com/Fischticks/tracker-ce_Migration/pull/20).
2. **Stage 16 — Pattern Flow Control** — in progress on draft PR [#21](https://github.com/Fischticks/tracker-ce_Migration/pull/21); owner hardware testing identified a Perform-mode Step Jump regression, now corrected on the branch pending CI and hardware retest. Working implementation guide: [CleanEdits PR #25](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/25).
3. **Stage 17 — Retrigger Pattern FX** — historical CleanEdits PR #27.
4. **Stage 18 — Final integration and regression validation**.

Do not restart Quantize or alter the agreed stage order. FND-06 and Stage 16 remain separate stacked changes; no PR is to be merged without explicit authorization.

## 2. Current branch and PR inventory

The ordered branch stack is:

| Order | PR | Stage | Branch | Current head |
|---:|---:|---|---|---|
| 1 | [#1](https://github.com/Fischticks/tracker-ce_Migration/pull/1) | FND-01 — Build configuration | `migration/fnd-01-build-config` | `10ba0e9` |
| 2 | [#2](https://github.com/Fischticks/tracker-ce_Migration/pull/2) | FND-02 — Shift + Pattern framework | `migration/fnd-02-shift-pattern-framework` | `e4512f6c` |
| 3 | [#3](https://github.com/Fischticks/tracker-ce_Migration/pull/3) | FND-03 — Pattern Settings + Pattern BPM | `migration/fnd-03-pattern-settings` | `3fce9b59` |
| 4 | [#4](https://github.com/Fischticks/tracker-ce_Migration/pull/4) | FND-04 — Quantize | `migration/fnd-04-quantize` | `761ff7f5` |
| 5 | [#8](https://github.com/Fischticks/tracker-ce_Migration/pull/8) | Preview Session foundation | `migration/preview-session-foundation` | `8d56a0d8` |
| 6 | [#9](https://github.com/Fischticks/tracker-ce_Migration/pull/9) | Sample Playback Boundary Capture | `migration/sample-boundary-capture` | `3739874a` |
| 7 | [#10](https://github.com/Fischticks/tracker-ce_Migration/pull/10) | Lazy Chop | `migration/lazy-chop` | `d384a75d` |
| 8 | [#11](https://github.com/Fischticks/tracker-ce_Migration/pull/11) | Stage 08 — Sample Instrument Effects | `migration/stage-08-sample-instrument-effects` | `434ba89d` |
| 9 | [#12](https://github.com/Fischticks/tracker-ce_Migration/pull/12) | Stage 09 — Sample Instrument Modulation | `migration/stage-09-sample-instrument-modulation` | `7d1f30cd` |
| 10 | [#13](https://github.com/Fischticks/tracker-ce_Migration/pull/13) | Stage 10 — MIDI Slot Select | `migration/stage-10-midi-slot-select` | `de875c6a` |
| 11 | [#14](https://github.com/Fischticks/tracker-ce_Migration/pull/14) | Stage 11 — Performance FX Opt-In / Shift + Perform Recall | `migration/stage-11-performance-opt-in-snapshot` | `5ffc0e27` |
| 12 | [#15](https://github.com/Fischticks/tracker-ce_Migration/pull/15) | Stage 12 — Performance Snapshot / Actual Pattern Timeline | `migration/stage-12-performance-snapshot-timeline` | `440de1e6` |
| 13 | [#16](https://github.com/Fischticks/tracker-ce_Migration/pull/16) | Stage 13 — Pattern Editor Playhead / Filter Compatibility | `migration/stage-13-pattern-editor-playhead-filter-compat` | `b0993686` |
| 14 | [#17](https://github.com/Fischticks/tracker-ce_Migration/pull/17) | Shift + Perform — Arming-Only Buffer | `migration/shift-perform-arming-only-buffer` | `efd1f264` |
| 15 | [#18](https://github.com/Fischticks/tracker-ce_Migration/pull/18) | Shift + Perform — Track-Scoped Pattern Length | `migration/shift-perform-track-scoped-pattern-length` | `31731b62` |
| 16 | [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19) | Stage 14 / FND-05 — Pattern FX Registry Foundation | `migration/fnd-05-pattern-fx-registry-foundation` | `f79faab2` |
| 17 | [#20](https://github.com/Fischticks/tracker-ce_Migration/pull/20) | Stage 15 / FND-06 — Pattern-Format Migration Chain | `migration/fnd-06-pattern-format-migration` | `cf24be83` |
| 18 | [#21](https://github.com/Fischticks/tracker-ce_Migration/pull/21) | Stage 16 — Pattern Flow Control | `migration/stage-16-pattern-flow-control` | live PR head (code validated at `b724db4d`) |

All 18 implementation PRs are open and draft. PR #19 targets PR #18, PR #20 targets PR #19, and PR #21 targets PR #20. Its ancestry now includes PR #18's current head. Validation-only PRs #5, #6, and #7 are closed and are not part of the implementation stack. No implementation PR is merged.

## 3. Earlier partial ancestry reconciliation (historical checkpoint)

This section records the earlier partial reconciliation only. It was not the complete chain repair; the latest full-stack repair checkpoint above supersedes it. The earlier December 12 operation was a **Git ancestry and shared-documentation/workflow operation**, not a feature-completion audit.

It:
- Connected the existing Stage 08–13 and Shift + Perform branches to their intended immediate parents.
- Reconciled the older Stage 08 base with the current Lazy Chop integration history.
- Propagated the FND-02 implementation documentation through downstream branches.
- Propagated the current Stage 13 feature-matrix workflow into both Shift + Perform refinements.
- Used two-parent integration commits and fast-forward ref updates; no feature commits were rewritten.

It did **not**:
- Implement Quantize or any other feature (those implementations already existed).
- Prove that every stage was fully tested.
- Resolve all hardware-validation gaps.
- Merge any PR.
- Change `migration/main` or the upstream Polyend repository.

The ordered ancestry is documented in [Migration PR and Build Order](build-order) and [Stages 08–13 Integration Audit](stages-08-13-integration-audit).

## 4. Implementation and evidence ledger

The table separates implementation from validation. “Previous validation” means a recorded run on an earlier feature head; it does not validate the reconciled head.

| Stage | Implementation state | Recorded evidence / remaining work |
|---|---|---|
| FND-01 | Build/config integration present | Earlier three-target build passed. PR-head check #49006931518 passed. Dedicated override/feature-off checks remain outstanding in the master plan. |
| FND-02 | Separate Shift + Pattern ModuleBase framework implemented | Code build passed before the documentation-only reconciliation. Corrected blank-space cover was visually accepted; separate post-correction hardware retest remains outstanding. Latest PR check queued. |
| FND-03 | Pattern Settings, Pattern BPM and format compatibility implementation present | User confirmed the controls/screen and reset behavior in hardware; the feature spec describes this as partial UI/hardware validation. Do not claim every range, tempo-precedence, or file round-trip case was tested. Latest PR check queued. |
| FND-04 | Quantize implementation complete | Host tests, default three-target build, feature-flag matrix, and Tracker Plus hardware validation are recorded as passed on earlier feature heads. Latest reconciled PR checks queued. |
| Preview Session | Shared lifecycle foundation implemented | Earlier firmware build and feature-flag matrix passed. No hardware test is required for this infrastructure-only stage. Latest PR checks queued. |
| Boundary Capture | Implemented | 49 host checks, three-target build, feature matrix, and Tracker Plus hardware validation are recorded as passed on earlier feature heads. Latest PR checks queued. |
| Lazy Chop | Implemented | 23 batch-insertion checks, three-target build, sister-feature matrix, and Tracker Plus hardware validation are recorded as passed on earlier feature heads. Latest PR checks queued. |
| Stage 08 — Sample Instrument Effects | Port implemented | Earlier three-target build passed. PTI round trips, resident/streamed runtime behavior, audio measurements, and effect runtime validation remain outstanding in the master plan. No dedicated host test is recorded. |
| Stage 09 — Sample Instrument Modulation | Port implemented | Corrected three-target build passed; user-reported hardware tests passed in the master plan. Persistence-specific validation remains outstanding. No dedicated host test is recorded. |
| Stage 10 — MIDI Slot Select | Port implemented | 171 mapping checks, default three-target build, and Tracker Plus hardware validation are recorded as passed. Feature-off build remains outstanding. |
| Stage 11 — Performance FX Opt-In / Recall | Port implemented | Default three-target build passed. Hardware validation was deferred by the user. No dedicated automated test isolates Performance ownership/recall. |
| Stage 12 — Performance Snapshot / Timeline | Port implemented | 26 timeline host checks and three-target build passed. **Hardware evidence conflict:** the integration audit says user hardware validation passed, while the master-plan execution record says it had not been performed. Resolve this before counting it as hardware-verified. |
| Stage 13 — Playhead / Filter compatibility | Port implemented | Three-target build passed; no dedicated host test. **Hardware evidence conflict:** the integration audit says user hardware validation passed, while the master-plan execution record says it had not been performed. Resolve this before counting it as hardware-verified. |
| Shift + Perform — Arming Buffer | Refinement implemented | Inherited timeline test and previous build are recorded as passed. No dedicated recall-buffer host test; hardware validation is not established. |
| Shift + Perform — Track-Scoped Pattern Length | Refinement implemented | Inherited timeline test and previous build are recorded as passed. Integration audit records user hardware validation as successful; keep the evidence explicitly user-reported. |
| FND-05 — Pattern FX Registry Foundation | Source implementation committed on PR #19; ancestry reconciled; draft, not complete | Registry IDs/count, names, pointer tables, hint keys, selection guards, random-fill candidate mapping, SD help and version bump are present. The source/test commit `5e2f065` had its FND-05 host test, Quantize/Lazy Chop regressions, feature matrices, and firmware runs cancelled. Ancestry reconciliation commit is `572035727f480a05ffc9a5aa04ca933f496d66df`; subsequent commits on the branch are documentation-only continuity updates. Hardware validation outstanding. At the reconciliation checkpoint the branch was 55 ahead / 0 behind PR #18; later docs-only commits have advanced the ahead count. GitHub reports the live PR as mergeable. |

### Latest exact-head CI state — live refresh, December 12

The following status comes from workflow runs queried against each currently reported PR head SHA. A missing run means no run was returned for that exact SHA; it is not a pass.

| PR / stage | Exact-head workflow result |
|---|---|
| #1 FND-01 | Firmware build completed successfully. |
| #2 FND-02 | Firmware build completed successfully. |
| #3 FND-03 | Firmware build and Pattern-File Compatibility Host Tests completed successfully. |
| #4 FND-04 | No exact-head workflow run returned in this query. Earlier feature-head validation remains recorded separately above; it does not validate this current head. |
| #8 Preview Session | Firmware build and Quantize host tests succeeded; feature matrix completed as skipped by workflow condition. |
| #9 Boundary Capture | Firmware build, Quantize host tests, and feature matrix succeeded. |
| #10 Lazy Chop | Firmware build, Quantize host tests, Lazy Chop host tests, and feature matrix succeeded. |
| #11 Stage 08 | No exact-head workflow run returned in this query. |
| #12 Stage 09 | No exact-head workflow run returned in this query. |
| #13–18 | Firmware build, Quantize host tests, Lazy Chop host tests, and migration feature matrix completed successfully on each queried head. |
| #19 FND-05 | On documentation-updated code head `d96806befc2b1daab6bdc2c856eb3cd43c131be7`, FND-05 FX Registry Host Tests, Quantize Host Tests, and Lazy Chop Batch Insertion Host Tests completed successfully; the feature matrix was skipped by its manual-only condition; the firmware build was cancelled. Subsequent commits on the live PR branch update documentation only. No workflow runs were returned for the latest docs-only head at the last poll, so the firmware build still lacks a successful result on the current branch head.

PR #19's current head is therefore **not CI-verified**. Do not describe its cancelled runs as failures, passes, or pending checks. The branch's source implementation and its automated validation status are separate facts.

See [GitHub Actions](https://github.com/Fischticks/tracker-ce_Migration/actions) for live status. Re-poll exact head SHAs before making later validation claims.

## 5. Remaining migration roadmap

The next feature work is defined by the accepted migration master plan in [ChatGPT_Prototyping — Tracker CE Migration Master Plan](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/Tracker_CE_Migration_Master_Plan.md). The following roadmap stages remain planned; FND-05 is already an active implementation branch/PR.

### Stage 14 / FND-05 — Pattern FX Registry Foundation

**Implemented on draft PR #19; ancestry reconciled, still in progress pending CI and hardware validation.**

Establish the target-baseline registry support required by the custom Pattern FX without yet porting the FX behaviors themselves.

Scope from the master plan:
- Separate internal FX IDs from visible menu indexes.
- Registry sizing and bounds checks.
- FX descriptions and selection/cycling behavior.
- Random-fill eligibility/exclusion.
- SD-card hint-key ordering and `/System/Text/fx_hints.txt` integration.
- Preserve stock FX IDs and the target baseline's current registry/help architecture.

This foundation is required by Step Jump, Condition, and Retrigger. The first-pass source audit and explicit mapping are complete in the [FND-05 Pattern FX Registry Extension source audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/01_Research/Source_Audits/FND-05_Pattern_FX_Registry_Extension.md).

The audit establishes:
- Stock internal FX IDs remain 0–50; custom IDs are Step Jump 51, Condition 52, and Retrigger 53 when `MOD_RETRIGGER_FX` is enabled.
- FND-05 fixes the visible list at 48 entries regardless of `MOD_RETRIGGER_FX`; Step Jump and Condition occupy indexes 45 and 46, and Break Pattern remains hidden at index 47. Retrigger ID 53 is reserved but not registered until Stage 17.
- The target already has the SD help loader and `/System` / `/.system` path abstraction; FND-05 extends the ordered hint-key table and `fx_hints.txt`.
- Existing conversion/count, random-fill, cycling, Pattern Editor, popup, and Project Editor previous-FX bounds require count-derived corrections.
- The target already enables `MOD_RETRIGGER_FX` by default; exposing its registry entry before Stage 17 would create a selectable but not-yet-functional FX.
- The owner resolved the PR #25/PR #27 Retrigger help discrepancy in favor of PR #27's Sample/Synth/MIDI destinations for Stage 17. The owner also approved the coordinated SD content version bump to `20261212`.

**Implementation status:** FND-05 source changes are on `migration/fnd-05-pattern-fx-registry-foundation`, draft PR [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19), based on PR #18. The implementation adds Step Jump and Condition registry entries but no execution behavior; Retrigger ID 53 is reserved and hidden. The source-contract host test compiles extracted registry values under both Retrigger flag configurations. Current PR-head validation is not yet verified: the source/test commit's earlier runs were cancelled, and fresh runs for the reconciled head must be confirmed. See the [FND-05 implementation reference](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/03_Implementation/FND-05_Implementation_Reference.md) and [host-test report](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/07_Testing/FND-05_Host_Test_Report.md) for file-level changes and validation status.

### Stage 15 / FND-06 — Pattern-Format Migration Chain

After FND-05, implement and validate the ordered pattern-format migration path required by the later Pattern Flow Control features.

The source plan identifies:
- Pattern BPM metadata at v8.
- Master Length metadata at v9.
- Pattern Change timing at v10.

Re-audit the current target pattern version, structure offsets, reserved-byte ownership, PatternFileValidation path, legacy translation chain, and save/load behavior before writing code. Preserve the existing FND-03 v8 Pattern BPM lineage. Do not assume historical reserved-byte offsets or version numbers still map directly to the new target baseline.

### Stage 16 — Pattern Flow Control (historical CleanEdits PR #25)

Depends on FND-02, FND-05, and FND-06. The source master plan lists:
- Master Length multiplier, 1×–8×.
- Condition Reset cycle handling.
- Pattern Change timing modes Normal and Cond.Reset.
- Step Jump Pattern FX.
- Condition Pattern FX with independent phase evaluation and deferred Step Jump behavior.
- Muted-track Chance handling.
- Pattern preload/queued-destination reliability and active-length restart synchronization.
- Shift + Pattern controls and reset behavior.
- FX registry, descriptions, navigation, and random-FX exclusion integration.

Historical source: [CleanEdits PR #25](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/25). Re-audit every shared sequencer hunk against the migration target's newer preloader and queued-pattern state machine. Do not transplant old files wholesale.

### Stage 17 — Retrigger Pattern FX (historical CleanEdits PR #27)

Depends on FND-05 and the migrated sequencer/FX integration. The source master plan lists:
- `MOD_RETRIGGER_FX`, default enabled.
- Normal, Rising, and Falling velocity modes.
- Per-track uStep scheduler; interval 01–40 hex, default 10 hex.
- Eight-point velocity changes clamped to 0–100.
- Captured reference, note ownership, and release cleanup.
- FX-only sample-track activation using effective live volume.
- Roll/Arp/Performance scheduler interactions.
- Exclusion from random FX generation.

Historical source: [CleanEdits PR #27](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/27). Combined Pattern Flow Control + Retrigger interactions must be tested on the new baseline.

### Stage 18 — Final Integration and Regression

After all feature stages:
- Full Original Tracker, Tracker+, and Tracker Mini builds with intended defaults.
- All host tests and applicable feature-flag combinations.
- Pattern and instrument format compatibility/save-load tests.
- Shared interaction regression: Quantize/Step Jump, Pattern Flow/Retrigger, Performance/Pattern Length, Sample FX/modulation.
- RAM, flash, CPU/audio-block headroom against the target baseline.
- Hardware validation recorded separately from CI.
- Final documentation and PR review. Merging remains a separate owner-authorized action.

## 6. Explicit exclusions

Do not add these to the migration without a new explicit decision:
- Song Slot Repeat — not part of historical PR #25.
- Master Multiplier — not implemented in the source firmware; do not confuse it with Master Length.
- LXR-02 PSYN work — separate plugin project, not Tracker CE firmware.
- MDMULT load-freeze investigation — investigation/documentation, not a firmware feature.
- Documentation-only CleanEdits PR #24 — preserve its source-lineage knowledge; it is not firmware behavior.
- MDMULT investigation PR #26 — not firmware behavior.
- Closed/unmerged experiments and superseded PRs #12, #15, #19–#21 — do not port independently.

## 7. Source and evidence authority

Use these sources in this order, for their distinct purposes:

1. **Migration inventory and intended full feature set:** the linked Tracker CE Migration Master Plan, including historical PR lineage and explicit exclusions.
2. **Current migration ancestry and PR state:** this repository's [build-order document](build-order) and live GitHub branch/PR metadata.
3. **Intended behavior:** the relevant accepted feature specification and settled design decisions.
4. **Implementation reality:** current migration source code, implementation records, and actual PR diffs.
5. **Automated evidence:** exact-head CI, host-test, and feature-matrix runs.
6. **Hardware evidence:** explicit user reports, recorded separately from builds and source review.

A branch name is not proof of implementation. A specification is not proof of implementation. A successful old-head build is not proof that a reconciled head passes. Do not silently resolve conflicting validation records; flag them and reconcile against the underlying user report or test record.

## 8. Mandatory continuity rules for future sessions

Before answering “where are we?” or “what is next?”:
1. Read this file.
2. Read [build-order.md](build-order) and the relevant implementation/audit documents.
3. Check live branch heads, PR states, and latest workflow runs; do not rely on a previous conversation summary for current CI state.
4. Treat the entire stack as implemented work under review; never restart at FND-04 or infer that Quantize is pending.
5. Use the roadmap in Section 5 for planned future work; do not invent a Stage 16 feature.
6. State whether a fact is implemented, source-reviewed, build-verified, host-tested, hardware-reported, queued, or unverified.
7. Do not merge, force-push, retarget PRs, modify `migration/main`, or touch upstream Polyend without explicit authorization.

## 9. Repository safety and scope

The active firmware migration workspace is **only** `Fischticks/tracker-ce_Migration`. Keep the clean baseline `migration/main` untouched. The current work belongs on the feature branches in the stack or their explicitly authorized descendants. Do not treat the historical custom firmware repository as the current migration workspace. Do not open upstream Polyend PRs.


## 10. FND-05 specification and implementation record — 2026-12-12

FND-05 owner decisions are settled. The authoritative specification and host-test plan are in [FND-05 — Pattern FX Registry Foundation](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Pattern_FX_Registry_Foundation_Specification.md); the accepted decisions are separately recorded in [FND-05 Design Decisions](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Design_Decisions.md), and the implementation handoff is [Task 08](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/05_Claude_Tasks/08_FND-05_Pattern_FX_Registry_Foundation.md).

Accepted registry contract:
- Step Jump = internal ID 51 / visible index 45.
- Condition = internal ID 52 / visible index 46.
- Retrigger ID 53 is reserved under `MOD_RETRIGGER_FX` but remains absent from the visible registry, names, pointer tables, and hint keys until Stage 17.
- FND-05 `FX_COUNT = 48` with `MOD_RETRIGGER_FX` both enabled and disabled; Break Pattern remains hidden at visible index 47.
- Add `STEP_JUMP` and `CONDITION` help sections and bump both SD content version values from `20261202` to `20261212`.
- Stage 17 help will use PR #27's Sample/Synth/MIDI destination semantics; PR #25's Pattern wording is treated as inconsistent with the later behavior.

The source audit covered all 87 `core/interface` and 74 `core/source` C++/header files, plus a targeted eight-file non-core spot-check. No direct registry consumers were found in those eight additional files; this was not a full repository-wide textual search.

### Implemented scope on PR #19

The PR description and implementation record identify these changes:
- `core/source/mtSequencer.h`: explicit Step Jump ID 51 and Condition ID 52; Retrigger ID 53 reserved under `MOD_RETRIGGER_FX` only.
- `core/source/mtStructs.h`: `FX_COUNT = 48`, one hidden entry retained, `FX_MAX` unchanged.
- `core/interface/core/interfaceDefs.h`: visible registry map, names, short names, pointer tables, conversion sentinels, and fixed count helper.
- `core/interface/core/interfaceFxDesc.h`: ordered `STEP_JUMP` and `CONDITION` hint keys; no Retrigger hint key.
- `core/source/mtSequencer_patternEdit.cpp`: registry-derived Random FX candidate selection and count-based FX cycling bounds.
- Pattern Editor, popup, and Project Editor paths: count-derived selection/persistence bounds and guards for invalid previous-FX indexes.
- `sd-card/System/Text/fx_hints.txt`: Step Jump and Condition help sections.
- `core/include/SdPaths.h` and `sd-card/System/version.txt`: coordinated System content version update to `20261212`.
- `tests/host/test_fxRegistry.py` and `.github/workflows/fnd-05-fx-registry-host-tests.yml`: source-contract host checks that inspect firmware declarations and compile/run extracted mapping/count logic for Retrigger flag-on and flag-off configurations.

The PR reports 45 commits in its head history. The current branch comparison against PR #18 lists changes in 20 paths, including the files above and workflow/test/documentation updates. The implementation does **not** add Step Jump or Condition execution behavior, Retrigger runtime/scheduler behavior, pattern/project serialization changes, or a pattern-format version change. It does not modify `migration/main`, CleanEdits, or upstream Polyend.

**Live implementation status:** FND-05 source implementation is present on draft PR [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19), branch `migration/fnd-05-pattern-fx-registry-foundation`, current live PR head (documentation-only continuity commits follow the ancestry reconciliation). The ancestry reconciliation is a two-parent merge commit whose first parent is the previous PR #19 head `f145004ddcd7974959ebec66d759dc136b7d9527` and whose second parent is PR #18 head `3b7354277ba7858fab2c503597bf33d857e7de8e`. The merge commit retains PR #19's complete tree, including its versions of the five workflow files, as explicitly approved by the owner. Comparing PR #18's current head to PR #19 now reports 55 commits ahead and 0 behind; GitHub reports `mergeable: true`. No force update was used.

The latest source/test commit named in the PR description, `5e2f0650ddb02bd5043d6228730d79019077f3a0`, had cancelled runs for the FND-05 registry host workflow, Quantize and Lazy Chop regression workflows, firmware build, and feature matrices. On code head `d96806befc2b1daab6bdc2c856eb3cd43c131be7`, FND-05, Quantize, and Lazy Chop host tests passed; the feature matrix was skipped by its manual-only condition; the firmware build was cancelled. Later documentation-only commits advanced the live PR head, and no workflow runs were returned for the latest docs-only head at the last poll. CI is therefore **not yet fully verified** on the live PR head; a successful firmware build remains outstanding. Hardware validation remains outstanding. `migration/main` remains untouched; no PR has been merged.

## FND-05 exact-head validation and review checkpoint — 2026-12-12

Validation was refreshed against PR #19 head `e7afa1bdd42a3924d8f549cc9e491460eefdd958` (the head at the time of this checkpoint):

| Validation | Run | Result | Evidence |
|---|---:|---|---|
| FND-05 FX Registry Host Tests | #47 | **Passed** | Source-contract checks on the exact PR head |
| FND-04 Quantize Host Tests | #226 | **Passed** | Descendant regression workflow on the exact PR head |
| Lazy Chop Batch Insertion Host Tests | #188 | **Passed** | Descendant regression workflow on the exact PR head |
| Build Tracker CE Firmware | #379 | **Passed** | Original Tracker, Tracker+, and Tracker Mini firmware builds; PTFX and PSYN packaging; SD `System/` assembly; firmware and SD artifacts uploaded; PR download links posted |
| Migration Feature-Flag Matrix | #171 | **Skipped** | Workflow is configured for manual dispatch; this PR event did not run the matrix |

The successful firmware build and three successful host-test workflows supersede the earlier cancelled/no-run validation notes above. The full feature-flag firmware matrix has **not** been run. The FND-05 host test compiles and executes extracted registry conversion/count method bodies under both `MOD_RETRIGGER_FX` configurations, but that is not equivalent to building all firmware targets with the flag both enabled and disabled.

### Final diff review

The live PR comparison against `migration/shift-perform-track-scoped-pattern-length` reports **61 commits ahead, 0 behind**, with 20 changed paths. The changed paths comprise the specified registry/source/help/version touch points, the FND-05 host test and workflow, descendant workflow trigger/path adjustments, and migration documentation. No pattern/project serialization files, format-version constants, sequencer execution implementation for Step Jump/Condition, or Retrigger runtime/scheduler implementation are included. The SD help loader remains unchanged.

The implementation is consistent with the FND-05 scope and registry contract on the reviewed diff. The source-contract test is a useful static/source-derived contract check, not a full behavioral test of every UI path. In particular, the specification's proposed boundary-case exercises for popup/fill-list/pad-selection/cycling/previous-FX UI behavior, and its Synth/missing-SD help-fallback checks, are not demonstrated by the current host test. Those remain review/validation gaps rather than passed tests.

### Remaining FND-05 acceptance work

- Owner hardware validation on Tracker Plus remains outstanding. Inspect registry order, hidden Break Pattern, selection/cycling and previous-FX restoration, Step Jump/Condition help text, Synth help fallback, and SD version recognition.
- Decide whether to add focused behavioral tests for the UI selection/persistence paths or explicitly accept the present source-contract checks as the available host-test scope.
- Run full firmware feature-flag builds with `MOD_RETRIGGER_FX` both absent and present if the FND-05 acceptance requirement is to be satisfied literally.
- PR #19 remains open, draft, and unmerged. No merge is authorized. `migration/main`, CleanEdits, and upstream Polyend remain untouched.


## FND-06 implementation checkpoint — 2026-12-12

- Branch: `migration/fnd-06-pattern-format-migration`.
- Draft PR: [#20](https://github.com/Fischticks/tracker-ce_Migration/pull/20), based on FND-05 PR #19.
- The target baseline was verified at pattern format v8. The existing `PatternFileValidation` already accepts v10 layouts, and `fileManagerPattern.cpp` already preserves the original source version and version-gates reserved-byte initialization. FND-06 completes the shared v10 promotion and formalizes the metadata accessors without changing `strPattern` size or offsets.
- v7 `rezerwa1` legacy Master Multiplier remains compatible; v8 `rezerwa2/3` Pattern BPM is preserved; v9 defines Master Length 1×–8× in `rezerwa1`; v10 defines Pattern Change Normal/Cond.Reset in `rezerwa4`.
- Host tests compile the actual metadata helper bodies and check byte ownership/version rules. This is not a full file migration/CRC round-trip or hardware test.
- Stage 16 remains a separate descendant, with CleanEdits PR #25 as its source implementation guide. No PR has been merged.


## FND-06 exact-head validation checkpoint — 2026-12-12

On FND-06 PR #20 commit `cf24be8334e360e2b151b642ee53e85c2ba2516d`:
- FND-06 Pattern Format Migration Host Tests #49038544544: passed.
- FND-04 Quantize Host Tests #49038544491: passed.
- Lazy Chop Batch Insertion Host Tests #49038544501: passed.
- Build Tracker CE Firmware #49038544576: passed.
- Migration Feature-Flag Matrix #49038544509: skipped (manual dispatch).

This verifies the FND-06 host contract and default firmware build on that exact head. It does not establish real-file save/load/CRC round trips or hardware validation. PR #20 remains draft and unmerged.

## Stage 16 implementation checkpoint — 2026-12-12

- Branch: `migration/stage-16-pattern-flow-control`.
- Draft PR: [#21](https://github.com/Fischticks/tracker-ce_Migration/pull/21), based on FND-06 PR #20.
- CleanEdits PR #25 is the working implementation guide. The port adapts its sequencer behavior to the migration target's newer Performance Pattern Timeline, pending queued-pattern state, preload API, and Quantize-aware Shift + Pattern screen; it does not copy CleanEdits files wholesale.
- Runtime scope includes Master Length 1×–8×, Condition Reset, Pattern Change Normal/Cond.Reset, Step Jump, Condition, muted-track read-only Chance gating, queued destination reliability, active-length restart synchronization, and Shift + Pattern controls.
- Stage 16 host tests passed on code head `b724db4dda0cf1c5d74ae6e651f1e7b336e6fa7c` (run #49040664408).
- Quantize Host Tests #49040664497, Lazy Chop Batch Insertion Host Tests #49040664385, and the inherited Sample Boundary Capture host test (job #150846022157) passed.
- The standard firmware build #49040664387 passed for Original Tracker, Tracker+, and Tracker Mini. The build also passed the inherited MIDI Slot Select mapping and Performance Pattern Timeline host tests, built PTFX/PSYN content, assembled SD System content, and uploaded firmware and SD artifacts.
- Migration Feature-Flag Matrix #49040664399 passed all seven valid configuration builds plus the expected invalid-dependency check. The separate Sample Boundary Capture host-logic job also passed.
- PR #21 remains open, draft, and unmerged. Hardware validation remains owner-controlled and separate.


## Stage 16 exact-head validation checkpoint — 2026-12-12

Code head: `b724db4dda0cf1c5d74ae6e651f1e7b336e6fa7c`. The subsequent documentation checkpoint changes only migration documents and does not change firmware source.

| Validation | Run / job | Result |
|---|---:|---|
| Stage 16 Pattern Flow Control Host Tests | #49040664408 | **Passed** |
| FND-04 Quantize Host Tests | #49040664497 | **Passed** |
| Lazy Chop Batch Insertion Host Tests | #49040664385 | **Passed** |
| Sample Boundary Capture host logic | job #150846022157 | **Passed** |
| MIDI Slot Select mapping | Build #49040664387 | **Passed** |
| Performance Pattern Timeline | Build #49040664387 | **Passed** |
| Migration Feature-Flag Matrix | #49040664399 | **Passed — all 8 jobs** |
| Build Tracker CE Firmware | #49040664387 | **Passed — Original, Tracker+, Tracker Mini; PTFX/PSYN packaging and SD System assembly** |

Build artifacts (Build `b724db4`):
- [Firmware ZIP — Original Tracker, Tracker+, Tracker Mini](https://nightly.link/Fischticks/tracker-ce_Migration/actions/runs/49040664387/polyend-tracker-ce-firmware.zip)
- [Matching SD Card System ZIP](https://nightly.link/Fischticks/tracker-ce_Migration/actions/runs/49040664387/polyend-tracker-ce-sd-card.zip)
- Tracker+ firmware filename: `TrackerPlus_CE_b724db4.ptf`.

The build and automated tests do not establish hardware behavior. Owner testing remains outstanding for Master Length 1×/2×/8×, Condition Reset phase synchronization, Normal versus Cond.Reset queued changes, Step Jump targets, Condition probability/count modes, muted-track Chance behavior, active-length restart, and queued-destination changes during preload. PR #21 remains draft and unmerged.


## Perform-mode Step Jump regression — 2026-12-12

The owner reports that hardware testing of the Stage 16 build otherwise passed, but Step Jump destinations stopped being respected after entering the Perform screen. Source review isolated two Performance-mode gates that blocked the feature: Step Jump scheduling in `play_microStep` and deferred destination application in `switchRowStep`.

A focused correction now separates Step Jump from Condition FX mode gating:
- Step Jump is enabled outside Selection mode, including Perform playback.
- Condition FX remains bypassed in Perform mode.
- Muted-track Step Jump follows the same rule without enabling Condition evaluation.
- Deferred application, active Performance track-length clamping, Pattern Break precedence, and queued pattern-transition precedence remain intact.

Changed files are limited to `core/source/mtSequencer.cpp`, `tests/host/test_patternFlowControl.py`, and the Stage 16 / migration status documents. This correction is source-reviewed but awaits exact-head CI and owner hardware retest. PR #21 remains draft and unmerged; `migration/main` and all other repositories remain untouched.

## Stage 16 owner hardware validation confirmation — 2026-12-12

After the Perform-mode Step Jump correction, the owner tested `TrackerPlus_CE_713778c.ptf`, built from Stage 16 source head `2f11317d504dea7548d1b18f5168a15076be2228`, and confirmed that all behavior works as intended. Stage 16 is therefore hardware-validated on Tracker Plus. This later owner report supersedes the earlier pending-hardware wording in the initial Stage 16 checkpoint. PR #21 remains open, draft, and unmerged.

## Stage 17 implementation checkpoint — 2026-12-12

- Branch: `migration/stage-17-retrigger-pattern-fx`, created directly from the hardware-tested Stage 16 head `2f11317d504dea7548d1b18f5168a15076be2228`.
- Historical behavior source: CleanEdits PR #27; migration-specific source lineage is documented in the collaborative [Stage 17 migration audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Retrigger_FX/01_Research/Source_Audits/Stage_17_Migration_Source_Lineage_Audit.md).
- Initial implementation now includes the independent per-track scheduler, interval/mode decoding helpers, note and FX-only activation, event velocity, immediate note replacement, Roll precedence, lifecycle cleanup, conditional registry exposure, help text, and UI ranges/default/labels.
- Registry contract: 49 entries with Retrigger enabled; 48 with it disabled; Break Pattern remains the final hidden entry. The default `MOD_RETRIGGER_FX` flag was already enabled.
- Added Stage 17 Retrigger source/logic host tests and updated the FND-05 registry host test for both feature configurations.
- Updated inherited CI branch filters and added a Retrigger-off feature-matrix build with the other default features left enabled.
- Implementation documentation: [Stage 17 — Retrigger Pattern FX](stage-17-retrigger-pattern-fx.md).
- Automated validation, all three firmware builds, and owner Tracker Plus hardware validation remain pending on the current Stage 17 head. Draft PR #22 targets Stage 16 and remains open and unmerged.
- `migration/main`, Stage 16 PR #21, CleanEdits, and upstream Polyend remain untouched.

