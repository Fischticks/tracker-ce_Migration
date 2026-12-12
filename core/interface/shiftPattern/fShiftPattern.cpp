#ifdef MOD_PATTERN_SETTINGS

#include "shiftPattern/shiftPattern.h"

#include <math.h>

#ifdef MOD_SHIFT_PATTERN_QUANTIZE
#include "quantizeSettings.h"
#endif

#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "fileManager.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "patternEditor/patternEditor.h"
#include "util_math.h"

cShiftPattern shiftPattern;
static cShiftPattern* SP = &shiftPattern;

static void functSwitchModule(uint8_t button);
static void functReturnToCaller(uint8_t button);
static void functSelectButton(uint8_t button, uint8_t state);
static void functPlayAction();
static void functDeleteAction(uint8_t state);
static void functLeft();
static void functRight();
static void functUp();
static void functDown();
static void functEncoder(int16_t value);
static void functMenu(uint8_t state);

uint8_t cShiftPattern::getPatternLength()
{
    return sequencer.getPatternToUI()->track[0].length + 1;
}

void cShiftPattern::setPatternLength(uint8_t length)
{
    length = static_cast<uint8_t>(clamp<int>(length, 1, Sequencer::MAXSTEP + 1));
    const uint8_t previousLength = getPatternLength();
    patternEditor.applyActualPatternLength(length - 1);
    if (length != previousLength)
        sequencer.requestPatternLengthRestart();
}

uint8_t cShiftPattern::getPatternDivider()
{
    return mtProject.values.patternDiv + 1;
}

void cShiftPattern::setPatternDivider(uint8_t divider)
{
    divider = static_cast<uint8_t>(clamp<int>(divider, 1, 16));
    mtProject.values.patternDiv = divider - 1;
    newFileManager.setProjectStructChanged();
}

uint8_t cShiftPattern::getMasterLength()
{
    return Sequencer::getPatternMasterLength(sequencer.getPatternToUI());
}

void cShiftPattern::setMasterLength(uint8_t multiplier)
{
    Sequencer::setPatternMasterLength(sequencer.getPatternToUI(), multiplier);
    newFileManager.setActualPatternStructChanged();
}

uint8_t cShiftPattern::getPatternChange()
{
    return Sequencer::getPatternChange(sequencer.getPatternToUI());
}

void cShiftPattern::setPatternChange(uint8_t mode)
{
    Sequencer::setPatternChange(sequencer.getPatternToUI(), mode);
    newFileManager.setActualPatternStructChanged();
}

#ifdef MOD_PATTERN_BPM
uint16_t cShiftPattern::getBpm()
{
    return Sequencer::getPatternBpm(sequencer.getPatternToUI());
}

void cShiftPattern::setBpm(uint16_t bpm)
{
    Sequencer::setPatternBpm(sequencer.getPatternToUI(), bpm);
    newFileManager.setActualPatternStructChanged();
}
#endif

void cShiftPattern::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    shownValid = false;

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
    ip->setButtonObj(interfaceButtonDelete, functDeleteAction);
    ip->setButtonObj(interfaceButtonMiniMenu, functMenu);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);

    for (uint8_t column = 0; column < 8; ++column)
    {
        ip->setButtonObj(interfaceButton0 + column, functSelectButton);
    }
    ip->setPotObj(interfacePot0, functEncoder);

    showDefaultScreen();
}

void cShiftPattern::stop()
{
    moduleRefresh = 0;
}

void cShiftPattern::update()
{
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (category == categoryQuantize)
    {
        return;
    }
#endif
    if (shownValid)
    {
        refreshValues(false);
    }
}

bool cShiftPattern::isColumnSelectable(uint8_t column) const
{
    if (column == kColCategory)
    {
        return true;
    }
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (category == categoryQuantize)
    {
        return column >= kQNoteOff && column <= kQBypass;
    }
#endif
    if (column == kColLength || column == kColDivider ||
        column == kColMasterLength || column == kColPatternChange)
    {
        return true;
    }
#ifdef MOD_PATTERN_BPM
    return column == kColBpm;
#else
    return false;
#endif
}

void cShiftPattern::selectColumn(uint8_t column)
{
    if (!isColumnSelectable(column))
    {
        return;
    }
    selectedPlace = column;
    activateFrame();
    display.synchronizeRefresh();
}

void cShiftPattern::moveSelection(int8_t direction)
{
    int16_t column = selectedPlace;
    while (true)
    {
        column += direction;
        if (column < 0 || column > 7)
        {
            return;
        }
        if (isColumnSelectable(static_cast<uint8_t>(column)))
        {
            selectColumn(static_cast<uint8_t>(column));
            return;
        }
    }
}

void cShiftPattern::changeCategory(int16_t value, bool rollOver)
{
    int16_t next = static_cast<int16_t>(category) + value;
    if (next < 0)
    {
        next = 0;
    }
    else if (next >= categoryCount)
    {
        next = rollOver ? 0 : categoryCount - 1;
    }
    category = static_cast<uint8_t>(next);
    if (!isColumnSelectable(selectedPlace))
    {
        selectedPlace = kColCategory;
    }
    showDefaultScreen();
}

void cShiftPattern::resetSelectedValue(uint8_t column)
{
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (category == categoryQuantize)
    {
        selectedPlace = column;
        if (!isQuantizeColumnEditable(column))
        {
            return;
        }
        quantizeSettings::Values& values = quantizeSettings::values;
        const quantizeSettings::Values defaults;
        switch (column)
        {
            case kQNoteOff: values.noteOff = defaults.noteOff; break;
            case kQQuantize: values.quantize = defaults.quantize; break;
            case kQStepQuantize: values.stepQuantize = defaults.stepQuantize; break;
            case kQDivision: values.division = defaults.division; break;
            case kQStrength: values.strength = defaults.strength; break;
            case kQQuarter: values.quarter = defaults.quarter; break;
            case kQBypass: values.bypass = defaults.bypass; break;
            default: return;
        }
        if (column == kQStepQuantize || column == kQDivision ||
            column == kQQuarter || column == kQBypass)
        {
            sequencer.invalidateStepQuantizePosition();
        }
        refreshQuantizeValues();
        return;
    }
#endif
    switch (column)
    {
        case kColLength: setPatternLength(32); break;
        case kColDivider: setPatternDivider(4); break;
        case kColMasterLength: setMasterLength(Sequencer::kMasterLengthMin); break;
        case kColPatternChange: setPatternChange(Sequencer::kPatternChangeNormal); break;
#ifdef MOD_PATTERN_BPM
        case kColBpm: setBpm(0); break;
#endif
        default: return;
    }
    refreshValues(false);
}

void cShiftPattern::changeSelectedValue(int16_t value)
{
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (category == categoryQuantize)
    {
        changeQuantizeValue(value);
        return;
    }
#endif
    switch (selectedPlace)
    {
        case kColLength:
        {
            const int16_t next = clamp<int>(static_cast<int>(getPatternLength()) + value, 1,
                                            Sequencer::MAXSTEP + 1);
            if (next != getPatternLength())
            {
                setPatternLength(static_cast<uint8_t>(next));
            }
            break;
        }
        case kColDivider:
        {
            const int16_t next = clamp<int>(static_cast<int>(getPatternDivider()) + value, 1, 16);
            if (next != getPatternDivider())
            {
                setPatternDivider(static_cast<uint8_t>(next));
            }
            break;
        }
        case kColMasterLength:
        {
            const int16_t next = clamp<int>(static_cast<int>(getMasterLength()) + value,
                                            Sequencer::kMasterLengthMin,
                                            Sequencer::kMasterLengthMax);
            if (next != getMasterLength())
                setMasterLength(static_cast<uint8_t>(next));
            break;
        }
        case kColPatternChange:
        {
            const int16_t next = clamp<int>(static_cast<int>(getPatternChange()) + value,
                                            Sequencer::kPatternChangeNormal,
                                            Sequencer::kPatternChangeConditionReset);
            if (next != getPatternChange())
                setPatternChange(static_cast<uint8_t>(next));
            break;
        }
#ifdef MOD_PATTERN_BPM
        case kColBpm:
        {
            const uint16_t current = getBpm();
            int16_t next;
            if (current == 0)
            {
                if (value <= 0)
                {
                    return;
                }
                next = static_cast<int16_t>(lroundf(mtProject.values.globalTempo)) + value - 1;
            }
            else
            {
                next = static_cast<int16_t>(current) + value;
                if (next < Sequencer::kPatternBpmMin)
                {
                    next = 0;
                }
            }
            if (next != 0)
            {
                next = clamp<int>(next, Sequencer::kPatternBpmMin, Sequencer::kPatternBpmMax);
            }
            if (next != current)
            {
                setBpm(static_cast<uint16_t>(next));
            }
            break;
        }
#endif
        default: return;
    }
    refreshValues(false);
}

static void functSwitchModule(uint8_t button)
{
    SP->eventFunct(eventSwitchModule, SP, &button, nullptr);
}

static void functReturnToCaller(uint8_t button)
{
    (void)button;
    SP->eventFunct(eventSwitchToPreviousModule, SP, nullptr, nullptr);
}

static void functSelectButton(uint8_t button, uint8_t state)
{
    if (state != buttonPress || button >= 8)
    {
        return;
    }
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (SP->category == cShiftPattern::categoryQuantize && SP->selectedPlace == button &&
        button >= cShiftPattern::kQNoteOff && button <= cShiftPattern::kQBypass &&
        button != cShiftPattern::kQStrength && SP->isQuantizeColumnEditable(button))
    {
        SP->cycleQuantizeValue();
        return;
    }
#endif
    if (button == cShiftPattern::kColCategory &&
        SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(1, true);
    }
    SP->selectColumn(button);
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
        patternEditor.trackerPattern.playheadPosition = 0;
    }
}

static void functDeleteAction(uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }
    for (uint8_t column = 1; column < 8; ++column)
    {
        if (mtInterface.getPlatform()->getButtons()->isButtonPressed(interfaceButton0 + column))
        {
            SP->resetSelectedValue(column);
            return;
        }
    }
}

static void functLeft() { SP->moveSelection(-1); }
static void functRight() { SP->moveSelection(1); }

static void functUp()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(-1, false);
        return;
    }
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (SP->category == cShiftPattern::categoryQuantize &&
        SP->selectedPlace >= cShiftPattern::kQNoteOff &&
        SP->selectedPlace <= cShiftPattern::kQBypass &&
        SP->selectedPlace != cShiftPattern::kQStrength)
    {
        SP->changeSelectedValue(-1);
        return;
    }
#endif
    SP->changeSelectedValue(1);
}

static void functDown()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(1, false);
        return;
    }
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (SP->category == cShiftPattern::categoryQuantize &&
        SP->selectedPlace >= cShiftPattern::kQNoteOff &&
        SP->selectedPlace <= cShiftPattern::kQBypass &&
        SP->selectedPlace != cShiftPattern::kQStrength)
    {
        SP->changeSelectedValue(1);
        return;
    }
#endif
    SP->changeSelectedValue(-1);
}

static void functEncoder(int16_t value)
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(interfaceGlobals.invertValForList ? -value : value, false);
    }
    else
    {
        SP->changeSelectedValue(value);
    }
}

static void functMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(SP);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(SP);
    }
}

#endif // MOD_PATTERN_SETTINGS
