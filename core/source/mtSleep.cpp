#include "mtSleep.h"
#include "FT812.h"
#include "PlatformServices.h"
#include <Audio.h>

mtSleep lowPower;

extern void interfaceEnvents(uint8_t event, void* param1, void* param2, void* param3);

void mtSleep::startPowerOffSequence()
{
    if (shutdownState == shutdownStateNone)
    {
        shutdownState = shutdownStateStart;
        shutdownTimer = 0;
    }
}

void mtSleep::stopPowerOffSequence()
{
    shutdownState = shutdownStateNone;
}

uint16_t mtSleep::getTimeLeft()
{
    return (shutdownTimer < TURN_OFF_TIME) ? TURN_OFF_TIME - shutdownTimer : 0;
}

uint8_t mtSleep::getShutdownProgress()
{
    return (shutdownTimer < TURN_OFF_TIME) ? ((TURN_OFF_TIME - shutdownTimer) * 100) / TURN_OFF_TIME
                                           : 100;
}

void mtSleep::wakeUp()
{
    shutdownState = shutdownStateNone;
    platform_services::platform()->setPowerMode(true);
}

void mtSleep::goLowPower()
{
    shutdownState = shutdownStateSleep;

    platform_services::platform()->setPowerMode(false);
}

void mtSleep::resetMCU()
{
    platform_services::platform()->resetMCU();
}
