# Instrument Kit Mode — framework reconciled with the accepted design

Branch **V004**. `MOD_INSTRUMENT_KITS` is included in `CUSTOM_DEFINES` by default; there is no per-build Kit option. V003 is the Kit-free CE compatibility baseline. Companion specifications live in
`Fischticks/ChatGPT_Prototyping` under `Instrument_Kits/` (Design_Decisions, Feature_Concept, Kit_Trigger_Architecture, Kit_Editor_UI,
Design_History); they are authoritative for intended behaviour and are not copied here. Status labels: **Implemented** = in this
branch and compiled; **Host-tested** = covered by `tests/host/test_instrumentKits.cpp`; **Not verified** = no automated or hardware
evidence. Hardware validation is called out explicitly below; code-level verification and device validation are tracked separately.

Task 01 (this revision) reconciled the first-pass framework (commit `888b1db`) with the accepted design. What changed is listed in
section 12.

## 1. What this is

Kit Mode is an **overlay on the existing Pattern Editor**, not a separate performance screen. It remaps only the eight physical
function buttons and their labels: normal context selects Pads 1-8, holding Shift selects Pads 9-16, and holding Instrument selects
Kits 1-8. The Pattern view and its other controls remain visible and active. A second Shift+Instrument chord opens the separate Kit
Editor module. Each pad ("member") stores optional Note, Velocity, Instrument, FX1, FX2. A press is resolved **once** and the same
resolved data goes to whichever of three consumers is active: Audition, Step Recording, Realtime Recording. The Kit Editor shell and parameter-editing controls are implemented in source. The user has hardware-tested the entry/navigation flow, temporary Pad/Kit selector contexts, and Copy/Paste/Delete actions. The latest pad-value, audition, instrument-order, octave-jog, and description-layout refinements are source-only pending a new manual build and hardware validation.

## 2. Data model — Implemented, Host-tested (`core/source/kitData.{h,cpp}`)

- 8 kits × 16 members. `Member` is 8 bytes: flags (`kHasNote/Instrument/Velocity/Fx1/Fx2`), note, instrument, velocity, fxType[2],
  fxValue[2]. Every field is optional and carries its own presence flag.
- `Kit` = type + flags + kit-level synth instrument + 16 members. Storage: `store[8]` = 1,056 B in `EXTERNAL_RAM` (`__NOINIT`).
- **Unused kits have no type (IK-D29).** `KitType` is `None / Sample / Midi / Synth`; there is no implicit Sample type and no
  "initialised" flag. A kit is *unused* when its type is `None` and it holds no data. `kits::reset()` and `resetKit()` return to that
  state.
- **The first valid instrument assignment sets the type** (`assignInstrument`). A later assignment of a different type is rejected
  (`kAssignTypeMismatch`). Sample assignment creates a default Note if none exists (IK-D30); MIDI creates none; Synth sets the kit-level
  shared Synth and creates no member data. Delete/reset of a kit returns it to untyped.
- **Selecting a kit never types a kit and never dirties the project.** There is no longer any "select/initialise" operation.
- **Event identity:** `eventId = 1000 + kit*16 + member` (1000..1127), independent of instrument and note, disjoint from pad sources
  (0..47) and MIDI-note sources (100..227). Two members sharing instrument and note stay distinct.

## 3. Persistence — Implemented, Host-tested (`core/FileManager/KitsStorage.{h,cpp}`)

A **sidecar file**; the project file and `PROJECT_FILE_VERSION` are **not** changed, so old projects and old firmware are unaffected.

| Location | Path |
|---|---|
| Workspace | `Workspace/patterns/kitsData` |
| Project folder | `<path>/<name>/patterns/kitsData` |

- Header `KITS` + **version 2** + counts + size + checksum, then 8 kits. **The sidecar version was raised from 1 to 2** because in
  v1 type value 0 meant Sample; in v2 it means untyped. A v1 file is rejected (kits load empty) rather than misread. v1 was only ever
  produced by the first-pass build behind the off-by-default flag, never by a release. Wrong id/version/size/checksum rejects the whole
  file; out-of-range values are cleared by `sanitize()` (which also clears a stray synth flag on a non-Synth kit).
- Hooks (unchanged): save → project folder, open → RAM + workspace, workspace load, new project → `kits::reset()`.
- No data in any kit → no file is written and a stale one is removed, so a project that never used kits is unchanged.
- Not persisted: the currently selected kit and the last-played pad per kit (runtime only).

### Save scheduling and error handling (source-reviewed, syntax-checked, host-tested tracking logic only)

- **Change detection:** `kits::hasUnpersistedChanges()` compares the live store with an exact copy of what last reached storage
  (1,056 B + a flag, external RAM). It sees every mutation path without instrumenting the editor, and is exact (the sidecar
  checksum is a weak rotate-xor and is not used for this). Unchanged kits cause no write. `isProjectChanged()` includes it, so
  unsaved-changes prompts and the autosave gate also see kit edits.
- **Workspace autosave:** a new `saveKitsFile` step in the existing `WorkspaceProjectSave` state machine (after the project file,
  before finish), run only when kits are pending. There is no separate timer; it rides the existing ~10 s autosave. The kit write is
  one small synchronous SD write inside one `cFileManager::update()` step, exactly like the other autosave steps; the File Manager
  already runs it only when no other operation is active and the sequencer is not rendering, and honours `workspaceSaveSuspended`.
  The SD file system here is synchronous (SdFat), so the write can stall the main loop for the duration of the SD access (normally
  milliseconds, occasionally longer during card housekeeping); audio is not produced by the main loop. No latency guarantee can be
  given from source; this is **unverified on hardware**.
- **Failure handling:** `writeImage()` writes a staging file (`kitsData.tmp`), checks the byte count, replaces the old file, and
  returns success. A failed or interrupted write keeps the kits pending (`markPersistenceUnknown`), so the next autosave retries. If
  the main file is missing but a complete staging file exists (interrupted between remove and rename), load recovers from it.
- **Project Save / Save As:** the final copy step writes the live kits to `patterns/kitsData` of the current project name (the new
  name for Save As), independent of the workspace state and of any UI flag. If that write fails the save ends with `fmSaveError`
  and the project is not reported as saved. Projects without kits remove/skip the file as before.
- **Open / New:** open reads the project sidecar (missing or invalid = empty kits), mirrors it into the workspace, and stays pending
  if the mirror write fails; new project resets all kits and only trusts the cleared workspace if no kits file survived.

## 4. Trigger architecture — Implemented, Host-tested

`kits::trigger(kit, member, currentTrackerInstrument, mode, sink, &resolved)` is the **single entry point** for Audition, Step
Recording and Realtime Recording. It runs `kits::resolve()` once, then calls exactly one `ModeSink` method (`audition`,
`stepRecord`, `realtimeRecord`) and only when the result is `kResolveOk`. Resolution and mode-specific execution are separate; the
sink is implemented by the module (`KitModeSink` in `fKitMode.cpp`). The host tests prove all three modes receive an identical
`Trigger` and that members that cannot sound reach no mode.

Resolution rules (IK-D31 and related), `resolve()`:

| Case | Result | Behaviour |
|---|---|---|
| 1. Member without a Note | `kResolveNoNote` | valid, **silent**, nothing written; stored data kept |
| 2. Note without explicit instrument | `kResolveOk` | uses the currently selected Tracker instrument (`lastUsedInstrument`) |
| 3. Synth kit with no shared Synth | `kResolveSynthUnassigned` | not played; nothing invented; recorded as a case (section 9) |
| 4. FX-only member | `kResolveNoNote` | valid, preserved, silent (see deferred D) |
| 5. Entirely empty member | `kResolveEmptyMember` | nothing happens |

Sample is **never** redirected to MIDI. In a Synth kit a member instrument is ignored and the kit's shared Synth is used.

### Held events and kit switching (IK-D43) — Host-tested logic, Not verified on device

`HeldTable` keeps, per physical button, the `Trigger` captured at press. Release uses that stored identity, never recomputes it.
Switching kits calls `cutOffAll()`: every held event is closed immediately with its own stored identity and the table is cleared, so
a late physical release finds nothing and cannot stop a newer event on the same instrument/note (the new kit's event has a different
`eventId`). Recording is not stopped or interrupted by a kit switch; held realtime events are closed with a normal recorded note-off
(my choice, section 9).

## 5. Audition = Pattern Preview — Implemented, **Not verified on device**

The existing Preview path is reused. `Sequencer::kitAudition()` injects a synthetic step (built by the same function Step
Recording uses) at the single pattern-step read in `play_microStep`, and starts ordinary selection playback (`playSelection()`) on a
one-step selection; the sequencer `selection` is saved and restored around the call. It never writes Pattern data, undo history, the
recording position or Pattern selection (code inspection only; **not** host-testable).

Obstacles found in the existing Preview path, with the narrowest adaptation used:

- `playSelection()` returns early while the pattern is playing normally. Adaptation: when playing and not recording, Audition falls back
  to a direct note-on/off (`Direct`), with a held-button note-off. While recording during playback Audition returns
  `UnavailableWhileRecording` (the direct path would record, as `handleNoteOn` records whenever `isRec()`).
- Preview plays one step and stops; there is no hold-until-release. Kit audition therefore sounds one step, as Preview does.
- A Sample member on a non-Sample track is refused, never redirected.
- No Note → no sound (resolution stage).

## 6. Step and Realtime Recording — Implemented, **Not verified on device**

**Confirmed policy — Kit Step Recording replaces the entire destination note event** (Note, Instrument, Velocity, FX1, FX2): no
merge, no fill-empty. The destination step is cleared (`clearStep`) and rebuilt from the member only; an absent optional field stays
absent, so no stale destination value survives. This is specific to Kit Step Recording. (The host test models this exactly through
`toStepEvent`, including stale-field clearing; the real `kitStepEntry` is not host-testable.) Step entry still applies the ordinary
Step Quantize target, stores a Pattern undo revision, and a Step Quantize micromove is applied after the replacement. Whether
whole-event replacement should reset a pre-existing micromove is my judgment: it is reset, then the Step Quantize value is applied.
An entirely empty member in Step Recording is a no-op (does not erase the destination) — unspecified by the design (section 9).

Realtime Recording keeps its ordinary Live Record Quantize and remains non-destructive: it writes only to empty steps, as before.

Step and Realtime Quantize behaviour is unchanged by the kit code but **not** verified on device. Kit events are monophonic on the
cursor track in all three modes (concurrent pad presses share it).

## 7. Input and Kit Editor — Framework and editor controls implemented in source; staged hardware validation

**Pattern-view Kit Mode overlay** (`fPatternEdit.cpp` + `fKitMode.cpp`):

- The first Shift+Instrument chord enters Kit Mode without deactivating Pattern Editor or changing its screen.
- Only the eight physical function-button assignments and their bottom-screen labels are remapped.
- No performance columns, replacement screen, or full-screen Audition view are created.
- With neither modifier held, buttons 1-8 trigger Pads P01-P08.
- While Shift is held, buttons 1-8 trigger Pads P09-P16. Releasing Shift returns to P01-P08.
- While Instrument is held, buttons 1-8 select Kits K1-K8. Releasing Instrument returns to the current Pad bank.
- The labels show the same context as the button assignments: P01-P08, P09-P16, or K1-K8.
- The Pattern view, cursor, playback, recording state, and non-function-button Pattern controls remain in place.
- The initial entry chord is latched until both modifiers have been released. A subsequent Shift+Instrument chord opens the Kit Editor.
- Leaving Pattern Editor releases held Kit members and clears the overlay state.

Layers (`kits::layerFor`, Host-tested):

| Shift | Instrument | Layer | Buttons 1–8 |
|---|---|---|---|
| – | – | Bank 1 | Pads 1–8 |
| held | – | Bank 2 | Pads 9–16 |
| – | held | Kit select | Kits 1–8 |
| held | held | Editor chord | no button action; opens Kit Editor |

**Kit Editor module** (`gKitMode.cpp`; three regions visible at once, no paging):

- Entered by a second Shift+Instrument chord from the Pattern overlay.
- Member overview: 2 rows × 8 cells (16 pads). Colour by state: bright white = has a Note (with or without FX); light gray = FX but
  no Note; dark gray = neither.
- Kit overview: 8 kit slots (bright when in use, dark when unused; unused shows `--` for type).
- Selected-member detail: five fields in order **Note, Velocity, Instrument, FX1, FX2**.
- Focus is **Pad Select** or **Kit Select**, mutually exclusive and persistent. The selected pad and kit stay highlighted independently
  of focus: **green border** when selected but unfocused, **red border** when focused.
- Bottom labels, exact order: **Audition, Pad Select, Kit Select, Pad Name, Kit Name, Kit Import, Kit Export, Back**.

| Button | Action |
|---|---|
| Audition | invokes the shared Audition path (section 5) for the selected pad |
| Pad Select / Kit Select | set focus and temporarily map the function buttons to the corresponding Pad / Kit grid |
| Pad Name, Kit Name, Kit Import, Kit Export | visible, **inert placeholders** (Host-tested as inactive) |
| Back | returns to the Pattern Editor |

On Kit Editor entry, the current Kit and its most recently selected Pad are restored; this per-Kit history is updated both by Pad
presses in Kit Mode and by Pad selection in the editor. If no Pad has been selected for that Kit, Pad 1 is selected. Performance
Mode's own re-entry rule remains separate: it still uses `lastPlayed[]`. The Pad grid receives focus by default. The Pattern button also returns to the previous module.

Implemented in source: physical parameter editing, adapted selectors, contextual parameter descriptions, Pad/Kit/parameter
Copy/Paste, Pad/Kit/parameter Delete, and immediate audition after rubber-pad parameter entry. Pad Select now preserves an active
parameter field while changing Pads; Kit Select exits parameter editing. The full Instrument selector is ordered Sample → MIDI →
Synth to match global instrument indices. Text entry, import/export workflows, and Undo/Redo remain out of scope. Pad Name
and Kit Name remain inert placeholders pending the user's decision on whether to remove them.

The Kit Editor mockup geometry, colours, five-field layout, overlay entry behavior, physical parameter editing, and held-key
selectors have been validated on Tracker hardware. The user has also confirmed the entry/navigation flow, temporary selector
contexts, and Copy/Paste/Delete actions. The latest refinements to pad-value mapping, audition, instrument ordering, octave jog,
and description layout are source-only until a new manual firmware build and hardware test.

## 8. Tests and builds

Toolchain: xPack arm-none-eabi-gcc 10.3.1, default feature list.

| Check | Result |
|---|---|
| Host test (`tests/host/test_instrumentKits.cpp`) | Previous recorded result: **824 checks, 0 failures**; latest mutation/navigation additions have **not yet been run** |
| V004 Tracker+ default (Kit enabled) | previously compiled and linked; latest changes require a fresh build |

| V004 Tracker Mini default (Kit enabled) | previously compiled and linked; latest changes require a fresh build |

The host test covers (kitData only): unused kit untyped; first assignment sets the type, mismatch rejected; selection cannot type or
dirty (no such operation); reset/delete returns to untyped; safe mutation API boundary/clear semantics (new tests not yet run);
no-Note member resolves without rejection and produces no note-on; Note
with no instrument uses the current Tracker instrument; FX-only and partial members retain data; identical resolved data reaches all
three modes and only the active one runs; whole-event replacement model including stale-field clearing; event identity uniqueness;
held-release identity and kit-switch cut-off; both-modifier chord inert; editor labels/order, focus exclusivity, navigation,
last-played restore, inert operations; serialisation round trip, v1/damaged files, sanitising.

**Not covered by any automated test:** Audition not mutating Pattern/undo/selection/recording position; Realtime
non-destructiveness; Step and Realtime Quantize behaviour; recording continuity across a kit switch; editor rendering and highlight;
save/open round trip on a device; the latest source-only pad mapping, audition note-off, instrument-order, octave-jog, and
description-layout refinements on hardware. These live in sequencer/display code that cannot be built on the host.

## 9. Deferred and unresolved (no policy invented)

**C — track compatibility (deferred).** Current behaviour, isolated in `kitAudition`/`kitStepEntry`/realtime override: a Sample member
on a non-Sample track (`track >= 8`) is refused (Step, Audition) or skipped (Realtime); MIDI and Synth members work on any track;
never redirected. Differences between modes: Step refuses with a status message, Realtime skips silently, Audition returns
`RefusedIncompatibleTrack`. Options: (a) keep refuse/skip; (b) make all three show the same message; (c) restrict kit playback to
compatible tracks up front. Recommendation: (b) as an interim, then decide (c) with the editor.

**D — FX-only member with no Note (deferred).** Stored FX are preserved and never discarded; the member does nothing in all three modes.
Options: (a) stay silent/inert (current); (b) Step Recording writes the FX to the destination without a note; (c) Realtime/Audition
trigger the FX alone. Recommendation: (a) until the editor exists, then (b) as an explicit opt-in.

Also unspecified, implemented as recommendations and easy to change: Synth kit with no shared Synth is inert; an entirely empty member
in Step Recording is a no-op; in-editor kit change selects Pad 1; kit-switch cut-off records a normal note-off; micromove is reset by
whole-event replacement.

The eight physical buttons remain the normal function buttons by default. After Pad Select or Kit Select is activated, they
temporarily become grid selectors until a function-button selection, arrow navigation, or parameter-field selection occurs.
Shift selects Pads 9-16 while the temporary Pad selector context is active.

## 10. Memory (Tracker+)

V003 Kit-free baseline: DTC 359,652 B (796 B free), external RAM 67,103,972 B (4,892 B free). V004 includes Kit Mode by default.

| Build | DTC used (free) | External used (free) | ITC | OC |
|---|---|---|---|---|
| V003 baseline (Kit-free) | 359,652 B (796 B) | 67,103,972 B (4,892 B) | 91,736 B | 23,596 B |
| V004 Tracker+ (Kit enabled by default) | 359,884 B (**564 B**) | 67,106,468 B (**2,396 B**) | 91,760 B | 23,596 B |
| V004 Tracker Mini (Kit enabled by default) | 360,276 B | 67,106,468 B | 91,744 B | 23,596 B |

Including Kit Mode costs **+232 B DTC** and **+2,496 B external RAM** (+72 B DTC and +1,088 B external over the first-pass build, from the editor
shell's text and colour buffers and the preview/event state). External RAM is the balancing pool (sample memory shrinks by the same
amount), DTC is the tight region. Flag-off identity is shown by the region sizes, not by a binary diff. No Mini flag-off comparison.

## 11. Current implementation status and limitations

- The Pattern overlay, Shift+Instrument entry gesture, Kit Editor mockup appearance, physical parameter editing, and held-key
  selectors have been confirmed on Tracker hardware by the user. The user has also confirmed the entry/navigation flow, temporary
  selector contexts, and Copy/Paste/Delete actions. The latest refinements listed below are committed in source but await a new
  manual firmware build and hardware test.
- Parameter editing: Note / Instrument / FX1 / FX2 physical keys select those fields; left/right arrows move through Note,
  Velocity, Instrument, FX1, FX2; up/down and the encoder edit the focused field. Shift+encoder (and Shift+up/down) changes
  Note in octave steps and auditions the updated Kit member; Shift+encoder cycles FX type while FX1/FX2 has focus.
- Physical pads set Note from the configured pad-note map. Velocity uses pad position across the 48-pad range (0-47 mapped
  to 0-100), matching the Pattern Editor's 0-100 volume/velocity convention. The data mutation API and sidecar sanitiser
  clamp legacy or pasted values above 100. Instrument uses the corresponding instrument bank. FX values use pad position
  across each effect's `getFxMin()` / `getFxMax()` range.
- A rubber-pad parameter edit auditions the updated selected Kit Pad through the shared Preview path. Empty or note-less
  members remain silent. When normal Pattern playback requires the direct audition fallback, the audition is held until the
  originating rubber-pad or Audition-button release. Jog-wheel audition has a short automatic note-off.
- While a parameter is armed, the rubber-pad backlight highlights the current value using the same pad mapping as Pattern
  editing: matching note pads, the current instrument slot, or the mapped Velocity/FX value.
- The full Instrument selector is ordered Sample instruments, MIDI channels, then Synth instruments. Its displayed positions
  map directly to the global instrument indices used by Kit data; Synth detail labels display Synth 1-3 rather than the
  global instrument number.
- The contextual description line above the five fixed parameter cells is right-aligned. The five parameter cells' appearance
  and size remain unchanged.
- Pad Select separates grid focus from the armed parameter: the Pad grid receives red focus and arrow navigation, while the
  last edited parameter remains armed with a green border and continues to accept rubber-pad edits. Arrow navigation exits the
  temporary function-button selector mapping but keeps Pad grid focus, so arrows continue to select Pads and the normal function
  buttons are restored. Kit Select exits parameter editing.
- Copy copies a complete Pad or complete Kit, or the active parameter value when parameter-edit focus is active. Shift+Copy
  pastes the matching clipboard item. Kit paste replaces the destination Kit including its type. The clipboard lives in
  external RAM, survives Kit switching, and is cleared when leaving the editor.
- Delete clears the selected Pad, or only the active parameter while parameter-edit focus is active. With Kit Select focus,
  the first Delete opens the confirmation popup and a second Delete confirms. Kit deletion clears all Kit data and its type,
  returning it to unused / untyped so a subsequent instrument assignment can establish a new type.
- Kit member edits, clipboard operations, and Delete change runtime data and are persisted by the Workspace autosave step and
  Project Save described in section 3 (source-reviewed only; not hardware-verified).
- **Beat Slice pads:** when the selected member's instrument (its own, or the current Tracker instrument if it has none) is a
  Beat Slice sample instrument, the armed Note field maps pads through the same converter as Pattern Edit
  (`mtPadBoard.getNoteFromPad(pad, true)`, note = pad + 24 for all 48 pads) and lights one back-layer pad per slice plus the
  current note's pad on the front layer (only for notes 24-71; Pattern Edit clamps instead). Non-Beat-Slice, MIDI and Synth
  behaviour is unchanged. Not hardware-verified.
- The latest pad-value mapping, audition, instrument-order, octave-jog, and description-layout refinements have not yet had a
  host-test run or firmware build. The latest V004 source must be manually built; Kit Mode is enabled in the default V004 configuration.
- Audition limits in section 5; Kit events are monophonic on the cursor track. Realtime path overhead has not been measured.
- V004's manual firmware workflow builds Kit Mode as part of the default configuration; V003 remains Kit-free.
## 12. What Task 01 changed relative to `888b1db`

Removed the implicit Sample type and the select-initialises-and-persists rule; sidecar v1 → v2; added `trigger()`/`ModeSink` shared
resolution; Preview-based Audition; whole-event Step replacement (replaces the earlier A/B policy constants); `HeldTable` identity
and kit-switch cut-off; Kit Editor shell (replaces the placeholder screen); rewritten host test.

## 13. Files

`core/source/kitData.{h,cpp}`, `core/FileManager/KitsStorage.{h,cpp}` (unchanged this task), `core/interface/kitMode/{kitMode.h,fKitMode.cpp,gKitMode.cpp}`,
`core/source/mtSequencer.{h,cpp}`, `core/source/mtSequencer_patternEdit.cpp`, `tests/host/test_instrumentKits.cpp`, this document.
Hooks unchanged from the first pass: `core/interface/core/{interfaceDefs.h,interface.cpp}`, `core/interface/patternEditor/fPatternEdit.cpp`,
`core/FileManager/*`, `custom-firmware.mk` (default feature definition). All kit code is guarded by `MOD_INSTRUMENT_KITS`.

- Copy, Paste, and Delete follow the focused selection: the focused Pad/Kit grid takes precedence over a parameter that remains armed for rubber-pad editing.
- Back from the Kit Editor performs a real module switch. Opening the editor deactivates Pattern Editor, which destroys all of its controls (`Interface::deactivateModule` -> `display.destroyModulesControls()`), so Back deactivates Kit Mode, re-activates Pattern Editor (rebuilding its controls and input map), restores the previous-module record that existed before the editor opened, and re-enters the Pattern button overlay (`enterPatternMode(false)`, no modifier assumed held). The selected Kit/Pad are kept in Kit Mode's state. An earlier in-place restore (commits 2531788, 04ec32b, ea7c0dc) touched destroyed Pattern controls and was replaced. Source-reviewed and syntax-checked only; **hardware validation pending**.
