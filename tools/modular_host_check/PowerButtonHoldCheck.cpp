// Host-only check of modular::PowerButtonHold. Not hardware validation.
#include "PowerButtonHold.h"
#include <cstdint>
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main()
{
    using modular::PowerButtonHold;
    {
        PowerButtonHold p;
        CHECK(!p.powerOffRequested(0));
        CHECK(!p.powerOffRequested(100000)); // never pressed
        p.onButtonChange(1, 1000);
        CHECK(p.isHeld());
        CHECK(!p.powerOffRequested(1000));
        CHECK(!p.powerOffRequested(2499));
        CHECK(p.powerOffRequested(2500));
        CHECK(p.powerOffRequested(9000));
        p.onButtonChange(0, 9100);
        CHECK(!p.powerOffRequested(20000)); // released
    }
    {
        PowerButtonHold p; // release before the hold time cancels
        p.onButtonChange(1, 500);
        p.onButtonChange(0, 1000);
        CHECK(!p.powerOffRequested(5000));
        p.onButtonChange(1, 6000); // a new press restarts the timer
        CHECK(!p.powerOffRequested(7000));
        CHECK(p.powerOffRequested(7500));
    }
    {
        PowerButtonHold p; // 32-bit millisecond wraparound
        p.onButtonChange(1, 0xFFFFFF00u);
        CHECK(!p.powerOffRequested(0x00000000u));
        CHECK(p.powerOffRequested(0xFFFFFF00u + 1500u));
    }
    {
        PowerButtonHold p; // release when never pressed is harmless
        p.onButtonChange(0, 10);
        CHECK(!p.isHeld());
    }
    std::printf(failures == 0 ? "PowerButtonHold: all checks passed\n" : "PowerButtonHold: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
