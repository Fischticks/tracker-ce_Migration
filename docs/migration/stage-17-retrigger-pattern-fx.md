# Stage 17 — Retrigger Pattern FX

**Status:** Implementation underway; automated validation and Tracker Plus hardware validation pending  
**Branch:** `migration/stage-17-retrigger-pattern-fx`  
**Base:** Stage 16 hardware-tested head `2f11317d504dea7548d1b18f5168a15076be2228`  
**Historical source:** [CleanEdits PR #27](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/27)  
**Migration source audit:** [Stage 17 Migration Source-Lineage Audit](https://github.com/Fischticks/ChatGPT_Prototyping/blob/main/Retrigger_FX/01_Research/Source_Audits/Stage_17_Migration_Source_Lineage_Audit.md)

## Scope

Migrate the independent Retrigger Pattern FX from the historical CleanEdits implementation into the current migration branch. Retrigger is a separate FX command and does not alter the existing Roll behavior when Retrigger is absent.

The migration implementation preserves Stage 16 Pattern Flow Control and the FND-05 FX registry architecture. It does not change pattern serialization, pattern structure, or the pattern-file format version.

## Behavior contract

- Stored parameter bands:
  - Normal: `0x01–0x40`
  - Rising: `0x41–0x80`
  - Falling: `0x81–0xC0`
- Decoded interval: `0x01–0x40`; default `0x10`.
- One decoded interval unit is 3 uSteps: `0x10` is 48 uSteps and `0x40` is 192 uSteps.
- UI labels show two-digit uppercase hexadecimal. Rising is prefixed `R`; Falling is prefixed `F`.
- Normal preserves velocity. Rising and Falling change velocity by 8 percentage points per event in the normalized 0–100 volume domain, clamped at 100 / 0. The first event preserves the captured reference; later events move by one increment.
- Note-triggered activation captures the new note's source velocity and waits one complete interval before its first Retrigger event.
- FX-only activation captures the current effective sample volume and fires its first event immediately.
- Each event sends note-off immediately before the replacement note-on. No half-interval note gate or independently timed Retrigger note-off is introduced.
- Retrigger takes precedence over Roll regardless of FX slot order. When both Retrigger slots are populated, FX column 1 is selected.
- Performance Step Repeater and Arp retain their existing scheduler priority ahead of Retrigger. Roll remains after Retrigger.
- Retrigger state is independent per track and is released/reset on note replacement, explicit pattern note-off, FX Off / same-slot replacement, cancellation, track deactivation, and mute.
- Retrigger intervals can span ordinary track-step boundaries. Stage 16 deferred Step Jump and Condition logic remains intact.

The 8-point velocity progression is carried forward from the merged historical implementation. It remains subject to owner validation on the current migration build; this migration document does not convert a prototype curve into a new user-approved requirement.

## Registry and feature flag

- Internal FX ID 53 was reserved in the migration baseline.
- `MOD_RETRIGGER_FX` was already enabled in the default `custom-firmware.mk`; no default flag change is required.
- Enabled registry: 49 entries; Retrigger is visible at index 47 and hidden Break Pattern remains at index 48.
- Disabled registry: 48 entries; Break Pattern remains hidden at index 47.
- Stock indexes 0–44 and Stage 16 Step Jump / Condition indexes 45–46 are unchanged.
- `FX_MAX` remains 49. The global `FX_VALUE_MAX` remains unchanged; Retrigger uses its per-FX maximum of `0xC0`.
- The SD help-key table and `fx_hints.txt` include Retrigger immediately before Break Pattern.
- Retrigger is excluded from Random FX selection.
- The feature-off configuration must compile without the enum, runtime state, visible registry entry, help key, or UI references.

## Source files and responsibilities

| File | Responsibility |
|---|---|
| `core/source/mtSequencer.h` | Conditional per-track Retrigger state and helper declarations; retains reserved ID 53. |
| `core/source/mtSequencer.cpp` | Activation, FX-only handling, independent countdown, event velocity, note replacement, Roll precedence, mute/deactivation/cancellation cleanup, and scheduler integration. |
| `core/source/retriggerFxLogic.h` | Pure encoded-value decoding, interval conversion, and event-volume progression shared by runtime and host tests. |
| `core/source/mtSequencer_patternEdit.cpp` | Per-FX min/max/default, mode-aware label, and Random FX exclusion. |
| `core/source/mtStructs.h` | Conditional 48/49 registry count; one hidden final FX remains. |
| `core/interface/core/interfaceDefs.h` | FX ID/name/short-name/pointer arrays. |
| `core/interface/core/interfaceFxDesc.h` | Conditional ordered Retrigger help key. |
| `sd-card/System/Text/fx_hints.txt` | Retrigger and Synth help sections. |
| `tests/host/test_retriggerFx.py` | Compiles and tests the actual pure helper header; checks runtime scheduler, source volume, replacement order, lifecycle, and Stage 16 compatibility. |
| `tests/host/test_fxRegistry.py` | Tests enabled/disabled registry mappings, arrays, labels, pointer tables, and help-key alignment. |
| `.github/workflows/stage-17-retrigger-host-tests.yml` | Runs Stage 17 logic, registry, and Stage 16 regression host tests. |
| `.github/workflows/build.yml` | Adds Stage 17 to inherited Lazy Chop, MIDI Slot Select, and Performance Pattern Timeline host-test branch allowlists. |
| `.github/workflows/fnd-04-quantize-feature-matrix.yml` | Adds Stage 17 and an enabled-default configuration with only Retrigger disabled. |
| FND-05 / FND-06 / Stage 16 host workflows | Allows inherited registry, pattern-format, and Pattern Flow tests on a PR targeting Stage 16. |

## Dependencies and source overlap

- Runtime dependency: the existing Pattern FX / sequencer infrastructure.
- Migration dependency: FND-05 registry foundation and FND-06 pattern-format baseline; Stage 16 is the direct parent.
- No new pattern-data field, reserved pattern byte, CRC change, or pattern-format version is introduced.
- The principal source overlap is `core/source/mtSequencer.cpp`, which Stage 16 changed for Condition gating, muted-track control processing, deferred Step Jump, and queued Pattern Flow transitions. Those Stage 16 paths are preserved; Retrigger is inserted as an independent scheduler after Arp and before Roll.
- The registry extension is conditional and retains the existing stock ordering and hidden Break Pattern contract.

## Validation plan

### Automated

- Compile the pure Retrigger logic helper and test all mode-band boundaries, interval conversions, first-event reference, 8-point increments, and clamps.
- Run the updated FND-05 registry host test with Retrigger enabled and disabled.
- Run Stage 16 Pattern Flow Control host tests.
- Run inherited FND-04 Quantize, Lazy Chop, MIDI Slot Select, Performance Pattern Timeline, and Sample Boundary Capture tests.
- Run the feature-flag matrix with Retrigger enabled by default, disabled while other defaults remain enabled, and all custom features disabled.
- Build Original Tracker, Tracker+, and Tracker Mini firmware and package SD System content.

### Tracker Plus hardware

- Normal interval and unchanged velocity.
- Rising/Falling progression and upper/lower clamps.
- `0x10` = 48 uSteps and `0x40` = 192 uSteps, including events across track-step boundaries.
- FX-only activation, short-hit decay reference, and immediate first event.
- Note-triggered activation and first-event delay.
- Retrigger-over-Roll precedence in either FX slot order; existing Roll unchanged when Retrigger is absent.
- Same-slot FX-only replacement, different-slot takeover, direction changes, and new-note restart.
- Immediate note-off before note-on; no half-interval gate.
- Stop, explicit note-off, FX Off, slot replacement, track mute/deactivation, and cancellation without stuck notes.
- Sample, MIDI, and Synth destinations.
- Step Jump while Retrigger spans a step boundary.
- Arp and Performance Step Repeater coexistence / priority.

## Implementation record

- Branch created from Stage 16 head `2f11317d504dea7548d1b18f5168a15076be2228`.
- Initial runtime / registry / help implementation commit: `fb7a98e81f1279fb04aa4f30294b41dcf5b7ee98`.
- Repeated note-dispatch sanitization commit: `64f36a941ec58bf2abfed7687a0f06987cc0a7bb`.
- Conditional registry test, Retrigger logic test, and inherited CI updates are on this branch.
- Automated test execution and firmware builds have not yet been confirmed on the current head.
- Draft PR #22 targets Stage 16 and remains open and unmerged. Stage 16 PR #21 remains open and draft; `migration/main`, CleanEdits, and upstream Polyend remain untouched.

Stage 17 is not complete until the automated checks pass, all three firmware targets build, and the owner confirms Tracker Plus hardware behavior. Stage 18 remains the final migration integration and regression close-out.
