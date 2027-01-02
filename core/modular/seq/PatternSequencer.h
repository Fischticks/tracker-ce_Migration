#ifndef MODULAR_SEQ_PATTERNSEQUENCER_H_
#define MODULAR_SEQ_PATTERNSEQUENCER_H_

// Pattern data and the event layer on top of the timing core (Pattern_Sequencer_Layer_Plan.md, Proposed design).
// Pure logic, host-tested. Turns the row starts of the Transport into note events for the 48 instrument slots.
//
// Implemented here: note on / off, velocity, micromove (a delay, as a fraction of the row), Gate length (a
// fraction of the row), Swing (per track, percent of the row), Speed (feeds the timing tables) and Chance
// (probability). The other FX in FxType are reserved and are ignored for now.
#ifdef MODULAR_INSTRUMENT

#include "PatternTiming.h"

namespace modular::seq
{
constexpr uint8_t kSlots = 48;
constexpr uint8_t kNoteEmpty = 0xFF;
constexpr uint8_t kNoteOff = 0xFE; // ends the track's sounding note
constexpr uint8_t kVelocityDefault = 0xFF;
constexpr uint8_t kDefaultVelocity = 100; // MIDI scale, used for kVelocityDefault
constexpr uint8_t kSlotNone = 0xFF;
constexpr uint8_t kFxSlots = 2;

// FX types. The kept and adapted FX of the plan; only some are implemented (see the header comment).
enum class FxType : uint8_t
{
    kNone = 0,
    kOff,         // cancels the sticky FX of the track (reserved)
    kRoll,        // reserved
    kChance,      // value 0..100: probability in percent; 101: same outcome as the last Chance on the track;
                  // 102: the opposite; 103..138: Play x / Skip y (x,y 1..6, idx = (x-1)*6 + (y-1));
                  // 139..174: Skip x / Play y. Cycles count this step's own passes (see the note in Sequencer).
    kRandomNote,  // reserved
    kRandomVelocity, // reserved
    kRandomValue, // reserved
    kRandomSlot,  // reserved
    kControlA, kControlB, kControlC, kControlD, kControlE, kControlF, // reserved: Pattern Control lanes
    kChord,       // reserved
    kTempo,       // reserved
    kSwing,       // value 0..100: percent of the row the odd rows are delayed by; sticky for the track
    kGlide,       // reserved
    kGate,        // value 1..255: gate length in 1/64 of the row (64 = the whole row); 0 = until replaced
    kArp,         // reserved
    kSlideUp,     // reserved
    kSlideDown,   // reserved
    kFinePitch,   // reserved
    kSpeed,       // value 1..255: micro-steps per row from this row on; 0 = default (48); sticky for the track
    kCount
};

struct Fx
{
    uint8_t type = static_cast<uint8_t>(FxType::kNone);
    uint8_t value = 0;
};

struct Step
{
    uint8_t note = kNoteEmpty; // MIDI note 0..127, kNoteOff or kNoteEmpty
    uint8_t slot = kSlotNone;  // instrument slot 0..47
    uint8_t velocity = kVelocityDefault;
    uint8_t micro = 0; // micromove: delay of the note in 1/128 of the row (0 = none)
    Fx fx[kFxSlots];
};

struct PatternData
{
    PatternConfig cfg;
    uint16_t bpm = 0; // Pattern BPM; 0 = use the project tempo
    Step step[kMaxTracks][kMaxRows];
};

// Extract the sticky FX rows of a pattern and build its timing bank.
void buildBank(const PatternData& pattern, Bank& bank);

enum class EventType : uint8_t
{
    kNoteOn,
    kNoteOff,
};

struct Event
{
    EventType type;
    uint8_t track;
    uint8_t slot;
    uint8_t note;
    uint8_t velocity; // kNoteOn only, 1..127
};

// Chance counting: a Play x / Skip y condition counts the encounters of its own step, one per pass over the
// step whether it played or not (a step visited twice per cycle by a ping-pong track counts twice). The count
// is derived from the track's loop counter, so tracks of different lengths each count their own passes, a
// master boundary or pattern change starts the count again, and an instant switch continues it as if the pattern
// had been playing since the last boundary. No per-step memory is used.
class Sequencer
{
  public:
    static constexpr uint16_t kMaxEvents = 64; // per tick

    // The pattern data must stay valid while it is playing. `bank` is the timing built from it.
    void start(const PatternData* pattern, const Bank* bank);
    void stop();
    void queue(const PatternData* pattern, const Bank* bank);
    void cancelQueue(); // the queued pattern is dropped; the current one keeps looping
    void switchInstant(const PatternData* pattern, const Bank* bank);
    // Replace the data of the pattern being played (an edit) without ending notes: the position on the master grid
    // is kept and each track continues from the row that position maps to.
    void hotSwap(const PatternData* pattern, const Bank* bank);

    // One tick. Fills `out` (at most kMaxEvents) and returns the number of events.
    uint16_t tick(Event* out);

    const Transport& transport() const { return transport_; }
    void seed(uint32_t s) { rng_ = s != 0 ? s : 1u; }

  private:
    struct Voice
    {
        bool sounding = false;
        uint8_t slot = 0;
        uint8_t note = 0;
        int32_t gate = -1; // ticks left, -1 = until replaced
        bool pending = false;
        uint32_t delay = 0;
        uint8_t pSlot = 0, pNote = 0, pVelocity = 0;
        int32_t pGate = -1;
    };
    uint16_t startNote(Voice& v, uint8_t track, Event* out, uint16_t n);
    uint16_t allOff(Event* out, uint16_t n);
    bool chancePasses(uint8_t track, uint8_t value, uint32_t encounter);

    Transport transport_;
    const PatternData* pattern_ = nullptr;
    const Bank* bank_ = nullptr;
    const Bank* seenBank_ = nullptr;
    const PatternData* queuedPattern_ = nullptr;
    const Bank* queuedBank_ = nullptr;
    Voice voice_[kMaxTracks];
    bool lastChance_[kMaxTracks] = { true, true, true, true, true, true, true, true,
                                     true, true, true, true, true, true, true, true };
    uint32_t rng_ = 0x2545F491u;
    bool clearRequested_ = false;
};
} // namespace modular::seq

#endif
#endif
