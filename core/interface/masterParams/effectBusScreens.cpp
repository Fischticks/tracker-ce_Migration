// Master page screens of the Effect Bus: main page, Input, Bus FX, Send FX, Master FX, effect editors and
// the Global and Synth mixer pages. Member functions of cMasterParams, kept out of the stock files.

#include "EffectBus/effectBusConfig.h"

#ifdef EFFECT_BUS

#include "EffectBus/effectBusControl.h"
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "fileManager.h"
#include "masterParams/masterParams.h"
#include "mtAudioEngine.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "util_math.h"
#ifdef FEATURE_SYNTH
#include "Synth.h"
#endif
#include <stdio.h>

// Stock master output controls (fMasterParams.cpp).
void changeSaturationType(int16_t value);
void changeBassBoost(int16_t value);
void changeStereoBoost(int16_t value);
void setDefaultSaturationType();
void setDefaultBassBoost();
void setDefaultStereoBoost();

namespace
{
constexpr int kColumnWidth = 800 / 8;
constexpr uint8_t kBackColumn = 7;

const uint16_t kColumnFrames[8][4] = {
    { kColumnWidth * 0 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 1 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 2 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 3 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 4 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 5 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 6 + 1, 31, kColumnWidth - 3, 391 },
    { kColumnWidth * 7 + 1, 31, kColumnWidth - 3, 391 },
};

const char* const kSourceNames[] = { "Line In", "Lowgain Mic", "Highgain Mic" };
const char* const kSlotNames[fxbus::kSlotCount] = { "Send 1",   "Send 2",   "Send 3",   "Bus FX 1",
                                                    "Bus FX 2", "Bus FX 3", "Master FX" };
const char* const kBusStripNames[8] = { "Line In", "Bus FX 1", "Bus FX 2", "Bus FX 3",
                                        "Send 1",  "Send 2",   "Send 3",   "Dry Mix" };
constexpr uint8_t kDefaultStripVolume = fxbus::kUnityVolume;

// Right channel bar of the stereo strips, -1 for the mono Bus FX strips.
int rightBarOfStrip(uint8_t strip)
{
    switch (strip)
    {
        case cMasterParams::lineInVolumeScreenPosition: return 8;
        case cMasterParams::send1VolumeScreenPosition: return 9;
        case cMasterParams::reverbVolumeScreenPosition: return 10;
        case cMasterParams::delayVolumeScreenPosition: return 11;
        case cMasterParams::dryMixVolumeScreenPosition: return 12;
        default: return -1;
    }
}

int busOfScreen(cMasterParams::FxScreen screen)
{
    return (int)screen - (int)cMasterParams::FxScreen::kBus1;
}

int slotOfScreen(cMasterParams::FxScreen screen)
{
    if (screen == cMasterParams::FxScreen::kMasterFx)
        return fxbus::kSlotMaster;
    return fxbus::kSlotBus1 + busOfScreen(screen);
}

// ---------------------------------------------------------------- drawing

bool gValueRefresh = false;

void setCell(uint8_t column, const char* name, const char* value)
{
    display.setControlValue(masterParams.label[column], 1);
    display.setControlText(masterParams.label[column], name);
    display.setControlText2(masterParams.label[column], value);
    display.refreshControl(masterParams.label[column]);
}

// A cell that is only a button: one centred line.
void setButtonCell(uint8_t column, const char* name, bool enabled = true)
{
    display.setControlValue(masterParams.label[column], 0);
    display.setControlColors(masterParams.label[column],
                             enabled ? display.getTheme().activeLabelsColors
                                     : display.getTheme().inactiveLabelsColors);
    display.setControlText(masterParams.label[column], name);
    display.setControlText2(masterParams.label[column], "");
    display.refreshControl(masterParams.label[column]);
}

// A button that shows its current option without becoming a wheel-selectable control.
void setValueButtonCell(uint8_t column, const char* name, const char* value)
{
    display.setControlValue(masterParams.label[column], 0);
    display.setControlColors(masterParams.label[column], display.getTheme().activeLabelsColors);
    display.setControlText(masterParams.label[column], name);
    display.setControlText2(masterParams.label[column], value);
    display.refreshControl(masterParams.label[column]);
}

void setBar(uint8_t column, int percent, bool muted = false)
{
    masterParams.barData[column].value = muted ? display.getTheme().grey_22 : display.getTheme().white;
    display.setControlColors(masterParams.barControl[column],
                             muted ? display.getTheme().inactiveBarColors
                                   : display.getTheme().activeBarColors);
    display.setControlValue(masterParams.barControl[column], percent);
    display.setControlShow(masterParams.barControl[column]);
    display.refreshControl(masterParams.barControl[column]);
    display.setControlColors(masterParams.label[column],
                             muted ? display.getTheme().inactiveLabelsColors
                                   : display.getTheme().activeLabelsColors);
}

// List in the given column, using one of the spare list controls.
void setList(uint8_t listIndex, uint8_t column, uint8_t count, uint8_t selected)
{
    strList& data = masterParams.fxListData[listIndex];
    // cList::setData() initializes its position from strList::start. Keep
    // that position on the selected item so a redraw does not animate from 0.
    data.start = selected;
    data.linesCount = count;
    data.length = count;
    data.data = (char**)masterParams.fxListTexts[listIndex];

    const hControl list = masterParams.fxList[listIndex];
    display.setControlData(list, &data);
    display.setControlPosition(list, kColumnWidth * column + 2, 29);
    display.setControlValue(list, selected);
    display.setControlShow(list);
    display.refreshControl(list);
}

// The effect types this slot can take; returns the position of the current one.
uint8_t fillTypeList(uint8_t listIndex, int slot, uint8_t& count)
{
    const uint8_t current = fxbus::slotType(effectBus::project, slot);
    uint8_t selected = 0;
    count = 0;
    for (int position = 0; position < fxbus::kDisplayCount; position++)
    {
        const uint8_t type = fxbus::kDisplayOrder[position];
        // A type that is no longer offered but is stored in this slot (a Compressor in a send) stays listed
        if (type != current && !fxbus::typeAllowed(effectBus::project, slot, type))
            continue;
        // Keep the UI buffer safe if the effect registry and list capacity ever diverge.
        if (count >= cMasterParams::kFxListLines)
            break;
        if (type == current)
            selected = count;
        masterParams.fxListTexts[listIndex][count++] = fxbus::fxName(type);
    }
    return selected;
}

void showTypeList(uint8_t listIndex, uint8_t column, int slot)
{
    uint8_t count = 0;
    const uint8_t selected = fillTypeList(listIndex, slot, count);
    setList(listIndex, column, count, selected);
}

void formatLevel(char* out, int size, uint8_t value)
{
    snprintf(out, size, "%0.2f dB", masterParams.calcLevelDecybelValue(value));
}

void showCover(uint8_t cover, uint8_t firstColumn, uint8_t columns)
{
    const hControl control = masterParams.blankSpaceCover[cover];
    // FX buttons need the same full-height body area as the category lists.
    // The stock covers 1-3 were initialized at y=64/h=359 for meter columns,
    // which left the 35-pixel strip above the button cells uncovered.
    display.setControlPosition(control, kColumnWidth * firstColumn + 2, 29);
    display.setControlSize(control, kColumnWidth * columns - 3, 394);
    display.setControlShow(control);
    display.refreshControl(control);
}

// Common start of every Effect Bus screen: empty columns, nothing but labels.
void clearScreen(const char* title)
{
    display.setControlHide(masterParams.delayPingpongEnableList);
    display.setControlHide(masterParams.delaySyncEnableList);
    display.setControlHide(masterParams.delaySyncRateList);
    display.setControlHide(masterParams.limiterSidechainList);
    display.setControlHide(masterParams.saturationList);
    masterParams.hideFxLists();
    for (uint8_t i = 0; i < 3; i++)
        display.setControlHide(masterParams.blankSpaceCover[i]);

    // A value change redraws the page; the title bar and frame are left alone then, or they flicker back.
    if (!gValueRefresh)
    {
        masterParams.titleBar->show();
        masterParams.titleBar->setTitle(title);
    }

    for (uint8_t i = 0; i < cMasterParams::kBarCount; i++)
        masterParams.barData[i].value = display.getTheme().white;

    if (!gValueRefresh)
    {
        masterParams.resizeToDefaultMaster();
        masterParams.resizeBarControl(cMasterParams::displayMode::masterValues);
    }

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlStyle2(masterParams.label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        setCell(i, " ", " ");
        display.setControlShow(masterParams.label[i]);
        display.setControlHide(masterParams.barControl[i]);
        display.refreshControl(masterParams.barControl[i]);
        display.setControlHide(masterParams.trackNameLabel[i]);
        display.refreshControl(masterParams.trackNameLabel[i]);
        display.setControlHide(masterParams.trackVolumeBar[i]);
        display.refreshControl(masterParams.trackVolumeBar[i]);
    }

    display.setControlValue(masterParams.bgLabel, 255);
    display.refreshControl(masterParams.bgLabel);
}

void showFrame(uint8_t column)
{
    masterParams.frameData.placesCount = 8;
    masterParams.frameData.startPlace = column;
    for (uint8_t i = 0; i < 8; i++)
        masterParams.frameData.places[i] = &kColumnFrames[i][0];
    display.setControlValue(masterParams.frameControl, column);
    display.setControlShow(masterParams.frameControl);
    display.refreshControl(masterParams.frameControl);
}

void drawInputScreen()
{
    clearScreen("Input");
    const bool shift = masterParams.buttons->isButtonPressed(interfaceButtonShift);

    for (uint8_t i = 0; i < fxbus::kInputSources; i++)
        masterParams.fxListTexts[0][i] = kSourceNames[i];
    for (uint8_t i = 0; i <= fxbus::kBuses; i++)
        masterParams.fxListTexts[1][i] = effectBus::destinationName(i);

    setCell(0, "Input", kSourceNames[effectBus::inputSource()]);
    setList(0, 0, fxbus::kInputSources, effectBus::inputSource());
    setCell(1, "Destination", effectBus::destinationName(effectBus::inputDestination()));
    setList(1, 1, fxbus::kBuses + 1, effectBus::inputDestination());

    // Send 2 and Send 3 are the stock line in Reverb and Delay sends.
    const uint8_t values[fxbus::kSends] = { effectBus::lineSend1(), mtProject.values.lineInReverbSend,
                                            mtProject.values.lineInDelaySend };
    const bool muted[fxbus::kSends] = { effectBus::lineSend1Muted(),
                                        mtProject.values.lineInReverbSendMute != 0,
                                        mtProject.values.lineInDelaySendMute != 0 };
    for (uint8_t send = 0; send < fxbus::kSends; send++)
    {
        const uint8_t column = 2 + send;
        if (shift)
            snprintf(masterParams.fxValueText[column],
                     sizeof(masterParams.fxValueText[column]),
                     "%s",
                     muted[send] ? "Unmute" : "Mute");
        else
            formatLevel(masterParams.fxValueText[column], sizeof(masterParams.fxValueText[column]), values[send]);
        setCell(column, kSlotNames[send], masterParams.fxValueText[column]);
        setBar(column, values[send], muted[send]);
    }

    // Input Gain: digital gain on the live input, -24 .. +24 dB
    const int gain = effectBus::inputGainDb();
    snprintf(masterParams.fxValueText[5], sizeof(masterParams.fxValueText[5]), "%+d dB", gain);
    setCell(5, "Gain", masterParams.fxValueText[5]);
    setBar(5, (gain - fxbus::kInputGainMin) * 100 / (fxbus::kInputGainMax - fxbus::kInputGainMin));

    setButtonCell(kBackColumn, "Back");
    showCover(0, 6, 2);
}

void drawBusScreen()
{
    const int bus = busOfScreen(masterParams.fxScreen);
    const int slot = fxbus::kSlotBus1 + bus;
    const uint8_t type = fxbus::slotType(effectBus::project, slot);
    clearScreen(kSlotNames[slot]);

    setCell(0, "FX", fxbus::fxName(type));
    showTypeList(0, 0, slot);
    setButtonCell(1, "Edit", type != fxbus::kBypass);
    for (uint8_t send = 0; send < fxbus::kSends; send++)
    {
        const uint8_t column = 2 + send;
        const uint8_t value = effectBus::busSend(bus, send);
        formatLevel(masterParams.fxValueText[column], sizeof(masterParams.fxValueText[column]), value);
        setCell(column, kSlotNames[send], masterParams.fxValueText[column]);
        setBar(column, value);
    }
    setButtonCell(kBackColumn, "Back");
    showCover(0, 1, 1);
    showCover(1, 5, 3);
}

void drawSendFxScreen()
{
    static const char* const kEditNames[fxbus::kSends] = { "S1 Edit", "S2 Edit", "S3 Edit" };
    clearScreen("Send FX");

    // Draw the background panels before the selectors and labels so that
    // the third selector cannot be obscured by the right-hand panel refresh.
    showCover(0, 1, 1);
    showCover(1, 3, 1);
    showCover(2, 5, 3);

    for (uint8_t send = 0; send < fxbus::kSends; send++)
    {
        const uint8_t type = fxbus::slotType(effectBus::project, send);
        setCell(send * 2, kSlotNames[send], fxbus::fxName(type));
        showTypeList(send, send * 2, send);
        setButtonCell(send * 2 + 1, kEditNames[send], type != fxbus::kBypass);
    }
    setButtonCell(6, "Routing");
    setButtonCell(kBackColumn, "Back");
}

void drawSendRoutingScreen()
{
    clearScreen("Routing");
    setValueButtonCell(0, "Routing", fxbus::sendRoutingName(effectBus::sendRouting()));
    setValueButtonCell(1, "Returns", fxbus::sendReturnsName(effectBus::sendReturns()));
    setButtonCell(kBackColumn, "Back");

    // One uninterrupted background panel spans both options and Back.
    showCover(0, 0, 8);
}

void drawMasterFxScreen()
{
    const uint8_t type = fxbus::slotType(effectBus::project, fxbus::kSlotMaster);
    clearScreen("Master FX");

    setCell(0, "FX", fxbus::fxName(type));
    showTypeList(0, 0, fxbus::kSlotMaster);
    setButtonCell(1, "Edit", type != fxbus::kBypass);
    setButtonCell(2, "Limiter");
    setButtonCell(3, "EQ");

    setCell(cMasterParams::kSaturationColumn, "Saturation", " ");
    setCell(cMasterParams::kBassBoostColumn, "Bass Boost", " ");
    setCell(cMasterParams::kStereoBoostColumn, "Space", " ");
    setBar(cMasterParams::kBassBoostColumn, 0);
    setBar(cMasterParams::kStereoBoostColumn, 0);
    display.setControlShow(masterParams.saturationList);
    masterParams.showSaturationType();
    masterParams.showBassBoost();
    masterParams.showStereoBoost();

    setButtonCell(kBackColumn, "Back");
    showCover(0, 1, 3);
    showCover(1, kBackColumn, 1);
}

void drawEditScreen()
{
    const int slot = masterParams.fxEditSlot;
    const uint8_t type = fxbus::slotType(effectBus::project, slot);
    snprintf(masterParams.fxTitle, sizeof(masterParams.fxTitle), "%s - %s", kSlotNames[slot], fxbus::fxName(type));
    clearScreen(masterParams.fxTitle);

    const int count = fxbus::paramCount(type);
    for (int i = 0; i < count; i++)
    {
        const fxbus::ParamSpec spec = fxbus::paramSpec(type, i);
        const int value = fxbus::getParam(effectBus::project, slot, i);
        fxbus::formatParam(type, i, value, masterParams.fxValueText[i], sizeof(masterParams.fxValueText[i]));
        setCell(i, spec.name, masterParams.fxValueText[i]);
        if (const int listCount = fxbus::listParamCount(type, i))
        {
            for (int item = 0; item < listCount; item++)
                masterParams.fxListTexts[0][item] = fxbus::listParamName(type, i, item);
            setList(0, i, listCount, value);
        }
        else
        {
            setBar(i, (value - spec.min) * 100 / (spec.max - spec.min));
        }
    }
    setButtonCell(kBackColumn, "Back");
    showCover(0, count, 8 - count); // blank background under the unused columns and Back
}

// ---------------------------------------------------------------- values

void stepSlotType(int slot, int value)
{
    const int direction = value > 0 ? 1 : -1;
    for (int i = 0; i != value; i += direction)
        fxbus::setSlotType(effectBus::project, slot, fxbus::stepType(effectBus::project, slot, direction));
}

void cycleSlotType(int slot)
{
    fxbus::setSlotType(effectBus::project, slot, fxbus::cycleType(effectBus::project, slot));
}

void setLineSendValue(uint8_t send, int value)
{
    value = clamp<int>(value, 0, LINE_IN_SEND_MAX);
    if (send == 0)
    {
        effectBus::setLineSend1(value);
        return;
    }
    newFileManager.setProjectStructChanged();
    if (send == 1)
    {
        mtProject.values.lineInReverbSend = value;
        engine.refreshLineInStreamReverbSend();
    }
    else
    {
        mtProject.values.lineInDelaySend = value;
        engine.refreshLineInStreamDelaySend();
    }
}

int lineSendValue(uint8_t send)
{
    if (send == 0)
        return effectBus::lineSend1();
    return send == 1 ? mtProject.values.lineInReverbSend : mtProject.values.lineInDelaySend;
}

void toggleLineSendMute(uint8_t send)
{
    if (send == 0)
    {
        effectBus::setLineSend1Muted(!effectBus::lineSend1Muted());
        return;
    }
    newFileManager.setProjectStructChanged();
    if (send == 1)
    {
        mtProject.values.lineInReverbSendMute = !mtProject.values.lineInReverbSendMute;
        engine.refreshLineInStreamReverbSend();
    }
    else
    {
        mtProject.values.lineInDelaySendMute = !mtProject.values.lineInDelaySendMute;
        engine.refreshLineInStreamDelaySend();
    }
}

void openScreenFromMainPage(uint8_t button, uint8_t state)
{
    static const cMasterParams::FxScreen kScreens[] = {
        cMasterParams::FxScreen::kInput, cMasterParams::FxScreen::kBus1,
        cMasterParams::FxScreen::kBus2,  cMasterParams::FxScreen::kBus3,
    };
    if (state != buttonPress || button < 1 || button > 7)
        return;
    if (button == 5)
    {
        effectBus::setBusRouting((effectBus::busRouting() + 1) % fxbus::kBusRoutingCount);
        masterParams.showMainFxPage();
        return;
    }
    if (button == 6)
        masterParams.closeToFxScreen(cMasterParams::FxScreen::kSendFx);
    else if (button == 7)
        masterParams.closeToFxScreen(cMasterParams::FxScreen::kMasterFx);
    else
        masterParams.closeToFxScreen(kScreens[button - 1]);
}

void fxButtonHandler(uint8_t button, uint8_t state)
{
    if (state == buttonPress)
        masterParams.fxButton(button);
}

void synthStripHandler(uint8_t strip, uint8_t state)
{
#ifdef FEATURE_SYNTH
    if (strip >= kSynthParts)
        return;
    if (state == buttonPress)
        masterParams.synthGainIsEdited[strip] = true;
    else if (state == buttonRelease)
        masterParams.synthGainIsEdited[strip] = false;
#else
    (void)strip;
    (void)state;
#endif
}

uint8_t stripVolume(uint8_t strip)
{
    switch (strip)
    {
        case cMasterParams::send1VolumeScreenPosition: return effectBus::send1Volume();
        case cMasterParams::delayVolumeScreenPosition: return mtProject.values.delayVolume;
        case cMasterParams::reverbVolumeScreenPosition: return mtProject.values.reverbVolume;
        case cMasterParams::dryMixVolumeScreenPosition: return mtProject.values.dryMixVolume;
        case cMasterParams::lineInVolumeScreenPosition: return mtProject.values.lineInVolume;
        default: return effectBus::busVolume(strip - cMasterParams::bus1VolumeScreenPosition);
    }
}

// Strips whose volume is one of the Effect Bus faders.
void setEffectStripVolume(uint8_t strip, int value)
{
    value = clamp<int>(value, 0, 100);
    if (strip == cMasterParams::send1VolumeScreenPosition)
        effectBus::setSend1Volume(value);
    else
        effectBus::setBusVolume(strip - cMasterParams::bus1VolumeScreenPosition, value);
}

bool isEffectStrip(uint8_t strip)
{
    return strip == cMasterParams::send1VolumeScreenPosition ||
           (strip >= cMasterParams::bus1VolumeScreenPosition &&
            strip <= cMasterParams::bus3VolumeScreenPosition);
}

void drawStripVolume(uint8_t strip)
{
    const uint8_t value = stripVolume(strip);
    const bool muted = masterParams.isStripMuted(strip);
    formatLevel(masterParams.fxValueText[strip], sizeof(masterParams.fxValueText[strip]), value);

    display.setControlColors(masterParams.trackVolumeBar[strip],
                             muted ? display.getTheme().inactiveBarColors
                                   : display.getTheme().activeBarColors);
    display.setControlValue(masterParams.trackVolumeBar[strip], value);
    display.setControlShow(masterParams.trackVolumeBar[strip]);
    display.refreshControl(masterParams.trackVolumeBar[strip]);

    display.setControlText(masterParams.label[strip], masterParams.fxValueText[strip]);
    display.refreshControl(masterParams.label[strip]);
}

// Common start of the two mixer pages.
void clearMixerScreen(const char* title)
{
    clearScreen(title);
    display.setControlHide(masterParams.frameControl);
    display.refreshControl(masterParams.frameControl);
    for (uint8_t i = 0; i < cMasterParams::kBarCount; i++)
    {
        display.setControlHide(masterParams.barControl[i]);
        display.refreshControl(masterParams.barControl[i]);
    }
}

void showMeter(uint8_t bar, int x, int width)
{
    display.setControlPosition(masterParams.barControl[bar], x, 64);
    display.setControlSize(masterParams.barControl[bar], width, 359);
    display.setControlColors(masterParams.barControl[bar], masterParams.levelBarColors[bar]);
    display.setControlShow(masterParams.barControl[bar]);
}

void showStripName(uint8_t strip, const char* name)
{
    display.setControlText(masterParams.trackNameLabel[strip], name);
    display.setControlShow(masterParams.trackNameLabel[strip]);
    display.refreshControl(masterParams.trackNameLabel[strip]);
}

void showChangedLevel(uint8_t bar, cMasterParams::strTrackLevel& level)
{
    if (level.value != level.lastValue)
        masterParams.showLevelBar(bar, &level);
    level.lastValue = level.value;
}

cMasterParams::strTrackLevel* sendMeterLevel(uint8_t send, uint8_t channel)
{
    const uint8_t type = fxbus::slotType(effectBus::project, send);
    if (type == fxbus::kReverb)
        return &masterParams.reverbLevel[channel];
    if (type == fxbus::kDelay)
        return &masterParams.delayLevel[channel];
    return &masterParams.sendLevelMeter[send][channel];
}

} // namespace

// ---------------------------------------------------------------- set up and navigation

void cMasterParams::initFxControls()
{
    strControlProperties prop;
    prop.style = controlStyleBackground |
                 (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    prop.x = 2;
    prop.y = 29;
    prop.w = kColumnWidth - 3;
    prop.h = 394;
    prop.colors = nullptr;
    for (uint8_t i = 0; i < kFxLists; i++)
    {
        fxListTexts[i][0] = "";
        fxListData[i].start = 0;
        fxListData[i].linesCount = 1;
        fxListData[i].length = 1;
        fxListData[i].data = (char**)fxListTexts[i];
        prop.data = &fxListData[i];
        fxList[i] = display.createControl<cList>(&prop);
    }
}

void cMasterParams::hideFxLists()
{
    for (uint8_t i = 0; i < kFxLists; i++)
    {
        display.setControlHide(fxList[i]);
        display.refreshControl(fxList[i]);
    }
}

void cMasterParams::showMainFxPage()
{
    clearScreen("Master 1/4");

    setCell(0, "Volume", " ");
    display.setControlShow(barControl[0]);
    display.setControlColors(barControl[0], display.getTheme().activeBarColors);
    showVolume();

    static const char* const kEntries[] = { "Input", "Bus FX 1", "Bus FX 2", "Bus FX 3" };
    for (uint8_t i = 0; i < 4; i++)
        setButtonCell(i + 1, kEntries[i]);
    setCell(5, "Bus Routing", fxbus::busRoutingName(effectBus::busRouting()));
    setButtonCell(6, "Send FX");
    setButtonCell(7, "Master");

    showCover(0, 1, 7);
    selectedPlace = 0;
    showFrame(0);
    display.synchronizeRefresh();
    lightUpPadBoard();
}

void cMasterParams::bindMainFxButtons()
{
    for (uint8_t button = interfaceButton1; button <= interfaceButton7; button++)
        ip->setButtonObj(button, openScreenFromMainPage);
}

// Opens a screen afresh, with the first column selected.
void cMasterParams::closeToFxScreen(FxScreen screen)
{
    fxPlace = 0;
    openFxScreen(screen);
}

void cMasterParams::openFxScreen(FxScreen screen)
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    ip->clearButton(interfaceButtonShift);
    keyboardManager.deactivateKeyboard();

    displayType = displayMode::masterValues;
    isDelayScreen = false;
    isReverbScreen = false;
    isLimiterScreen = false;
    isEqualizerScreen = false;
    fxScreen = screen;

    for (uint8_t button = interfaceButton0; button <= interfaceButton7; button++)
        ip->setButtonObj(button, fxButtonHandler);

    drawFxScreen();
}

void cMasterParams::openFxEditScreen(uint8_t slot)
{
    const uint8_t type = fxbus::slotType(effectBus::project, slot);
    fxParent = FxScreen::kSendFx;
    if (type == fxbus::kReverb)
    {
        switchToReverbScreen();
    }
    else if (type == fxbus::kDelay)
    {
        switchToDelayScreen();
    }
    else if (fxbus::isRackFx(type))
    {
        fxEditSlot = slot;
        closeToFxScreen(FxScreen::kEdit);
    }
}

void cMasterParams::drawFxScreen(bool valueRefresh)
{
    gValueRefresh = valueRefresh;
    switch (fxScreen)
    {
        case FxScreen::kInput: drawInputScreen(); break;
        case FxScreen::kBus1:
        case FxScreen::kBus2:
        case FxScreen::kBus3: drawBusScreen(); break;
        case FxScreen::kSendFx: drawSendFxScreen(); break;
        case FxScreen::kSendRouting: drawSendRoutingScreen(); break;
        case FxScreen::kMasterFx: drawMasterFxScreen(); break;
        case FxScreen::kEdit: drawEditScreen(); break;
        default: gValueRefresh = false; return;
    }
    gValueRefresh = false;
    if (fxScreen == FxScreen::kSendRouting)
    {
        display.setControlHide(frameControl);
        display.refreshControl(frameControl);
    }
    else if (!valueRefresh)
    {
        showFrame(fxPlace);
    }
    display.synchronizeRefresh();
    lightUpPadBoard();
}

void cMasterParams::fxShiftChanged()
{
    if (fxScreen == FxScreen::kInput)
        drawFxScreen();
}

// ---------------------------------------------------------------- screen buttons

void cMasterParams::fxButton(uint8_t button)
{
    const bool again = fxPlace == button;

    switch (fxScreen)
    {
        case FxScreen::kInput:
            if (button == kBackColumn)
            {
                switchToMaster();
                return;
            }
            if (button > 5)
                return;
            if (button >= 2 && button <= 4 && buttons->isButtonPressed(interfaceButtonShift))
            {
                toggleLineSendMute(button - 2);
                break;
            }
            if (again && button == 0)
                effectBus::setInputSource((effectBus::inputSource() + 1) % fxbus::kInputSources);
            else if (again && button == 1)
                effectBus::setInputDestination((effectBus::inputDestination() + 1) % (fxbus::kBuses + 1));
            fxPlace = button;
            break;

        case FxScreen::kBus1:
        case FxScreen::kBus2:
        case FxScreen::kBus3:
            if (button == kBackColumn)
            {
                switchToMaster();
                return;
            }
            if (button == 1)
            {
                openFxEditScreen(slotOfScreen(fxScreen));
                return;
            }
            if (button > 4)
                return;
            if (again && button == 0)
                cycleSlotType(slotOfScreen(fxScreen));
            fxPlace = button;
            break;

        case FxScreen::kSendFx:
            if (button == kBackColumn)
            {
                switchToMaster();
                return;
            }
            if (button == 6)
            {
                fxPlace = 0;
                openFxScreen(FxScreen::kSendRouting);
                return;
            }
            if (button > 5)
                return;
            if (button % 2)
            {
                openFxEditScreen(button / 2);
                return;
            }
            if (again)
                cycleSlotType(button / 2);
            fxPlace = button;
            break;

        case FxScreen::kSendRouting:
            if (button == kBackColumn)
            {
                fxPlace = 6;
                openFxScreen(FxScreen::kSendFx);
                return;
            }
            if (button == 0)
                effectBus::setSendRouting((effectBus::sendRouting() + 1) % fxbus::kSendRoutingCount);
            else if (button == 1)
                effectBus::setSendReturns((effectBus::sendReturns() + 1) % fxbus::kSendReturnsCount);
            else
                return;
            // These are momentary option buttons, not selectable parameters.
            drawFxScreen(true);
            return;

        case FxScreen::kMasterFx:
            switch (button)
            {
                case 0:
                    if (again)
                        cycleSlotType(fxbus::kSlotMaster);
                    fxPlace = button;
                    break;
                case 1: openFxEditScreen(fxbus::kSlotMaster); return;
                case 2: switchToLimiterScreen(); return;
                case 3: switchToEqualizerScreen(); return;
                case kSaturationColumn:
                    if (again)
                    {
                        // Wraps round, as the stock button does.
                        const int next = (mtProject.values.saturationType + 1) %
                                         (int)SaturationType::kSaturationTypeEnd;
                        changeSaturationType(next - mtProject.values.saturationType);
                    }
                    fxPlace = button;
                    break;
                case kBassBoostColumn:
                case kStereoBoostColumn: fxPlace = button; break;
                default: switchToMaster(); return;
            }
            break;

        case FxScreen::kEdit:
        {
            if (button == kBackColumn)
            {
                if (fxEditSlot <= fxbus::kSlotSend3)
                {
                    fxPlace = fxEditSlot * 2;
                    openFxScreen(FxScreen::kSendFx);
                }
                else if (fxEditSlot <= fxbus::kSlotBus3)
                {
                    closeToFxScreen((FxScreen)((int)FxScreen::kBus1 + fxEditSlot - fxbus::kSlotBus1));
                }
                else
                {
                    closeToFxScreen(FxScreen::kMasterFx);
                }
                return;
            }
            const uint8_t type = fxbus::slotType(effectBus::project, fxEditSlot);
            if (button >= fxbus::paramCount(type))
                return;
            if (again && fxbus::listParamCount(type, button) > 0)
            {
                const int item = fxbus::getParam(effectBus::project, fxEditSlot, button);
                fxbus::setParam(effectBus::project, fxEditSlot, button, (item + 1) % fxbus::listParamCount(type, button));
            }
            fxPlace = button;
            break;
        }

        default: return;
    }

    drawFxScreen();
}

// ---------------------------------------------------------------- wheel, arrows, delete

// value: wheel detents, or +1 / -1 for the Up / Down arrows.
void cMasterParams::fxChange(int16_t value, bool fromWheel)
{
    if (value == 0)
        return;
    // In a list, Up and a reversed wheel move towards the top.
    const int listValue = fromWheel ? (interfaceGlobals.invertValForList ? -value : value) : -value;
    const int listStep = listValue > 0 ? 1 : -1;

    switch (fxScreen)
    {
        case FxScreen::kInput:
            if (fxPlace == 0)
                effectBus::setInputSource(
                  clamp<int>(effectBus::inputSource() + listStep, 0, fxbus::kInputSources - 1));
            else if (fxPlace == 1)
                effectBus::setInputDestination(
                  clamp<int>(effectBus::inputDestination() + listStep, 0, fxbus::kBuses));
            else if (fxPlace == 5)
                effectBus::setInputGainDb(effectBus::inputGainDb() + value);
            else
                setLineSendValue(fxPlace - 2, lineSendValue(fxPlace - 2) + value);
            break;

        case FxScreen::kBus1:
        case FxScreen::kBus2:
        case FxScreen::kBus3:
            if (fxPlace == 0)
                stepSlotType(slotOfScreen(fxScreen), listValue);
            else
            {
                const int bus = busOfScreen(fxScreen);
                const int send = fxPlace - 2;
                effectBus::setBusSend(bus, send, clamp<int>(effectBus::busSend(bus, send) + value, 0, 100));
            }
            break;

        case FxScreen::kSendFx:
            if (fxPlace < 6)
                stepSlotType(fxPlace / 2, listValue);
            break;

        case FxScreen::kSendRouting:
            // Routing and Returns are changed only by pressing their option buttons.
            break;

        case FxScreen::kMasterFx:
            if (fxPlace == 0)
                stepSlotType(fxbus::kSlotMaster, listValue);
            else if (fxPlace == kSaturationColumn)
                changeSaturationType(listValue);
            else if (fxPlace == kBassBoostColumn)
                changeBassBoost(value);
            else if (fxPlace == kStereoBoostColumn)
                changeStereoBoost(value);
            break;

        case FxScreen::kEdit:
        {
            const uint8_t type = fxbus::slotType(effectBus::project, fxEditSlot);
            const int step = fxbus::listParamCount(type, fxPlace) > 0 ? listStep : value;
            fxbus::setParam(effectBus::project,
                            fxEditSlot,
                            fxPlace,
                            fxbus::getParam(effectBus::project, fxEditSlot, fxPlace) + step);
            break;
        }

        default: return;
    }

    drawFxScreen(true);
}

void cMasterParams::fxSetDefault()
{
    switch (fxScreen)
    {
        case FxScreen::kInput:
            if (fxPlace == 0)
                effectBus::setInputSource(0);
            else if (fxPlace == 1)
                effectBus::setInputDestination(0);
            else if (fxPlace == 5)
                effectBus::setInputGainDb(0);
            else
                setLineSendValue(fxPlace - 2, 0);
            break;

        case FxScreen::kBus1:
        case FxScreen::kBus2:
        case FxScreen::kBus3:
            if (fxPlace == 0)
                fxbus::setSlotType(effectBus::project, slotOfScreen(fxScreen), fxbus::kBypass);
            else
                effectBus::setBusSend(busOfScreen(fxScreen), fxPlace - 2, 0);
            break;

        case FxScreen::kSendFx:
            // Does nothing if the default (Reverb or Delay) is in use on another send.
            if (fxPlace < 6)
                fxbus::setSlotType(effectBus::project, fxPlace / 2, fxbus::defaultType(fxPlace / 2));
            break;

        case FxScreen::kSendRouting:
            if (fxPlace == 0)
                effectBus::setSendRouting(fxbus::kSendAllToMaster);
            else if (fxPlace == 1)
                effectBus::setSendReturns(fxbus::kSendReturnsPreMaster);
            break;

        case FxScreen::kMasterFx:
            if (fxPlace == 0)
                fxbus::setSlotType(effectBus::project, fxbus::kSlotMaster, fxbus::kBypass);
            else if (fxPlace == kSaturationColumn)
                setDefaultSaturationType();
            else if (fxPlace == kBassBoostColumn)
                setDefaultBassBoost();
            else if (fxPlace == kStereoBoostColumn)
                setDefaultStereoBoost();
            break;

        case FxScreen::kEdit:
        {
            const uint8_t type = fxbus::slotType(effectBus::project, fxEditSlot);
            fxbus::setParam(effectBus::project, fxEditSlot, fxPlace, fxbus::paramSpec(type, fxPlace).def);
            break;
        }

        default: return;
    }

    drawFxScreen(true);
}

void cMasterParams::fxMove(int8_t direction)
{
    // Columns that hold a value, per screen.
    uint8_t mask = 0;
    switch (fxScreen)
    {
        case FxScreen::kInput: mask = 0b00111111; break;
        case FxScreen::kBus1:
        case FxScreen::kBus2:
        case FxScreen::kBus3: mask = 0b00011101; break;
        case FxScreen::kSendFx: mask = 0b00010101; break;
        case FxScreen::kSendRouting: mask = 0; break;
        case FxScreen::kMasterFx: mask = 0b01110001; break;
        case FxScreen::kEdit:
            mask = (1 << fxbus::paramCount(fxbus::slotType(effectBus::project, fxEditSlot))) - 1;
            break;
        default: return;
    }

    for (int place = fxPlace + direction; place >= 0 && place < 8; place += direction)
    {
        if (mask & (1 << place))
        {
            fxPlace = place;
            showFrame(fxPlace);
            return;
        }
    }
}

// ---------------------------------------------------------------- Global Mixer page

bool cMasterParams::isStripMuted(uint8_t strip) const
{
    switch (strip)
    {
        case send1VolumeScreenPosition: return effectBus::send1Muted();
        case delayVolumeScreenPosition: return mtProject.values.delayMute;
        case reverbVolumeScreenPosition: return mtProject.values.reverbMute;
        case dryMixVolumeScreenPosition: return mtProject.values.dryMixMute;
        case lineInVolumeScreenPosition: return mtProject.values.lineInMute;
        default: return effectBus::busMuted(strip - bus1VolumeScreenPosition);
    }
}

void cMasterParams::setStripMuted(uint8_t strip, bool muted)
{
    switch (strip)
    {
        case send1VolumeScreenPosition: effectBus::setSend1Muted(muted); break;
        case delayVolumeScreenPosition: mtProject.values.delayMute = muted; break;
        case reverbVolumeScreenPosition: mtProject.values.reverbMute = muted; break;
        case dryMixVolumeScreenPosition: mtProject.values.dryMixMute = muted; break;
        case lineInVolumeScreenPosition: mtProject.values.lineInMute = muted; break;
        default: effectBus::setBusMuted(strip - bus1VolumeScreenPosition, muted); break;
    }
}

void cMasterParams::showBusMixerScreen()
{
    clearMixerScreen("Global Mixer 3/4");

    for (uint8_t strip = 0; strip < screenPositionCount; strip++)
    {
        const int x = kColumnWidth * strip + 2;
        const int right = rightBarOfStrip(strip);

        // Volume fader on the left, level meter (stereo or mono) beside it.
        display.setControlPosition(trackVolumeBar[strip], x, 64);
        display.setControlSize(trackVolumeBar[strip], 32, 359);
        if (right >= 0)
        {
            showMeter(strip, x + 32, 32);
            showMeter(right, x + 64, 32);
        }
        else
        {
            showMeter(strip, x + 32, 64);
        }
        showStripName(strip, kBusStripNames[strip]);

        const bool muted = isStripMuted(strip);
        const char* action = isSolo ? (soloTrack == 20 + strip ? "Unsolo" : "Solo") : (muted ? "Unmute" : "Mute");
        setCell(strip, " ", action);
        display.setControlColors(label[strip],
                                 muted ? display.getTheme().inactiveLabelsColors
                                       : display.getTheme().activeLabelsColors);
        drawStripVolume(strip);
    }

    refreshBusMixerDisplay();
    display.synchronizeRefresh();
    lightUpPadBoard();
}

// Redraws every meter at its present level.
void cMasterParams::refreshBusMixerDisplay()
{
    for (uint8_t s = 0; s < fxbus::kSends; s++)
    {
        const uint8_t strip = send1VolumeScreenPosition + s;
        showLevelBar(strip, sendMeterLevel(s, 0));
        showLevelBar(rightBarOfStrip(strip), sendMeterLevel(s, 1));
    }
    for (uint8_t b = 0; b < 3; b++)
        showLevelBar(bus1VolumeScreenPosition + b, &busLevelMeter[b]);
    showLevelBar(dryMixVolumeScreenPosition, &dryMixLevel[0]);
    showLevelBar(rightBarOfStrip(dryMixVolumeScreenPosition), &dryMixLevel[1]);
    showLevelBar(lineInVolumeScreenPosition, &lineInLevel[0]);
    showLevelBar(rightBarOfStrip(lineInVolumeScreenPosition), &lineInLevel[1]);
}

void cMasterParams::resetBusMixerLevels()
{
    for (uint8_t s = 0; s < fxbus::kSends; s++)
    {
        resetLevel(&sendLevelMeter[s][0]);
        resetLevel(&sendLevelMeter[s][1]);
        float left, right;
        effectBus::sendLevels(s, left, right);
    }
    for (int b = 0; b < 3; b++)
    {
        resetLevel(&busLevelMeter[b]);
        effectBus::busLevel(b);
    }
}

void cMasterParams::updateBusMixer()
{
    calcDelayLevel();
    calcReverbLevel();
    calcLineInLevel();
    calcDryMixLevel(); // has to follow the three above

    for (uint8_t s = 0; s < fxbus::kSends; s++)
    {
        float left, right;
        effectBus::sendLevels(s, left, right); // Drain rack meter even when a stock effect owns the displayed VU.
        const uint8_t type = fxbus::slotType(effectBus::project, s);
        if (type == fxbus::kDelay || type == fxbus::kReverb)
            continue; // Stock effects expose their own true stereo RMS meters.
        if (left >= 0.0f)
            calcLevel(&sendLevelMeter[s][0], left);
        if (right >= 0.0f)
            calcLevel(&sendLevelMeter[s][1], right);
    }
    for (int b = 0; b < 3; b++)
    {
        const float level = effectBus::busLevel(b);
        if (level >= 0.0f)
            calcLevel(&busLevelMeter[b], level);
    }

    static elapsedMillis timer;
    if (timer < 50 || mtMenuPopup.isPopupVisible())
        return;
    timer = 0;

    for (uint8_t s = 0; s < fxbus::kSends; s++)
    {
        const uint8_t strip = send1VolumeScreenPosition + s;
        showChangedLevel(strip, *sendMeterLevel(s, 0));
        showChangedLevel(rightBarOfStrip(strip), *sendMeterLevel(s, 1));
    }
    for (uint8_t b = 0; b < 3; b++)
        showChangedLevel(bus1VolumeScreenPosition + b, busLevelMeter[b]);
    showChangedLevel(dryMixVolumeScreenPosition, dryMixLevel[0]);
    showChangedLevel(rightBarOfStrip(dryMixVolumeScreenPosition), dryMixLevel[1]);
    showChangedLevel(lineInVolumeScreenPosition, lineInLevel[0]);
    showChangedLevel(rightBarOfStrip(lineInVolumeScreenPosition), lineInLevel[1]);
    display.synchronizeRefresh();

    refreshOtherMixerVolume(); // changes made over MIDI CC
}

void cMasterParams::changeBusStrips(int16_t value)
{
    for (uint8_t strip = 0; strip < screenPositionCount; strip++)
    {
        if (!busStripIsEdited[strip])
            continue;
        ignoreBusStripRelease[strip] = true;

        switch (strip)
        {
            case delayVolumeScreenPosition: changeDelayVolume(value); break;
            case reverbVolumeScreenPosition: changeReverbVolume(value); break;
            case dryMixVolumeScreenPosition: changeDryMixVolume(value); break;
            case lineInVolumeScreenPosition: changeLineInVolume(value); break;
            default:
                setEffectStripVolume(strip, stripVolume(strip) + value);
                drawStripVolume(strip);
                break;
        }
    }
}

void cMasterParams::setDefaultBusStrips()
{
    for (uint8_t strip = 0; strip < screenPositionCount; strip++)
    {
        if (!busStripIsEdited[strip])
            continue;
        ignoreBusStripRelease[strip] = true;

        if (isEffectStrip(strip))
        {
            setEffectStripVolume(strip, kDefaultStripVolume);
            drawStripVolume(strip);
            continue;
        }
        switch (strip)
        {
            case delayVolumeScreenPosition: setDefaultDelayVolume(); break;
            case reverbVolumeScreenPosition: setDefaultReverbVolume(); break;
            case dryMixVolumeScreenPosition: setDefaultDryMixVolume(); break;
            default: setDefaultLineInVolume(); break;
        }
    }
}

// Hold to edit with the wheel; a plain press mutes, or solos with Shift.
void cMasterParams::busStripButton(uint8_t strip, uint8_t state)
{
    if (displayType != displayMode::mixerDelayReverb || strip >= screenPositionCount)
        return;

    if (state == buttonPress)
    {
        busStripIsEdited[strip] = true;
        return;
    }
    if (state != buttonRelease)
        return;

    busStripIsEdited[strip] = false;
    if (ignoreBusStripRelease[strip])
    {
        ignoreBusStripRelease[strip] = false;
        return;
    }

    if (isSolo)
    {
        const bool unsolo = soloTrack == 20 + strip;
        for (uint8_t other = 0; other < screenPositionCount; other++)
            setStripMuted(other, !unsolo && other != strip);
        soloTrack = unsolo ? -1 : 20 + strip;
    }
    else
    {
        setStripMuted(strip, !isStripMuted(strip));
        soloTrack = -1;
    }

    newFileManager.setProjectStructChanged();
    engine.refreshTrackVolume();
    engine.refreshDelayVolume();
    engine.refreshReverbVolume();
    engine.refreshLineInStreamVolume();
    engine.refreshLineInStreamDelaySend();
    engine.refreshLineInStreamReverbSend();
    showBusMixerScreen();
}

// ---------------------------------------------------------------- Synth mixer page

void cMasterParams::switchToMixerSynth()
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    ip->clearButton(interfaceButtonShift);
    ip->clearButton(interfaceButtonRec);
    for (uint8_t button = interfaceButton0; button <= interfaceButton2; button++)
        ip->setButtonObj(button, synthStripHandler);

    keyboardManager.deactivateKeyboard();
    editTrackNameMode = 0;
    displayType = displayMode::mixerSynth;

#ifdef FEATURE_SYNTH
    for (int i = 0; i < kSynthParts; i++)
    {
        synthGainIsEdited[i] = false;
        resetLevel(&synthLevel[i]);
    }
#endif
    showSynthMixerScreen();
}

void cMasterParams::showSynthMixerScreen()
{
    clearMixerScreen("Synth Mixer 4/4");

#ifdef FEATURE_SYNTH
    for (int i = 0; i < kSynthParts; i++)
    {
        const int x = kColumnWidth * i + 2;
        display.setControlPosition(trackVolumeBar[i], x, 64);
        display.setControlSize(trackVolumeBar[i], 800 / 16 - 3, 359);
        display.setControlColors(trackVolumeBar[i], display.getTheme().activeBarColors);
        showMeter(i, x + 800 / 16, 800 / 16 - 3);

        snprintf(synthVoiceLabel[i], sizeof(synthVoiceLabel[i]), "Synth %d", i + 1);
        showStripName(i, synthVoiceLabel[i]);
        setCell(i, " ", " ");
        showSynthGain(i);
        showLevelBar(i, &synthLevel[i]);
    }
    showCover(0, kSynthParts, 8 - kSynthParts);
#endif
    display.synchronizeRefresh();
    lightUpPadBoard();
}

void cMasterParams::updateSynthMixer()
{
#ifdef FEATURE_SYNTH
    calcSynthLevels();

    static elapsedMillis timer;
    if (timer < 50 || mtMenuPopup.isPopupVisible())
        return;
    timer = 0;

    for (int i = 0; i < kSynthParts; i++)
        showChangedLevel(i, synthLevel[i]);
    display.synchronizeRefresh();
#endif
}

#endif
