#ifndef MODULARINPUTEVENT_H_
#define MODULARINPUTEVENT_H_

// Physical input events as the modular application sees them. Plain data, no platform or
// Tracker dependencies, so controllers built on it can be tested on the host.
#include <stdint.h>

namespace modular::input
{
enum class Source : uint8_t
{
    kButtonPush,
    kButtonRelease,
    kButtonHold, // delivered repeatedly while a button stays down
    kPadPush,
    kPadRelease,
    kPadHold,
    kPot,
};

struct Event
{
    Source source;
    uint8_t index; // button, pad or pot number
    int16_t delta; // pot movement; 0 for buttons and pads
};

// Physical button numbers as reported by the Tracker Plus platform buttons driver (the layout of
// the hardware, not of the Tracker application). Used by the patcher's input mapping.
namespace key
{
constexpr uint8_t kPlay = 23;
constexpr uint8_t kCopy = 24;
constexpr uint8_t kInsert = 25;
constexpr uint8_t kUp = 26;
constexpr uint8_t kDelete = 27;
constexpr uint8_t kRec = 28;
constexpr uint8_t kShift = 29;
constexpr uint8_t kLeft = 30;
constexpr uint8_t kDown = 31;
constexpr uint8_t kRight = 32;
} // namespace key
} // namespace modular::input

#endif /* MODULARINPUTEVENT_H_ */
