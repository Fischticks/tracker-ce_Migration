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
//   - Osc FM In and Filter CV In are exponential: 1.0 = one octave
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
    kOsc = 1,
    kLfo = 2,
    kFilter = 3,
    kOutput = 4
};

struct Node
{
    model::ModuleId id;
    uint16_t stateSerial; // changes when the state slot is handed to a different module
    uint8_t kind;         // NodeKind
    uint8_t stateIndex;   // index into Work::state and Work::out
    uint8_t option;       // wave / shape / filter type
    uint8_t reserved;
    float a, b, c; // parameters, already in engineering units (see PatchEngine.cpp)
};

struct Edge
{
    uint8_t src;       // node index
    uint8_t dst;       // node index
    uint8_t dstInput;  // 0 or 1: which input of the destination
    uint8_t delayed;   // 1 = closes a cycle, reads the previous block
    float gain;
};

struct Compiled
{
    uint8_t nodeCount;
    uint16_t edgeCount;
    uint8_t order[model::kMaxModules]; // node indices in processing order
    Node nodes[model::kMaxModules];
    Edge edges[model::kMaxConnections];
};

struct State
{
    uint16_t serial;
    float phase;
    float z1, z2; // filter integrators
    float held;   // sample & hold
    uint32_t rng;
};

// All memory the engine uses. The firmware places one instance in external RAM; the host tests use
// the heap. begin() initialises it, so it may come from an uninitialised (noinit) section.
struct Work
{
    Compiled config[3];
    State state[model::kMaxModules];
    float out[model::kMaxModules][kBlockSamples];
    float in[2][kBlockSamples];
    // mailbox (see class comment)
    volatile uint8_t published;
    volatile uint8_t inUse;
    volatile uint8_t hasPublished;
    uint8_t reserved;
    uint16_t stateOwnerSerial[model::kMaxModules];
    model::ModuleId stateOwner[model::kMaxModules];
    volatile uint32_t blocksRendered;
};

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
