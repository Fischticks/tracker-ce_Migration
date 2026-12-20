#ifdef MOD_INSTRUMENT_KITS

#include "kitMode/kitMode.h"

#include <stdio.h>
#include <string.h>

#include <cr_section_macros.h>

#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "core/interfacePopups.h"
#include "fileManager.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "mtPadBoard.h"
#include "patternEditor/patternEditor.h"

cKitMode kitMode;
static cKitMode* KM = &kitMode;
static constexpr uint32_t kKitEditorStartOption = 1;

static void functSwitchModule(uint8_t button);
static void functReturnToCaller(uint8_t button);
static void functEightButtons(uint8_t button, uint8_t state);
static void functShiftButton(uint8_t state);
static void functInstrumentButton(uint8_t state);
static void functPlayAction();
static void functMenu(uint8_t state);
static void functArrow(uint8_t button);
static void functEditorShortcut(uint8_t button, uint8_t state);
static void functEditorEncoder(int16_t value);
static void functEditorPads(uint8_t pad, uint8_t state, int16_t velocity);
static void functCopyPaste(uint8_t state);
static void functDelete(uint8_t state);
static void cancelKitDeleteConfirmation();
static void restoreEditorInputHandlers();

static bool isHeld(uint8_t button)
{
    return mtInterface.getPlatform()->getButtons()->isButtonPressed(button);
}

namespace
{
enum EditorClipboardKind : uint8_t
{
    kClipboardEmpty = 0,
    kClipboardPad,
    kClipboardKit,
    kClipboardParameter
};

struct EditorClipboard
{
    uint8_t kind;
    uint8_t field;
    uint8_t present;
    uint8_t kitType;
    uint8_t value;
    uint8_t fxType;
    kits::Member member;
    kits::Kit kit;
};

// Keep the full-Kit clipboard out of the already tight DTC RAM region.
__NOINIT(EXTERNAL_RAM)
EditorClipboard editorClipboard;

// The module that was "previous" before the Pattern overlay opened the Kit Editor. Opening the
// editor deactivates Pattern Editor (which destroys its controls); Back re-activates it and
// restores this so the editor round trip leaves the module history as it found it.
struct EditorReturnState
{
    hModule previousModule;
    uint32_t previousOptions;
    bool valid;
};

__NOINIT(EXTERNAL_RAM)
EditorReturnState editorReturn;
} // namespace

// ---------------------------------------------------------------------------------------------
// State machine
// ---------------------------------------------------------------------------------------------

cKitMode::Layer cKitMode::currentLayer() const
{
    // The Pattern overlay tracks modifier events itself. The platform's pressed-state query can
    // lag the callback currently being dispatched, so do not use it for overlay layer decisions.
    const bool shiftHeld = patternModeActive ? patternShiftHeld : isHeld(interfaceButtonShift);
    const bool instrHeld = patternModeActive ? patternInstrHeld : isHeld(interfaceButtonInstr);
    return layerFor(shiftHeld, instrHeld);
}

// ---------------------------------------------------------------------------------------------
// Module lifecycle
// ---------------------------------------------------------------------------------------------

void cKitMode::start(uint32_t options)
{
    moduleRefresh = 1;
    screen = screenEdit;
    if (options == kKitEditorStartOption)
    {
        nav.enterEditor();
    }
    else
    {
        nav.enter(lastPlayed[nav.kit]); // Performance Mode keeps its separate last-played Pad rule.
    }
    patternModeActive = false;
    patternShiftHeld = false;
    patternInstrHeld = false;
    editorShiftHeld = isHeld(interfaceButtonShift);
    functionSelectMode = false;
    kitDeleteConfirmationPending = false;
    memset(&editorClipboard, 0, sizeof(editorClipboard));
    editorPopupOpen = false;
    editorPopupButton = 0xFF;
    for (uint8_t i = 0; i < 4; ++i)
    {
        editorButtonPressed[i] = false;
    }
    status = statusNone;
    dirty = true;
    kits::Trigger discard[kits::kBankSize];
    held.cutOffAll(discard);
    chordLatch = false;

    ip->setButtonObj(interfaceButtonPerformance, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonParams, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonFile, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonConfig, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonMaster, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSamplePlay, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleEdit, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleRec, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleLoad, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSong, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonPattern, buttonPress, functReturnToCaller);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlayAction);
    ip->setButtonObj(interfaceButtonMiniMenu, functMenu);
    ip->setButtonObj(interfaceButtonPattern, buttonPress, functReturnToCaller);
    ip->setButtonObj(interfaceButtonShift, functShiftButton);
    if (options == kKitEditorStartOption)
    {
        ip->setButtonObj(interfaceButtonNote, functEditorShortcut);
        ip->setButtonObj(interfaceButtonInstr, functEditorShortcut);
        ip->setButtonObj(interfaceButtonFx1, functEditorShortcut);
        ip->setButtonObj(interfaceButtonFx2, functEditorShortcut);
        ip->setButtonObj(interfaceButtonCopy, functCopyPaste);
        ip->setButtonObj(interfaceButtonDelete, functDelete);
        ip->setPotObj(interfacePot0, functEditorEncoder, false);
        ip->setPadsGlobal(functEditorPads);
        selectedField = fieldNote;
        fieldEditActive = false;
        fieldHasFocus = false;
        editorAuditionTimer = 0;
    }
    else
    {
        ip->setButtonObj(interfaceButtonInstr, functInstrumentButton);
    }
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functArrow);

    for (uint8_t column = 0; column < kits::kBankSize; ++column)
    {
        ip->setButtonObj(interfaceButton0 + column, functEightButtons);
    }

    showScreen();
}

void cKitMode::stop()
{
    cancelKitDeleteConfirmation();
    memset(&editorClipboard, 0, sizeof(editorClipboard));
    if (editorPopupOpen)
    {
        finishEditorPopup();
    }
    for (uint8_t i = 0; i < 4; ++i)
    {
        editorButtonPressed[i] = false;
    }
    // Every sounding member gets its own note-off before the Pattern handlers come back.
    releaseAllMembers();
    if (editorAuditionNeedsOff)
    {
        sequencer.kitNoteOff(editorAuditionTrigger);
        editorAuditionNeedsOff = false;
        editorAuditionPad = 0xFF;
        editorAuditionButton = 0xFF;
    }
    fieldHasFocus = false;
    sequencer.kitStopPreview();
    sequencer.stopManualNotes();
    moduleRefresh = 0;
    patternModeActive = false;
    patternShiftHeld = false;
    patternInstrHeld = false;
    editorShiftHeld = false;
    functionSelectMode = false;
    chordLatch = false;
    status = statusNone;
}

void cKitMode::update()
{
    if (screen == screenEdit && !patternModeActive && !editorPopupOpen &&
        mtPopups.getStepPopupState() == stepPopupNone)
    {
        for (uint8_t i = 0; i < 4; ++i)
        {
            const uint16_t delay = i == 0 ? kEditorNotePopupShowDelay : kEditorPopupShowDelay;
            if (editorButtonPressed[i] && editorButtonTimers[i] > delay)
            {
                openEditorPopup(i == 0 ? fieldNote
                                  : i == 1 ? fieldInstrument
                                  : i == 2 ? fieldFx1
                                           : fieldFx2);
                break;
            }
        }
    }
    else if (editorPopupOpen && mtPopups.getStepPopupState() == stepPopupNone)
    {
        finishEditorPopup();
    }

    if (editorAuditionNeedsOff && editorAuditionPad == 0xFF &&
        editorAuditionButton == 0xFF && editorAuditionTimer > 120)
    {
        // Jog-wheel auditions have no physical release event; keep the direct note brief.
        sequencer.kitNoteOff(editorAuditionTrigger);
        editorAuditionNeedsOff = false;
    }

    if (dirty)
    {
        refresh(false);
    }
}

// ---------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------

bool cKitMode::onModifier(uint8_t modifierButton, uint8_t state)
{
    if (!patternModeActive)
    {
        // The editor uses Shift only to address Pads 9-16 while its temporary Pad
        // selector context is active. Track events here rather than querying the
        // platform during callback dispatch.
        if (modifierButton == interfaceButtonShift &&
            (state == buttonPress || state == buttonRelease))
        {
            editorShiftHeld = state == buttonPress;
            if (functionSelectMode && nav.focus == kits::kFocusPad)
            {
                dirty = true;
            }
        }
        return false;
    }

    // Track callback events rather than querying the platform mid-dispatch. This makes the
    // contextual Pattern overlay independent of when the button driver updates its held-state map.
    const bool pressed = state == buttonPress;
    if (modifierButton == interfaceButtonShift)
    {
        if (state == buttonPress || state == buttonRelease)
        {
            patternShiftHeld = pressed;
        }
    }
    else if (modifierButton == interfaceButtonInstr)
    {
        if (state == buttonPress || state == buttonRelease)
        {
            patternInstrHeld = pressed;
        }
    }

    // The first entry chord is latched only until either modifier is released.
    // This permits Shift to remain held while Instrument is pressed again (or vice versa).
    if (state == buttonRelease)
    {
        chordLatch = false;
    }

    if (state == buttonPress && patternShiftHeld && patternInstrHeld && !chordLatch)
    {
        openEdit();
        return true;
    }

    refreshPatternButtons();
    return false;
}

void cKitMode::enterPatternMode(bool fromChord)
{
    // Restore the Pattern action-button labels without changing cursor or selection state.
    patternEditor.refreshActualActionButtonPage();
    patternModeActive = true;
    // Entry by chord is itself a Shift+Instrument press. Seed both states so its releases are
    // consumed here and the next complete chord, not the entry gesture, opens the editor.
    // Returning from the Kit Editor is not a chord: no modifier is considered held.
    patternShiftHeld = fromChord;
    patternInstrHeld = fromChord;
    chordLatch = fromChord;
    status = statusNone;
    refreshPatternButtons();
}

void cKitMode::leavePatternMode()
{
    if (!patternModeActive)
    {
        return;
    }
    cutOffHeld();
    patternModeActive = false;
    patternShiftHeld = false;
    patternInstrHeld = false;
    chordLatch = false;
}

void cKitMode::refreshPatternButtons()
{
    if (!patternModeActive)
    {
        return;
    }

    const Layer layer = currentLayer();
    for (uint8_t column = 0; column < kits::kBankSize; ++column)
    {
        // cLabel retains the supplied text pointer; use a persistent external-RAM buffer rather
        // than a loop-local stack array, which becomes invalid as soon as this function returns.
        char* labelText = getPatternLabelBuffer(column);
        if (layer == layerKitSelect)
        {
            snprintf(labelText, 6, "K%d", column + 1);
        }
        else
        {
            const uint8_t member = memberFor(layer == layerChord ? layerBank1 : layer, column);
            snprintf(labelText, 6, "P%02d", member + 1);
        }

        // Pattern Editor action labels may still carry the More-page dot indicator or
        // hidden/disabled styling. Replace the complete presentation, not just the text.
        ip->setButtonObj(interfaceButton0 + column, functEightButtons);
        display.setControlData(patternEditor.label[column], nullptr);
        display.setControlValue(patternEditor.label[column], 1);
        display.setControlColors(patternEditor.label[column], display.getTheme().activeLabelsColors);
        display.setControlStyle(patternEditor.label[column],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 |
                                  controlStyleShow);
        display.setControlStyle2(patternEditor.label[column],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlText(patternEditor.label[column], labelText);
        display.setControlText2(patternEditor.label[column], "");
        display.refreshControl(patternEditor.label[column]);
    }
    display.synchronizeRefresh();
}

void cKitMode::onButton(uint8_t button, uint8_t state)
{
    if (button >= kits::kBankSize)
    {
        return;
    }

    if (state == buttonRelease)
    {
        // A direct audition while the Pattern is playing is held only for the source gesture.
        if (editorAuditionNeedsOff && editorAuditionButton == button)
        {
            sequencer.kitNoteOff(editorAuditionTrigger);
            editorAuditionNeedsOff = false;
            editorAuditionButton = 0xFF;
            editorAuditionPad = 0xFF;
        }
        // Release always uses the identity captured at press time, whatever the layer is now.
        releaseMember(button);
        return;
    }
    if (state != buttonPress)
    {
        return;
    }

    if (!patternModeActive)
    {
        onEditorButton(button);
        return;
    }

    const Layer layer = currentLayer();
    if (layer == layerKitSelect)
    {
        selectKit(button);
    }
    else if (layer == layerBank1 || layer == layerBank2)
    {
        pressMember(button, memberFor(layer, button));
    }
    // The chord itself is handled by onModifier; function buttons are inert while both are held.
    refreshPatternButtons();
}

static void syncSelectionToCursor()
{
    // Recording actions address the single cursor step, even if the editor has a multi-selection.
    const uint8_t step = patternEditor.trackerPattern.actualStep;
    const uint8_t track = patternEditor.trackerPattern.actualTrack;
    sequencer.setSelection(step, track, step, track);
}

namespace
{
// Downstream, mode-specific behaviour behind the single shared trigger entry point (kits::trigger).
struct KitModeSink : kits::ModeSink
{
    cKitMode::Status status = cKitMode::statusNone;
    bool needsOff = false; // the press must be balanced by a note-off on release

    void audition(const kits::Trigger& t) override
    {
        const uint8_t step = patternEditor.trackerPattern.actualStep;
        const uint8_t track = patternEditor.trackerPattern.actualTrack;
        switch (sequencer.kitAudition(t, track, step))
        {
            case Sequencer::kKitAuditionDirect: needsOff = true; break;
            case Sequencer::kKitAuditionRefusedIncompatibleTrack:
                status = cKitMode::statusIncompatibleTrack;
                break;
            case Sequencer::kKitAuditionRefusedNoSelection: status = cKitMode::statusNoSelection; break;
            case Sequencer::kKitAuditionUnavailableWhileRecording:
                status = cKitMode::statusRecording;
                break;
            default: break; // Preview played, or no sound
        }
    }

    void stepRecord(const kits::Trigger& t) override
    {
        syncSelectionToCursor();
        const Sequencer::KitStepResult r = sequencer.kitStepEntry(t);
        if (r == Sequencer::kKitStepWritten)
        {
            patternEditor.moveCursorByStep(); // Step Jump + Step Quantize advance
        }
        else
        {
            status = r == Sequencer::kKitStepRefusedIncompatibleTrack ? cKitMode::statusIncompatibleTrack
                                                                      : cKitMode::statusNoSelection;
        }
    }

    void realtimeRecord(const kits::Trigger& t) override
    {
        syncSelectionToCursor();
        needsOff = true;
        sequencer.kitNoteOn(t);
    }
};

kits::Mode currentMode()
{
    // Same precedence as the Pattern pad handler: realtime, then step, then audition.
    if (sequencer.isRec())
    {
        return kits::kModeRealtimeRecording;
    }
    return isEditMode() ? kits::kModeStepRecording : kits::kModeAudition;
}
} // namespace

void cKitMode::pressMember(uint8_t button, uint8_t member)
{
    lastPlayed[nav.kit] = member + 1;
    // A Kit Mode pad press is the latest member selection for this Kit. Store it
    // through the same per-Kit selection path used by the editor so entry restores it.
    nav.selectPad(member);

    KitModeSink sink;
    kits::Trigger trigger;
    const kits::ResolveResult result = kits::trigger(
      nav.kit, member, mtProject.values.lastUsedInstrument, currentMode(), sink, &trigger);

    status = sink.status;
    if (result == kits::kResolveEmptyMember)
    {
        status = statusEmptyMember;
    }
    else if (result == kits::kResolveNoNote)
    {
        status = statusNoNote; // stored data is kept; nothing sounds (IK-D49)
    }
    else if (result == kits::kResolveSynthUnassigned)
    {
        status = statusNoSynth;
    }

    if (sink.needsOff)
    {
        held.press(button, trigger); // identity captured at press time
    }
}

void cKitMode::releaseMember(uint8_t button)
{
    kits::Trigger t;
    if (held.release(button, t))
    {
        sequencer.kitNoteOff(t);
        dirty = true;
    }
}

void cKitMode::releaseAllMembers()
{
    kits::Trigger t[kits::kBankSize];
    const uint8_t n = held.cutOffAll(t);
    for (uint8_t i = 0; i < n; ++i)
    {
        sequencer.kitNoteOff(t[i]);
    }
    dirty = true;
}

void cKitMode::cutOffHeld()
{
    // IK-D43: voices of the previous kit stop at once. Recording itself is untouched: the realtime
    // note-off is recorded like any release. Every held event is closed with the identity it was
    // started with and removed, so a late physical release finds nothing left to stop.
    releaseAllMembers();
    sequencer.kitStopPreview();
}

void cKitMode::selectKit(uint8_t kit)
{
    if (kit >= kits::kKitCount || kit == nav.kit)
    {
        return; // selecting a kit never touches stored data or the project
    }
    cutOffHeld();
    nav.selectKit(kit); // Performance kit change begins on Pad 1 (IK-D44)
    status = statusNone;
    refreshPatternButtons();
}

void cKitMode::openEdit()
{
    if (!patternModeActive)
    {
        return;
    }

    cutOffHeld();
    patternModeActive = false;
    patternShiftHeld = false;
    patternInstrHeld = false;
    chordLatch = false;
    editorReturn.previousModule = mtInterface.getPreviousModule();
    editorReturn.previousOptions = mtInterface.getPreviousModuleOptions();
    editorReturn.valid = true;
    uint8_t options = kKitEditorStartOption; // open the Kit Editor, not a separate Kit performance screen
    eventFunct(eventActivateKitMode, &patternEditor, &options, nullptr);
}

void cKitMode::backToPerformance()
{
    status = statusNone;
    cancelKitDeleteConfirmation();
    if (editorPopupOpen)
    {
        finishEditorPopup();
    }
    releaseAllMembers();
    if (editorAuditionNeedsOff)
    {
        sequencer.kitNoteOff(editorAuditionTrigger);
        editorAuditionNeedsOff = false;
    }
    sequencer.kitStopPreview();
    memset(&editorClipboard, 0, sizeof(editorClipboard));

    // The Kit Editor is a separate module: entering it deactivated Pattern Editor, which destroyed
    // every Pattern control (Interface::deactivateModule -> display.destroyModulesControls()).
    // Pattern's control handles are therefore stale here and must not be touched. Return the way
    // any module switch does - deactivate this module, re-activate Pattern Editor so it rebuilds
    // its controls and input map - then re-enter the button overlay on the fresh Pattern view.
    const bool restorePrevious = editorReturn.valid;
    const hModule previousModule = editorReturn.previousModule;
    const uint32_t previousOptions = editorReturn.previousOptions;
    editorReturn.valid = false;

    mtInterface.deactivateModule(this);
    mtInterface.activateModule(&patternEditor, 0);
    if (restorePrevious)
    {
        mtInterface.setPreviousModule(previousModule, previousOptions);
    }
    enterPatternMode(false);
    // Nothing of this module is on screen any more; callers must not touch Kit Editor state.
}

// ---------------------------------------------------------------------------------------------
// Kit Editor shell input
// ---------------------------------------------------------------------------------------------

void cKitMode::auditionSelectedPad(uint8_t sourcePad, uint8_t sourceButton)
{
    // Close an earlier direct audition before starting another one. This matters when the Pattern
    // is playing: that path is a held note-on/off pair rather than the one-step Preview.
    if (editorAuditionNeedsOff)
    {
        sequencer.kitNoteOff(editorAuditionTrigger);
        editorAuditionNeedsOff = false;
    }
    editorAuditionPad = 0xFF;
    editorAuditionButton = 0xFF;
    editorAuditionTimer = 0;

    // Audition the selected member through the shared trigger entry point; never changes recording.
    KitModeSink sink;
    kits::Trigger trigger;
    const kits::ResolveResult result = kits::trigger(
      nav.kit, nav.pad, mtProject.values.lastUsedInstrument, kits::kModeAudition, sink, &trigger);
    if (sink.needsOff)
    {
        editorAuditionTrigger = trigger;
        editorAuditionNeedsOff = true;
        editorAuditionPad = sourcePad;
        editorAuditionButton = sourceButton;
    }
    status = sink.status;
    if (result == kits::kResolveEmptyMember)
    {
        status = statusEmptyMember;
    }
    else if (result == kits::kResolveNoNote)
    {
        status = statusNoNote;
    }
    else if (result == kits::kResolveSynthUnassigned)
    {
        status = statusNoSynth;
    }
    dirty = true;
}

void cKitMode::onEditorButton(uint8_t button)
{
    if (kitDeleteConfirmationPending)
    {
        cancelKitDeleteConfirmation();
    }
    status = statusNone;
    if (functionSelectMode)
    {
        // In the temporary selector context all eight function buttons are grid
        // selectors. Shift addresses the second Pad bank; Kit selection is 1-8.
        if (nav.focus == kits::kFocusKit)
        {
            nav.selectKitEditor(button);
        }
        else
        {
            nav.selectPad(static_cast<uint8_t>(button + (editorShiftHeld ? kits::kBankSize : 0)));
        }
        functionSelectMode = false;
        dirty = true;
        return;
    }
    switch (kits::editorActionFor(button))
    {
        case kits::kActAudition: auditionSelectedPad(0xFF, button); break;
        case kits::kActPadSelect:
            // Pad grid takes focus; the last parameter remains armed for rubber-pad editing.
            fieldHasFocus = false;
            nav.setFocus(kits::kFocusPad);
            functionSelectMode = true;
            break;
        case kits::kActKitSelect:
            fieldEditActive = false;
            fieldHasFocus = false;
            nav.setFocus(kits::kFocusKit);
            functionSelectMode = true;
            break;
        case kits::kActBack:
            backToPerformance();
            return; // this module is no longer active; do not schedule an editor refresh
        case kits::kActReserved: break; // Deferred controls are intentionally inert.
        default: break;
    }
    dirty = true;
}

void cKitMode::onArrow(uint8_t arrowButton)
{
    if (patternModeActive || screen != screenEdit)
    {
        return;
    }
    if (kitDeleteConfirmationPending)
    {
        cancelKitDeleteConfirmation();
    }
    status = statusNone;
    // Restore normal function-button actions, but keep the Pad/Kit grid as arrow focus.
    functionSelectMode = false;
    if (fieldHasFocus)
    {
        if (arrowButton == interfaceButtonLeft)
        {
            selectEditorField(static_cast<EditorField>((selectedField + fieldCount - 1) % fieldCount));
        }
        else if (arrowButton == interfaceButtonRight)
        {
            selectEditorField(static_cast<EditorField>((selectedField + 1) % fieldCount));
        }
        else if (arrowButton == interfaceButtonUp)
        {
            changeEditorValue(1, isHeld(interfaceButtonShift));
        }
        else if (arrowButton == interfaceButtonDown)
        {
            changeEditorValue(-1, isHeld(interfaceButtonShift));
        }
    }
    else
    {
        if (arrowButton == interfaceButtonLeft) nav.move(kits::kArrowLeft);
        else if (arrowButton == interfaceButtonRight) nav.move(kits::kArrowRight);
        else if (arrowButton == interfaceButtonUp) nav.move(kits::kArrowUp);
        else if (arrowButton == interfaceButtonDown) nav.move(kits::kArrowDown);
    }
    dirty = true;
}

uint8_t cKitMode::inheritedFxType() const
{
    if (lastEditedFxTypeValid)
    {
        return lastEditedFxType;
    }
    const uint8_t fxCount = FX_COUNT - FX_COUNT_HIDDEN_FXes;
    const uint8_t fxIndex = mtProject.values.lastUsedFx >= 2 && mtProject.values.lastUsedFx < fxCount
                              ? mtProject.values.lastUsedFx : 2;
    return interfaceGlobals.fxIDs[fxIndex];
}

void cKitMode::rememberFxType(uint8_t fxType)
{
    lastEditedFxType = fxType;
    lastEditedFxTypeValid = true;
    const int nameIndex = interfaceGlobals.fxIdToName(fxType);
    const uint8_t fxCount = FX_COUNT - FX_COUNT_HIDDEN_FXes;
    if (nameIndex > 1 && nameIndex < fxCount)
    {
        mtProject.values.lastUsedFx = static_cast<uint8_t>(nameIndex);
    }
}

void cKitMode::selectEditorField(EditorField field)
{
    if (field >= fieldCount)
    {
        return;
    }
    if (kitDeleteConfirmationPending)
    {
        cancelKitDeleteConfirmation();
    }
    selectedField = field;
    fieldEditActive = true;
    fieldHasFocus = true;
    functionSelectMode = false;
    nav.setFocus(kits::kFocusPad);
    status = statusNone;
    dirty = true;
}

void cKitMode::changeEditorValue(int16_t delta, bool changeFxType)
{
    if (!fieldEditActive || !fieldHasFocus || delta == 0)
    {
        return;
    }
    functionSelectMode = false;

    kits::Kit& selectedKit = kits::kit(nav.kit);
    kits::Member& member = selectedKit.members[nav.pad];
    int result = kits::kMutationOk;

    switch (selectedField)
    {
        case fieldNote:
        {
            int value = (member.flags & kits::kHasNote) ? member.note : 60;
            value += changeFxType ? delta * 12 : delta;
            if (value < 0) value = 0;
            if (value > 127) value = 127;
            result = kits::setNote(nav.kit, nav.pad, static_cast<uint8_t>(value));
            break;
        }
        case fieldVelocity:
        {
            if (!(member.flags & kits::kHasNote))
            {
                status = statusNoNote;
                dirty = true;
                return;
            }
            int value = (member.flags & kits::kHasVelocity) ? member.velocity : 100;
            if (value > 100) value = 100; // clamp legacy values to the Pattern Editor range
            value += delta;
            if (value < 0) value = 0;
            if (value > 100) value = 100;
            result = kits::setVelocity(nav.kit, nav.pad, static_cast<uint8_t>(value));
            break;
        }
        case fieldInstrument:
        {
            kits::KitType type = static_cast<kits::KitType>(selectedKit.type);
            if (type == kits::kTypeNone)
            {
                type = kits::kTypeSample;
            }

            int first = 0;
            int last = kSampleInstrumentsCount - 1;
            if (type == kits::kTypeMidi)
            {
                first = MIDI_INSTRUMENTS_START_IDX;
                last = MIDI_INSTRUMENTS_START_IDX + kMidiInstrumentsCount - 1;
            }
#if GUI_HANDLE_SYNTH
            else if (type == kits::kTypeSynth)
            {
                first = SYNTH_INSTRUMENTS_START_IDX;
                last = SYNTH_INSTRUMENTS_START_IDX + kSynthParts - 1;
            }
#endif
            int value = (type == kits::kTypeSynth && (selectedKit.flags & kits::kKitHasSynth))
                          ? selectedKit.synthInstrument
                          : ((member.flags & kits::kHasInstrument) ? member.instrument
                                                                  : mtProject.values.lastUsedInstrument);
            value += delta;
            if (value < first) value = first;
            if (value > last) value = last;
            result = kits::assignInstrument(nav.kit,
                                            nav.pad,
                                            static_cast<uint8_t>(value),
                                            type,
                                            (member.flags & kits::kHasNote) ? member.note : 60,
                                            static_cast<uint8_t>(last + 1));
            break;
        }
        case fieldFx1:
        case fieldFx2:
        {
            const uint8_t slot = selectedField == fieldFx1 ? 0 : 1;
            const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
            const bool hasFx = (member.flags & flag) != 0;
            uint8_t fxType = hasFx ? member.fxType[slot] : inheritedFxType();
            uint8_t fxValue = hasFx ? member.fxValue[slot]
                                    : static_cast<uint8_t>(sequencer.getFxDefault(fxType));
            if (changeFxType)
            {
                const uint8_t count = FX_COUNT - FX_COUNT_HIDDEN_FXes;
                int nameIndex = interfaceGlobals.fxIdToName(fxType);
                if (nameIndex < 1 || nameIndex >= count) nameIndex = 2;
                nameIndex += delta;
                if (nameIndex < 1) nameIndex = count - 1;
                if (nameIndex >= count) nameIndex = 1;
                fxType = static_cast<uint8_t>(interfaceGlobals.fxNameToId(nameIndex));
            }

            const int minValue = sequencer.getFxMin(fxType);
            const int maxValue = sequencer.getFxMax(fxType);
            int value = changeFxType
                           ? (hasFx ? fxValue : sequencer.getFxDefault(fxType))
                           : fxValue + delta;
            if (value < minValue) value = minValue;
            if (value > maxValue) value = maxValue;
            fxValue = static_cast<uint8_t>(value);
            result = kits::setFx(nav.kit, nav.pad, slot, fxType, fxValue);
            break;
        }
        default: return;
    }

    if (result == kits::kMutationOk)
    {
        status = statusNone;
        dirty = true;
        if (selectedField == fieldFx1 || selectedField == fieldFx2)
        {
            const uint8_t slot = selectedField == fieldFx1 ? 0 : 1;
            rememberFxType(member.fxType[slot]);
        }
        if (selectedField == fieldNote && changeFxType)
        {
            // Match Pattern Note octave-jog: audition the newly selected note.
            auditionSelectedPad();
        }
    }
    else
    {
        status = statusReserved;
        dirty = true;
    }
}

bool cKitMode::selectedMemberIsBeatSlice() const
{
    const kits::Kit& kit = kits::kitConst(nav.kit);
    if (kit.type != kits::kTypeNone && kit.type != kits::kTypeSample)
    {
        return false; // MIDI and Synth kits have no slices
    }
    const kits::Member& member = kit.members[nav.pad];
    const uint8_t instrument = (member.flags & kits::kHasInstrument)
                                 ? member.instrument
                                 : mtProject.values.lastUsedInstrument;
    // Same test as Pattern Editor's rubber-pad Note entry.
    return instrument < kSampleInstrumentsCount &&
           mtProject.instrument[instrument].playMode == playModeBeatSlice;
}

void cKitMode::onEditorPad(uint8_t pad, uint8_t state, int16_t velocity)
{
    (void)velocity; // Pad entry is position-based, matching the Pattern Editor's rubber-pad mapping.
    if (patternModeActive || pad >= interfacePadsCount)
    {
        return;
    }
    if (state == padRelease)
    {
        if (editorAuditionNeedsOff && editorAuditionPad == pad)
        {
            sequencer.kitNoteOff(editorAuditionTrigger);
            editorAuditionNeedsOff = false;
            editorAuditionPad = 0xFF;
            editorAuditionButton = 0xFF;
        }
        return;
    }
    if (state != padPress)
    {
        return;
    }

    if (!fieldEditActive)
    {
        return;
    }
    functionSelectMode = false;

    switch (selectedField)
    {
        case fieldNote:
        {
            // Pattern Editor maps pads through the Beat Slice converter for a Beat Slice instrument.
            const uint8_t note = mtPadBoard.getNoteFromPad(pad, selectedMemberIsBeatSlice());
            kits::setNote(nav.kit, nav.pad, note);
            break;
        }
        case fieldVelocity:
        {
            if (!(kits::kitConst(nav.kit).members[nav.pad].flags & kits::kHasNote))
            {
                status = statusNoNote;
                dirty = true;
                return;
            }
            // Match Pattern volume/velocity editing: 48 pads span 0-100.
            const int value = (static_cast<int>(pad) * 100 + 23) / 47;
            kits::setVelocity(nav.kit, nav.pad, static_cast<uint8_t>(value));
            break;
        }
        case fieldInstrument:
        {
            const kits::KitType type = static_cast<kits::KitType>(kits::kitConst(nav.kit).type);
            if (type == kits::kTypeNone || type == kits::kTypeSample)
            {
                if (pad < kSampleInstrumentsCount)
                {
                    kits::assignInstrument(nav.kit, nav.pad, pad, kits::kTypeSample, 60,
                                           kSampleInstrumentsCount);
                }
            }
            else if (type == kits::kTypeMidi && pad < kMidiInstrumentsCount)
            {
                kits::assignInstrument(nav.kit, nav.pad, MIDI_INSTRUMENTS_START_IDX + pad,
                                       kits::kTypeMidi,
                                       (kits::kitConst(nav.kit).members[nav.pad].flags & kits::kHasNote)
                                         ? kits::kitConst(nav.kit).members[nav.pad].note : 60,
                                       MIDI_INSTRUMENTS_START_IDX + kMidiInstrumentsCount);
            }
#if GUI_HANDLE_SYNTH
            else if (type == kits::kTypeSynth && pad < kSynthParts)
            {
                kits::assignInstrument(nav.kit, nav.pad, SYNTH_INSTRUMENTS_START_IDX + pad,
                                       kits::kTypeSynth, 60,
                                       SYNTH_INSTRUMENTS_START_IDX + kSynthParts);
            }
#endif
            break;
        }
        case fieldFx1:
        case fieldFx2:
        {
            const uint8_t slot = selectedField == fieldFx1 ? 0 : 1;
            const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
            const kits::Member& m = kits::kitConst(nav.kit).members[nav.pad];
            const uint8_t type = (m.flags & flag) ? m.fxType[slot] : inheritedFxType();
            const int minValue = sequencer.getFxMin(type);
            const int maxValue = sequencer.getFxMax(type);
            const int padRange = maxValue - minValue;
            const int lastHandledPad = padRange < 47 ? padRange : 47;
            const int selectedPad = pad < lastHandledPad ? pad : lastHandledPad;
            const int value = lastHandledPad > 0
                                ? minValue + (padRange * selectedPad + lastHandledPad / 2) /
                                               lastHandledPad
                                : minValue;
            const int result = kits::setFx(nav.kit, nav.pad, slot, type, static_cast<uint8_t>(value));
            if (result == kits::kMutationOk)
            {
                rememberFxType(type);
            }
            break;
        }
        default: break;
    }
    status = statusNone;
    dirty = true;
    // Audition the updated member immediately; empty or note-less members remain silent.
    auditionSelectedPad(pad, 0xFF);
}

static void cancelKitDeleteConfirmation()
{
    if (KM->kitDeleteConfirmationPending)
    {
        mtPopups.hideInfoPopup();
        KM->kitDeleteConfirmationPending = false;
        KM->dirty = true;
    }
}

static void copyEditorSelection()
{
    if (KM->fieldHasFocus)
    {
        const kits::Kit& kit = kits::kitConst(KM->nav.kit);
        const kits::Member& member = kit.members[KM->nav.pad];
        editorClipboard.kind = kClipboardParameter;
        editorClipboard.field = KM->selectedField;
        editorClipboard.present = 0;
        editorClipboard.kitType = kit.type;
        editorClipboard.value = 0;
        editorClipboard.fxType = 0;

        switch (KM->selectedField)
        {
            case cKitMode::fieldNote:
                editorClipboard.present = (member.flags & kits::kHasNote) != 0;
                editorClipboard.value = member.note;
                break;
            case cKitMode::fieldVelocity:
                editorClipboard.present = (member.flags & kits::kHasVelocity) != 0;
                editorClipboard.value = member.velocity;
                break;
            case cKitMode::fieldInstrument:
                if (kit.type == kits::kTypeSynth)
                {
                    editorClipboard.present = (kit.flags & kits::kKitHasSynth) != 0;
                    editorClipboard.value = kit.synthInstrument;
                }
                else
                {
                    editorClipboard.present = (member.flags & kits::kHasInstrument) != 0;
                    editorClipboard.value = member.instrument;
                }
                break;
            case cKitMode::fieldFx1:
            case cKitMode::fieldFx2:
            {
                const uint8_t slot = KM->selectedField == cKitMode::fieldFx1 ? 0 : 1;
                const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
                editorClipboard.present = (member.flags & flag) != 0;
                editorClipboard.fxType = member.fxType[slot];
                editorClipboard.value = member.fxValue[slot];
                break;
            }
            default:
                editorClipboard.kind = kClipboardEmpty;
                return;
        }
        mtPopups.show(0, "Copied parameter");
    }
    else if (KM->nav.focus == kits::kFocusKit)
    {
        editorClipboard.kind = kClipboardKit;
        editorClipboard.kit = kits::kitConst(KM->nav.kit);
        mtPopups.show(0, "Copied Kit");
    }
    else
    {
        editorClipboard.kind = kClipboardPad;
        editorClipboard.kitType = kits::kitConst(KM->nav.kit).type;
        editorClipboard.member = kits::kitConst(KM->nav.kit).members[KM->nav.pad];
        mtPopups.show(0, "Copied Pad");
    }
}

static bool pasteEditorParameter()
{
    if (editorClipboard.kind != kClipboardParameter ||
        editorClipboard.field != KM->selectedField)
    {
        return false;
    }

    kits::Kit& kit = kits::kit(KM->nav.kit);
    kits::Member& member = kit.members[KM->nav.pad];
    kits::MutationResult result = kits::kMutationOk;

    switch (KM->selectedField)
    {
        case cKitMode::fieldNote:
            result = editorClipboard.present
                       ? kits::setNote(KM->nav.kit, KM->nav.pad, editorClipboard.value)
                       : kits::clearNote(KM->nav.kit, KM->nav.pad);
            break;
        case cKitMode::fieldVelocity:
            result = editorClipboard.present
                       ? kits::setVelocity(KM->nav.kit, KM->nav.pad, editorClipboard.value)
                       : kits::clearVelocity(KM->nav.kit, KM->nav.pad);
            break;
        case cKitMode::fieldInstrument:
            if (editorClipboard.present)
            {
                if (editorClipboard.kitType == kits::kTypeNone ||
                    editorClipboard.kitType >= kits::kTypeCount ||
                    (kit.type != kits::kTypeNone && kit.type != editorClipboard.kitType))
                {
                    return false;
                }
                kit.type = editorClipboard.kitType;
                if (kit.type == kits::kTypeSynth)
                {
                    kit.flags |= kits::kKitHasSynth;
                    kit.synthInstrument = editorClipboard.value;
                }
                else
                {
                    member.instrument = editorClipboard.value;
                    member.flags |= kits::kHasInstrument;
                }
            }
            else if (kit.type == kits::kTypeSynth)
            {
                kit.flags &= ~kits::kKitHasSynth;
                kit.synthInstrument = 0;
            }
            else
            {
                member.flags &= ~kits::kHasInstrument;
                member.instrument = 0;
            }
            break;
        case cKitMode::fieldFx1:
        case cKitMode::fieldFx2:
        {
            const uint8_t slot = KM->selectedField == cKitMode::fieldFx1 ? 0 : 1;
            result = editorClipboard.present
                       ? kits::setFx(KM->nav.kit, KM->nav.pad, slot,
                                     editorClipboard.fxType, editorClipboard.value)
                       : kits::clearFx(KM->nav.kit, KM->nav.pad, slot);
            break;
        }
        default:
            return false;
    }

    return result == kits::kMutationOk;
}

static void pasteEditorSelection()
{
    bool pasted = false;
    if (KM->fieldHasFocus)
    {
        pasted = pasteEditorParameter();
    }
    else if (KM->nav.focus == kits::kFocusKit && editorClipboard.kind == kClipboardKit)
    {
        kits::kit(KM->nav.kit) = editorClipboard.kit;
        pasted = true;
    }
    else if (KM->nav.focus == kits::kFocusPad && editorClipboard.kind == kClipboardPad)
    {
        kits::Kit& destination = kits::kit(KM->nav.kit);
        if (editorClipboard.member.flags & kits::kHasInstrument)
        {
            // An explicit Sample / MIDI instrument belongs to the source Kit's type.
            // Preserve the untyped-first-assignment invariant when pasting into a new Kit.
            if ((editorClipboard.kitType != kits::kTypeSample &&
                 editorClipboard.kitType != kits::kTypeMidi) ||
                (destination.type != kits::kTypeNone && destination.type != editorClipboard.kitType))
            {
                KM->status = cKitMode::statusClipboardMismatch;
                KM->dirty = true;
                return;
            }
            if (destination.type == kits::kTypeNone)
            {
                destination.type = editorClipboard.kitType;
            }
        }
        destination.members[KM->nav.pad] = editorClipboard.member;
        pasted = true;
    }

    if (pasted)
    {
        KM->status = cKitMode::statusNone;
        mtPopups.show(0, "Pasted");
    }
    else
    {
        KM->status = cKitMode::statusClipboardMismatch;
    }
    KM->dirty = true;
}

static void deleteEditorParameter()
{
    kits::Kit& kit = kits::kit(KM->nav.kit);
    kits::Member& member = kit.members[KM->nav.pad];
    switch (KM->selectedField)
    {
        case cKitMode::fieldNote: kits::clearNote(KM->nav.kit, KM->nav.pad); break;
        case cKitMode::fieldVelocity: kits::clearVelocity(KM->nav.kit, KM->nav.pad); break;
        case cKitMode::fieldInstrument:
            if (kit.type == kits::kTypeSynth)
            {
                kit.flags &= ~kits::kKitHasSynth;
                kit.synthInstrument = 0;
            }
            else
            {
                member.flags &= ~kits::kHasInstrument;
                member.instrument = 0;
            }
            break;
        case cKitMode::fieldFx1: kits::clearFx(KM->nav.kit, KM->nav.pad, 0); break;
        case cKitMode::fieldFx2: kits::clearFx(KM->nav.kit, KM->nav.pad, 1); break;
        default: break;
    }
    KM->status = cKitMode::statusNone;
    KM->dirty = true;
}

static void functCopyPaste(uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }
    if (KM->kitDeleteConfirmationPending)
    {
        cancelKitDeleteConfirmation();
        return;
    }
    if (isHeld(interfaceButtonShift))
    {
        pasteEditorSelection();
    }
    else
    {
        copyEditorSelection();
    }
    KM->dirty = true;
}

static void functDelete(uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }
    if (KM->kitDeleteConfirmationPending)
    {
        cancelKitDeleteConfirmation();
        kits::resetKit(KM->nav.kit);
        KM->nav.lastSelectedPadPlus1[KM->nav.kit] = 0;
        KM->lastPlayed[KM->nav.kit] = 0;
        KM->nav.pad = 0;
        KM->fieldEditActive = false;
        KM->functionSelectMode = false;
        KM->status = cKitMode::statusNone;
        KM->dirty = true;
        mtPopups.show(0, "Kit cleared");
        return;
    }

    if (KM->fieldHasFocus)
    {
        deleteEditorParameter();
    }
    else if (KM->nav.focus == kits::kFocusKit)
    {
        KM->kitDeleteConfirmationPending = true;
        mtPopups.showInfoPopup("Delete this Kit?", "Delete again: yes; Copy/arrow: cancel");
    }
    else
    {
        kits::clearMember(KM->nav.kit, KM->nav.pad);
        KM->status = cKitMode::statusNone;
        KM->dirty = true;
        mtPopups.show(0, "Pad cleared");
    }
}

void cKitMode::openEditorPopup(EditorField field)
{
    if (patternModeActive || screen != screenEdit || editorPopupOpen ||
        mtPopups.getStepPopupState() != stepPopupNone)
    {
        return;
    }

    selectEditorField(field);
    editorPopupField = field;
    editorPopupOpen = true;
    editorPopupButton = field == fieldNote ? 0
                        : field == fieldInstrument ? 1
                        : field == fieldFx1 ? 2
                                            : 3;

    switch (field)
    {
        case fieldNote:
        {
            int8_t initialPad = -1;
            const kits::Member& member = kits::kitConst(nav.kit).members[nav.pad];
            if (member.flags & kits::kHasNote)
            {
                uint8_t matchingPads[interfacePadsCount] = {};
                if (mtPadBoard.countPadsWithNote(member.note, matchingPads))
                {
                    for (uint8_t i = 0; i < interfacePadsCount; ++i)
                    {
                        if (matchingPads[i]) initialPad = i;
                    }
                }
            }
            mtPopups.showStepPopup(stepPopupNote, initialPad);
            break;
        }
        case fieldInstrument:
        {
            const kits::Kit& kit = kits::kitConst(nav.kit);
            const kits::Member& member = kit.members[nav.pad];
            const kits::KitType type = static_cast<kits::KitType>(kit.type);
            const enumStepPopups popup = type == kits::kTypeMidi ? stepPopupOnlyMidiInstr
                                                                 : stepPopupInstr;
            const uint8_t initialInstrument =
              type == kits::kTypeSynth && (kit.flags & kits::kKitHasSynth)
                ? kit.synthInstrument
                : (member.flags & kits::kHasInstrument) ? member.instrument
                                                        : mtProject.values.lastUsedInstrument;
            mtProject.values.lastUsedInstrument = initialInstrument;
            mtPopups.showStepPopup(popup, initialInstrument);
            break;
        }
        case fieldFx1:
        case fieldFx2:
        {
            const uint8_t slot = field == fieldFx1 ? 0 : 1;
            const kits::Member& member = kits::kitConst(nav.kit).members[nav.pad];
            const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
            const uint8_t fxType = (member.flags & flag) ? member.fxType[slot] : inheritedFxType();
            const int nameIndex = interfaceGlobals.fxIdToName(fxType);
            const uint8_t fxCount = FX_COUNT - FX_COUNT_HIDDEN_FXes;
            if (nameIndex > 1 && nameIndex < fxCount)
            {
                mtProject.values.lastUsedFx = static_cast<uint8_t>(nameIndex);
            }
            mtPopups.showStepPopup(stepPopupFx, mtProject.values.lastUsedFx);
            break;
        }
        default:
            editorPopupOpen = false;
            editorPopupButton = 0xFF;
            break;
    }
    dirty = true;
}

void cKitMode::finishEditorPopup()
{
    if (!editorPopupOpen)
    {
        return;
    }

    const EditorField field = editorPopupField;
    kits::Kit& kit = kits::kit(nav.kit);
    kits::Member& member = kit.members[nav.pad];
    int result = kits::kMutationOk;

    switch (field)
    {
        case fieldNote:
            result = kits::setNote(nav.kit, nav.pad, mtProject.values.lastUsedNote);
            break;
        case fieldInstrument:
        {
            const uint8_t instrument = mtProject.values.lastUsedInstrument;
            kits::KitType type = instrument < kSampleInstrumentsCount ? kits::kTypeSample
                                : instrument < SYNTH_INSTRUMENTS_START_IDX ? kits::kTypeMidi
                                                                            : kits::kTypeSynth;
            uint8_t limit = kSampleInstrumentsCount;
            if (type == kits::kTypeMidi)
            {
                limit = MIDI_INSTRUMENTS_START_IDX + kMidiInstrumentsCount;
            }
#if GUI_HANDLE_SYNTH
            else if (type == kits::kTypeSynth)
            {
                limit = SYNTH_INSTRUMENTS_START_IDX + kSynthParts;
            }
#else
            else if (type == kits::kTypeSynth)
            {
                status = statusReserved;
                break;
            }
#endif
            result = kits::assignInstrument(nav.kit, nav.pad, instrument, type,
                                            (member.flags & kits::kHasNote) ? member.note : 60,
                                            limit);
            break;
        }
        case fieldFx1:
        case fieldFx2:
        {
            const uint8_t slot = field == fieldFx1 ? 0 : 1;
            const uint8_t fxCount = FX_COUNT - FX_COUNT_HIDDEN_FXes;
            const uint8_t fxIndex = mtProject.values.lastUsedFx >= 2 && mtProject.values.lastUsedFx < fxCount
                                      ? mtProject.values.lastUsedFx : 2;
            const uint8_t fxType = interfaceGlobals.fxIDs[fxIndex];
            const int minValue = sequencer.getFxMin(fxType);
            const int maxValue = sequencer.getFxMax(fxType);
            const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
            int value = (member.flags & flag) ? member.fxValue[slot] : sequencer.getFxDefault(fxType);
            if (value < minValue) value = minValue;
            if (value > maxValue) value = maxValue;
            result = kits::setFx(nav.kit, nav.pad, slot, fxType, static_cast<uint8_t>(value));
            if (result == kits::kMutationOk)
            {
                rememberFxType(fxType);
            }
            break;
        }
        default: break;
    }

    editorPopupOpen = false;
    editorPopupButton = 0xFF;
    mtPopups.hideStepPopups();
    restoreEditorInputHandlers();
    if (result != kits::kMutationOk && status == statusNone)
    {
        status = statusReserved;
    }
    dirty = true;
}

// ---------------------------------------------------------------------------------------------
// Button handlers
// ---------------------------------------------------------------------------------------------

static void functSwitchModule(uint8_t button)
{
    KM->eventFunct(eventSwitchModule, KM, &button, nullptr);
}

static void functReturnToCaller(uint8_t button)
{
    (void)button;
    KM->eventFunct(eventSwitchToPreviousModule, KM, nullptr, nullptr);
}

static void functEightButtons(uint8_t button, uint8_t state)
{
    KM->onButton(button, state);
}

static void functShiftButton(uint8_t state)
{
    KM->onModifier(interfaceButtonShift, state);
}

static void functInstrumentButton(uint8_t state)
{
    KM->onModifier(interfaceButtonInstr, state);
}

static void functPlayAction()
{
    if (sequencer.getSeqState() == Sequencer::SEQ_STATE_STOP)
    {
        sequencer.playPattern();
    }
    else
    {
        sequencer.stop();
    }
}

static void functMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(KM);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(KM);
    }
}

static void functEditorShortcut(uint8_t button, uint8_t state)
{
    uint8_t index = 0xFF;
    cKitMode::EditorField field = cKitMode::fieldNote;
    switch (button)
    {
        case interfaceButtonNote: index = 0; field = cKitMode::fieldNote; break;
        case interfaceButtonInstr: index = 1; field = cKitMode::fieldInstrument; break;
        // The physical VOL key is Pattern FX1; the physical FX key is Pattern FX2.
        case interfaceButtonFx2: index = 2; field = cKitMode::fieldFx1; break;
        case interfaceButtonFx1: index = 3; field = cKitMode::fieldFx2; break;
        default: return;
    }

    if (state == buttonPress)
    {
        KM->selectEditorField(field);
        KM->editorButtonPressed[index] = true;
        KM->editorButtonTimers[index] = 0;
    }
    else if (state == buttonHold)
    {
        KM->selectEditorField(field);
        KM->openEditorPopup(field);
    }
    else if (state == buttonRelease)
    {
        KM->editorButtonPressed[index] = false;
        if (KM->editorPopupOpen && KM->editorPopupButton == index)
        {
            KM->finishEditorPopup();
        }
    }
}

static void functEditorEncoder(int16_t value)
{
    KM->changeEditorValue(value, isHeld(interfaceButtonShift));
}

static void functEditorPads(uint8_t pad, uint8_t state, int16_t velocity)
{
    KM->onEditorPad(pad, state, velocity);
}

static void restoreEditorInputHandlers()
{
    mtInterface.ip->setButtonObj(interfaceButtonNote, functEditorShortcut);
    mtInterface.ip->setButtonObj(interfaceButtonInstr, functEditorShortcut);
    mtInterface.ip->setButtonObj(interfaceButtonFx1, functEditorShortcut);
    mtInterface.ip->setButtonObj(interfaceButtonFx2, functEditorShortcut);
    mtInterface.ip->setButtonObj(interfaceButtonCopy, functCopyPaste);
    mtInterface.ip->setButtonObj(interfaceButtonDelete, functDelete);
    mtInterface.ip->setButtonObj(interfaceButtonShift, functShiftButton);
    KM->editorShiftHeld = isHeld(interfaceButtonShift); // popup input temporarily clears the Shift handler
    for (uint8_t column = 0; column < kits::kBankSize; ++column)
    {
        mtInterface.ip->setButtonObj(interfaceButton0 + column, functEightButtons);
    }
    mtInterface.ip->setButtonObj(interfaceButtonLeft, buttonPress, functArrow);
    mtInterface.ip->setButtonObj(interfaceButtonRight, buttonPress, functArrow);
    mtInterface.ip->setButtonObj(interfaceButtonUp, buttonPress, functArrow);
    mtInterface.ip->setButtonObj(interfaceButtonDown, buttonPress, functArrow);
    mtInterface.ip->setPotObj(interfacePot0, functEditorEncoder, false);
    mtInterface.ip->setPadsGlobal(functEditorPads);
}

static void functArrow(uint8_t button)
{
    KM->onArrow(button);
}

#endif // MOD_INSTRUMENT_KITS
