#ifndef POWERBUTTONHOLD_H_
#define POWERBUTTONHOLD_H_

// Hold-to-power-off logic for the modular application (pure logic, host-testable).
//
// Mirrors the essential hardware behaviour of the Tracker application without its UI: pressing the
// power button starts a hold timer, releasing it before the hold time cancels, and holding it for
// the full time requests power-off. The Tracker application uses the same 1500 ms
// (TURN_OFF_TIME in mtSleep.h) and, while holding, shows a shutdown screen and saves the project;
// the modular application has neither yet. When modular project persistence exists, saving
// belongs between "hold completed" and the power-off call.
#include <stdint.h>

namespace modular
{
class PowerButtonHold
{
  public:
    static constexpr uint32_t kHoldTimeMs = 1500;

    // value: 1 = pressed, 0 = released (as delivered by the platform power-button callback).
    void onButtonChange(int value, uint32_t nowMs)
    {
        if (value != 0)
        {
            held = true;
            pressedAtMs = nowMs;
        }
        else
        {
            held = false;
        }
    }

    // True once the button has been held for kHoldTimeMs. Stays true while held.
    bool powerOffRequested(uint32_t nowMs) const
    {
        return held && static_cast<uint32_t>(nowMs - pressedAtMs) >= kHoldTimeMs;
    }

    bool isHeld() const { return held; }

  private:
    bool held = false;
    uint32_t pressedAtMs = 0;
};
} // namespace modular

#endif /* POWERBUTTONHOLD_H_ */
