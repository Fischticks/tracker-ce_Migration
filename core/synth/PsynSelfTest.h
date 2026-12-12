#pragma once
// Minimal on-device test path for .psyn plugins on the Original Tracker.
// Compiled only with ORIGINAL_PSYN=1 ORIGINAL_PSYN_SELFTEST=1 (default off).
// No UI: ~3 s after boot it logs the discovered plugins to SD and plays test
// notes through each one, logging audio CPU/RAM figures. See docs/original_psyn.md.
#include "config.h"

#if defined(FEATURE_SYNTH_ORIGINAL) && defined(PSYN_SELFTEST)
#include <cstdint>
#include <string>

class Platform;
class Synth;

class PsynSelfTest
{
  public:
    void init(Platform* platform, Synth* synth);
    // Call from the main loop; cheap when idle.
    void update();

  private:
    enum class State : uint8_t
    {
        kWaitBoot,
        kSwitchType,
        kNoteOn,
        kNoteOff,
        kDone,
    };

    void log(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    void logResources(const char* tag);

    Platform* platform_ = nullptr;
    Synth* synth_ = nullptr;
    std::string path_;
    State state_ = State::kWaitBoot;
    uint32_t nextMs_ = 0;
    int typeIdx_ = 0;
    int noteIdx_ = 0;
};
#endif
