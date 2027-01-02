// Master page of the modular instrument: the Compressor (in the place of the Reverb screen) and the Oscilloscope (in
// the place of the Delay screen). Compiled in every build; empty unless MODULAR_INSTRUMENT.
#ifdef MODULAR_INSTRUMENT

#include "masterParams/masterParams.h"

#include <cstdio>
#include <cstring>

#include "../../modular/audio/ModularAudio.h"
#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "mtAudioEngine.h"
#include "fileManager.h"
#include "spectrumControl.h"

namespace
{
constexpr uint16_t kScopePoints = 600;     // the waveform control draws 600 points
constexpr int kScopeX = 100, kScopeY = 80, kScopeW = 600, kScopeH = 300;
constexpr int kScopeAmplitude = 54;        // the control draws +-54 counts over the height
constexpr uint32_t kScopeRefreshMs = 40;   // 25 pictures a second
} // namespace

// ------------------------------------------------------------------------------------------------ compressor
void cMasterParams::compressorShow(uint8_t p)
{
    using namespace modular::master;
    if (p >= kCompressorParams)
    {
        return;
    }
    compressorText(mtProject.values.perfTracksState, p, compressorVal[p], sizeof compressorVal[p]);
    display.setControlValue(barControl[p], compressorBar(mtProject.values.perfTracksState, p));
    display.refreshControl(barControl[p]);
    display.setControlText2(label[p], compressorVal[p]);
    display.refreshControl(label[p]);
}

void cMasterParams::compressorChange(uint8_t p, int16_t delta)
{
    modular::master::compressorChange(mtProject.values.perfTracksState, p, delta);
    newFileManager.setProjectStructChanged();
    compressorShow(p);
}

void cMasterParams::compressorDefault(uint8_t p)
{
    modular::master::compressorDefault(mtProject.values.perfTracksState, p);
    newFileManager.setProjectStructChanged();
    compressorShow(p);
}

void cMasterParams::showCompressorScreen()
{
    using namespace modular::master;
    scopeLeave();
    display.setControlHide(saturationList);
    display.setControlHide(delayPingpongEnableList);
    display.setControlHide(delaySyncEnableList);
    display.setControlHide(delaySyncRateList);
    display.setControlHide(limiterSidechainList);

    for (uint8_t i = 0; i < 8; i++)
    {
        barData[i].value = display.getTheme().white;
    }

    titleBar->show();
    titleBar->setTitle("Master Compressor");

    for (uint8_t i = 0; i < kCompressorParams; i++)
    {
        display.setControlText(label[i], compressorName(i));
    }
    display.setControlText(label[6], " ");
    display.setControlText2(label[6], " ");
    display.setControlText(label[7], "Back");
    display.setControlText2(label[7], " ");

    resizeToDefaultMaster();
    resizeBarControl(displayMode::masterValues);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], 1);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);

        if (i < kCompressorParams)
        {
            display.setControlShow(barControl[i]);
        }
        else
        {
            display.setControlHide(barControl[i]);
        }
        display.refreshControl(barControl[i]);
    }

    for (uint8_t i = 0; i < kCompressorParams; i++)
    {
        compressorShow(i);
    }

    frameData.placesCount = 6;
    frameData.startPlace = selectedPlaceReverb;
    for (uint8_t i = 0; i < 8; i++)
    {
        frameData.places[i] = framesPlace(i);
    }
    refreshReverbFrame();

    display.refreshControl(bgLabel);
    display.setControlValue(bgLabel, 255);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlHide(trackNameLabel[i]);
        display.refreshControl(trackNameLabel[i]);
        display.setControlHide(trackVolumeBar[i]);
        display.refreshControl(trackVolumeBar[i]);
    }

    // empty space cover over the two unused columns
    display.setControlPosition(blankSpaceCover[0], (800 / 8) * 6 + 2, -1);
    display.setControlSize(blankSpaceCover[0], (800 / 8) * 2 - 3, -1);
    display.setControlShow(blankSpaceCover[0]);
    display.refreshControl(blankSpaceCover[0]);
    display.setControlHide(blankSpaceCover[1]);
    display.setControlHide(blankSpaceCover[2]);

    display.synchronizeRefresh();
    lightUpPadBoard();
}

// ------------------------------------------------------------------------------------------------ oscilloscope
// Controls: 0 Source, 1 Time (per screen), 2 Gain, 3 Trigger, 4 Hold. The picture is drawn by the Tracker's waveform
// control (the one of the sample pages) from a capture the audio side makes only while this screen is shown.
void cMasterParams::scopeApply()
{
    modular::audio::scopeSet(scopeShown, scope.source, modular::master::scopeDecimation(scope.time));
}

void cMasterParams::scopeShowParam(uint8_t p)
{
    using namespace modular::master;
    switch (p)
    {
        case 0: std::snprintf(scopeVal[0], sizeof scopeVal[0], "%s", scopeSourceName(scope.source)); break;
        case 1:
        {
            const float ms = scopeMsPerScreen(scope.time, kScopePoints, AUDIO_SAMPLE_RATE_EXACT);
            if (ms < 100.0f)
            {
                const int tenths = static_cast<int>(ms * 10.0f + 0.5f); // (no float printf on this platform)
                std::snprintf(scopeVal[1], sizeof scopeVal[1], "%d.%dms", tenths / 10, tenths % 10);
            }
            else
            {
                std::snprintf(scopeVal[1], sizeof scopeVal[1], "%dms", static_cast<int>(ms));
            }
            break;
        }
        case 2: std::snprintf(scopeVal[2], sizeof scopeVal[2], "x%d", scopeGainFactor(scope.gain)); break;
        case 3: std::snprintf(scopeVal[3], sizeof scopeVal[3], "%s", scopeTriggerName(scope.trigger)); break;
        case 4: std::snprintf(scopeVal[4], sizeof scopeVal[4], "%s", scope.hold ? "Hold" : "Run"); break;
        default: return;
    }
    display.setControlText2(label[p], scopeVal[p]);
    display.refreshControl(label[p]);
}

void cMasterParams::scopeChange(uint8_t p, int16_t delta)
{
    using namespace modular::master;
    if (delta == 0)
    {
        return;
    }
    const int step = delta > 0 ? 1 : -1;
    auto wrap = [step](uint8_t v, uint8_t count) { return static_cast<uint8_t>((v + count + step) % count); };
    switch (p)
    {
        case 0: scope.source = wrap(scope.source, kScopeSources); break;
        case 1: // the time base does not wrap: turning past the end stays at the end
            if (step > 0 && scope.time + 1 < kScopeTimes) ++scope.time;
            else if (step < 0 && scope.time > 0) --scope.time;
            break;
        case 2:
            if (step > 0 && scope.gain + 1 < kScopeGains) ++scope.gain;
            else if (step < 0 && scope.gain > 0) --scope.gain;
            break;
        case 3: scope.trigger = wrap(scope.trigger, kScopeTriggers); break;
        case 4: scope.hold = scope.hold ? 0 : 1; break;
        default: return;
    }
    scopeApply();
    scopeShowParam(p);
    scopeTimer = kScopeRefreshMs; // draw at once
}

void cMasterParams::scopeDefault(uint8_t p)
{
    const modular::master::ScopeSettings d;
    switch (p)
    {
        case 0: scope.source = d.source; break;
        case 1: scope.time = d.time; break;
        case 2: scope.gain = d.gain; break;
        case 3: scope.trigger = d.trigger; break;
        case 4: scope.hold = d.hold; break;
        default: return;
    }
    scopeApply();
    scopeShowParam(p);
}

void cMasterParams::scopeCreate()
{
    auto* picture = static_cast<strTrackerSpectrum*>(modular::audio::scopeSpectrum());
    picture->init(kScopePoints, strTrackerSpectrum::PointsLimit::k600);
    picture->spectrumType = 1;
    strControlProperties prop;
    prop.x = kScopeX;
    prop.y = kScopeY;
    prop.w = kScopeW;
    prop.h = kScopeH;
    prop.data = picture;
    scopeControl = display.createControl<cSpectrum>(&prop);
    if (scopeControl >= 0)
    {
        display.setControlHide(scopeControl);
    }
}

void cMasterParams::scopeLeave()
{
    if (!scopeShown)
    {
        return;
    }
    scopeShown = false;
    scopeApply(); // the capture stops
    if (scopeControl >= 0)
    {
        display.setControlHide(scopeControl);
        display.refreshControl(scopeControl);
    }
}

void cMasterParams::showScopeScreen()
{
    using namespace modular::master;
    display.setControlHide(saturationList);
    display.setControlHide(delayPingpongEnableList);
    display.setControlHide(delaySyncEnableList);
    display.setControlHide(delaySyncRateList);
    display.setControlHide(limiterSidechainList);

    titleBar->show();
    titleBar->setTitle("Master Scope");

    static const char* const names[5] = { "Source", "Time", "Gain", "Trigger", "Run" };
    for (uint8_t i = 0; i < 5; i++)
    {
        display.setControlText(label[i], names[i]);
    }
    display.setControlText(label[4], "Hold");
    display.setControlText(label[5], " ");
    display.setControlText2(label[5], " ");
    display.setControlText(label[6], " ");
    display.setControlText2(label[6], " ");
    display.setControlText(label[7], "Back");
    display.setControlText2(label[7], " ");

    resizeToDefaultMaster();
    resizeBarControl(displayMode::masterValues);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], 1);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
        display.setControlHide(barControl[i]);
        display.refreshControl(barControl[i]);
        display.setControlHide(trackNameLabel[i]);
        display.refreshControl(trackNameLabel[i]);
        display.setControlHide(trackVolumeBar[i]);
        display.refreshControl(trackVolumeBar[i]);
    }

    for (uint8_t i = 0; i < 5; i++)
    {
        scopeShowParam(i);
    }

    frameData.placesCount = 5;
    frameData.startPlace = selectedPlaceDelay;
    for (uint8_t i = 0; i < 8; i++)
    {
        frameData.places[i] = framesPlace(i);
    }
    refreshDelayFrame();

    display.refreshControl(bgLabel);
    display.setControlValue(bgLabel, 255);

    // the picture sits on a cover of the whole bar area, like the bars it replaces
    display.setControlPosition(blankSpaceCover[0], 0, -1);
    display.setControlSize(blankSpaceCover[0], 800, -1);
    display.setControlShow(blankSpaceCover[0]);
    display.refreshControl(blankSpaceCover[0]);
    display.setControlHide(blankSpaceCover[1]);
    display.setControlHide(blankSpaceCover[2]);

    auto* picture = static_cast<strTrackerSpectrum*>(modular::audio::scopeSpectrum());
    picture->init(kScopePoints, strTrackerSpectrum::PointsLimit::k600);
    picture->spectrumType = 1;
    if (scopeControl < 0)
    {
        scopeCreate(); // normally done when the page's controls are made
    }
    if (scopeControl < 0)
    {
        return; // the display has no free control
    }
    display.setControlData(scopeControl, picture);
    display.setControlShow(scopeControl);
    display.refreshControl(scopeControl);

    scopeShown = true;
    scopeApply();
    scopeTimer = kScopeRefreshMs;

    display.synchronizeRefresh();
    lightUpPadBoard();
}

void cMasterParams::scopeUpdate()
{
    using namespace modular::master;
    if (!scopeShown || scopeControl < 0 || scope.hold || scopeTimer < kScopeRefreshMs)
    {
        return;
    }
    scopeTimer = 0;
    int8_t samples[kScopePoints];
    scopeExtract(modular::audio::scopeData(), modular::audio::kScopeSamples, modular::audio::scopeWritePos(), kScopePoints,
                 scope.trigger, scopeGainFactor(scope.gain), samples);
    auto* picture = static_cast<strTrackerSpectrum*>(modular::audio::scopeSpectrum());
    for (uint16_t i = 0; i < kScopePoints; i++)
    {
        const int v = samples[i] * kScopeAmplitude / 127; // the control draws +-54 counts over its height
        picture->upperData[i] = static_cast<int8_t>(v > 0 ? v : 0);
        picture->lowerData[i] = static_cast<int8_t>(v < 0 ? v : 0);
    }
    display.refreshControl(scopeControl);
    display.synchronizeRefresh();
}

#endif // MODULAR_INSTRUMENT
