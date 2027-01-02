#ifndef MODULAR_AUDIO_PATCHENGINE_H_
#define MODULAR_AUDIO_PATCHENGINE_H_

// Audio engine for the modular patch: "the patch is the instrument". There is no global voice
// allocator, polyphony or Tracker-style sequencing here. Each module instance in the patch owns
// its own DSP state; connections carry audio-rate float signals between named blocks.
//
// Threading: sync() runs on the UI thread and publishes a compiled snapshot of the patch through a
// triple-buffered mailbox; render() runs on the audio thread and never blocks or allocates.
// The class itself has no firmware dependencies, so it is host-tested (tools/modular_host_check).
//
// Signal conventions (first slice, revisit with the user):
//   - every signal is a float, nominally -1..+1, at the audio sample rate
//   - unconnected inputs read 0; several connections into one input are summed, each scaled by
//     the connection strength
//   - Osc FM In is exponential: 1.0 = one octave (times the connection strength)
//   - a connection into a parameter block adds CV to the parameter's normalised position (0..1),
//     scaled by the connection strength, as on the ZOIA; strength can be negative
//   - signals used as gates or clocks are "high" above 0.5; clocks and gates made by the clock,
//     sequencer and trigger modules are 0 or 1
//   - a block hidden by an option cannot be connected, so it reads as an unconnected input
//   - connections that form a cycle are allowed; the edge that closes the cycle reads the source's
//     output from the previous block (one block of delay)
#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"
#include "../seq/PatternEvent.h"

#include <cstdint>

namespace modular::audio
{

inline constexpr uint32_t kBlockSamples = 128; // audio library block size

enum class NodeKind : uint8_t
{
    kOutput = 1,
    kOsc = 2,
    kLfo = 3,
    kSvf = 4,
    kVca = 5,
    kAdsr = 6,
    kNoise = 7,
    kEnvFollower = 8,
    kValue = 9,
    kInvert = 10,
    kClock = 11,
    kSeq = 12,
    kTrigger = 13,
    kSampleHold = 14,
    kRandom = 15,
    kTrackerClock = 16,
    kAudioIn = 17,
    kDelay = 18,
    kMixer = 19,
    kPanner = 20,
    kSlew = 21,
    kMultiply = 22,
    kCompressor = 23,
    kQuantizer = 24,
    kComparator = 25,
    kFlipFlop = 26,
    kRectify = 27,
    kCvFilter = 28,
    kMidiNotes = 29,
    kSteps = 30,
    kCvMixer = 31,
    kTapCv = 32,
    kBitCrusher = 33,
    kBalance = 34,
    kInSwitch = 35,
    kOutSwitch = 36,
    kAudInSwitch = 37,
    kAudOutSwitch = 38,
    kMidiCc = 39,
    kRingMod = 40,
    kTremolo = 41,
    kPhaser = 42,
    kChorus = 43,
    kFlanger = 44,
    kReverb = 45,
    kVibrato = 46,
    kGate = 47,
    kEnvFilter = 48,
    kFuzz = 49,
    kOverdrive = 50,
    kCabinet = 51,
    kModDelay = 52,
    kMultiFilter = 53,
    kToneControl = 54,
    kAllPass = 55,
    kStereoSpread = 56,
    kBitModulator = 57,
    kDiffuser = 58,
    kPitchShifter = 59,
    kOnset = 60,
    kPitchDetector = 61,
    kCvDelay = 62,
    kLooper = 63,
    kCvLoop = 64,
    kRhythm = 65,
    kGranular = 66,
    kMidiBend = 67,
    kMidiPressure = 68,
    kMidiCcOut = 69,
    kMidiPcOut = 70,
    kMidiNoteOut = 71,
    kMidiClockOut = 72,
    kUiButton = 73,
    kAliaser = 74,
    kSampler = 75,
    kPatternNotes = 76
};

inline constexpr uint8_t kMaxInputs = 18;  // signal inputs per module (registry input ports, in order)
inline constexpr uint8_t kMaxOutputs = 18; // signal outputs per module (registry output ports, in order)
// Output buffers come from one pool: a module takes as many as its type has output ports.
inline constexpr uint16_t kOutBuffers = 256;
inline constexpr uint8_t kMaxParams = 8;  // parameter blocks per module, in descriptor order (hidden
                                          // blocks keep their slot so indices do not depend on options)
inline constexpr uint8_t kMaxOptions = 10; // option values per module, in registry value order
inline constexpr uint8_t kNoInput = 0xFF;

// Delay lines live in a separate pool of 16-bit samples (external RAM on the device): a few fixed
// slots, each long enough for the longest Max Time option (11.8 s). A delay module owns one slot.
// The pool is cut into small units so that the short memories of the modulation effects and the
// reverb do not each take a whole delay slot: a Delay takes one aligned run of kUnitsPerDelay units,
// a Chorus, Flanger or Reverb takes one unit.
inline constexpr uint8_t kDelaySlots = 4;
inline constexpr uint32_t kDelayLength = 1u << 19; // samples per delay slot (power of two)
inline constexpr uint32_t kUnitLength = 1u << 15;  // samples per pool unit (power of two)
inline constexpr uint8_t kUnitsPerDelay = kDelayLength / kUnitLength;
inline constexpr uint8_t kPoolUnits = kDelaySlots * kUnitsPerDelay;
inline constexpr uint32_t kDelayPoolSamples = kDelaySlots * kDelayLength;

// A parameter block. As on the ZOIA the stored value is the bias: connections add CV to the
// normalised position and the sum (clamped to 0..1) is mapped back through the law.
struct Param
{
    float norm;    // bias, 0..1
    float lo;      // value at norm 0
    float span;    // linear: hi - lo; exponential: log2(hi / lo)
    uint8_t exp;   // 1 = exponential law
    uint8_t cvInput; // index of the input that drives it, or kNoInput
    uint8_t pad[2];
    float cvScale;   // normalised position moved per unit of CV (1 = the CV sweeps the whole range)
};

struct Node
{
    model::ModuleId id;
    uint16_t stateSerial; // changes when the state slot is handed to a different module
    uint8_t kind;         // NodeKind
    uint8_t stateIndex;   // index into Work::state and Work::out
    uint8_t options[kMaxOptions]; // option values in registry order
    uint32_t outMask;             // bit n set: output n has at least one connection
    uint8_t slot;                 // first pool unit of this module's memory, or 0xFF
    uint8_t constant;             // output is constant for this compile: rendered once, then skipped
    Param p[kMaxParams];  // parameter blocks in block order
};

struct Edge
{
    uint8_t src;       // node index
    uint8_t srcOutput; // output ordinal of the source
    uint8_t dst;       // node index
    uint8_t dstInput;  // input ordinal of the destination
    uint8_t delayed;   // 1 = closes a cycle, reads the previous block
    uint8_t direct;    // 1 = the only, unity-gain, undelayed edge into its input: read the source in place
    uint8_t pad[2];
    float gain;        // connection strength, -1..+1
};

struct Compiled
{
    uint16_t generation; // changes on every sync
    uint8_t nodeCount;
    uint16_t edgeCount;
    uint8_t order[model::kMaxModules]; // node indices in processing order, 0xFF terminated
    Node nodes[model::kMaxModules];
    Edge edges[model::kMaxConnections];
    // Incoming edges grouped by destination node: edgeIndex[edgeFirst[n] .. edgeFirst[n] + edgeCountOf[n])
    // are the indices into edges[] that feed node n.
    uint16_t edgeIndex[model::kMaxConnections];
    uint16_t edgeFirst[model::kMaxModules];
    uint8_t edgeCountOf[model::kMaxModules];
};

struct State
{
    uint16_t serial;
    uint16_t cfg;  // Compiled::generation at which a constant node last rendered
    uint8_t stage; // ADSR stage
    uint8_t reserved;
    float phase;
    float z1, z2; // filter integrators / follower level
    float held;   // sample & hold
    float level;  // ADSR level
    float aux;    // ADSR release step
    uint32_t rng;
    uint32_t pos;    // delay write position
    uint32_t filled; // delay samples written so far (reads beyond it are silence)
    // MIDI Notes In voices
    uint8_t vnote[8];
    uint32_t vage[8];
    uint8_t vgate;   // bit k: voice k is held
    uint8_t vretrig; // bit k: drop voice k's gate at the start of the next block
    uint8_t vrr;     // round-robin pointer
    uint32_t vseq;
    float vvel;
    float vtrig;     // samples left of the trigger pulse
    float sw[16];    // switch gains / MIDI CC value
    float fx[48];    // effect filter memories
    uint16_t fxi[32]; // effect buffer positions
    uint32_t ev[32];  // recorded trigger times (Rhythm)
};

// One MIDI note event from the Tracker's MIDI input (firmware side -> audio thread).
struct MidiEvent
{
    uint8_t channel; // 1..16
    uint8_t note;
    uint8_t velocity;
    uint8_t on;
    uint8_t kind;     // 0 = note (note, velocity, on); 1 = controller change (note = controller, velocity = value)
};
inline constexpr uint8_t kMidiRing = 64; // power of two
// kind 2 = pitch bend (note = low 7 bits, velocity = high 7 bits); kind 3 = channel pressure (velocity = value)

// One MIDI message the patch wants to send (audio thread -> main loop). kind: 0 note on, 1 note off,
// 2 controller change, 3 program change, 4 real-time (d1 = 0xF8 clock, 0xFA start, 0xFB continue,
// 0xFC stop).
struct MidiOut
{
    uint8_t kind;
    uint8_t channel; // 1..16
    uint8_t d1;
    uint8_t d2;
};
inline constexpr uint8_t kMidiOutRing = 64; // power of two
inline constexpr uint8_t kUiButtons = 8;    // UI Button modules that can be held at once

// All memory the engine uses. The firmware places one instance in external RAM; the host tests use
// the heap. begin() initialises it, so it may come from an uninitialised (noinit) section.
// A sample of the sample pool, as the Sampler module reads it. `right` is null for a mono sample.
struct SampleRef
{
    const int16_t* left;
    const int16_t* right;
    uint32_t frames;
};
// Supplied by the firmware (the pool lives in the Tracker's sample memory). Called from the audio thread
// once per block and Sampler; false = the slot holds no usable sample.
using SampleLookup = bool (*)(uint8_t slot, SampleRef* out);
void setSampleLookup(SampleLookup lookup);

// Groups of the Master page: an Output module can send to one of eight group buses instead of the master bus.
inline constexpr uint8_t kGroups = 8;

// Oscilloscope capture ring: the Master page reads it while it is shown (see PatchEngine::setScope).
inline constexpr uint16_t kScopeSamples = 2048;

// Master limiter look-ahead (samples): the signal is delayed by this much while the gain is found.
inline constexpr uint8_t kLimiterLookahead = 32;

inline constexpr uint8_t kLoopRestores = 16;
struct LoopRestore
{
    volatile model::ModuleId id; // 0 = free
    volatile uint8_t phase;      // 1 hold, 2 apply
    volatile uint32_t filled;    // stored samples
};

struct Work
{
    Compiled config[3];
    State state[model::kMaxModules];
    float outPool[kOutBuffers][kBlockSamples];
    float outScratch[kBlockSamples]; // target of outputs a module does not have
    uint16_t outBase[model::kMaxModules];  // first pool buffer of each state slot
    uint8_t outCount[model::kMaxModules];  // buffers held by each state slot (0 = none)
    uint8_t outUsed[kOutBuffers];          // 1 = taken
    float in[kMaxInputs][kBlockSamples];
    // mailbox (see class comment)
    volatile uint8_t published;
    volatile uint8_t inUse;
    volatile uint8_t hasPublished;
    uint8_t reserved;
    uint16_t stateOwnerSerial[model::kMaxModules];
    model::ModuleId stateOwner[model::kMaxModules];
    volatile uint32_t blocksRendered;
    // Inputs the firmware feeds before each block.
    float audioIn[2][kBlockSamples];
    volatile float extBpm;         // the Tracker's current tempo (its own BPM or measured MIDI clock)
    volatile uint8_t extRunning;   // the Tracker transport is playing
    volatile uint32_t extPulses;   // MIDI clock pulses received so far (24 per quarter note)
    volatile uint8_t extStartSerial; // changes whenever a MIDI Start / Continue arrives
    MidiEvent midiRing[kMidiRing];
    volatile uint8_t midiHead, midiTail;
    MidiOut midiOutRing[kMidiOutRing];
    volatile uint8_t midiOutHead, midiOutTail;
    volatile model::ModuleId uiHeld[kUiButtons]; // ids of the UI Buttons being held (0 = free)
    model::ModuleId delayOwner[kPoolUnits];
    // Looper contents loaded from a project: the firmware copies the audio into the module's pool memory and then
    // asks the audio side to make it the module's loop (phase 1: keep the memory as it is, 2: adopt it).
    LoopRestore loopRestore[kLoopRestores];
    // Group buses (plain data: the firmware sets the gains, the audio side publishes the levels).
    float group[kGroups][2][kBlockSamples];
    volatile float groupGain[kGroups];  // linear gain of each group (0 = muted)
    float groupGainNow[kGroups];        // the gain applied at the end of the last block (for the ramp)
    volatile float groupLevel[kGroups]; // RMS of the group's signal (after its gain), last block
    volatile uint8_t groupUsed;         // bit g: an Output module sends to group g in the published patch
    // Master compressor (the first effect of the master chain) and the oscilloscope tap, both set by the Master page.
    volatile float mcThresholdDb, mcRatio, mcAttackMs, mcReleaseMs, mcMakeup, mcMix; // mcMix 0 = off (no work at all)
    // Master saturation and limiter (after the compressor): set by the Master page from the project's values.
    volatile float limThreshold;        // linear ceiling (>= 1 = the limiter is off)
    volatile float limAttack, limRelease; // gain smoothing per sample (see the Master page)
    volatile float limGain;             // average limiter gain of the last block (1 = no reduction)
    volatile uint8_t satType;           // 0 hard clip (no shaping), 1 soft clip, 2 saturate, 3 overdrive, 4 drive+
    uint8_t limPos;
    float limDelay[2][kLimiterLookahead];
    volatile uint8_t scopeOn;           // 1 while the oscilloscope is shown: the audio side captures, otherwise it does not
    volatile uint8_t scopeSource;       // 0 = left, 1 = right, 2 = left + right
    volatile uint8_t scopeDecimate;     // one captured point per this many samples (1..64)
    volatile uint16_t scopeWrite;       // next write position in scope[]
    int8_t scope[kScopeSamples];        // captured master output (-127..127), a ring
};

// Output calibration: a module signal of +-1 leaves the Output module at 0 dB gain as this
// fraction of full scale (-20 dB), so that patches are usable at the default gain and the
// Output's +20 dB gain reaches full scale.
inline constexpr float kOutputCalibration = 0.1f;

class PatchEngine
{
  public:
    // `work` must stay valid for the lifetime of the engine.
    // `delayPool` (optional) holds kDelayPoolSamples 16-bit samples for the Delay modules; without it
    // Delay modules are silent.
    void begin(Work* work, float sampleRate, int16_t* delayPool = nullptr);
    // Firmware, before each render(): the Tracker's tempo and transport state, and the line input.
    // `pulses` is the running count of MIDI clock pulses and `startSerial` changes on every MIDI
    // Start / Continue; the Tracker Clock locks to them while pulses arrive.
    void setTransport(float bpm, bool running, uint32_t pulses = 0, uint8_t startSerial = 0);
    // The pattern sequencer's note events for the next render() call (ascending offsets). The list must stay valid
    // until then; it is cleared after the block.
    void setPatternEvents(const seq::PatternEvent* events, uint16_t count)
    {
        patEvents_ = events;
        patCount_ = count;
    }
    float* audioInput(int channel) { return work_->audioIn[channel & 1]; }
    // MIDI input thread: queue a note event for the MIDI Notes In modules (drops it when the queue is
    // full). One producer thread only.
    void midiNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on);
    // Same queue: a controller change (value 0..127) for the MIDI CC In modules.
    void midiCc(uint8_t channel, uint8_t controller, uint8_t value);
    // Same queue: a pitch bend (14-bit, 0..16383, 8192 = centre) and channel pressure (0..127).
    void midiPitchBend(uint8_t channel, uint16_t value);
    void midiPressure(uint8_t channel, uint8_t value);
    // Main loop: takes the next message the MIDI Out modules queued; false when there is none.
    bool popMidiOut(MidiOut* out);
    // UI thread: a UI Button module is pressed or released.
    void uiButton(model::ModuleId id, bool down);
    // UI thread: compile the patch and publish it. Cheap enough to call after every edit.
    void sync(const model::PatchModel& patch);
    // Audio thread: renders `frames` (<= kBlockSamples) samples of mono output into left/right
    // (overwritten). Produces silence before the first sync().
    void render(float* left, float* right, uint32_t frames);

    // Master page: the linear gain of a group (0 = muted) and its level (RMS, after the gain).
    void setGroupGain(uint8_t group, float gain)
    {
        if (work_ != nullptr && group < kGroups) work_->groupGain[group] = gain;
    }
    // Master page: the compressor (mix 0 = off; ratio as n:1; makeup as a linear gain).
    void setMasterCompressor(float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupLinear, float mix)
    {
        if (work_ == nullptr) return;
        work_->mcThresholdDb = thresholdDb;
        work_->mcRatio = ratio;
        work_->mcAttackMs = attackMs;
        work_->mcReleaseMs = releaseMs;
        work_->mcMakeup = makeupLinear;
        work_->mcMix = mix;
    }
    // Master page: oscilloscope capture of the master output. Off = no work in the audio callback. `decimate` keeps
    // one point per that many samples (the peak of the bucket), so slower time bases cost the same.
    void setScope(bool on, uint8_t source, uint8_t decimate)
    {
        if (work_ == nullptr) return;
        work_->scopeSource = source;
        work_->scopeDecimate = decimate < 1 ? 1 : decimate;
        work_->scopeOn = on ? 1 : 0;
    }
    // Master page: saturation type and limiter (threshold as linear amplitude; attack / release as per-sample
    // coefficients 0..1; a threshold of 1 or more switches the limiter off).
    void setMasterDynamics(uint8_t saturationType, float threshold, float attack, float release)
    {
        if (work_ == nullptr) return;
        work_->satType = saturationType;
        work_->limThreshold = threshold;
        work_->limAttack = attack;
        work_->limRelease = release;
    }
    // Looper / CV Loop contents (saved with the project, exported as audio). `data` is the module's pool memory.
    struct LoopInfo
    {
        int16_t* data = nullptr;
        uint32_t capacity = 0;   // stored samples the module can hold
        uint32_t count = 0;      // stored samples recorded (0 when empty or still recording)
        uint32_t sampleRate = 0; // stored samples per second
        bool cv = false;
    };
    bool loopInfo(model::ModuleId id, LoopInfo* out) const;
    bool loopRestoreBegin(model::ModuleId id);                     // after sync: keep the pool memory as loaded
    void loopRestoreApply(model::ModuleId id, uint32_t filled);    // after the samples are in place
    float limiterGain() const { return work_ != nullptr ? work_->limGain : 1.0f; }
    const int8_t* scopeData() const { return work_ != nullptr ? work_->scope : nullptr; }
    uint16_t scopeWritePos() const { return work_ != nullptr ? work_->scopeWrite : 0; }
    float groupLevel(uint8_t group) const { return work_ != nullptr && group < kGroups ? work_->groupLevel[group] : 0.0f; }

    uint32_t blocksRendered() const { return work_ ? work_->blocksRendered : 0; }
    // Compiled snapshot most recently published (test access).
    const Compiled* published() const;

  private:
    const seq::PatternEvent* patEvents_ = nullptr;
    uint16_t patCount_ = 0;
    Work* work_ = nullptr;
    float sampleRate_ = 44100.0f;
    int16_t* delayPool_ = nullptr;
    uint16_t syncGeneration_ = 0;
    // Tracker Clock timeline (24 ticks per quarter note), advanced once per block.
    void advanceClock(uint32_t frames);
    double tick_ = 0.0;          // tick position at the start of the block being rendered
    double pulseTick_ = 0.0;     // tick of the most recent MIDI pulse
    uint32_t lastPulses_ = 0, pulseBase_ = 0, idleBlocks_ = 0;
    uint8_t lastSerial_ = 0;
    bool clockInit_ = false, lastRunning_ = false, extActive_ = false;
    float resetLeft_ = 0.0f;     // samples left of the reset pulse
    double publishedTick_ = 0.0;  // the timeline as the nodes of this block see it
    float publishedReset_ = 0.0f;
    float tickRate_ = 0.0f;      // ticks per sample
    // master compressor state and oscilloscope bucket
    float mcEnv_ = 0.0f, mcGain_ = 1.0f;
    float scopeAcc_ = 0.0f;
    uint8_t scopeCount_ = 0;
    void masterCompressor(float* left, float* right, uint32_t frames);
    void masterSaturateLimit(float* left, float* right, uint32_t frames);
    float limGainState_ = 1.0f;
    void captureScope(const float* left, const float* right, uint32_t frames);
};

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_AUDIO_PATCHENGINE_H_ */
