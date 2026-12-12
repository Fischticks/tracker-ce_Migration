# Migration PR and Build Order

This document is the authoritative sequence for the staged migration pull requests. Keep it updated whenever a new migration stage is prepared so a completed feature cannot be left out of the integrated build.

## Current stack

| Order | PR | Feature / branch | Base |
|---:|---:|---|---|
| 1 | #1 | FND-01 — `migration/fnd-01-build-config` | `main` |
| 2 | #2 | FND-02 — `migration/fnd-02-shift-pattern-framework` | FND-01 |
| 3 | #3 | FND-03 — `migration/fnd-03-pattern-settings` | FND-02 |
| 4 | #4 | FND-04 — `migration/fnd-04-quantize` | FND-03 |
| 5 | #8 | Preview Session foundation — `migration/preview-session-foundation` | FND-04 |
| 6 | #9 | Sample Playback Boundary Capture — `migration/sample-boundary-capture` | Preview Session |
| 7 | #10 | Lazy Chop — `migration/lazy-chop` | Boundary Capture |

The PR numbers are not the execution order; the order above is. PRs #1–#4, #8, #9, and #10 are intended to remain stacked and draft until the owner reviews and authorizes merges. Do not merge or retarget them as part of routine sequencing work.

## Build-trigger policy

The main firmware workflow must use the following branch filters for both `push` and `pull_request`:

- `main`
- `migration/**`

This makes every current and future migration branch eligible for the standard firmware build without requiring a per-branch edit to the trigger list. Preserve this wildcard when editing `.github/workflows/build.yml`.

The standard workflow builds Original Tracker, Tracker+, and Tracker Mini, bundles the PTFX and PSYN components, assembles the SD-card `System/` content, and publishes firmware/SD-card artifacts. Feature-specific host tests and feature-flag matrices remain separate checks; the standard build does not replace them.

## Rules for every future stage

1. Create each feature branch from the immediately preceding integration branch unless the feature is explicitly independent.
2. Open its PR against that same preceding branch. Do not target `main` merely because it is the repository default.
3. Keep each feature's scope separate. A shared foundation may be a prerequisite without absorbing the dependent feature's identity.
4. Add the new stage to the ordered table above and record its branch, PR, base, dependencies, and validation evidence.
5. Confirm that the main firmware workflow still contains `main` and `migration/**` under both `push` and `pull_request`.
6. Add or retain feature-specific host-test and feature-matrix workflows where appropriate, and verify that they run on the feature branch.
7. After any workflow or build-configuration change, inspect the Actions runs for the new head commit. A successful run on an earlier commit does not validate the updated head.
8. Keep implementation, CI validation, user hardware validation, PR status, and merge status as separate facts.

## Current integration checkpoint

Lazy Chop's branch is eight commits ahead of the Boundary Capture branch and has no divergence from it. Its implementation and Tracker Plus hardware validation are already complete per user report. The missing work was placing that tested branch into the PR sequence and ensuring the standard build workflow recognizes the new stack stage.

No merge is authorized by this document.
