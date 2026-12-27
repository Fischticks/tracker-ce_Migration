# Harmony persistence (`harmonyData`)

Applies to builds with `MOD_CHORD_PAD_HARMONY` (Tracker Plus). Without the flag none of this code is compiled and no file is read or written.

## What is stored
The complete Harmony state of a project: current settings and per-position constraints (Auto, Lock, Lock + voicing, degree anchors), the settings behind the progression on screen, the progression (chords, slash basses), the exact notes, locked chords and locked notes, and the counters / seeds. The notes are the ground truth: opening a project never runs the generator and never reinterprets a chord.
Not stored: pad mode (Default / Harmony), the Config screen's focus and column, the last failure message.

## Where
`patterns/harmonyData`, next to `patternsMetadata` and `kitsData`, in the Workspace and in each project folder. `project.mt` is unchanged. A pristine state (nothing generated, default settings, no locks) has no file.

## Lifecycle (`core/FileManager/HarmonyStorage.*`, logic in `core/interface/harmony/harmonyStore.*`)
| Event | Behaviour |
|---|---|
| New project | model reset to defaults |
| Project open | read project file, replace the model, mirror into the Workspace |
| Workspace resume | read the Workspace file |
| Workspace autosave | extra step after kits; writes only when the state differs from what last reached storage |
| Project Save / Save As | writes the file for the target project name; a failed write fails the save (`operationError`) |
| Unsaved-changes prompt / autosave trigger | `isProjectChanged()` also reports Harmony changes (compared by fingerprint) |
| Rename / Save As | the model is **not** touched (the old behaviour wiped it when the project name changed) |

Writes go through a `.tmp` staging file; a missing main file with a complete staging file is recovered on load.

## Compatibility rules
Container header 16 B (`HARM`, version, header size, total size, CRC-32), then records `tag u16 | version u8 | flags u8 | length u16 | payload`. Tag bit 15 = critical.
* add a field: append to the record; older readers ignore the tail
* change a field: bump that record's version
* new feature: new tag (reserved: `0x0007` influence profile, `0x0008` structural chords, `0x0009` extra generation settings)
* ids in the file are persistent table indices (quality, function, scale, preset, constraint kind), never raw enum values; tables are append-only (see `harmonyPersist.cpp`, frozen by `test_harmonyPersist.cpp`)

A file this firmware cannot represent (newer container/record version, unknown critical record, unknown id, or anything larger than 1 KB that is a consistent HARM container) is **preserved**: the model starts at defaults and the original bytes are copied back unchanged on the next save, as long as the user has not changed the Harmony state. The bytes stay in the Workspace file (or the project file), never in RAM. A damaged file (bad CRC, truncated, not a container) is discarded. A well-formed file with unknown optional records loads normally and is also written back unchanged until the state is edited.

## RAM
Fast RAM (`SRAM_DTC`) is full on the Tracker Plus, so the working set lives in external RAM: one 1 KB scratch buffer, one `PersistentState`, three fingerprints and one path (about 1.7 KB in total).

## Tests
`tests/host/test_harmonyPersist.cpp` (codec, model export/import), `tests/host/test_harmonyStore.cpp` (file layer and lifecycle on an in-memory file system with fault injection). The platform adapter (`HarmonyStorage.cpp`) is compiled by the firmware build only; it has not been run on a card.

## Task 08 addendum: vocabulary byte and new ids

- SC (current settings) and SG (generated settings) records gain one appended byte after the 12 constraint pairs: the
  chord vocabulary (0 Diatonic, 1 Expanded). Record version stays 1 (append-only rule). A 35-byte record written by earlier
  firmware loads as Diatonic; a value >= 2 makes the file Unsupported (preserved untouched).
- `kQualityById` gains Sus2 = 12, Dom7Sus4 = 13, Quartal3 = 14, Quartal4 = 15; `kFunctionById` gains Approach = 8,
  Prolongation = 9, Sustain = 10. Frozen; add new values at the end only.
- Older firmware reading a file that uses these ids reports it Unsupported rather than misreading it.

## Task 10 addendum: influence byte
- SC/SG records gain a second appended byte after the vocabulary byte: the influence profile (0 None, 1 Evans, 2 Debussy);
  36 -> 37 bytes, record version unchanged. A record without it (written by Task 08 firmware) loads as None; a value >= 3
  makes the file Unsupported.
- `kFunctionById` gains Planing = 11 (frozen).

## Task 11 addendum: Structural constraint kind
- Constraint kind 4 = Structural (arg must be 0), appended to the frozen kind list; Config option 17. The chord it keeps is
  stored in the existing LK (locks) record exactly like a Lock; the kind is what makes it structural. Files from earlier
  firmware never contain kind 4; older firmware reading kind 4 reports the file Unsupported and preserves it untouched.

## Task 13 addendum: structural degree anchors
- Constraint kind 4 now accepts arg 1..14 = a structural **degree** anchor, arg = 1 + (degree * 2 + seventh); arg 0 stays the
  captured Structural chord. Config options 18..31 (kAnchorOptions is now 32). A degree structural anchor stores no chord in the
  LK record (the chord follows from key + degree). Arg > 14 makes the file Unsupported. Files from Task 11/12 firmware (arg 0 only)
  load unchanged; older firmware reading arg != 0 reports Unsupported and preserves the file.

## Task 14 addendum: new presets
- `kPresetIndexById` grows from 7 to 15 entries (ids 8..15 = engine presets 7..14), identity-mapped and frozen. Files that
  select a new preset are written with the same preset byte; older firmware (7 presets) reads src > 7 as Unsupported and
  preserves the file. No record layout change. Presets contain no stored chords; they are rebuilt from the table.

## Task 16 addendum: preset families
- `kPresetIndexById` grows from 15 to 24 entries (ids 16..24 = engine presets 15..23), identity-mapped and frozen. Same rule
  as Task 14: older firmware reads a larger preset byte as Unsupported and preserves the file.

## Task 17 addendum: density levels and cadence flavours
- Vocabulary byte: ids 2 (Expanded Light) and 3 (Expanded Rich) are now valid (kVocabCount 4); ids >= 4 stay Unsupported.
  Older firmware reads 2/3 as Unsupported and preserves the file.
- Cadence byte (= Ending + 1): ids 7..9 (Tritone, Backdoor, Minor plagal) are now valid (kEndingCount 9). No record layout change.
- Substitute chord edits the generated progression only; nothing new is stored.

## Task 18 addendum: preset families
- `kPresetIndexById` grows from 24 to 34 entries (ids 25..34 = engine presets 24..33), identity-mapped and frozen; same rule as Tasks 14/16.
