#ifdef MOD_PATTERN_SETTINGS

#include "shiftPattern/shiftPattern.h"

namespace
{
uint16_t framePlaces[8][4] = {
    { 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 1 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 2 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 3 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 4 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 5 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 6 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 7 + 1, 31, 800 / 8 - 3, 391 }
};

char patternCategoryName[] = "Pattern";
char* categoryNames[cShiftPattern::categoryCount] = { patternCategoryName };
} // namespace

void cShiftPattern::initDisplayControls()
{
    strControlProperties labelProperties;
    labelProperties.value = 1;
    labelProperties.colors = display.getTheme().activeLabelsColors;
    labelProperties.text = const_cast<char*>("");
    labelProperties.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
    labelProperties.y = 424;
    labelProperties.h = 55;

    for (uint8_t column = 0; column < 8; ++column)
    {
        labelProperties.x = (800 / 8) * column + (800 / 16);
        labelProperties.w = 800 / 8 - 6;
        label[column] = display.createControl<cLabel>(&labelProperties);
    }

    strControlProperties frameProperties;
    frameData.placesCount = 8;
    frameData.startPlace = selectedPlace;
    for (uint8_t column = 0; column < 8; ++column)
    {
        frameData.places[column] = &framePlaces[column][0];
    }
    frameProperties.style = 0;
    frameProperties.value = selectedPlace;
    frameProperties.data = &frameData;
    frameControl = display.createControl<cFrame>(&frameProperties);

    strControlProperties backgroundProperties;
    backgroundProperties.text = nullptr;
    backgroundProperties.colors = nullptr;
    backgroundProperties.value = 255;
    backgroundProperties.style = controlStyleNoTransparency | controlStyleShow;
    backgroundProperties.x = 0;
    backgroundProperties.w = 800;
    backgroundProperties.y = 425;
    backgroundProperties.h = 54;
    bgLabel = display.createControl<cBgLabel>(&backgroundProperties);

    strControlProperties categoryProperties;
    categoryList.linesCount = categoryCount;
    categoryList.start = category;
    categoryList.length = categoryCount;
    categoryList.data = categoryNames;
    categoryProperties.x = 2;
    categoryProperties.y = 29;
    categoryProperties.w = 800 / 8 - 3;
    categoryProperties.h = 394;
    categoryProperties.data = &categoryList;
    categoryProperties.style = controlStyleBackground |
        (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    categoryListControl = display.createControl<cList>(&categoryProperties);

    // Match the blank-space cover convention used by the existing Tracker CE screens.
    // Keep the unused seven-column area clear until later FND stages add their controls.
    strControlProperties blankSpaceProperties;
    blankSpaceProperties.text = nullptr;
    blankSpaceProperties.data = nullptr;
    blankSpaceProperties.colors = display.getTheme().blankSpaceCoverLabelColors;
    blankSpaceProperties.value = 0;
    blankSpaceProperties.style = controlStyleBackground |
        (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    blankSpaceProperties.x = (800 / 8) + 2;
    blankSpaceProperties.y = 29;
    blankSpaceProperties.w = (800 / 8) * 7 - 3;
    blankSpaceProperties.h = 394;
    blankSpaceCover = display.createControl<cLabel>(&blankSpaceProperties);
}

void cShiftPattern::showDefaultScreen()
{
    titleBar->show();
    titleBar->setTitle("Shift + Pattern");

    categoryList.start = category;
    categoryList.length = categoryCount;
    categoryList.linesCount = categoryCount;
    categoryList.data = categoryNames;
    display.setControlData(categoryListControl, &categoryList);
    display.setControlValue(categoryListControl, category);
    display.setControlShow(categoryListControl);
    display.refreshControl(categoryListControl);

    display.setControlText(label[kColCategory], "Category");
    display.setControlText2(label[kColCategory], "Pattern");
    display.setControlShow(label[kColCategory]);
    display.refreshControl(label[kColCategory]);

    for (uint8_t column = 1; column < 8; ++column)
    {
        display.setControlText(label[column], "");
        display.setControlText2(label[column], "");
        display.setControlShow(label[column]);
        display.refreshControl(label[column]);
    }

    display.setControlShow(blankSpaceCover);
    display.refreshControl(blankSpaceCover);
    activateFrame();
    display.synchronizeRefresh();
}

void cShiftPattern::activateFrame()
{
    display.setControlValue(frameControl, selectedPlace);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

#endif // MOD_PATTERN_SETTINGS
