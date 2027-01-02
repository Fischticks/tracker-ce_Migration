#ifdef MODULAR_INSTRUMENT

#include "shiftPattern/shiftPattern.h"
#include "core/interface.h"

#include <math.h>

#include "core/interfaceMenuPopup.h"
#include "patternEditor/patternEditor.h"
#include "../../modular/seq/TrackerPatternAdapter.h"
#include "quantizeSettings.h"

#include "fileManager.h"
#include "mtSequencer.h"
#include "mtStructs.h"

cShiftPattern shiftPattern;
static cShiftPattern* SP = &shiftPattern;

static void functSwitchModule(uint8_t button);
static void functSelectButton(uint8_t button, uint8_t state);
static void functPlayAction();
static void functDeleteAction(uint8_t state);
static void functLeft();
static void functRight();
static void functUp();
static void functDown();
static void functEncoder(int16_t value);
static void functMenu(uint8_t state);

//==============================================================================================================
// Underlying settings. No state of its own is kept here.
//==============================================================================================================

using modular::seq::PatternSettings;

// Pattern length: stored zero based per track (user value = stored + 1). The Pattern Length column sets the eight
// sample tracks together, as the Pattern Editor's own Length control does; the Tracks category sets one track.
uint8_t cShiftPattern::getPatternLength()
{
    return sequencer.getPatternToUI()->track[0].length + 1;
}

uint8_t cShiftPattern::getTrackLength(uint8_t track)
{
    return sequencer.getPatternToUI()->track[track].length + 1;
}

void cShiftPattern::setPatternLength(uint8_t length)
{
    length = clamp<int>(length, 1, Sequencer::MAXSTEP + 1);

    Sequencer::strPattern* pattern = sequencer.getPatternToUI();
    for (uint8_t i = 0; i < 8; i++)
    {
        pattern->track[i].length = length - 1;
    }
    // the editor's cached length and cursor (its display is rebuilt when the screen is left)
    patternEditor.trackerPattern.patternLength = length;
    if (patternEditor.trackerPattern.actualStep > length - 1)
    {
        patternEditor.trackerPattern.actualStep = length - 1;
    }
    newFileManager.setActualPatternStructChanged();
}

void cShiftPattern::setTrackLength(uint8_t track, uint8_t length)
{
    length = clamp<int>(length, 1, Sequencer::MAXSTEP + 1);
    sequencer.getPatternToUI()->track[track].length = length - 1;
    if (track == 0)
    {
        patternEditor.trackerPattern.patternLength = length;
    }
    newFileManager.setActualPatternStructChanged();
}

// Pattern divider: project setting mtProject.values.patternDiv, stored zero based (user value = stored + 1).
uint8_t cShiftPattern::getPatternDivider()
{
    return mtProject.values.patternDiv + 1;
}

void cShiftPattern::setPatternDivider(uint8_t divider)
{
    divider = clamp<int>(divider, 1, 16);

    mtProject.values.patternDiv = divider - 1;
    // The Pattern Editor derives trackerPattern.stepDevider from this value every time it is opened.
    newFileManager.setProjectStructChanged();
}

void cShiftPattern::readSettings(PatternSettings& out)
{
    modular::seq::readPatternSettings(*sequencer.getPatternToUI(), out);
}

void cShiftPattern::writeSettings(const PatternSettings& settings)
{
    modular::seq::writePatternSettings(*sequencer.getPatternToUI(), settings);
    newFileManager.setActualPatternStructChanged();
}

//==============================================================================================================

void cShiftPattern::start(uint32_t options)
{
    (void)options;

    moduleRefresh = 1;
    shownValid = false;

    if (category >= categoryCount)
    {
        category = categoryQuantize;
    }
    if (!isColumnSelectable(selectedPlace))
    {
        selectedPlace = kColCategory;
    }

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
    ip->setButtonObj(interfaceButtonPattern, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlayAction);
    ip->setButtonObj(interfaceButtonDelete, functDeleteAction);

    ip->setButtonObj(interfaceButtonMiniMenu, functMenu);

    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);

    for (uint8_t i = 0; i < 8; i++)
    {
        ip->setButtonObj(interfaceButton0 + i, functSelectButton);
    }

    ip->setPotObj(interfacePot0, functEncoder);

    showDefaultScreen();
}

void cShiftPattern::stop()
{
    moduleRefresh = 0;
}

// Follows changes made elsewhere, e.g. the playing pattern changing while this screen is open.
void cShiftPattern::update()
{
    if (shownValid)
    {
        if (category != categoryQuantize)
        {
            refreshValues(false);
        }
    }
}

bool cShiftPattern::isColumnSelectable(uint8_t column) const
{
    if (category == categoryQuantize)
    {
        return column < 8; // all seven controls are selectable; Bypass only blocks editing
    }
    if (category == categoryTracks)
    {
        return column <= kTColDirection;
    }
    switch (column)
    {
        case kColCategory:
        case kColLength:
        case kColDivider:
        case kColMasterLength:
        case kColMasterScale:
        case kColBpm: return true;
        default: return false;
    }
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
    int8_t column = selectedPlace;
    while (true)
    {
        column += direction;
        if (column < 0 || column > 7)
        {
            return; // no wrap around
        }
        if (isColumnSelectable(column))
        {
            selectColumn(column);
            return;
        }
    }
}

void cShiftPattern::changeCategory(int16_t value, bool rollOver)
{
    int16_t next = category + value;
    if (next < 0)
    {
        next = 0;
    }
    else if (next >= categoryCount)
    {
        next = rollOver ? 0 : categoryCount - 1;
    }

    category = next;
    // The categories have different controls: redraw the whole screen.
    showDefaultScreen();
}

void cShiftPattern::resetSelectedValue(uint8_t column)
{
    if (column == kColCategory)
    {
        return;
    }

    selectedPlace = column;
    if (category == categoryQuantize)
    {
        quantizeSettings::Values& v = quantizeSettings::values;
        const quantizeSettings::Values defaults;
        switch (column)
        {
            case kQNoteOff: v.noteOff = defaults.noteOff; break;
            case kQQuantize: v.quantize = defaults.quantize; break;
            case kQStepQuantize: v.stepQuantize = defaults.stepQuantize; break;
            case kQDivision: v.division = defaults.division; break;
            case kQStrength: v.strength = defaults.strength; break;
            case kQQuarter: v.quarter = defaults.quarter; break;
            case kQBypass: v.bypass = defaults.bypass; break;
            default: return;
        }
        refreshQuantizeValues();
        return;
    }
    PatternSettings st;
    readSettings(st);
    if (category == categoryTracks)
    {
        switch (column)
        {
            case kTColTrack: selectedTrack = 0; break;
            case kTColLength: setTrackLength(selectedTrack, 32); break;
            case kTColScale: st.trackScale[selectedTrack] = modular::seq::kScaleUnity; writeSettings(st); break;
            case kTColDirection:
                st.trackDirection[selectedTrack] = modular::seq::Direction::kForward;
                writeSettings(st);
                break;
            default: return;
        }
        refreshValues(false);
        return;
    }
    switch (column)
    {
        case kColLength: setPatternLength(32); break;
        case kColDivider: setPatternDivider(4); break;
        case kColMasterLength: st.masterLength = 0; writeSettings(st); break; // infinite: the tracks run free
        case kColMasterScale: st.masterScale = modular::seq::kScaleUnity; writeSettings(st); break;
        case kColBpm: st.bpm = 0; writeSettings(st); break; // OFF follows the Project BPM
        default: return;
    }
    refreshValues(false);
}

void cShiftPattern::changeSelectedValue(int16_t value)
{
    if (category == categoryQuantize)
    {
        changeQuantizeValue(value);
        return;
    }
    const bool shift = mtInterface.getPlatform()->getButtons()->isButtonPressed(interfaceButtonShift);
    PatternSettings st;
    readSettings(st);

    if (category == categoryTracks)
    {
        switch (selectedPlace)
        {
            case kTColTrack:
                selectedTrack = clamp<int>((int)selectedTrack + value, 0, modular::seq::kSettingsTracks - 1);
                break;
            case kTColLength:
                setTrackLength(selectedTrack,
                               clamp<int>((int)getTrackLength(selectedTrack) + value, 1, Sequencer::MAXSTEP + 1));
                break;
            case kTColScale:
                st.trackScale[selectedTrack] =
                  clamp<int>((int)st.trackScale[selectedTrack] + value, 0, modular::seq::kScaleCount - 1);
                writeSettings(st);
                break;
            case kTColDirection:
                st.trackDirection[selectedTrack] = static_cast<modular::seq::Direction>(
                  clamp<int>((int)st.trackDirection[selectedTrack] + value, 0, 2));
                writeSettings(st);
                break;
            default: return;
        }
        refreshValues(false);
        return;
    }

    switch (selectedPlace)
    {
        case kColLength: setPatternLength(clamp<int>((int)getPatternLength() + value, 1, Sequencer::MAXSTEP + 1)); break;
        case kColDivider: setPatternDivider(clamp<int>((int)getPatternDivider() + value, 1, 16)); break;
        case kColMasterLength:
            // 0 is infinite (the tracks run free); Shift steps by 16 rows
            st.masterLength = clamp<int>((int)st.masterLength + value * (shift ? 16 : 1), 0, modular::seq::kMaxMasterLength);
            writeSettings(st);
            break;
        case kColMasterScale:
            st.masterScale = clamp<int>((int)st.masterScale + value, 0, modular::seq::kScaleCount - 1);
            writeSettings(st);
            break;
        case kColBpm:
        {
            // OFF is its own state: OFF -> first step up starts at the Project BPM, and stepping down from the
            // minimum returns to OFF. The Project BPM is not touched.
            int16_t next;
            if (st.bpm == 0)
            {
                if (value <= 0)
                {
                    return;
                }
                next = (int16_t)lroundf(mtProject.values.globalTempo) + value - 1;
            }
            else
            {
                next = (int16_t)st.bpm + value * (shift ? 10 : 1);
                if (next < modular::seq::kBpmMin)
                {
                    next = 0;
                }
            }
            if (next != 0)
            {
                next = clamp<int>(next, modular::seq::kBpmMin, modular::seq::kBpmMax);
            }
            st.bpm = next;
            writeSettings(st);
            break;
        }
        default: return;
    }

    refreshValues(false);
}

//==============================================================================================================
// Inputs
//==============================================================================================================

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

static void functSwitchModule(uint8_t button)
{
    SP->eventFunct(eventSwitchModule, SP, &button, 0);
}

// Button N selects column N; pressing the category column again steps to the next category (wraps), as the
// Sample Recorder does for its source list.
static void functSelectButton(uint8_t button, uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }

    if (SP->category == cShiftPattern::categoryQuantize && SP->selectedPlace == button &&
        button >= cShiftPattern::kQNoteOff && button <= cShiftPattern::kQBypass &&
        button != cShiftPattern::kQStrength && SP->isQuantizeColumnEditable(button))
    {
        SP->cycleQuantizeValue();
        return;
    }

    if (button == cShiftPattern::kColCategory && SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(1, true);
    }

    SP->selectColumn(button);
}

static void functLeft()
{
    SP->moveSelection(-1);
}

static void functRight()
{
    SP->moveSelection(1);
}

// In the category column Up/Down walk the category list (Up = previous), elsewhere they step the value.
static void functUp()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(-1, false);
        return;
    }
    if (SP->category == cShiftPattern::categoryQuantize &&
        SP->selectedPlace >= cShiftPattern::kQNoteOff && SP->selectedPlace <= cShiftPattern::kQBypass &&
        SP->selectedPlace != cShiftPattern::kQStrength)
    {
        SP->changeSelectedValue(-1);
        return;
    }
    SP->changeSelectedValue(1);
}

static void functDown()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(1, false);
        return;
    }
    if (SP->category == cShiftPattern::categoryQuantize &&
        SP->selectedPlace >= cShiftPattern::kQNoteOff && SP->selectedPlace <= cShiftPattern::kQBypass &&
        SP->selectedPlace != cShiftPattern::kQStrength)
    {
        SP->changeSelectedValue(1);
        return;
    }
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

static void functDeleteAction(uint8_t state)
{
    if (state != buttonPress)
    {
        return;
    }

    // Tracker convention: Delete restores the default of the selected field. A column button that is held
    // names the field instead (and selects it), so it also works without moving the selection first.
    for (uint8_t column = 1; column < 8; column++)
    {
        if (mtInterface.getPlatform()->getButtons()->isButtonPressed(interfaceButton0 + column))
        {
            SP->resetSelectedValue(column);
            return;
        }
    }
    SP->resetSelectedValue(SP->selectedPlace);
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

#endif // MODULAR_INSTRUMENT
