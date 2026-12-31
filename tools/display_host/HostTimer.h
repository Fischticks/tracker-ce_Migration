#ifndef HOSTTIMER_H_
#define HOSTTIMER_H_
#include "Platform.h"

// Manually advanced clock so that harness runs are deterministic.
class HostTimer : public Timer
{
  public:
    uint32_t millis() override { return nowUs / 1000; }
    uint32_t micros() override { return nowUs; }
    void delay(int ms) override { nowUs += (uint32_t)ms * 1000; }
    uint32_t clockCycles() override { return nowUs * 528; }
    uint32_t clockCyclesPerUs() override { return 528; }
    void advanceMs(uint32_t ms) { nowUs += ms * 1000; }
    uint32_t nowUs = 0;
};
#endif
