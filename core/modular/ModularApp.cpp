#include "ModularApp.h"

#ifdef MODULAR_INSTRUMENT

#include "DisplayStartup.h"
#include "ModularInput.h"
#include "Platform.h"
#include "PlatformServices.h"
#include "PowerButtonHold.h"
#include "ui/FirmwareCanvas.h"
#include "ui/PatcherController.h"
#include "ui/PatcherView.h"
#include "elapsedMillis.h"

#include <cstdint>
#include <cstring>


static ModularApp instance;
static modular::model::PatchModel patchModel;
static volatile bool modularModelReady = false;
static modular::ui::PatcherController patcher(patchModel);
static modular::ui::FirmwareCanvas canvas;
static bool patcherDirty = true; // first frame is drawn on the first update
static modular::PowerButtonHold powerButton;
static bool powerOffIssued = false;

// Platform power-button callback. Registered in init(); the platform calls it from its main-loop
// hardware update (read from PowerControl, not verified at runtime).
static void modularPowerButtonChange(int value)
{
    Platform* platform = platform_services::platform();
    if (platform != nullptr)
    {
        powerButton.onButtonChange(value, platform->getTimer()->millis());
    }
}

modular::model::PatchModel& ModularApp::getPatch()
{
    return patchModel;
}

ModularApp* ModularApp::getInstance()
{
    return &instance;
}

Platform* ModularApp::getPlatform()
{
    return platform;
}

InputHandlers ModularApp::getInputHandlers()
{
    return modular::input::handlers();
}

void (*ModularApp::getStartDisplayFunc())(Platform*)
{
    return startDisplay;
}

void ModularApp::init(Platform* platform)
{
    this->platform = platform;
    platform_services::init(platform);

    // The platform calls this callback on every power-button change. Registering it explicitly
    // means a button press can never reach an unset handler.
    platform->setPowerButtonCallback(modularPowerButtonChange);

    Timer* timer = platform->getTimer();
    elapsedMicros::init(timer);
    elapsedMillis::init(timer);
    elapsedMicrosAudio::init(timer);
    elapsedMillisAudio::init(timer);

    // The patch model starts empty (all-zero .bss image). Checking it here keeps the model linked
    // into the image so its real memory cost shows up in the linker report.
    modularModelReady = patchModel.checkInvariants();
}

void ModularApp::update()
{
    // Physical input -> patcher; redraw only when something visible changed.
    modular::input::Event event;
    while (modular::input::pop(&event))
    {
        patcherDirty |= patcher.handle(event);
    }
    if (patcherDirty)
    {
        patcherDirty = false;
        modular::ui::drawPatcher(patcher, canvas);
    }

    if (platform != nullptr && !powerOffIssued &&
        powerButton.powerOffRequested(platform->getTimer()->millis()))
    {
        powerOffIssued = true;
        // Same hardware power-off the Tracker application reaches after its shutdown sequence.
        // No project is saved because the modular application has no persistence yet.
        platform->setPowerMode(false);
    }
}

void ModularApp::updateAudioBuffers(void* left, void* right, int length)
{
    // Output buffers are mono int16 blocks, one per channel (see AudioOutputStream::update).
    const size_t bytes = static_cast<size_t>(length) * sizeof(int16_t);
    if (left != nullptr)
    {
        memset(left, 0, bytes);
    }
    if (right != nullptr)
    {
        memset(right, 0, bytes);
    }
}

void ModularApp::updateInputAudioBuffers(void* dataI2s, void* dataUsb, int length)
{
    (void)dataI2s;
    (void)dataUsb;
    (void)length;
}

#endif // MODULAR_INSTRUMENT
