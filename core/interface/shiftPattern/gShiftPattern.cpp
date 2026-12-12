#ifdef MOD_PATTERN_SETTINGS

#include "shiftPattern/shiftPattern.h"

#include <stdio.h>

#include "mtSequencer.h"

namespace
{
constexpr uint8_t kLengthMax = Sequencer::MAXSTEP + 1;
constexpr uint8_t kDividerMax = 16;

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

#ifdef MOD_SHIFT_PATTERN_QUANTIZE
char quantizeCategoryName[] = "Quantize";
char patternCategoryName[] = "Pattern";
char* categoryNames[cShiftPattern::categoryCount] = { quantizeCategoryName, patternCategoryName };
#else
char patternCategoryName[] = "Pattern";
char* categoryNames[cShiftPattern::categoryCount] = { patternCategoryName };
#endif

int16_t barLength(uint8_t length)
{
    return ((length - 1) * 100) / (kLengthMax - 1);
}

int16_t barDivider(uint8_t divider)
{
    return ((divider - 1) * 100) / (kDividerMax - 1);
}

int16_t barMasterLength(uint8_t multiplier)
{
    return ((multiplier - 1) * 100) / (Sequencer::kMasterLengthMax - 1);
}

int16_t barPatternChange(uint8_t mode)
{
    return mode == Sequencer::kPatternChangeConditionReset ? 100 : 0;
}

#ifdef MOD_PATTERN_BPM
int16_t barBpm(uint16_t bpm)
{
    if (bpm == 0)
    {
        return 0;
    }
    return 1 + ((bpm - Sequencer::kPatternBpmMin) * 99) /
                 (Sequencer::kPatternBpmMax - Sequencer::kPatternBpmMin);
}
#endif
} // namespace

void cShiftPattern::initDisplayControls()
{
    strControlProperties labelProperties;
    for (uint8_t column = 0; column < 8; ++column)
    {
        labelProperties.value = 1;
        labelProperties.colors = display.getTheme().activeLabelsColors;
        labelProperties.text = const_cast<char*>("");
        labelProperties.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        labelProperties.x = (800 / 8) * column + (800 / 16);
        labelProperties.w = 800 / 8 - 6;
        labelProperties.y = 424;
        labelProperties.h = 55;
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

    strControlProperties barProperties;
    barProperties.x = (800 / 8) * kColLength + 2;
    barProperties.y = 29;
    barProperties.w = 800 / 8 - 3;
    barProperties.h = 394;
    barProperties.colors = nullptr;
    barProperties.style = controlStyleShow | controlStyleValue_0_100 | controlStyleBackground |
        (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
        (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    barControl[0] = display.createControl<cBar>(&barProperties);
    barProperties.x = (800 / 8) * kColDivider + 2;
    barControl[1] = display.createControl<cBar>(&barProperties);
#ifdef MOD_PATTERN_BPM
    barProperties.x = (800 / 8) * kColBpm + 2;
    barControl[2] = display.createControl<cBar>(&barProperties);
#endif
    barProperties.x = (800 / 8) * kColMasterLength + 2;
    barControl[3] = display.createControl<cBar>(&barProperties);
    barProperties.x = (800 / 8) * kColPatternChange + 2;
    barControl[4] = display.createControl<cBar>(&barProperties);

    strControlProperties blankProperties;
    blankProperties.value = 0;
    blankProperties.data = nullptr;
    blankProperties.text = nullptr;
    blankProperties.colors = display.getTheme().blankSpaceCoverLabelColors;
    blankProperties.style = controlStyleBackground |
        (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    blankProperties.x = (800 / 8) * 5 + 2;
#ifdef MOD_PATTERN_BPM
    blankProperties.w = (800 / 8) * 2 - 3; // columns 5..6
#else
    blankProperties.w = (800 / 8) * 3 - 3; // columns 5..7
#endif
    blankProperties.y = 29;
    blankProperties.h = 394;
    blankSpaceCover = display.createControl<cLabel>(&blankProperties);
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    initQuantizeControls();
#endif
}

void cShiftPattern::showCategory()
{
    categoryList.start = category;
    categoryList.length = categoryCount;
    categoryList.linesCount = categoryCount;
    categoryList.data = categoryNames;
    display.setControlData(categoryListControl, &categoryList);
    display.setControlValue(categoryListControl, category);
    display.setControlShow(categoryListControl);
    display.refreshControl(categoryListControl);

    display.setControlText(label[kColCategory], "Category");
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    display.setControlText2(label[kColCategory],
                            category == categoryQuantize ? "Quantize" : "Pattern");
#else
    display.setControlText2(label[kColCategory], "Pattern");
#endif
    display.refreshControl(label[kColCategory]);
}

void cShiftPattern::activateFrame()
{
    display.setControlValue(frameControl, selectedPlace);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

void cShiftPattern::refreshValues(bool force)
{
    const uint8_t length = getPatternLength();
    const uint8_t divider = getPatternDivider();

    if (force || !shownValid || length != shownLength)
    {
        shownLength = length;
        snprintf(lengthText, sizeof(lengthText), "%d", static_cast<int>(length));
        display.setControlText(label[kColLength], "Length");
        display.setControlText2(label[kColLength], lengthText);
        display.refreshControl(label[kColLength]);
        display.setControlValue(barControl[0], barLength(length));
        display.setControlShow(barControl[0]);
        display.refreshControl(barControl[0]);
    }

    if (force || !shownValid || divider != shownDivider)
    {
        shownDivider = divider;
        snprintf(dividerText, sizeof(dividerText), "%d", static_cast<int>(divider));
        display.setControlText(label[kColDivider], "Divider");
        display.setControlText2(label[kColDivider], dividerText);
        display.refreshControl(label[kColDivider]);
        display.setControlValue(barControl[1], barDivider(divider));
        display.setControlShow(barControl[1]);
        display.refreshControl(barControl[1]);
    }

    const uint8_t masterLength = getMasterLength();
    if (force || !shownValid || masterLength != shownMasterLength)
    {
        shownMasterLength = masterLength;
        snprintf(masterLengthText, sizeof(masterLengthText), "%dx", masterLength);
        display.setControlText(label[kColMasterLength], "Master Len");
        display.setControlText2(label[kColMasterLength], masterLengthText);
        display.refreshControl(label[kColMasterLength]);
        display.setControlValue(barControl[3], barMasterLength(masterLength));
        display.setControlShow(barControl[3]);
        display.refreshControl(barControl[3]);
    }

    const uint8_t patternChange = getPatternChange();
    if (force || !shownValid || patternChange != shownPatternChange)
    {
        shownPatternChange = patternChange;
        snprintf(patternChangeText, sizeof(patternChangeText), "%s",
                 patternChange == Sequencer::kPatternChangeConditionReset ? "Cond.Reset" : "Normal");
        display.setControlText(label[kColPatternChange], "Pat Change");
        display.setControlText2(label[kColPatternChange], patternChangeText);
        display.refreshControl(label[kColPatternChange]);
        display.setControlValue(barControl[4], barPatternChange(patternChange));
        display.setControlShow(barControl[4]);
        display.refreshControl(barControl[4]);
    }

#ifdef MOD_PATTERN_BPM
    const uint16_t bpm = getBpm();
    if (force || !shownValid || bpm != shownBpm)
    {
        shownBpm = bpm;
        if (bpm == 0)
        {
            snprintf(bpmText, sizeof(bpmText), "OFF");
        }
        else
        {
            snprintf(bpmText, sizeof(bpmText), "%d", static_cast<int>(bpm));
        }
        display.setControlText(label[kColBpm], "BPM");
        display.setControlText2(label[kColBpm], bpmText);
        display.refreshControl(label[kColBpm]);
        display.setControlValue(barControl[2], barBpm(bpm));
        display.setControlShow(barControl[2]);
        display.refreshControl(barControl[2]);
    }
#endif

    shownValid = true;
    display.synchronizeRefresh();
}

void cShiftPattern::showDefaultScreen()
{
    titleBar->show();
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    titleBar->setTitle(category == categoryQuantize ? "Quantize" : "Pattern Settings");
#else
    titleBar->setTitle("Pattern Settings");
#endif

    for (uint8_t column = 0; column < 8; ++column)
    {
        display.setControlText(label[column], "");
        display.setControlText2(label[column], "");
        display.setControlStyle(label[column],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlStyle2(label[column],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlColors(label[column], display.getTheme().activeLabelsColors);
        display.setControlValue(label[column], 1);
    }

    display.setControlValue(bgLabel, 255);
    display.refreshControl(bgLabel);
    showCategory();

#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    if (category == categoryQuantize)
    {
        display.setControlHide(blankSpaceCover);
        display.setControlHide(barControl[0]);
        display.setControlHide(barControl[1]);
        display.setControlHide(barControl[3]);
        display.setControlHide(barControl[4]);
#ifdef MOD_PATTERN_BPM
        display.setControlHide(barControl[2]);
#endif
        showQuantizeScreen();
    }
    else
    {
        hideQuantizeControls();
        display.setControlShow(blankSpaceCover);
        display.refreshControl(blankSpaceCover);
        refreshValues(true);
    }
#else
    display.setControlShow(blankSpaceCover);
    display.refreshControl(blankSpaceCover);
    refreshValues(true);
#endif

    for (uint8_t column = 0; column < 8; ++column)
    {
        display.setControlShow(label[column]);
        display.refreshControl(label[column]);
    }

    activateFrame();
    display.synchronizeRefresh();
}

#endif // MOD_PATTERN_SETTINGS
