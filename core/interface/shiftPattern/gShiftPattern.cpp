#ifdef MODULAR_INSTRUMENT

#include "shiftPattern/shiftPattern.h"

#include <stdio.h>

#include "mtSequencer.h"

namespace
{
constexpr uint8_t kLengthMax = Sequencer::MAXSTEP + 1; // 128 steps
constexpr uint8_t kDividerMax = 16;

// Same column frames as the Sample Recorder config screen.
uint16_t framesPlaces[8][4] = { { 0 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 1 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 2 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 3 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 4 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 5 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 6 + 1, 31, 800 / 8 - 3, 391 },
                                { (800 / 8) * 7 + 1, 31, 800 / 8 - 3, 391 } };

// Selector entries: the category column is 100 px wide, so names are short. The screen title has the full name.
const char* const categoryNames[cShiftPattern::categoryCount] = { "Quantize", "Pattern", "Tracks" };

const char* categoryTitle(uint8_t category)
{
    switch (category)
    {
        case cShiftPattern::categoryQuantize: return "Quantize";
        case cShiftPattern::categoryTracks: return "Track Settings";
        default: return "Pattern Settings";
    }
}

// bar position (0..100) of each value
int16_t barLength(uint8_t length)
{
    return ((length - 1) * 100) / (kLengthMax - 1);
}

int16_t barDivider(uint8_t divider)
{
    return ((divider - 1) * 100) / (kDividerMax - 1);
}

int16_t barMasterLength(uint16_t rows)
{
    return (rows * 100) / modular::seq::kMaxMasterLength;
}

int16_t barScale(uint8_t scale)
{
    return (scale * 100) / (modular::seq::kScaleCount - 1);
}

int16_t barDirection(uint8_t direction)
{
    return direction * 50;
}

int16_t barBpm(uint16_t bpm)
{
    if (bpm == 0)
    {
        return 0;
    }
    return 1 + ((bpm - modular::seq::kBpmMin) * 99) / (modular::seq::kBpmMax - modular::seq::kBpmMin);
}

const char* const ratioNames[modular::seq::kScaleCount] = { "1/4", "1/3", "1/2", "2/3", "3/4", "1", "3/2", "2", "3" };
const char* const directionLabels[3] = { "Forward", "Reverse", "PingPong" };
} // namespace

void cShiftPattern::initDisplayControls()
{
    strControlProperties prop;
    for (uint8_t i = 0; i < 8; i++)
    {
        prop.value = 1;
        prop.colors = display.getTheme().activeLabelsColors;
        prop.text = (char*)"";
        prop.style = (controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        prop.x = (800 / 8) * i + (800 / 16);
        prop.w = 800 / 8 - 6;
        prop.y = 424;
        prop.h = 55;
        label[i] = display.createControl<cLabel>(&prop);
    }

    // selection frame
    strControlProperties prop3;
    frameData.placesCount = 8;
    frameData.startPlace = 0;
    for (uint8_t i = 0; i < 8; i++)
    {
        frameData.places[i] = &framesPlaces[i][0];
    }
    prop3.style = 0;
    prop3.value = 0;
    prop3.data = &frameData;
    frameControl = display.createControl<cFrame>(&prop3);

    strControlProperties prop2;
    prop2.text = nullptr;
    prop2.colors = nullptr;
    prop2.value = 255;
    prop2.style = controlStyleNoTransparency | controlStyleShow;
    prop2.x = 0;
    prop2.w = 800;
    prop2.y = 425;
    prop2.h = 54;
    bgLabel = display.createControl<cBgLabel>(&prop2);

    // category selector (column 0)
    strControlProperties prop4;
    categoryList.linesCount = categoryCount;
    categoryList.start = category;
    categoryList.length = categoryCount;
    categoryList.data = (char**)categoryNames;
    prop4.x = 0 + 2;
    prop4.y = 29;
    prop4.w = 800 / 8 - 3;
    prop4.h = 394;
    prop4.data = &categoryList;
    prop4.style = controlStyleBackground |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    categoryListControl = display.createControl<cList>(&prop4);

    // value sliders
    strControlProperties prop5;
    prop5.x = (800 / 8) * kColLength + 2;
    prop5.y = 29;
    prop5.w = 800 / 8 - 3;
    prop5.h = 394;
    prop5.colors = nullptr;
    prop5.style = controlStyleShow | controlStyleValue_0_100 | controlStyleBackground |
                  (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    barControl[0] = display.createControl<cBar>(&prop5);
    prop5.x = (800 / 8) * kColDivider + 2;
    barControl[1] = display.createControl<cBar>(&prop5);
    prop5.x = (800 / 8) * kColBpm + 2;
    barControl[2] = display.createControl<cBar>(&prop5);
    prop5.x = (800 / 8) * kColMasterLength + 2;
    barControl[3] = display.createControl<cBar>(&prop5);
    prop5.x = (800 / 8) * kColMasterScale + 2;
    barControl[4] = display.createControl<cBar>(&prop5);

    // empty space of the columns kept free for future controls
    strControlProperties prop6;
    prop6.value = 0;
    prop6.data = nullptr;
    prop6.text = nullptr;
    prop6.colors = display.getTheme().blankSpaceCoverLabelColors;
    prop6.style = controlStyleBackground |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    prop6.x = (800 / 8) * 5 + 2;
    prop6.w = (800 / 8) * 2 - 3; // columns 5..6
    prop6.y = 29;
    prop6.h = 394;
    blankSpaceCover = display.createControl<cLabel>(&prop6);
    prop6.x = (800 / 8) * 7 + 2;
    prop6.w = 800 / 8 - 3;
    blankSpaceCover2 = display.createControl<cLabel>(&prop6);

    initQuantizeControls();
}

void cShiftPattern::showCategory()
{
    categoryList.start = category;
    categoryList.length = categoryCount;
    categoryList.linesCount = categoryCount;
    categoryList.data = (char**)categoryNames;

    display.setControlData(categoryListControl, &categoryList);
    display.setControlValue(categoryListControl, category);
    display.setControlShow(categoryListControl);
    display.refreshControl(categoryListControl);

    display.setControlText(label[kColCategory], "Category");
    display.setControlText2(label[kColCategory], categoryNames[category]);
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
    auto drawLabel = [&](uint8_t col, const char* name, const char* text) {
        display.setControlText(label[col], name);
        display.setControlText2(label[col], text);
        display.refreshControl(label[col]);
    };
    auto drawBar = [&](uint8_t bar, int16_t value) {
        display.setControlValue(barControl[bar], value);
        display.setControlShow(barControl[bar]);
        display.refreshControl(barControl[bar]);
    };

    modular::seq::PatternSettings st;
    readSettings(st);

    if (category == categoryTracks)
    {
        const uint8_t track = selectedTrack;
        const uint8_t length = getTrackLength(track);
        const uint8_t scale = st.trackScale[track];
        const uint8_t direction = static_cast<uint8_t>(st.trackDirection[track]);
        if (force || !shownValid || track != shownTrack || length != shownTrackLength || scale != shownTrackScale ||
            direction != shownTrackDirection)
        {
            shownTrack = track;
            shownTrackLength = length;
            shownTrackScale = scale;
            shownTrackDirection = direction;
            snprintf(trackText, sizeof(trackText), "%d", track + 1);
            drawLabel(kTColTrack, "Track", trackText);
            drawBar(0, (track * 100) / (modular::seq::kSettingsTracks - 1));
            snprintf(trackLengthText, sizeof(trackLengthText), "%d", length);
            drawLabel(kTColLength, "Length", trackLengthText);
            drawBar(1, barLength(length));
            snprintf(trackScaleText, sizeof(trackScaleText), "x%s", ratioNames[scale]);
            drawLabel(kTColScale, "Scale", trackScaleText);
            drawBar(3, barScale(scale));
            snprintf(trackDirectionText, sizeof(trackDirectionText), "%s", directionLabels[direction]);
            drawLabel(kTColDirection, "Direction", trackDirectionText);
            drawBar(4, barDirection(direction));
        }
        shownValid = true;
        display.synchronizeRefresh();
        return;
    }

    const uint8_t length = getPatternLength();
    const uint8_t divider = getPatternDivider();

    if (force || !shownValid || length != shownLength)
    {
        shownLength = length;
        snprintf(lengthText, sizeof(lengthText), "%d", length);
        drawLabel(kColLength, "Length", lengthText);
        drawBar(0, barLength(length));
    }

    if (force || !shownValid || divider != shownDivider)
    {
        shownDivider = divider;
        snprintf(dividerText, sizeof(dividerText), "%d", divider);
        drawLabel(kColDivider, "Divider", dividerText);
        drawBar(1, barDivider(divider));
    }

    if (force || !shownValid || st.masterLength != shownMasterLength)
    {
        shownMasterLength = st.masterLength;
        if (st.masterLength == 0)
        {
            snprintf(masterLengthText, sizeof(masterLengthText), "Inf");
        }
        else
        {
            snprintf(masterLengthText, sizeof(masterLengthText), "%d", st.masterLength);
        }
        drawLabel(kColMasterLength, "Master Len", masterLengthText);
        drawBar(3, barMasterLength(st.masterLength));
    }

    if (force || !shownValid || st.masterScale != shownMasterScale)
    {
        shownMasterScale = st.masterScale;
        snprintf(masterScaleText, sizeof(masterScaleText), "x%s", ratioNames[st.masterScale]);
        drawLabel(kColMasterScale, "Mstr Scale", masterScaleText);
        drawBar(4, barScale(st.masterScale));
    }

    if (force || !shownValid || st.bpm != shownBpm)
    {
        shownBpm = st.bpm;
        if (st.bpm == 0)
        {
            snprintf(bpmText, sizeof(bpmText), "OFF");
        }
        else
        {
            snprintf(bpmText, sizeof(bpmText), "%d", st.bpm);
        }
        drawLabel(kColBpm, "BPM", bpmText);
        drawBar(2, barBpm(st.bpm));
    }

    shownValid = true;
    display.synchronizeRefresh();
}

void cShiftPattern::showDefaultScreen()
{
    titleBar->show();
    titleBar->setTitle(categoryTitle(category));

    // Same label setup as the Sample Recorder: control name in the label style (Font3), value line (text2) in
    // Font2. setControlStyle() replaces the whole style word, which clears controlStyleShow, so every label has to
    // be shown again explicitly (loop at the end) - without that the bottom row stays invisible.
    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlText(label[i], "");
        display.setControlText2(label[i], "");
        display.setControlStyle(label[i],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlColors(label[i], display.getTheme().activeLabelsColors);
        display.setControlValue(label[i], 1);
    }

    // Only one category's controls are visible at a time.
    display.setControlHide(blankSpaceCover2);
    if (category == categoryQuantize)
    {
        display.setControlHide(blankSpaceCover);
        for (uint8_t i = 0; i < 5; i++)
        {
            display.setControlHide(barControl[i]);
        }
    }
    else
    {
        hideQuantizeControls();
        if (category == categoryTracks)
        {
            display.setControlHide(barControl[2]); // column 7 (BPM) belongs to Pattern Settings
        }
    }

    // Columns without a control are drawn as empty inactive buttons.
    for (uint8_t i = 1; i < 8; i++)
    {
        if (category != categoryQuantize && !isColumnSelectable(i))
        {
            display.setControlColors(label[i], display.getTheme().inactiveLabelsColors);
            display.setControlValue(label[i], 0);
        }
    }

    display.setControlValue(bgLabel, 255);
    display.refreshControl(bgLabel);

    showCategory();

    if (category == categoryQuantize)
    {
        showQuantizeScreen();
    }
    else
    {
        display.setControlShow(blankSpaceCover);
        display.refreshControl(blankSpaceCover);
        if (category == categoryTracks)
        {
            display.setControlShow(blankSpaceCover2);
            display.refreshControl(blankSpaceCover2);
        }
        refreshValues(true);
    }

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }

    activateFrame();

    display.synchronizeRefresh();
}

#endif // MODULAR_INSTRUMENT
