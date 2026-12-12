#ifndef CORE_SOURCE_PERFORMANCE_PATTERN_TIMELINE_H_
#define CORE_SOURCE_PERFORMANCE_PATTERN_TIMELINE_H_

#include <stdint.h>

namespace performancePatternTimeline
{
constexpr bool isAtOrPastLastStep(uint16_t currentPosition, uint8_t lastStep)
{
    return currentPosition >= lastStep;
}

constexpr bool hasReachedPatternEnd(uint16_t nextPosition, uint8_t lastStep, bool forceBreak)
{
    return nextPosition > lastStep || forceBreak;
}

constexpr int32_t stepsRemaining(uint16_t currentPosition, uint8_t lastStep)
{
    return static_cast<int32_t>(lastStep) - static_cast<int32_t>(currentPosition);
}

constexpr bool shouldPreloadNextPattern(uint16_t currentPosition,
                                        uint8_t lastStep,
                                        int32_t lookaheadSteps)
{
    return stepsRemaining(currentPosition, lastStep) < lookaheadSteps;
}
} // namespace performancePatternTimeline

#endif // CORE_SOURCE_PERFORMANCE_PATTERN_TIMELINE_H_
