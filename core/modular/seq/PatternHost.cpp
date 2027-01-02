#include "PatternHost.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::seq
{
uint16_t PatternHost::runBlock(float bpm, bool playing, uint32_t frames, float sampleRate, PatternEvent* out, uint16_t max)
{
    uint16_t n = 0;
    Event e[Sequencer::kMaxEvents];
    auto emit = [&](uint16_t count, uint16_t offset) {
        for (uint16_t k = 0; k < count && n < max; ++k)
        {
            out[n++] = PatternEvent{ offset, static_cast<uint8_t>(e[k].type == EventType::kNoteOn ? 1 : 0), e[k].track,
                                     e[k].slot, e[k].note, e[k].velocity };
        }
    };
    if (__atomic_load_n(&pending_, __ATOMIC_ACQUIRE) != 0)
    {
        if (reqSwitch_ == Switch::kCancelQueue)
        {
            if (running_)
            {
                seq_.cancelQueue();
            }
            queuedPattern_ = nullptr;
            queuedBank_ = nullptr;
        }
        else if (running_ && pattern_ != nullptr && reqSwitch_ == Switch::kQueued)
        {
            seq_.queue(reqPattern_, reqBank_); // pattern_ / bank_ change at the boundary
            queuedPattern_ = reqPattern_;
            queuedBank_ = reqBank_;
        }
        else
        {
            if (running_ && pattern_ != nullptr)
            {
                if (reqSwitch_ == Switch::kInstant) seq_.switchInstant(reqPattern_, reqBank_);
                else seq_.hotSwap(reqPattern_, reqBank_);
            }
            pattern_ = reqPattern_;
            bank_ = reqBank_;
            queuedPattern_ = nullptr;
            queuedBank_ = nullptr;
        }
        __atomic_store_n(&pending_, static_cast<uint8_t>(0), __ATOMIC_RELEASE);
    }
    if (pattern_ == nullptr || bank_ == nullptr)
    {
        return 0;
    }
    if (!playing)
    {
        oneShotDone_ = false;
    }
    if (playing && !running_ && !oneShotDone_)
    {
        running_ = true;
        startTick_ = true;
        queuedPattern_ = nullptr;
        queuedBank_ = nullptr;
        seq_.start(pattern_, bank_);
        phase_ = 0; // the first tick (the pattern's first row) is at the first sample
    }
    else if (!playing && running_)
    {
        running_ = false;
        queuedPattern_ = nullptr;
        queuedBank_ = nullptr;
        seq_.stop();
        emit(seq_.tick(e), 0); // the note-offs
        return n;
    }
    if (!running_)
    {
        return 0;
    }
    if (bpm < 10.0f) bpm = 10.0f;
    if (bpm > 999.0f) bpm = 999.0f;
    // samples per tick = sampleRate * 60 / (bpm * 192), in 1/65536 sample units
    const uint64_t perTick = static_cast<uint64_t>(sampleRate * 60.0f * 65536.0f / (bpm * static_cast<float>(kTicksPerBeat)));
    const uint64_t end = static_cast<uint64_t>(frames) << 16;
    while (phase_ < end)
    {
        const uint16_t produced = seq_.tick(e);
        if (seq_.transport().boundary() && !startTick_ && __atomic_load_n(&oneShot_, __ATOMIC_ACQUIRE) != 0)
        {
            // One pass is done: count the boundary, end the sounding notes and stay stopped (the events of the new
            // pass, produced by this tick, are dropped).
            __atomic_store_n(&boundaries_, boundaries_ + 1, __ATOMIC_RELEASE);
            running_ = false;
            oneShotDone_ = true;
            queuedPattern_ = nullptr;
            queuedBank_ = nullptr;
            seq_.stop();
            emit(seq_.tick(e), static_cast<uint16_t>(phase_ >> 16));
            phase_ = 0;
            return n;
        }
        emit(produced, static_cast<uint16_t>(phase_ >> 16));
        if (seq_.transport().boundary())
        {
            if (startTick_)
            {
                startTick_ = false; // the pattern's own start is not a boundary of a running pattern
            }
            else
            {
                if (queuedPattern_ != nullptr)
                {
                    pattern_ = queuedPattern_;
                    bank_ = queuedBank_;
                    queuedPattern_ = nullptr;
                    queuedBank_ = nullptr;
                }
                __atomic_store_n(&boundaries_, boundaries_ + 1, __ATOMIC_RELEASE);
            }
        }
        phase_ += perTick > 0 ? perTick : 1;
    }
    phase_ -= end;
    return n;
}
} // namespace modular::seq

#endif
