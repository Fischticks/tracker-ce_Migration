#ifdef MOD_INSTRUMENT_KITS

#include "kitMode/kitMode.h"

#include <stdio.h>
#include <string.h>

#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "fileManager.h"
#include "mtSequencer.h"
#include "mtStructs.h"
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

static bool isHeld(uint8_t button)
{
    return mtInterface.getPlatform()->getButtons()->isButtonPressed(button);
}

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
    ip->setButtonObj(interfaceButtonShift, functShiftButton);
    ip->setButtonObj(interfaceButtonInstr, functInstrumentButton);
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
    // Every sounding member gets its own note-off before the Pattern handlers come back.
    releaseAllMembers();
    sequencer.kitStopPreview();
    sequencer.stopManualNotes();
    moduleRefresh = 0;
    patternModeActive = false;
    patternShiftHeld = false;
    patternInstrHeld = false;
    chordLatch = false;
    status = statusNone;
}

void cKitMode::update()
{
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

    if (!patternShiftHeld && !patternInstrHeld)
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

void cKitMode::enterPatternMode()
{
    // Restore the Pattern action-button labels without changing cursor or selection state.
    patternEditor.refreshActualActionButtonPage();
    patternModeActive = true;
    // Entry is itself a Shift+Instrument chord. Seed both states so its releases are consumed
    // here and the next complete chord, not the entry gesture, opens the editor.
    patternShiftHeld = true;
    patternInstrHeld = true;
    chordLatch = true;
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
    uint8_t options = kKitEditorStartOption; // open the Kit Editor, not a separate Kit performance screen
    eventFunct(eventActivateKitMode, &patternEditor, &options, nullptr);
}

void cKitMode::backToPerformance()
{
    status = statusNone;
    eventFunct(eventSwitchToPreviousModule, this, nullptr, nullptr);
}

// ---------------------------------------------------------------------------------------------
// Kit Editor shell input
// ---------------------------------------------------------------------------------------------

void cKitMode::auditionSelectedPad()
{
    // Explicit Audition of the selected member through the shared trigger entry point. It never
    // changes the recording state, so it always uses the audition mode.
    KitModeSink sink;
    const kits::ResolveResult result = kits::trigger(
      nav.kit, nav.pad, mtProject.values.lastUsedInstrument, kits::kModeAudition, sink);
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
    status = statusNone;
    switch (kits::editorActionFor(button))
    {
        case kits::kActAudition: auditionSelectedPad(); break;
        case kits::kActPadSelect: nav.setFocus(kits::kFocusPad); break;
        case kits::kActKitSelect: nav.setFocus(kits::kFocusKit); break;
        case kits::kActBack: backToPerformance(); break;
        case kits::kActReserved: status = statusReserved; break; // Pad/Kit Name, Import, Export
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
    status = statusNone;
    if (arrowButton == interfaceButtonLeft) nav.move(kits::kArrowLeft);
    else if (arrowButton == interfaceButtonRight) nav.move(kits::kArrowRight);
    else if (arrowButton == interfaceButtonUp) nav.move(kits::kArrowUp);
    else if (arrowButton == interfaceButtonDown) nav.move(kits::kArrowDown);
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

static void functArrow(uint8_t button)
{
    KM->onArrow(button);
}

#endif // MOD_INSTRUMENT_KITS
