#ifndef MODULAR_SEQ_PATTERNHOST_H_
#define MODULAR_SEQ_PATTERNHOST_H_

// Runs the pattern sequencer against the audio block clock: converts tempo into ticks per sample, steps the
// sequencer once per tick and stamps each event with its sample offset in the block. Pure logic (host-tested).
#ifdef MODULAR_INSTRUMENT

#include "PatternEvent.h"
#include "PatternSequencer.h"

namespace modular::seq
{
class PatternHost
{
  public:
    // The pattern and its bank must stay valid while playing.
    void setPattern(const PatternData* pattern, const Bank* bank)
    {
        pattern_ = pattern;
        bank_ = bank;
    }

    // Advance by one audio block. `playing` follows the transport; the pattern starts on a rising edge and all
    // notes are ended on a falling edge. Returns the number of events written to `out` (at most `max`).
    uint16_t runBlock(float bpm, bool playing, uint32_t frames, float sampleRate, PatternEvent* out, uint16_t max);

    bool running() const { return running_; }
    Sequencer& sequencer() { return seq_; }

  private:
    Sequencer seq_;
    const PatternData* pattern_ = nullptr;
    const Bank* bank_ = nullptr;
    bool running_ = false;
    uint64_t phase_ = 0; // samples until the next tick, in 1/65536 sample units
};
} // namespace modular::seq

#endif
#endif
