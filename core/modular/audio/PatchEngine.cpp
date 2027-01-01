#include "PatchEngine.h"

#ifdef MODULAR_INSTRUMENT

#include "../model/ModuleRegistry.h"

#include <cmath>
#include <cstring>

namespace modular::audio
{

using namespace model;

namespace
{

constexpr float kTwoPi = 6.28318530718f;

// ---- module type / key knowledge. These mirror the catalog in ModuleRegistry.cpp; the host test
// ---- (AudioCheck) asserts that every catalog value key exists with the range used here.
constexpr uint16_t kTypeOsc = 1, kTypeLfo = 2, kTypeFilter = 3, kTypeOutput = 4;

float valueOf(const PatchModel& patch, ModuleId id, ValueKey key, float fallback)
{
    float v = fallback;
    return patch.getValue(id, key, &v) ? v : fallback;
}

// Which of the node's two signal inputs a destination port feeds, or -1.
int inputIndex(NodeKind kind, PortKey port)
{
    switch (kind)
    {
        case NodeKind::kOsc: return port == 1 ? 0 : -1;    // FM In
        case NodeKind::kFilter: return port == 1 ? 0 : (port == 2 ? 1 : -1); // In, CV In
        case NodeKind::kOutput: return port == 1 ? 0 : -1; // In
        default: return -1;
    }
}

float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// sin(2*pi*p) for p in [0,1): parabola with one refinement step, |error| < 0.002.
inline float sineOfPhase(float p)
{
    float t = 2.0f * p - 1.0f; // -1..1
    float y = 4.0f * t * (1.0f - std::fabs(t));
    y = 0.225f * (y * std::fabs(y) - y) + y;
    return -y;
}

inline float polyBlep(float t, float dt)
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

inline float xorshift(uint32_t& s)
{
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return static_cast<float>(static_cast<int32_t>(s)) * (1.0f / 2147483648.0f); // -1..1
}

void resetState(State& st, ModuleId id, uint16_t serial)
{
    std::memset(&st, 0, sizeof(st));
    st.serial = serial;
    st.rng = (static_cast<uint32_t>(id) * 2654435761u) | 1u;
}

// ---------------------------------------------------------------------------- DSP blocks

void renderOsc(const Node& n, State& st, const float* fm, float* out, uint32_t frames, float sr)
{
    const float level = n.b;
    const float baseDt = n.a / sr;
    for (uint32_t i = 0; i < frames; ++i)
    {
        float dt = baseDt;
        if (fm != nullptr)
        {
            dt *= std::exp2(clampf(fm[i], -8.0f, 4.0f));
        }
        dt = clampf(dt, 0.0f, 0.45f);
        float p = st.phase;
        float y;
        switch (n.option)
        {
            case 1: y = 1.0f - 4.0f * std::fabs(p - 0.5f); break; // triangle
            case 2: y = 2.0f * p - 1.0f - polyBlep(p, dt); break; // saw
            case 3:                                               // square
            {
                float p2 = p + 0.5f;
                if (p2 >= 1.0f) p2 -= 1.0f;
                y = (p < 0.5f ? 1.0f : -1.0f) + polyBlep(p, dt) - polyBlep(p2, dt);
                break;
            }
            default: y = sineOfPhase(p); break; // sine
        }
        out[i] = y * level;
        p += dt;
        if (p >= 1.0f) p -= 1.0f;
        st.phase = p;
    }
}

void renderLfo(const Node& n, State& st, float* out, uint32_t frames, float sr)
{
    const float dt = clampf(n.a / sr, 0.0f, 0.25f);
    const float depth = n.b;
    for (uint32_t i = 0; i < frames; ++i)
    {
        float p = st.phase;
        float y;
        switch (n.option)
        {
            case 1: y = 1.0f - 4.0f * std::fabs(p - 0.5f); break;
            case 2: y = 2.0f * p - 1.0f; break;
            case 3: y = st.held; break; // sample & hold
            default: y = sineOfPhase(p); break;
        }
        out[i] = y * depth;
        p += dt;
        if (p >= 1.0f)
        {
            p -= 1.0f;
            st.held = xorshift(st.rng);
        }
        st.phase = p;
    }
}

// Topology-preserving state variable filter. Coefficients update every kControlRate samples.
void renderFilter(const Node& n, State& st, const float* in, const float* cv, float* out,
                  uint32_t frames, float sr)
{
    constexpr uint32_t kControlRate = 16;
    const float k = 2.0f - 1.96f * n.b; // reso 0..1 -> damping 2 (Q 0.5) .. 0.04
    float a1 = 0, a2 = 0, a3 = 0;
    float z1 = st.z1, z2 = st.z2;
    for (uint32_t i = 0; i < frames; ++i)
    {
        if ((i % kControlRate) == 0)
        {
            float fc = n.a;
            if (cv != nullptr)
            {
                fc *= std::exp2(clampf(cv[i], -8.0f, 8.0f));
            }
            fc = clampf(fc, 20.0f, 0.45f * sr);
            const float g = std::tan(3.14159265f * fc / sr);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
        const float x = in != nullptr ? in[i] : 0.0f;
        const float v3 = x - z2;
        const float v1 = a1 * z1 + a2 * v3;
        const float v2 = z2 + a2 * z1 + a3 * v3;
        z1 = 2.0f * v1 - z1;
        z2 = 2.0f * v2 - z2;
        float y;
        switch (n.option)
        {
            case 1: y = x - k * v1 - v2; break; // high-pass
            case 2: y = v1; break;              // band-pass
            default: y = v2; break;             // low-pass
        }
        out[i] = y;
    }
    // flush denormals / runaway
    if (!(std::fabs(z1) > 1e-15f) || !(std::fabs(z1) < 1e6f)) z1 = 0.0f;
    if (!(std::fabs(z2) > 1e-15f) || !(std::fabs(z2) < 1e6f)) z2 = 0.0f;
    st.z1 = z1;
    st.z2 = z2;
}

inline float softClip(float x)
{
    x = clampf(x, -1.5f, 1.5f);
    return x - (4.0f / 27.0f) * x * x * x; // reaches exactly +-1 at +-1.5
}

} // namespace

// -------------------------------------------------------------------------------- PatchEngine

void PatchEngine::begin(Work* work, float sampleRate)
{
    work_ = work;
    sampleRate_ = sampleRate;
    std::memset(work_, 0, sizeof(Work));
    work_->published = 0;
    work_->inUse = 0;
    work_->hasPublished = 0;
}

const Compiled* PatchEngine::published() const
{
    return (work_ && work_->hasPublished) ? &work_->config[work_->published] : nullptr;
}

void PatchEngine::sync(const PatchModel& patch)
{
    if (work_ == nullptr)
    {
        return;
    }
    // Pick a slot the audio thread is neither using nor about to use.
    uint8_t w = 0;
    while (w == work_->published || w == work_->inUse)
    {
        ++w;
    }
    Compiled& c = work_->config[w];
    std::memset(&c, 0, sizeof(c));

    // ---- nodes: one per module whose type has DSP
    // Free state slots whose module is gone, then assign.
    bool stillPresent[kMaxModules] = {};
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch.moduleIdAtSlot(slot);
        if (id == kInvalidModuleId)
        {
            continue;
        }
        for (uint8_t s = 0; s < kMaxModules; ++s)
        {
            if (work_->stateOwner[s] == id)
            {
                stillPresent[s] = true;
            }
        }
    }
    for (uint8_t s = 0; s < kMaxModules; ++s)
    {
        if (!stillPresent[s])
        {
            work_->stateOwner[s] = kInvalidModuleId;
        }
    }

    ModuleId nodeIds[kMaxModules];
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch.moduleIdAtSlot(slot);
        if (id == kInvalidModuleId)
        {
            continue;
        }
        const ModuleRecord* rec = patch.findModule(id);
        if (rec == nullptr)
        {
            continue;
        }
        NodeKind kind;
        switch (rec->type.typeId)
        {
            case kTypeOsc: kind = NodeKind::kOsc; break;
            case kTypeLfo: kind = NodeKind::kLfo; break;
            case kTypeFilter: kind = NodeKind::kFilter; break;
            case kTypeOutput: kind = NodeKind::kOutput; break;
            default: continue; // no DSP for this type
        }
        // state slot
        int s = -1;
        for (uint8_t i = 0; i < kMaxModules; ++i)
        {
            if (work_->stateOwner[i] == id)
            {
                s = i;
                break;
            }
        }
        if (s < 0)
        {
            for (uint8_t i = 0; i < kMaxModules; ++i)
            {
                if (work_->stateOwner[i] == kInvalidModuleId)
                {
                    s = i;
                    work_->stateOwner[i] = id;
                    ++work_->stateOwnerSerial[i];
                    break;
                }
            }
        }
        if (s < 0)
        {
            continue;
        }
        Node& n = c.nodes[c.nodeCount];
        n.id = id;
        n.kind = static_cast<uint8_t>(kind);
        n.stateIndex = static_cast<uint8_t>(s);
        n.stateSerial = work_->stateOwnerSerial[s];
        switch (kind)
        {
            case NodeKind::kOsc:
                n.a = clampf(valueOf(patch, id, 1, 440.0f), 1.0f, 20000.0f);
                n.b = clampf(valueOf(patch, id, 2, 80.0f) * 0.01f, 0.0f, 1.0f);
                n.option = static_cast<uint8_t>(clampf(valueOf(patch, id, 3, 0.0f), 0.0f, 3.0f));
                break;
            case NodeKind::kLfo:
                n.a = clampf(valueOf(patch, id, 1, 1.0f), 0.001f, 100.0f);
                n.b = clampf(valueOf(patch, id, 2, 100.0f) * 0.01f, 0.0f, 1.0f);
                n.option = static_cast<uint8_t>(clampf(valueOf(patch, id, 3, 0.0f), 0.0f, 3.0f));
                break;
            case NodeKind::kFilter:
                n.a = clampf(valueOf(patch, id, 1, 2000.0f), 20.0f, 20000.0f);
                n.b = clampf(valueOf(patch, id, 2, 10.0f) * 0.01f, 0.0f, 1.0f);
                n.option = static_cast<uint8_t>(clampf(valueOf(patch, id, 3, 0.0f), 0.0f, 2.0f));
                break;
            case NodeKind::kOutput:
                n.a = clampf(valueOf(patch, id, 1, 80.0f) * 0.01f, 0.0f, 1.0f);
                break;
        }
        nodeIds[c.nodeCount] = id;
        ++c.nodeCount;
    }

    auto nodeIndexOf = [&](ModuleId id) -> int {
        for (uint8_t i = 0; i < c.nodeCount; ++i)
        {
            if (nodeIds[i] == id)
            {
                return i;
            }
        }
        return -1;
    };

    // ---- edges
    for (uint16_t i = 0; i < patch.connectionCount() && c.edgeCount < kMaxConnections; ++i)
    {
        const ConnectionRecord& cr = patch.connectionAt(i);
        const int s = nodeIndexOf(cr.srcModule);
        const int d = nodeIndexOf(cr.dstModule);
        if (s < 0 || d < 0)
        {
            continue;
        }
        const int input = inputIndex(static_cast<NodeKind>(c.nodes[d].kind), cr.dstPort);
        if (input < 0)
        {
            continue;
        }
        Edge& e = c.edges[c.edgeCount++];
        e.src = static_cast<uint8_t>(s);
        e.dst = static_cast<uint8_t>(d);
        e.dstInput = static_cast<uint8_t>(input);
        e.gain = cr.strength;
    }

    // ---- processing order: depth-first from every Output over reversed edges. An edge back to a
    // ---- node that is still on the stack closes a cycle and is marked delayed. Modules that do
    // ---- not reach an Output are not rendered.
    uint8_t color[kMaxModules] = {};
    uint8_t orderCount = 0;
    struct Frame
    {
        uint8_t node;
        uint16_t next;
    };
    Frame stack[kMaxModules];
    for (uint8_t root = 0; root < c.nodeCount; ++root)
    {
        if (c.nodes[root].kind != static_cast<uint8_t>(NodeKind::kOutput) || color[root] != 0)
        {
            continue;
        }
        int sp = 0;
        stack[sp++] = { root, 0 };
        color[root] = 1;
        while (sp > 0)
        {
            Frame& f = stack[sp - 1];
            bool descended = false;
            while (f.next < c.edgeCount)
            {
                Edge& e = c.edges[f.next++];
                if (e.dst != f.node)
                {
                    continue;
                }
                if (color[e.src] == 1)
                {
                    e.delayed = 1; // feedback edge
                }
                else if (color[e.src] == 0)
                {
                    color[e.src] = 1;
                    stack[sp++] = { e.src, 0 };
                    descended = true;
                    break;
                }
            }
            if (!descended)
            {
                color[f.node] = 2;
                c.order[orderCount++] = f.node;
                --sp;
            }
        }
    }
    // Store the order length in the first unused slot marker: nodes not in `order` are skipped.
    // (edgeCount / nodeCount stay as compiled; render() walks order[] until a sentinel.)
    for (uint8_t i = orderCount; i < kMaxModules; ++i)
    {
        c.order[i] = 0xFF;
    }

    // Publish.
    __atomic_store_n(&work_->published, w, __ATOMIC_RELEASE);
    __atomic_store_n(&work_->hasPublished, static_cast<uint8_t>(1), __ATOMIC_RELEASE);
}

void PatchEngine::render(float* left, float* right, uint32_t frames)
{
    if (frames > kBlockSamples)
    {
        frames = kBlockSamples;
    }
    std::memset(left, 0, frames * sizeof(float));
    std::memset(right, 0, frames * sizeof(float));
    if (work_ == nullptr || !__atomic_load_n(&work_->hasPublished, __ATOMIC_ACQUIRE))
    {
        return;
    }
    uint8_t idx;
    do
    {
        idx = __atomic_load_n(&work_->published, __ATOMIC_ACQUIRE);
        __atomic_store_n(&work_->inUse, idx, __ATOMIC_SEQ_CST);
    } while (idx != __atomic_load_n(&work_->published, __ATOMIC_SEQ_CST));

    const Compiled& c = work_->config[idx];
    float* const sum[2] = { work_->in[0], work_->in[1] };

    for (uint8_t oi = 0; oi < kMaxModules && c.order[oi] != 0xFF; ++oi)
    {
        const Node& n = c.nodes[c.order[oi]];
        State& st = work_->state[n.stateIndex];
        if (st.serial != n.stateSerial || (st.rng == 0))
        {
            resetState(st, n.id, n.stateSerial);
            std::memset(work_->out[n.stateIndex], 0, sizeof(work_->out[0]));
        }
        float* out = work_->out[n.stateIndex];

        // gather inputs
        bool have[2] = { false, false };
        for (uint16_t ei = 0; ei < c.edgeCount; ++ei)
        {
            const Edge& e = c.edges[ei];
            if (e.dst != c.order[oi])
            {
                continue;
            }
            const float* src = work_->out[c.nodes[e.src].stateIndex];
            float* acc = sum[e.dstInput];
            if (!have[e.dstInput])
            {
                std::memset(acc, 0, frames * sizeof(float));
                have[e.dstInput] = true;
            }
            for (uint32_t i = 0; i < frames; ++i)
            {
                acc[i] += src[i] * e.gain;
            }
        }

        switch (static_cast<NodeKind>(n.kind))
        {
            case NodeKind::kOsc:
                renderOsc(n, st, have[0] ? sum[0] : nullptr, out, frames, sampleRate_);
                break;
            case NodeKind::kLfo: renderLfo(n, st, out, frames, sampleRate_); break;
            case NodeKind::kFilter:
                renderFilter(n, st, have[0] ? sum[0] : nullptr, have[1] ? sum[1] : nullptr, out,
                             frames, sampleRate_);
                break;
            case NodeKind::kOutput:
                if (have[0])
                {
                    for (uint32_t i = 0; i < frames; ++i)
                    {
                        const float y = sum[0][i] * n.a;
                        left[i] += y;
                        right[i] += y;
                    }
                }
                break;
        }
    }
    for (uint32_t i = 0; i < frames; ++i)
    {
        left[i] = softClip(left[i]);
        right[i] = softClip(right[i]);
    }
    __atomic_store_n(&work_->blocksRendered, work_->blocksRendered + 1, __ATOMIC_RELAXED);
}

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
