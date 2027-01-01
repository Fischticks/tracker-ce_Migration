#ifndef MODULAR_SEQ_PATTERNTIMING_H_
#define MODULAR_SEQ_PATTERNTIMING_H_

// Timing core of the modular pattern sequencer layer (Pattern_Sequencer_Layer_Plan.md, Proposed design).
// Pure logic with no platform dependencies so it can be host-tested and later run inside the audio engine.
//
//   Tick        one micro-step: 192 per beat, 48 per default row (a 16th note).
//   Track       own length, scale, direction and its own row durations (Speed FX). Its position is a pure
//               function of its phase, so any track can be placed anywhere in its loop at any time.
//   Master      a master length (steps) and a scale give the pattern period. At the boundary a queued
//               pattern starts, or the same pattern restarts. Tracks longer than the period are cut.
//   Switching   queue() waits for the boundary; switchInstant() keeps the master position.
//
// Nothing is allocated. The timing tables are RAM only and are derived from the pattern.
#ifdef MODULAR_INSTRUMENT

#include <stdint.h>

namespace modular::seq
{
constexpr uint16_t kMaxRows = 256;
constexpr uint8_t kMaxTracks = 16;
constexpr uint32_t kTicksPerBeat = 192;
constexpr uint32_t kTicksPerRow = 48; // default row duration: a 16th note
constexpr uint16_t kMaxMasterLength = 1024;

// Scale (master and per track): 1/4, 1/3, 1/2, 2/3, 3/4, 1, 3/2, 2, 3. A scale of m plays m times faster.
struct Ratio
{
    uint8_t num;
    uint8_t den;
};
constexpr uint8_t kScaleCount = 9;
constexpr uint8_t kScaleUnity = 5;
extern const Ratio kScales[kScaleCount];

enum class Direction : uint8_t
{
    kForward,
    kReverse,
    kPingPong, // 0..n-1 then n-2..1, so the end rows are played once per cycle
};

struct TrackConfig
{
    uint16_t length = 32; // rows, 1..kMaxRows
    uint8_t scale = kScaleUnity;
    Direction direction = Direction::kForward;
};

struct PatternConfig
{
    uint8_t tracks = 8; // tracks in use, 1..kMaxTracks (work is only done for these)
    uint16_t masterLength = 32; // master steps, 1..kMaxMasterLength; 0 = infinite (no boundary)
    uint8_t masterScale = kScaleUnity;
    TrackConfig track[kMaxTracks];
};

// Row starts of one track: start[r] is the tick at which row r begins when played forwards. start[length] is
// the loop length of a forward pass. Row durations are never below one tick.
struct TrackTable
{
    uint32_t start[kMaxRows + 1];
    uint16_t length;
    uint8_t scale;
    Direction direction;
    uint32_t cycle; // ticks in one full cycle of the track, including the way back for ping-pong
    uint8_t swing[kMaxRows]; // swing per row in percent of the row's duration (from the Swing FX; 0 = none)

    uint32_t duration(uint16_t row) const { return start[row + 1] - start[row]; }
};

// speedFx: one entry per row, -1 = no Speed FX on the row, 0 = back to the default, 1..255 = micro-steps per row.
// A Speed FX applies to its row and the rows after it until the next one; every loop starts at the default.
// swingFx: the same convention for Swing (0..100 percent); 0 switches it off. Either array may be nullptr.
void buildTrackTable(TrackTable& out, const TrackConfig& cfg, const int16_t* speedFx, const int16_t* swingFx = nullptr);

// Ticks in one master step for a scale index; master period in ticks for a configuration (0 = infinite).
uint32_t masterStepTicks(uint8_t scale);
uint32_t masterPeriod(const PatternConfig& cfg);

// A pattern's configuration with its timing tables.
struct Bank
{
    PatternConfig cfg;
    TrackTable table[kMaxTracks];
    // speedFx[t] / swingFx[t] may be nullptr (no such FX on the track); the arrays themselves may be nullptr.
    void build(const PatternConfig& config, const int16_t* const* speedFx, const int16_t* const* swingFx = nullptr);
};

// Position of one track while playing.
struct TrackPlayer
{
    uint16_t row = 0;
    uint32_t tickInRow = 0;
    uint32_t rowLength = 1;
    int8_t dir = 1; // ping-pong: +1 going forwards, -1 coming back

    void startOfCycle(const TrackTable& t);
    void setPhase(const TrackTable& t, uint32_t phase); // phase in [0, t.cycle)
    bool advance(const TrackTable& t);                  // one tick; true when a new row begins
};

class Transport
{
  public:
    // Begin playing a pattern at its start; the first tick() reports the rows that begin at phase 0.
    void start(const Bank* bank);
    void stop() { active_ = nullptr; }
    bool running() const { return active_ != nullptr; }

    // Queue a pattern to start at the next master boundary (nullptr cancels). The bank must stay valid.
    void queue(const Bank* bank) { queued_ = bank; }
    // Switch now. The master position is kept (mod the new period) and each track continues from the row that
    // position maps to. No row begins at the switch itself.
    void switchInstant(const Bank* bank);

    // Advance one tick. Returns the mask of tracks that begin a new row at the new tick position.
    // boundary() reports whether this tick was a master boundary (the pattern restarted or changed).
    uint16_t tick();
    bool boundary() const { return boundary_; }

    const Bank* active() const { return active_; }
    const TrackPlayer& player(uint8_t track) const { return player_[track]; }
    uint32_t masterPhase() const { return phase_; }
    uint32_t loopCount(uint8_t track) const { return loops_[track]; } // completed cycles since the pattern began

  private:
    uint16_t beginPattern(const Bank* bank);
    const Bank* active_ = nullptr;
    const Bank* queued_ = nullptr;
    TrackPlayer player_[kMaxTracks];
    uint32_t loops_[kMaxTracks] = {};
    uint32_t phase_ = 0;
    uint32_t period_ = 0;
    bool fresh_ = false;
    bool boundary_ = false;
};
} // namespace modular::seq

#endif
#endif
