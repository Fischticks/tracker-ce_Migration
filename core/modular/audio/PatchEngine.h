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
    kRandom = 15
};

inline constexpr uint8_t kMaxInputs = 8;  // signal inputs per module (registry input ports, in order)
inline constexpr uint8_t kMaxOutputs = 3; // signal outputs per module (registry output ports, in order)
inline constexpr uint8_t kMaxParams = 8;  // parameter blocks per module, in descriptor order (hidden
                                          // blocks keep their slot so indices do not depend on options)
inline constexpr uint8_t kMaxOptions = 8; // option values per module, in registry value order
inline constexpr uint8_t kNoInput = 0xFF;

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
};

struct Node
{
    model::ModuleId id;
    uint16_t stateSerial; // changes when the state slot is handed to a different module
    uint8_t kind;         // NodeKind
    uint8_t stateIndex;   // index into Work::state and Work::out
    uint8_t options[kMaxOptions]; // option values in registry order
    Param p[kMaxParams];  // parameter blocks in block order
};

struct Edge
{
    uint8_t src;       // node index
    uint8_t srcOutput; // output ordinal of the source
    uint8_t dst;       // node index
    uint8_t dstInput;  // input ordinal of the destination
    uint8_t delayed;   // 1 = closes a cycle, reads the previous block
    uint8_t pad[3];
    float gain;        // connection strength, -1..+1
};

struct Compiled
{
    uint8_t nodeCount;
    uint16_t edgeCount;
    uint8_t order[model::kMaxModules]; // node indices in processing order, 0xFF terminated
    Node nodes[model::kMaxModules];
    Edge edges[model::kMaxConnections];
};

struct State
{
    uint16_t serial;
    uint8_t stage; // ADSR stage
    uint8_t reserved;
    float phase;
    float z1, z2; // filter integrators / follower level
    float held;   // sample & hold
    float level;  // ADSR level
    float aux;    // ADSR release step
    uint32_t rng;
};

// All memory the engine uses. The firmware places one instance in external RAM; the host tests use
// the heap. begin() initialises it, so it may come from an uninitialised (noinit) section.
struct Work
{
    Compiled config[3];
    State state[model::kMaxModules];
    float out[model::kMaxModules][kMaxOutputs][kBlockSamples];
    float in[kMaxInputs][kBlockSamples];
    // mailbox (see class comment)
    volatile uint8_t published;
    volatile uint8_t inUse;
    volatile uint8_t hasPublished;
    uint8_t reserved;
    uint16_t stateOwnerSerial[model::kMaxModules];
    model::ModuleId stateOwner[model::kMaxModules];
    volatile uint32_t blocksRendered;
};

// Output calibration: a module signal of +-1 leaves the Output module at 0 dB gain as this
// fraction of full scale (-20 dB), so that patches are usable at the default gain and the
// Output's +20 dB gain reaches full scale.
inline constexpr float kOutputCalibration = 0.1f;

class PatchEngine
{
  public:
    // `work` must stay valid for the lifetime of the engine.
    void begin(Work* work, float sampleRate);
    // UI thread: compile the patch and publish it. Cheap enough to call after every edit.
    void sync(const model::PatchModel& patch);
    // Audio thread: renders `frames` (<= kBlockSamples) samples of mono output into left/right
    // (overwritten). Produces silence before the first sync().
    void render(float* left, float* right, uint32_t frames);

    uint32_t blocksRendered() const { return work_ ? work_->blocksRendered : 0; }
    // Compiled snapshot most recently published (test access).
    const Compiled* published() const;

  private:
    Work* work_ = nullptr;
    float sampleRate_ = 44100.0f;
};

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_AUDIO_PATCHENGINE_H_ */
