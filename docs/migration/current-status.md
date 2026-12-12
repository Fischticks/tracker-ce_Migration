# Migration Status and Continuity Record

**Status date:** 2026-12-12  
**Current migration repository:** [Fischticks/tracker-ce_Migration](https://github.com/Fischticks/tracker-ce_Migration)  
**Accepted clean baseline:** `main` at `95333a0870c2722c15795f7596425e8e882ec3e1`  
**Last feature-code integration commit:** `9fa2a0fb8b85f8c75a6d53f2a101f85299d72f4e`  
**Continuity documentation:** added after the feature-code endpoint in the December 12 documentation-only commit; use the live [PR #18 head](https://github.com/Fischticks/tracker-ce_Migration/pull/18) as the current branch SHA.  
**Current stack endpoint:** PR [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19) — FND-05, draft and in progress  
**Merge policy:** All implementation PRs remain draft and unmerged. Do not merge without explicit owner authorization.

This is the first document to consult when resuming migration work. It records the current state of the whole migration, not just the branch or feature discussed most recently. Update it whenever branch order, implementation status, validation, PR state, or the next planned stage changes.

## 1. Executive status

The migration is **not at Quantize** and is **not at the beginning of the feature port**. The current staged implementation chain contains 16 migration branches and 16 open draft implementation PRs, from FND-01 through FND-05. The first 15 branches are the previously reconciled stack; PR #19 is the new FND-05 descendant.

The latest prior completed implementation stage is **Shift + Perform — Track-Scoped Pattern Length (PR #18)**. **FND-05 (PR #19) is now in progress** as the next descendant stage; it is not yet validated or complete. The next planned migration work from the authoritative master plan is:

1. **FND-05 — Pattern FX registry foundation**
2. **FND-06 — Pattern-format migration chain**
3. **Pattern Flow Control — historical CleanEdits PR #25**
4. **Retrigger Pattern FX — historical CleanEdits PR #27**
5. **Final integration and regression validation**

Do not invent a Stage 16 feature. FND-05 is now implemented on a focused draft branch/PR, with validation pending. FND-06 remains the next planned source-audit/specification stage after FND-05 review and acceptance.

## 2. Current branch and PR inventory

The ordered branch stack is:

| Order | PR | Stage | Branch | Current head |
|---:|---:|---|---|---|
| 1 | [#1](https://github.com/Fischticks/tracker-ce_Migration/pull/1) | FND-01 — Build configuration | `migration/fnd-01-build-config` | `aa4e1c2` |
| 2 | [#2](https://github.com/Fischticks/tracker-ce_Migration/pull/2) | FND-02 — Shift + Pattern framework | `migration/fnd-02-shift-pattern-framework` | `ee8e316` |
| 3 | [#3](https://github.com/Fischticks/tracker-ce_Migration/pull/3) | FND-03 — Pattern Settings + Pattern BPM | `migration/fnd-03-pattern-settings` | `5eb7973` |
| 4 | [#4](https://github.com/Fischticks/tracker-ce_Migration/pull/4) | FND-04 — Quantize | `migration/fnd-04-quantize` | `47afa4d` |
| 5 | [#8](https://github.com/Fischticks/tracker-ce_Migration/pull/8) | Preview Session foundation | `migration/preview-session-foundation` | `f6cd261` |
| 6 | [#9](https://github.com/Fischticks/tracker-ce_Migration/pull/9) | Sample Playback Boundary Capture | `migration/sample-boundary-capture` | `8f5a856` |
| 7 | [#10](https://github.com/Fischticks/tracker-ce_Migration/pull/10) | Lazy Chop | `migration/lazy-chop` | `951ba32` |
| 8 | [#11](https://github.com/Fischticks/tracker-ce_Migration/pull/11) | Stage 08 — Sample Instrument Effects | `migration/stage-08-sample-instrument-effects` | `b81bbd4` |
| 9 | [#12](https://github.com/Fischticks/tracker-ce_Migration/pull/12) | Stage 09 — Sample Instrument Modulation | `migration/stage-09-sample-instrument-modulation` | `8501f70` |
| 10 | [#13](https://github.com/Fischticks/tracker-ce_Migration/pull/13) | Stage 10 — MIDI Slot Select | `migration/stage-10-midi-slot-select` | `0577f08` |
| 11 | [#14](https://github.com/Fischticks/tracker-ce_Migration/pull/14) | Stage 11 — Performance FX Opt-In / Shift + Perform Recall | `migration/stage-11-performance-opt-in-snapshot` | `203d757` |
| 12 | [#15](https://github.com/Fischticks/tracker-ce_Migration/pull/15) | Stage 12 — Performance Snapshot / Actual Pattern Timeline | `migration/stage-12-performance-snapshot-timeline` | `8882621` |
| 13 | [#16](https://github.com/Fischticks/tracker-ce_Migration/pull/16) | Stage 13 — Pattern Editor Playhead / Filter Compatibility | `migration/stage-13-pattern-editor-playhead-filter-compat` | `d5170ba` |
| 14 | [#17](https://github.com/Fischticks/tracker-ce_Migration/pull/17) | Shift + Perform — Arming-Only Buffer | `migration/shift-perform-arming-only-buffer` | `f3cbac2` |
| 15 | [#18](https://github.com/Fischticks/tracker-ce_Migration/pull/18) | Shift + Perform — Track-Scoped Pattern Length | `migration/shift-perform-track-scoped-pattern-length` | `9fa2a0f` |
| 16 | [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19) | FND-05 — Pattern FX Registry Foundation | `migration/fnd-05-pattern-fx-registry-foundation` | `8fae4a9` |

All 16 implementation PRs are open and draft. PR #19 targets PR #18's branch and is the active FND-05 implementation. Validation-only PRs #5, #6, and #7 are closed and are not part of the implementation stack. No implementation PR is merged.

## 3. What the ancestry reconciliation actually did

The December 12 reconciliation was a **Git ancestry and shared-documentation/workflow operation**, not a feature-completion audit.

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
| FND-05 — Pattern FX Registry Foundation | Source changes implemented on PR #19; draft, not complete | Registry IDs/count, names, pointer tables, hint keys, selection guards, random-fill candidate mapping, SD help and version bump are in the branch. Host source-contract tests, feature matrix, Quantize/Lazy Chop regression tests, and three-target firmware builds are queued on the current head. Hardware validation outstanding. |

### Latest CI state after branch reconciliation

The latest pull-request event checks were polled on December 12. FND-01's PR check completed successfully. The PR checks for FND-02 through the final Shift + Perform branch were still **queued**, including the applicable firmware build, Quantize host test, Lazy Chop host test, feature-flag matrix, and sister-feature matrix. These queued runs are not passes or failures.

The relevant run IDs are:
- FND-02: #49011660802
- FND-03: #49012035977
- FND-04: #49012045369, #49012045380
- Preview Session: #49012052527, #49012052550, #49012052558
- Boundary Capture: #49012063845, #49012063864, #49012063944
- Lazy Chop: #49012071069, #49012071070, #49012071075, #49012071094, #49012071173
- Stage 08: #49012113691, #49012113713, #49012113717, #49012113729, #49012113753
- Stage 09: #49012120574, #49012120575, #49012120614, #49012120620, #49012120623
- Stage 10: #49012138698, #49012138717, #49012138725, #49012138726, #49012138753
- Stage 11: #49012146392, #49012146404, #49012146409, #49012146410, #49012146417
- Stage 12: #49012163961, #49012163963, #49012163968, #49012163972, #49012163974
- Stage 13: #49012173646, #49012173653, #49012173670, #49012173682, #49012173788
- Arming Buffer: #49012197015, #49012197027, #49012197077, #49012197086, #49012197111
- Track-Scoped Pattern Length: #49012203658, #49012203663, #49012203672, #49012203673, #49012203819

See [GitHub Actions](https://github.com/Fischticks/tracker-ce_Migration/actions) for live status. Re-poll before reporting current validation.

## 5. Remaining migration roadmap

The next feature work is defined by the accepted migration master plan in [ChatGPT_Prototyping — Tracker CE Migration Master Plan](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/Tracker_CE_Migration_Master_Plan.md). The following stages are **planned, not yet implemented on migration branches**.

### Stage 14 / FND-05 — Pattern FX Registry Foundation

**This is the active migration stage (draft PR #19).**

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

**Implementation status:** FND-05 source changes are on `migration/fnd-05-pattern-fx-registry-foundation`, draft PR [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19), based on PR #18. The implementation adds Step Jump and Condition registry entries but no execution behavior; Retrigger ID 53 is reserved and hidden. The source-contract host test compiles extracted registry values under both Retrigger flag configurations. Current validation is queued; do not call it passed until the exact PR head completes. See the [FND-05 implementation reference](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/03_Implementation/FND-05_Implementation_Reference.md) and [host-test report](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/07_Testing/FND-05_Host_Test_Report.md) for file-level changes and validation status.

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


## 10. FND-05 specification checkpoint — 2026-12-12

FND-05 owner decisions are settled. The authoritative specification and host-test plan are in [FND-05 — Pattern FX Registry Foundation](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Pattern_FX_Registry_Foundation_Specification.md); the accepted decisions are separately recorded in [FND-05 Design Decisions](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/02_Specifications/FND-05_Design_Decisions.md), and the implementation handoff is [Task 08](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Tracker_CE_Migration/05_Claude_Tasks/08_FND-05_Pattern_FX_Registry_Foundation.md).

Accepted registry contract:
- Step Jump = internal ID 51 / visible index 45.
- Condition = internal ID 52 / visible index 46.
- Retrigger ID 53 is reserved under `MOD_RETRIGGER_FX` but remains absent from the visible registry, names, pointer tables, and hint keys until Stage 17.
- FND-05 `FX_COUNT = 48` with `MOD_RETRIGGER_FX` both enabled and disabled; Break Pattern remains hidden at visible index 47.
- Add `STEP_JUMP` and `CONDITION` help sections and bump both SD content version values from `20261202` to `20261212`.
- Stage 17 help will use PR #27's Sample/Synth/MIDI destination semantics; PR #25's Pattern wording is treated as inconsistent with the later behavior.

The source audit covered all 87 `core/interface` and 74 `core/source` C++/header files, plus a targeted eight-file non-core spot-check. No direct registry consumers were found in those eight additional files; this was not a full repository-wide textual search.

**Implementation status:** FND-05 is in progress on draft PR [#19](https://github.com/Fischticks/tracker-ce_Migration/pull/19), branch `migration/fnd-05-pattern-fx-registry-foundation`, based on PR #18 head `3c022ff360124779812b7f773db6ecbe1beb9b9a`. The latest verified PR head is `8fae4a965a68557975c685834da28f6fea594315` (31 commits; 16 changed files). Exact-head workflow runs currently queued: FND-05 host tests #49020537687, Quantize host tests #49020537758, Lazy Chop sister-feature matrix #49020537831, firmware build #49020537675, Lazy Chop batch host tests #49020537724, and migration feature-flag matrix #49020537739. The feature-flag matrix includes one skipped Boundary Capture job; no pass is claimed for any queued job. Hardware validation remains outstanding. `migration/main` remains untouched; no merge has been performed.
