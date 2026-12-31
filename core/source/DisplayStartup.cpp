// Application-neutral display start-up, shared by the Tracker and modular applications.
// Split out of Tracker.cpp without changes to its behaviour.
#include "DisplayStartup.h"
#include "Platform.h"
#include "display.h"

void startDisplay(Platform* platform)
{
    [[maybe_unused]] bool powerButtonState = platform->getPowerButtonState();

    display.begin(platform->getDisplayDriver(), platform->getTimer(), platform->getFileSystem());
#ifdef PLATFORM_IMX
    // delay to hide white screen before driver initialize the screen
    platform->getTimer()->delay(200);
#endif

#ifdef TRACKER_MINI
    // only in release build mode (always start device immediately in debug mode)
#if !defined(DEBUG) && !defined(FORCED_AUTOSTART)
    if (platform->readForceStartUp() == false &&
        (!powerButtonState || platform->getBattery()->isEmpty()))
    {
        Battery* battery = platform->getBattery();
        display.showBatteryScreen(
          battery->isEmpty(), battery->getCharging(), battery->getLevel(), battery->getVoltage());
        platform->getTimer()->delay(100);
        display.turnOn();
        display.showBatteryScreen(
          battery->isEmpty(), battery->getCharging(), battery->getLevel(), battery->getVoltage());
        platform->getTimer()->delay(2000);
        platform->setPowerMode(false);
    }
#endif
#endif

    display.turnOn();
}
