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

static void functSwitchModule(uint8_t button);
static void functReturnToCaller(uint8_t button);
static void functEightButtons(uint8_t button, uint8_t state);
static void functShiftButton(uint8_t state);
static void functInstrumentButton(uint8_t state);
static void functPlayAction();
static void functMenu(uint8_t state);

static bool isHeld(uint8_t button)
{
    return mtInterface.getPlatform()->getButtons()->isButtonPressed(button);
}

// ---------------------------------------------------------------------------------------------
// State machine
// ---------------------------------------------------------------------------------------------

cKitMode::Layer cKitMode::currentLayer() const
{
    return layerFor(isHeld(interfaceButtonShift), isHeld(interfaceButtonInstr));
}

// ---------------------------------------------------------------------------------------------
// Module lifecycle
// ---------------------------------------------------------------------------------------------

void cKitMode::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    screen = screenPerformance;
    status = statusNone;
    dirty = true;
    for (auto& h : held)
    {
        h = Held();
    }
    // The press that brought us here is still down; it must not count as the Kit Edit chord.
    chordLatch = isHeld(interfaceButtonShift) || isHeld(interfaceButtonInstr);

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
    sequencer.stopManualNotes();
    moduleRefresh = 0;
    screen = screenPerformance;
    chordLatch = false;
    status = statusNone;
}

void cKitMode::update()
{
    if (screen == screenPerformance && currentLayer() != shownLayer)
    {
        dirty = true;
    }
    if (dirty)
    {
        refresh(false);
    }
}

// ---------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------

void cKitMode::onModifier(uint8_t modifierButton, uint8_t state)
{
    (void)modifierButton;
    const bool shiftHeld = isHeld(interfaceButtonShift);
    const bool instrHeld = isHeld(interfaceButtonInstr);

    if (!shiftHeld && !instrHeld)
    {
        chordLatch = false; // both modifiers released: the chord can fire again
    }

    if (state == buttonPress && shiftHeld && instrHeld && !chordLatch &&
        screen == screenPerformance)
    {
        openEdit();
    }
    dirty = true;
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

    if (screen == screenEdit)
    {
        if (button == 0)
        {
            backToPerformance();
        }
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
    // layerChord: inert by design
    dirty = true;
}

static void syncSelectionToCursor()
{
    // Kit actions always address the single cursor step, even if the editor has a multi-selection.
    const uint8_t step = patternEditor.trackerPattern.actualStep;
    const uint8_t track = patternEditor.trackerPattern.actualTrack;
    sequencer.setSelection(step, track, step, track);
}

void cKitMode::pressMember(uint8_t button, uint8_t member)
{
    kits::Trigger trigger;
    const kits::ResolveResult result = kits::resolve(activeKit, member, trigger);
    if (result != kits::kResolveOk)
    {
        status = result == kits::kResolveEmpty ? statusEmptyMember : statusNoInstrument;
        return;
    }
    status = statusNone;
    held[button].active = true;
    held[button].needsOff = false;
    held[button].trigger = trigger;

    syncSelectionToCursor();

    if (sequencer.isRec())
    {
        // Realtime recording: existing non-destructive realtime path.
        held[button].needsOff = true;
        sequencer.kitNoteOn(trigger);
    }
    else if (isEditMode())
    {
        // Step recording: write the member at the edit position, then advance (Step Jump / Step Quantize).
        const Sequencer::KitStepResult result2 = sequencer.kitStepEntry(trigger);
        if (result2 == Sequencer::kKitStepWritten)
        {
            patternEditor.moveCursorByStep();
        }
        else
        {
            status = result2 == Sequencer::kKitStepRefusedIncompatibleTrack
                       ? statusIncompatibleTrack
                       : statusNoSelection;
            held[button].active = false;
        }
    }
    else
    {
        // Inactive: audition only.
        held[button].needsOff = true;
        sequencer.kitNoteOn(trigger);
    }
}

void cKitMode::releaseMember(uint8_t button)
{
    if (button >= kits::kBankSize || !held[button].active)
    {
        return;
    }
    if (held[button].needsOff)
    {
        sequencer.kitNoteOff(held[button].trigger);
    }
    held[button] = Held();
    dirty = true;
}

void cKitMode::releaseAllMembers()
{
    for (uint8_t b = 0; b < kits::kBankSize; ++b)
    {
        releaseMember(b);
    }
}

void cKitMode::selectKit(uint8_t kit)
{
    if (kit >= kits::kKitCount)
    {
        return;
    }
    activeKit = kit;
    if (kits::selectKit(kit))
    {
        // First selection initialises the kit (type default, no members) and persists it.
        kitsStorage::writeWorkspace();
    }
}

void cKitMode::openEdit()
{
    releaseAllMembers();
    screen = screenEdit;
    status = statusNone;
    showScreen();
}

void cKitMode::backToPerformance()
{
    screen = screenPerformance;
    status = statusNone;
    showScreen();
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

#endif // MOD_INSTRUMENT_KITS
