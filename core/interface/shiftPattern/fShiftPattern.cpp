#ifdef MOD_PATTERN_SETTINGS

#include "shiftPattern/shiftPattern.h"

#include "core/interface.h"
#include "core/interfaceMenuPopup.h"

cShiftPattern shiftPattern;
static cShiftPattern* SP = &shiftPattern;

static void functSwitchModule(uint8_t button);
static void functReturnToCaller(uint8_t button);
static void functSelectButton(uint8_t button, uint8_t state);
static void functLeft();
static void functRight();
static void functUp();
static void functDown();
static void functEncoder(int16_t value);
static void functMenu(uint8_t state);

void cShiftPattern::start(uint32_t options)
{
    (void)options;

    moduleRefresh = 1;

    if (category >= categoryCount)
    {
        category = categoryPatternSettings;
    }
    if (!isColumnSelectable(selectedPlace))
    {
        selectedPlace = kColCategory;
    }

    // Match the existing module-navigation behavior without adding Shift + Pattern to the
    // hardware module table. The screen is activated only through its dedicated interface event.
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
    // FND-02 is a UI framework only. Category-specific live refresh belongs to later feature stages.
}

bool cShiftPattern::isColumnSelectable(uint8_t column) const
{
    return column < 8;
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
    const int16_t next = static_cast<int16_t>(selectedPlace) + direction;
    if (next >= 0 && next < 8)
    {
        selectColumn(static_cast<uint8_t>(next));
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
    showDefaultScreen();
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

    if (button == cShiftPattern::kColCategory &&
        SP->selectedPlace == cShiftPattern::kColCategory)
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

static void functUp()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(-1, false);
    }
}

static void functDown()
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(1, false);
    }
}

static void functEncoder(int16_t value)
{
    if (SP->selectedPlace == cShiftPattern::kColCategory)
    {
        SP->changeCategory(value, false);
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
