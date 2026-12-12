# FND-06 — Pattern-Format Migration Chain

**Status:** In Progress — implementation on `migration/fnd-06-pattern-format-migration`  
**Prerequisite:** FND-05 Pattern FX Registry Foundation  
**Reference implementation:** [CleanEdits Pattern Flow Control PR #25](https://github.com/Fischticks/tracker_ce_CleanEdits/pull/25)

## Purpose

Promote the migration target's existing shared pattern format from v8 to v10 before implementing Stage 16 Pattern Flow Control. Preserve the existing FND-03 Pattern BPM lineage and the historical ownership of each reserved metadata byte.

## Verified target baseline

At the FND-05 head:
- `PATTERN_FILE_VERSION` is 8.
- `strPattern` already contains `rezerwa1` through `rezerwa4`; the structure size is unchanged.
- `rezerwa2` / `rezerwa3` already store Pattern BPM (little-endian) from FND-03.
- `core/include/patternFileValidation.h` already accepts pattern versions through v10 and recognizes the existing v5 legacy and current layouts.
- `fileManagerPattern.cpp` already captures the original source version, initializes reserved bytes by version, and promotes older files without overwriting newer supported source versions. Its comments still described this as an intermediate v8 stage.

## Shared format contract

| Version | Reserved-byte meaning | Migration rule |
|---|---|---|
| v7 | `rezerwa1`: historical Master Multiplier, raw 0–3 (1×–4×) | Preserve for v7+; zero for earlier files |
| v8 | `rezerwa2` low byte and `rezerwa3` high byte: Pattern BPM; zero means OFF | Preserve for v8+; zero both bytes for earlier files |
| v9 | `rezerwa1`: Master Length raw 0–7 (1×–8×) | Preserve the existing v7 byte; interpret legacy 0–3 values compatibly |
| v10 | `rezerwa4`: Pattern Change, 0 = Normal, 1 = Cond.Reset | Preserve for v10; initialize to Normal for earlier files |

The on-disk `strPattern` layout and byte offsets do not change. The format version is shared across feature-flag configurations; metadata validity must not depend on `MOD_PATTERN_BPM` or other build flags.

## Implementation

- `core/source/mtStructs.h`: set `PATTERN_FILE_VERSION = 10` and document the shared v7–v10 lineage.
- `core/source/mtSequencer.h`: add clamped Master Length getters/setters and normalized Pattern Change getters/setters over the existing reserved bytes. Keep FND-03 Pattern BPM helpers unchanged.
- `core/FileManager/fileManagerPattern.cpp`: retain the source-version-based legacy translation and reserved-byte initialization, update the explanation to the now-current v10 chain.
- `core/include/patternFileValidation.h`: retain its existing v10 acceptance limit and layout validation; no structure-size change is required.
- `tests/host/test_patternFormatMigration.py` and `.github/workflows/fnd-06-pattern-format-host-tests.yml`: compile the actual metadata helper methods and assert version/byte ownership and compatibility contracts.

## Acceptance criteria

- New saves advertise pattern format v10.
- v5 and earlier legacy translation behavior remains unchanged.
- v7 Master Length values 0–3 remain interpreted as 1×–4×.
- v8 Pattern BPM bytes remain intact and are not reset by the v9/v10 promotion.
- v9 Master Length supports 1×–8× using `rezerwa1`.
- v10 Pattern Change supports Normal and Cond.Reset using `rezerwa4`.
- v5/v6/v7/v8/v9 inputs promote to v10 with only bytes introduced after their source version initialized.
- v10 input retains its metadata; unsupported future versions are rejected by validation.
- `sizeof(Sequencer::strPattern)`, pattern-size constants, and CRC/file layout remain unchanged.
- Host tests and the full Original Tracker / Tracker+ / Tracker Mini firmware build pass.

## Validation distinctions

The host test is a source-contract and compiled-helper test. It does not by itself prove real-file migration, save/load round trips, CRC compatibility, or hardware behavior. Those require integration tests and owner hardware validation after Stage 16 is built.
