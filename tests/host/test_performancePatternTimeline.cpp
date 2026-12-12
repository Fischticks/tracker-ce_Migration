// Host tests for the actual-pattern timeline arithmetic used by mtSequencer.cpp.
// Build: g++ -std=c++17 -Wall -Wextra -Icore/source tests/host/test_performancePatternTimeline.cpp -o /tmp/test_performancePatternTimeline && /tmp/test_performancePatternTimeline
#include "performancePatternTimeline.h"

#include <cstdio>

using namespace performancePatternTimeline;

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                                  \
    do                                                                                    \
    {                                                                                     \
        checks++;                                                                         \
        if (!(condition))                                                                 \
        {                                                                                 \
            failures++;                                                                   \
            std::printf("FAIL %s:%d  %s\\n", __FILE__, __LINE__, #condition);             \
        }                                                                                 \
    } while (0)

int main()
{
    // A 64-step actual pattern has last-step index 63.
    CHECK(!isAtOrPastLastStep(0, 63));
    CHECK(!isAtOrPastLastStep(62, 63));
    CHECK(isAtOrPastLastStep(63, 63));
    CHECK(isAtOrPastLastStep(64, 63));

    // A local Performance Pattern Length of 16 may wrap at 15, 31, and 47.
    // Those local cycles are not the actual pattern/Song boundary.
    const uint16_t localCycleWraps[] = { 15, 31, 47 };
    for (uint16_t position : localCycleWraps)
    {
        CHECK(!hasReachedPatternEnd(position + 1, 63, false));
        CHECK(!isAtOrPastLastStep(position, 63));
    }
    CHECK(hasReachedPatternEnd(64, 63, false));

    // Pattern Break is a forced boundary regardless of actual pattern position.
    CHECK(hasReachedPatternEnd(1, 63, true));
    CHECK(hasReachedPatternEnd(63, 63, true));
    CHECK(hasReachedPatternEnd(64, 63, true));

    // Playback can begin at an offset; the counter remains tied to the actual pattern.
    CHECK(stepsRemaining(32, 63) == 31);
    CHECK(!shouldPreloadNextPattern(32, 63, 2));
    CHECK(shouldPreloadNextPattern(62, 63, 2));
    CHECK(shouldPreloadNextPattern(63, 63, 2));
    CHECK(!shouldPreloadNextPattern(61, 63, 2));
    CHECK(shouldPreloadNextPattern(61, 63, 3));

    // The maximum supported 128-step pattern uses last-step index 127.
    CHECK(!hasReachedPatternEnd(127, 127, false));
    CHECK(hasReachedPatternEnd(128, 127, false));
    CHECK(isAtOrPastLastStep(127, 127));
    CHECK(stepsRemaining(126, 127) == 1);

    // An already-past-end counter must not underflow the remaining-step calculation.
    CHECK(stepsRemaining(128, 63) == -65);
    CHECK(shouldPreloadNextPattern(128, 63, 1));

    std::printf("%d checks, %d failures\\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
