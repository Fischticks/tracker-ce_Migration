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

    // Hand over a rebuilt pattern from the main thread. It is applied at the start of the next block: an instant
    // switch to a different pattern (ends the notes), or a hot swap of an edited one (notes go on). Returns false if the
    // previous request has not been taken yet; the caller must not touch the data of a pending or active request.
    bool request(const PatternData* pattern, const Bank* bank, bool instant)
    {
        return request(pattern, bank, instant ? Switch::kInstant : Switch::kHotSwap);
    }
    // kQueued: the pattern starts at the next master boundary and the current one plays to its end (song mode).
    // Both buffers stay in use until boundaryCount() has moved on. Not playing: applied at once.
    enum class Switch : uint8_t { kHotSwap, kInstant, kQueued, kCancelQueue };
    bool request(const PatternData* pattern, const Bank* bank, Switch how)
    {
        if (pending_ != 0) return false;
        reqPattern_ = pattern;
        reqBank_ = bank;
        reqSwitch_ = how;
        __atomic_store_n(&pending_, static_cast<uint8_t>(1), __ATOMIC_RELEASE);
        return true;
    }
    // Number of master boundaries that passed while playing (the start of the pattern is not counted). Read by the
    // main loop to follow the song.
    // One pass only: at the first master boundary the pattern stops instead of starting over (play selection once).
    // The host does not start again until `playing` has gone false.
    void setOneShot(bool on) { __atomic_store_n(&oneShot_, static_cast<uint8_t>(on ? 1 : 0), __ATOMIC_RELEASE); }
    uint32_t boundaryCount() const { return __atomic_load_n(&boundaries_, __ATOMIC_ACQUIRE); }
    bool requestPending() const { return pending_ != 0; }
    const PatternData* activePattern() const { return pattern_; }

    // Advance by one audio block. `playing` follows the transport; the pattern starts on a rising edge and all
    // notes are ended on a falling edge. Returns the number of events written to `out` (at most `max`).
    uint16_t runBlock(float bpm, bool playing, uint32_t frames, float sampleRate, PatternEvent* out, uint16_t max);

    bool running() const { return running_; }
    // Row a track is on (for the editor's playhead); valid while running().
    uint16_t playheadRow(uint8_t track) const { return seq_.transport().player(track).row; }
    // Position inside the row as the Tracker's micro-step, 1..48 (for live recording).
    uint8_t playheadMicroStep(uint8_t track) const
    {
        const TrackPlayer& p = seq_.transport().player(track);
        const uint32_t len = p.rowLength > 0 ? p.rowLength : 1;
        const uint32_t pos = p.tickInRow < len ? p.tickInRow : len - 1;
        return static_cast<uint8_t>(1 + (pos * kTicksPerRow) / len);
    }
    Sequencer& sequencer() { return seq_; }

  private:
    Sequencer seq_;
    const PatternData* pattern_ = nullptr;
    const Bank* bank_ = nullptr;
    bool running_ = false;
    uint64_t phase_ = 0; // samples until the next tick, in 1/65536 sample units
    volatile uint8_t pending_ = 0;
    const PatternData* reqPattern_ = nullptr;
    const Bank* reqBank_ = nullptr;
    Switch reqSwitch_ = Switch::kHotSwap;
    const PatternData* queuedPattern_ = nullptr; // a kQueued request waiting for its boundary
    const Bank* queuedBank_ = nullptr;
    volatile uint32_t boundaries_ = 0;
    bool startTick_ = false;
    volatile uint8_t oneShot_ = 0;
    bool oneShotDone_ = false;
};
} // namespace modular::seq

#endif
#endif
