#include "ModularApp.h"

#ifdef MODULAR_INSTRUMENT

#include "ModularInput.h"
#include "Platform.h"
#include "elapsedMillis.h"

#include <cstdint>
#include <cstring>

// Defined in source/Tracker.cpp; shared display start-up (display driver + turn on).
extern void startDisplay(Platform* platform);

static ModularApp instance;
static modular::model::PatchModel patchModel;
static volatile bool modularModelReady = false;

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
