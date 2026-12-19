# Instrument Kit Mode — base framework

Branch: `V003` · Flag: `MOD_INSTRUMENT_KITS` (**off by default**) · Targets: Tracker+ (and Mini compiles)

Status labels follow the project convention. **Implemented** = code is in the branch and compiles. **Verified** = host test or
build result recorded in section 7. **Nothing in this document has been run on hardware.**

## 1. What this is

A Kit is a bank of 16 *members*. Eight kits exist per project. Kit Mode is a performance view reached from Pattern with
**Shift + Instrument**. The eight buttons under the screen trigger members, so a member can be auditioned, step-recorded or
realtime-recorded with its own note, instrument, velocity and two FX.

Out of scope (not implemented): the Kit Editor. There is no member editing, no selectors, no copy/paste/delete/rename, no type
selection, no import/export and no matrices. Because there is no editor yet, **kits can only hold data that a future editor (or
a hand-written sidecar file) puts there; on a fresh project every member is empty.** The only screen beyond the performance view
is a placeholder Kit Edit screen with a Back control.

## 2. Data model — Implemented (`core/source/kitData.{h,cpp}`)

- 8 kits × 16 members. `Kit` = `type` (Sample 0 / MIDI 1 / Synth 2), `flags` (initialised, has-synth), `synthInstrument`, 16 × `Member`.
- `Member` (8 bytes) = `flags`, `note`, `instrument`, `velocity`, `fxType[2]`, `fxValue[2]`.
  Every field has its own presence flag, so members can be empty or partially configured. Nothing is ever defaulted.
- FX index 0 is **displayed FX1** (written to `step->fx[1]`), index 1 is **displayed FX2** (`step->fx[0]`).
- Synth kits own one shared synth instrument; each member supplies note, velocity and FX. The member's own instrument is ignored.
- `kits::resolve()` turns a member into a `Trigger` and returns `Empty` (no note) or `NoInstrument` (needs an instrument that is not
  assigned). It never invents an instrument.
- **Event identity:** `eventId = 1000 + kit*16 + member` (1000..1127). It does not depend on the instrument index and cannot
  collide with pad sources (0..47) or MIDI-note sources (100..227). Two members sharing an instrument therefore stay distinct.
- Storage: `store[8]` = 1,056 bytes in `EXTERNAL_RAM` (`__NOINIT`). Not in DTC (see section 9).

## 3. Persistence — Implemented (`core/FileManager/KitsStorage.{h,cpp}`)

A **sidecar file**, not a project-file change. `PROJECT_FILE_VERSION` is untouched and the project file keeps its size, so old
projects and old firmware are unaffected.

| Location | Path |
|---|---|
| Workspace | `Workspace/patterns/kitsData` |
| Project folder | `<path>/<name>/patterns/kitsData` |

- Header `KITS` + version 1 + kit count + size + checksum, followed by the 8 kits (1,076 bytes). A wrong id, version, size or
  checksum rejects the whole file (kits stay empty) and out-of-range field values are cleared by `sanitize()`.
- Hooks: save (`ProjectSave::saveProjectFinish` → project folder), open (`ProjectOpen::openProjectFinish` → RAM + workspace),
  workspace load (`WorkspaceProjectLoad`), new project (`createNewProjectInWorkspace` → `kits::reset()`).
- A project without the file loads with all kits empty. When every kit is empty and never initialised, no file is written and a stale
  one is removed, so a project that never used kits stays byte-identical to before.
- **Selecting a kit initialises it** (sets the initialised flag, type stays Sample, **no members are created**) and writes the
  workspace file / marks the project unsaved. Entering Kit Mode does not select anything and does not dirty the project.
- Not persisted: the currently active kit (runtime only, defaults to kit 1).

## 4. Input state machine — Implemented (`core/interface/kitMode/`)

The eight buttons are `interfaceButton0..7`. The layer is a pure function of which modifiers are held, evaluated on every event
(`kits::layerFor`, host-tested):

| Shift | Instrument | Layer | Buttons 1–8 |
|---|---|---|---|
| – | – | Bank 1 | members 1–8 |
| held | – | Bank 2 | members 9–16 (momentary) |
| – | held | Kit select | kits 1–8 (hold layer, not a toggle) |
| held | held | Chord | **inert** |

**Precedence (decision made, flagged in section 9):** with both modifiers held the eight buttons do nothing. The combination is
reserved for the Kit Edit gesture, so no member can sound and no kit can change by accident while the chord is down.

**Entry:** Shift + Instrument in Pattern (`functInstrument`) raises `eventActivateKitMode`. The hook runs first in the handler and
returns, so Pattern position, recording state, editing state and the Instrument-popup logic are untouched.

**Kit Edit chord:** Shift + Instrument pressed while already in Kit Mode opens the placeholder screen. A latch set on entry
swallows the entering press; it clears once both modifiers have been released. In Kit Edit the button 1 label reads **Back**;
pressing it returns to the performance view. The other buttons do nothing there. Members held when the chord fires are released first.

**Exit:** Pattern button → `eventSwitchToPreviousModule` (same mechanism as Shift+Pattern). `stop()` releases every held member
(its own note-off), then `stopManualNotes()`. Pattern's `start()` re-registers its own handlers, so no Kit handlers remain; the
modifier state is queried live from the hardware and is not cached.

**Held members:** each press stores a copy of the resolved `Trigger` per physical button. Release uses that copy, so changing
Shift/Instrument between press and release cannot change which note is released.

Other buttons: module-switch buttons behave as in Shift+Pattern; **Play** starts/stops the pattern (no Rec combination — Kit Mode
never toggles recording); the menu popup is available.

## 5. Sequencer integration — Implemented (`mtSequencer.{h,cpp}`, `mtSequencer_patternEdit.cpp`)

Mode is read from existing state, in the same precedence the pad handler uses: **realtime if `isRec()`, else step if
`PTE->editMode == 1`, else audition.** Kit Mode never changes any of these.

- **Audition (inactive):** `kitNoteOn/kitNoteOff` → `handleNoteOn/Off(GRID_INSIDE_PATTERN, …)` with a *kit override* active. This
  is the existing play-mode branch; it never writes the pattern (a guard also disables its edit-mode chord-entry block for kit
  events). The member's instrument is used instead of `lastUsedInstrument`.
- **Realtime recording:** the same call with `GRID_OUTSIDE_PATTERN`, i.e. the existing realtime branch: ordinary Live Record Quantize,
  microtiming, armed-track selection, held-note tracking and the note-off marker. It still only writes into a step that is empty and
  has no FX, so it never overwrites. Additions for kit events: instrument from the member (no redirect), velocity from the member,
  FX written to the empty step.
- **Step recording:** `Sequencer::kitStepEntry` mirrors `setSelectionNote` (undo revision, Step Quantize target and micromove,
  change flag, `playSelection()` preview when stopped) and also writes instrument, velocity and FX. Kit Mode then calls
  `moveCursorByStep()`, which applies Step Jump and the remembered Step Quantize advance.
- **Velocity:** a member's velocity is used regardless of the global Record Velocity setting, scaled by `getInstrumentVelo()` as
  before, and written to `step->volume` only when the member has a velocity. Without one the sound is full velocity and no volume
  is written.
- **Identity:** the source passed to the sequencer is the unique `eventId`. Single-armed realtime matches held notes by source; the
  multi-armed note-off matches by a new `player.track[].kitEventId` (set on kit note-on, cleared on release) instead of by note,
  which would be ambiguous when two members share a note. `GRID_INSIDE_PATTERN_INSTRUMENT` is not used.
- **Track compatibility:** `isSampleTrack` is `track < 8`. A Sample instrument is never redirected to MIDI. Audition skips
  non-Sample tracks (existing loop behaviour), realtime skips the track, step entry is refused with the status text
  "Incompatible track" and nothing is written. MIDI and Synth members work on any track.
- **Selection:** before every action Kit Mode sets the sequencer selection to the single cursor step (`actualStep`/`actualTrack`).
  A multi-selection in the editor is not modified in the editor, but the sequencer's copy is replaced.

## 6. UI — Implemented, visually unverified

Reuses `cLabel`/`cBgLabel` and the Shift+Pattern label geometry (8 columns, bottom labels at y=424). Eight body panels show the
member number and a one-line summary (`C-4 i12`, `Empty`, `C-4 no instr`); the bottom labels show `M1`…`M16`. The kit-select layer
shows `Kit 1`…`Kit 8` with the type and marks the active kit. The title bar shows kit, type and bank; its right label shows
`AUDITION` / `STEP` / `REC`, or a transient status (`Empty member`, `No instrument`, `Incompatible track`, `No step`). Display text
buffers are in external RAM. Pattern popups are not reused. **Layout, text fit and highlight colours have not been seen on a device.**

## 7. Build and test record

Toolchain: xPack arm-none-eabi-gcc 10.3.1 (the project toolchain), `make plus`, default feature list.

| Check | Result |
|---|---|
| `tests/host/test_instrumentKits.cpp` (data model, layers, resolve, identity, serialisation, damaged files, sanitising) | 622 checks, 0 failures |
| Tracker+ , default features + `MOD_INSTRUMENT_KITS` | compiles and links |
| Tracker+ , default features (flag off) | compiles and links; RAM regions byte-identical to the pre-feature V003 build (section 8) |
| Tracker Mini, default features + `MOD_INSTRUMENT_KITS` | compiles and links (DTC 360,204 B, external 67,105,380 B); no Mini flag-off comparison was made |

Not performed: hardware testing of anything, emulator testing, a project save/open round trip on a device, realtime/step recording
with Kit members, and the non-Plus targets other than the Mini build above. The pad-handler paths were changed only behind
`#ifdef MOD_INSTRUMENT_KITS`, but "flag off is identical" is shown only by the build and the size comparison in section 8, not by a
binary diff.

## 8. Memory (Tracker+)

Baseline V003 default build: DTC 359,652 B (796 B free), external RAM 67,103,972 B (4,892 B free).

| Build | DTC used (free) | External used (free) |
|---|---|---|
| flag **on** | 359,812 B (**636 B**) | 67,105,380 B (**3,484 B**) |
| flag off | 359,652 B (796 B) — identical to baseline | 67,103,972 B (4,892 B) — identical to baseline |

Flag on costs **+160 B DTC** and **+1,408 B external RAM** (store 1,056 B + display text buffers). My first draft cost +568 B DTC;
moving the text buffers to external RAM brought it down. External RAM is the balancing pool (sample memory shrinks by the same
amount at link time because `SAMPLE_MEMORY_SIZE` is computed from the budget — see the memory audit), so the real cost of the
feature is about 1.4 KB less sample memory, not new headroom risk. DTC is the tight region.

## 9. Decisions

These were left open by the specification. Each is **implemented as a recommendation and isolated so it is cheap to change**; none
is settled until you confirm it.

| | Question | What the code does now | Why / alternatives |
|---|---|---|---|
| A | Existing FX at a step-entry destination | Step entry **replaces** the FX slot for each FX the member *has*; slots the member leaves unassigned are untouched. Constant `kits::kStepEntryReplacesAssignedFx`. | Step entry is an explicit edit, like typing over a note, and undo is stored. Alternative: fill only empty FX slots. Realtime never overwrites regardless. |
| B | Existing note/instrument at a step-entry destination | Step entry **replaces** note and instrument. Constant `kStepEntryReplacesNoteInstrument`. | Same as existing `setSelectionNote` replacing the note. Realtime stays non-destructive. |
| C | Track compatibility | Never redirect. Sample member on a non-Sample track: refused in step entry (message), skipped in realtime/audition. MIDI/Synth anywhere. | Redirecting to MIDI would sound a different instrument without telling you. Alternative: restrict Kit Mode to Sample tracks for Sample kits. |
| D | Empty / partial members | No note → inert ("Empty member"). Note but no instrument (Sample/MIDI kit) or no kit synth (Synth kit) → inert ("No instrument"). Missing velocity → full velocity, no `volume` written. Missing FX → nothing written. | Never plays or records anything you did not assign. |
| E | Initialisation and persistence | New kits are type Sample with no members. First *selection* initialises and persists. Sidecar file, no project-format change. | A project-file change needs a version bump and translation and would break old-firmware compatibility; the Pattern metadata file is the existing precedent. |
| F | Shift+Instrument precedence | Both held = buttons inert; chord latched on entry. | Alternative: Instrument wins, or Shift wins. Inert is the only option with no accidental sound/kit change. |
| G | Default enablement | **Off.** Not in `CUSTOM_DEFINES`. | Per project rules a new optional feature stays off until you approve. Free DTC is already small. |

## 10. Known limitations and risks

- **No editor:** there is no way yet to create member data from the device, so Kit Mode is not usable end-to-end until the editor exists.
  Verification so far can only use a hand-built `kitsData` file.
- **Never run on a device.** Layout, held-button behaviour, step/realtime recording with kit members, the Pattern return, and project
  save/open persistence are all untested on hardware.
- **Memory:** DTC headroom is 636 B with the flag on. The debug build (`plus-usb-debug`) is already over budget and is unaffected by this
  feature except for the same +160 B.
- **Timing:** the kit paths add a few comparisons to the realtime note-on/off path only when `MOD_INSTRUMENT_KITS` is compiled in. No
  allocations. Not measured.
- **`kitEventId`** can in theory go stale if a non-kit note reuses a track whose kit release never arrives; `stop()` releases all held
  members, which bounds this.
- Step entry while the sequencer is playing writes the step but does not preview it (same as the existing step-entry path).
- The editor's multi-selection is not preserved in the sequencer's selection while Kit Mode is used.
- The pattern-edit step-entry path uses Step Quantize; realtime uses the ordinary Live Record Quantize, not Step Quantize.
- The CI host-test list is branch-gated and has not been extended for the new test; the default CI build does not compile the feature.

## 11. Files

New: `core/source/kitData.{h,cpp}`, `core/FileManager/KitsStorage.{h,cpp}`, `core/interface/kitMode/{kitMode.h,fKitMode.cpp,gKitMode.cpp}`,
`tests/host/test_instrumentKits.cpp`, this document.
Modified (all guarded by `MOD_INSTRUMENT_KITS`): `core/source/mtSequencer.{h,cpp}`, `core/source/mtSequencer_patternEdit.cpp`,
`core/interface/core/{interfaceDefs.h,interface.cpp}`, `core/interface/patternEditor/fPatternEdit.cpp`,
`core/FileManager/{fileManager.h,fileManagerDefs.h,fileManagerWorkspace.cpp,ProjectOpen.cpp,ProjectSave.cpp,WorkspaceProjectLoad.cpp}`,
`custom-firmware.mk` (comment only).
