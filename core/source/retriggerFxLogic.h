#ifndef RETRIGGER_FX_LOGIC_H
#define RETRIGGER_FX_LOGIC_H

#include <stdint.h>

namespace retriggerFxLogic
{
enum Mode : uint8_t
{
    Normal = 0,
    Rising = 1,
    Falling = 2
};

static constexpr uint8_t kVelocityIncrement = 8;

inline bool decode(uint8_t encodedValue, uint8_t& mode, uint8_t& interval)
{
    if (encodedValue < 0x01 || encodedValue > 0xC0)
        return false;

    if (encodedValue > 0x80)
    {
        mode = Falling;
        interval = encodedValue - 0x80;
    }
    else if (encodedValue > 0x40)
    {
        mode = Rising;
        interval = encodedValue - 0x40;
    }
    else
    {
        mode = Normal;
        interval = encodedValue;
    }

    return interval >= 0x01 && interval <= 0x40;
}

inline uint16_t intervalToUSteps(uint8_t decodedInterval)
{
    return static_cast<uint16_t>(decodedInterval) * 3U;
}

inline uint8_t volumeForEvent(uint8_t baseVolume, uint8_t mode, uint16_t eventCount)
{
    if (mode == Normal)
        return baseVolume;

    const int delta = static_cast<int>(kVelocityIncrement) * eventCount;
    const int value = mode == Rising
                        ? static_cast<int>(baseVolume) + delta
                        : static_cast<int>(baseVolume) - delta;
    return static_cast<uint8_t>(value < 0 ? 0 : (value > 100 ? 100 : value));
}
} // namespace retriggerFxLogic

#endif // RETRIGGER_FX_LOGIC_H
