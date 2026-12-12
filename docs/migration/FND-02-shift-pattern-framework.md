# FND-02 — Shift + Pattern Screen Framework

## Purpose

FND-02 establishes the dedicated Shift + Pattern screen as a separate `ModuleBase` module. It provides the screen lifecycle, activation path, eight-column frame, category selector, bottom labels, navigation, and neutral placeholder treatment for columns that later stages will populate.

This stage is framework only. It does not implement Pattern Settings controls or behavior, Quantize, Pattern Flow Control, sequencer behavior, persistence, or file-format changes.

## Implementation reference

| File | Responsibility |
|---|---|
| `core/interface/shiftPattern/shiftPattern.h` | Declares `cShiftPattern`, its category/column state, display-control handles, frame data, and module interface. |
| `core/interface/shiftPattern/fShiftPattern.cpp` | Implements module lifecycle, button and encoder navigation, category selection, and return/switch events. |
| `core/interface/shiftPattern/gShiftPattern.cpp` | Creates and renders the eight-column frame, category list, bottom labels, and blank-space cover. |
| `core/interface/core/interfaceDefs.h` | Declares the guarded `eventActivateShiftPattern` interface event. |
| `core/interface/core/interface.cpp` | Includes the module and handles activation by leaving the caller and activating the persistent Shift + Pattern module instance. |
| `core/interface/patternEditor/fPatternEdit.cpp` | Detects Shift + Pattern on the Pattern Editor's ordinary Pattern-button press and dispatches the activation event. |

## Activation and module lifecycle

- The activation event and module integration are guarded by `MOD_PATTERN_SETTINGS`.
- The Shift + Pattern gesture is checked in the Pattern Editor's Pattern-button press handler, after the existing Fill-state early return.
- When Shift is held, the handler dispatches `eventActivateShiftPattern` and returns immediately. The ordinary Pattern-button path remains unchanged when Shift is not held.
- The event handler deactivates the calling module and activates the persistent `shiftPattern` instance.
- The module is not added to the hardware module table; no module index or hardware-button mapping is changed.
- The Pattern button on the Shift + Pattern screen returns through `eventSwitchToPreviousModule`, allowing the existing interface machinery to restore the caller and its saved options.
- Other module buttons use the existing `eventSwitchModule` path.

## Screen construction method

The screen uses the existing Tracker CE display-control system rather than drawing a custom bitmap or introducing a new rendering layer.

### Eight-column frame

- The display width is divided into eight equal columns.
- Each frame place is defined by an `x, y, width, height` tuple in `framePlaces`.
- A single `cFrame` is created with eight places and tracks `selectedPlace`.
- Eight bottom `cLabel` controls are created, one per column. Their horizontal positions are centered within the corresponding column.
- The frame is updated by setting its control value to `selectedPlace`, then showing and refreshing it.

### Category selector

- The first column is the category column (`kColCategory == 0`).
- The category list is a `cList` backed by `categoryList` and `categoryNames`.
- The initial category is `Pattern`. The category enum and list are deliberately minimal in FND-02; later stages can add categories without changing the screen's basic layout.
- The category list uses the standard background style and conditionally applies the theme's bottom-screen shadow.

### Unused-column cover

- Columns 1–7 are reserved for future category controls.
- A single `cLabel` spans those seven columns and uses `display.getTheme().blankSpaceCoverLabelColors`.
- The cover uses the standard background style and conditionally applies the same bottom-screen shadow convention.
- It has no text or data. This avoids the oversized text placeholder that was present in the initial scaffold and keeps the unused area visually neutral until later stages populate it.

### Bottom labels

- The first label displays `Category` on its primary line and `Pattern` on its secondary line.
- The remaining seven labels are shown with empty primary and secondary text.
- Labels use the active-label theme colors and centered, vertically centered font-3 styling.

### Refresh order

`showDefaultScreen()` sets the title, refreshes the category-list data and value, sets and refreshes the bottom labels, shows and refreshes the blank-space cover, activates the frame, and synchronizes the display refresh.

## Navigation and state

- `category` and `selectedPlace` are members of the persistent global module instance, so their values survive a return to the caller and later re-entry.
- Left and Right move the frame selection within columns 0–7.
- Up and Down change the category only while column 0 is selected.
- The encoder changes the category only while column 0 is selected.
- Pressing the category column while it is already selected advances the category with rollover.
- Column-button presses select the corresponding frame column; pressing the category column while selected also advances the category.
- Invalid column indices are ignored.

## Dependencies and boundaries

- Compile-time guard: `MOD_PATTERN_SETTINGS`.
- Base module: `ModuleBase`.
- Uses the existing interface event dispatcher, button/encoder bindings, menu popup, display controls, and theme properties.
- FND-03 intentionally builds on the same `shiftPattern` module files to add Pattern Settings. Keep the framework and its activation/navigation contract intact when extending those files.
- No changes are made to the module table, sequencer, Pattern Editor data model, project serialization, or pattern-file format in FND-02.

## Validation record

- The current FND-02 head is `6fa1d0aa4c505b29aefedf6f1f28530b8f8b03f1`.
- The standard firmware workflow completed successfully for the current PR head: [Actions run #49006938933](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/49006938933). The Original Tracker, Tracker+, and Tracker Mini firmware builds, PTFX build, PSYN bundle, SD-card assembly, and artifact uploads all passed.
- An earlier feature-disabled build/packaging run succeeded before the blank-space-cover correction: [Actions run #48811194821](https://github.com/Fischticks/tracker-ce_Migration/actions/runs/48811194821). It is not a build of the current FND-02 head.
- Tracker Plus activation of the screen was confirmed before the blank-space-cover correction. The corrected layout was accepted visually; a separate post-correction hardware retest is not recorded here.

## Scope status

FND-02 remains a draft migration PR. It is based on `migration/fnd-01-build-config`. Do not merge it or retarget it as part of routine migration cleanup.
