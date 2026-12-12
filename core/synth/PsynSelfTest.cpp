#include "PsynSelfTest.h"

#if defined(FEATURE_SYNTH_ORIGINAL) && defined(PSYN_SELFTEST)
#include "Platform.h"
#include "Profiler.h"
#include "SdPaths.h"
#include "Synth.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace
{
constexpr uint32_t kBootDelayMs = 3000;
constexpr uint32_t kNoteOnMs = 900;
constexpr uint32_t kNoteOffMs = 1200;
constexpr uint32_t kSwitchSettleMs = 300;
constexpr int kPart = 0;
constexpr int kTestVoices = 4;
constexpr int kNotes[] = {48, 60, 67};
constexpr int kNoteCount = sizeof(kNotes) / sizeof(kNotes[0]);
} // namespace

void PsynSelfTest::init(Platform* platform, Synth* synth)
{
    platform_ = platform;
    synth_ = synth;
    path_ = SdPaths::synthsDir(platform->getFileSystem()) + "/psyn_selftest.log";
    nextMs_ = platform->getTimer()->millis() + kBootDelayMs;
    state_ = State::kWaitBoot;
}

void PsynSelfTest::log(const char* fmt, ...)
{
    char line[160];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof(line) - 1, fmt, args);
    va_end(args);
    if (n <= 0)
    {
        return;
    }
    n = std::min<int>(n, sizeof(line) - 2);
    line[n++] = '\n';

    FileSystem* fs = platform_->getFileSystem();
    auto [ok, handle] = fs->openFile(path_.c_str(), FileSystem::kWriteAppend);
    if (!ok)
    {
        return;
    }
    fs->writeFile(line, n, handle);
    fs->closeFile(handle);
}

void PsynSelfTest::logResources(const char* tag)
{
    Profiler::AudioProcessorUsage u{};
    Profiler::getInstance()->getAudioProcessingUsagePercent(u, true);
    log("%s: audioCPU%% last=%d avg=%d max=%d | freeRam=%u maxStack=%u",
        tag,
        u.last,
        u.average,
        u.maximum,
        (unsigned)Profiler::getInstance()->freeRamBytes(),
        (unsigned)Profiler::getInstance()->maxStackBytes());
}

void PsynSelfTest::update()
{
    if (platform_ == nullptr || state_ == State::kDone)
    {
        return;
    }
    const uint32_t now = platform_->getTimer()->millis();
    if (static_cast<int32_t>(now - nextMs_) < 0)
    {
        return;
    }

    const auto& types = synth_->getSynthTypes();

    switch (state_)
    {
    case State::kWaitBoot:
    {
        FileSystem* fs = platform_->getFileSystem();
        if (!fs->isSdCardInserted())
        {
            nextMs_ = now + 1000;
            return;
        }
        fs->remove(path_.c_str());
        log("PSYN SELFTEST (Original) start, t=%u ms", (unsigned)now);
        log("plugin types found: %d", (int)types.size());
        for (int i = 0; i < (int)types.size(); ++i)
        {
            log("  [%d] %s", i, synth_->getInstrumentTypeName(i).c_str());
        }
        logResources("boot");
        typeIdx_ = 0;
        state_ = types.empty() ? State::kDone : State::kSwitchType;
        if (types.empty())
        {
            log("no plugins: put .psyn files in %s/", SdPaths::synthsDir(fs).c_str());
            log("DONE");
        }
        nextMs_ = now;
        break;
    }
    case State::kSwitchType:
    {
        if (typeIdx_ >= (int)types.size())
        {
            logResources("end");
            log("DONE");
            state_ = State::kDone;
            return;
        }
        log("-- type %d: %s", typeIdx_, synth_->getInstrumentTypeName(typeIdx_).c_str());
        synth_->setInstrumentType(kPart, types[typeIdx_]);
        const int voices = std::min(kTestVoices, synth_->getMaxVoiceCount(kPart));
        synth_->setVoiceCount(kPart, voices);
        log("   loaded, voices=%d patch=%s", voices, synth_->getPatchName(kPart).c_str());
        logResources("   after load");
        noteIdx_ = 0;
        state_ = State::kNoteOn;
        nextMs_ = now + kSwitchSettleMs;
        break;
    }
    case State::kNoteOn:
        Profiler::getInstance()->resetMeasuringAudio();
        synth_->triggerTestNote(kPart, kNotes[noteIdx_], true);
        state_ = State::kNoteOff;
        nextMs_ = now + kNoteOnMs;
        break;
    case State::kNoteOff:
    {
        char tag[24];
        snprintf(tag, sizeof(tag), "   note %d held", kNotes[noteIdx_]);
        logResources(tag);
        synth_->triggerTestNote(kPart, kNotes[noteIdx_], false);
        ++noteIdx_;
        if (noteIdx_ >= kNoteCount)
        {
            ++typeIdx_;
            state_ = State::kSwitchType;
        }
        else
        {
            state_ = State::kNoteOn;
        }
        nextMs_ = now + kNoteOffMs;
        break;
    }
    case State::kDone:
        break;
    }
}
#endif
