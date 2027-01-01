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

// Catalog type ids (mirror ModuleRegistry.cpp; AudioCheck asserts the mapping by name).
constexpr uint16_t kTypeOutput = 0x10, kTypeOsc = 0x11, kTypeLfo = 0x12, kTypeSvf = 0x13,
                   kTypeVca = 0x14, kTypeAdsr = 0x15, kTypeNoise = 0x16, kTypeEnv = 0x17,
                   kTypeValue = 0x18, kTypeInvert = 0x19, kTypeClock = 0x1A, kTypeSeq = 0x1B,
                   kTypeTrigger = 0x1C, kTypeSampleHold = 0x1D, kTypeRandom = 0x1E;

float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

float valueOf(const PatchModel& patch, ModuleId id, const ValueDescriptor& vd)
{
    float v = vd.defaultValue;
    patch.getValue(id, vd.key, &v);
    return v;
}

// Engineering value of a parameter for the bias plus an optional CV sample.
inline float paramValue(const Param& p, float cv)
{
    const float n = clampf(p.norm + cv, 0.0f, 1.0f);
    return p.exp ? p.lo * std::exp2(p.span * n) : p.lo + p.span * n;
}
inline float paramValueAt(const Param& p, const float* cv, uint32_t i)
{
    return paramValue(p, cv != nullptr ? cv[i] : 0.0f);
}

// sin(2*pi*p) for p in [0,1): parabola with one refinement step, |error| < 0.002.
inline float sineOfPhase(float p)
{
    float t = 2.0f * p - 1.0f;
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

// Everything a module needs to render one block.
struct Ctx
{
    const Node& n;
    State& st;
    const float* in[kMaxInputs];
    float* out[kMaxOutputs];
    uint32_t frames;
    float sr;
    const float* cv(const Param& p) const { return p.cvInput == kNoInput ? nullptr : in[p.cvInput]; }
};

// ---------------------------------------------------------------------------- DSP blocks

// Waveform option order follows the ZOIA list: square, triangle, sawtooth, sine.
void renderOsc(Ctx& c)
{
    const Param& freq = c.n.p[0];
    const Param& duty = c.n.p[1];
    const float* fm = c.in[1];
    const float* cvFreq = c.cv(freq);
    const float fixedDt = paramValue(freq, 0.0f) / c.sr;
    const bool dutyOn = c.n.options[2] != 0; // Duty Ctl off = 50 %
    const float* cvDuty = dutyOn ? c.cv(duty) : nullptr;
    const float fixedPw = dutyOn ? clampf(paramValue(duty, 0.0f) * 0.01f, 0.05f, 0.95f) : 0.5f;
    State& st = c.st;
    float* out = c.out[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float dt = cvFreq ? paramValue(freq, cvFreq[i]) / c.sr : fixedDt;
        if (fm != nullptr)
        {
            dt *= std::exp2(clampf(fm[i], -8.0f, 4.0f));
        }
        dt = clampf(dt, 0.0f, 0.45f);
        const float pw = cvDuty ? clampf(paramValue(duty, cvDuty[i]) * 0.01f, 0.05f, 0.95f) : fixedPw;
        float p = st.phase;
        float y;
        switch (c.n.options[0])
        {
            case 0: // square (pulse width = duty cycle)
            {
                float p2 = p - pw;
                if (p2 < 0.0f) p2 += 1.0f;
                y = (p < pw ? 1.0f : -1.0f) + polyBlep(p, dt) - polyBlep(p2, dt);
                break;
            }
            case 1: y = 1.0f - 4.0f * std::fabs(p - 0.5f); break;  // triangle
            case 2: y = 2.0f * p - 1.0f - polyBlep(p, dt); break;  // sawtooth
            default: y = sineOfPhase(p); break;                    // sine
        }
        out[i] = y;
        p += dt;
        if (p >= 1.0f) p -= 1.0f;
        st.phase = p;
    }
}

// Waveform option order follows the ZOIA list: square, sine, triangle, sawtooth, ramp, random.
// Range option: 0 = 0..1, 1 = -1..1.
void renderLfo(Ctx& c)
{
    const Param& freq = c.n.p[0];
    const float* cvFreq = c.cv(freq);
    const float fixedDt = clampf(paramValue(freq, 0.0f) / c.sr, 0.0f, 0.25f);
    const bool bipolar = c.n.options[1] != 0;
    const float* phaseIn = c.in[1]; // Phase In block (option): offset in cycles
    const float* resetIn = c.in[2]; // Reset In block (option): rising edge restarts the cycle
    State& st = c.st;
    float* out = c.out[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float dt = cvFreq ? clampf(paramValue(freq, cvFreq[i]) / c.sr, 0.0f, 0.25f) : fixedDt;
        if (resetIn != nullptr)
        {
            if (resetIn[i] > 0.5f && st.z1 <= 0.5f)
            {
                st.phase = 0.0f;
            }
            st.z1 = resetIn[i];
        }
        float p = st.phase;
        if (phaseIn != nullptr)
        {
            p += phaseIn[i];
            p -= std::floor(p);
        }
        float y;
        switch (c.n.options[0])
        {
            case 0: y = p < 0.5f ? 1.0f : -1.0f; break;
            case 1: y = sineOfPhase(p); break;
            case 2: y = 1.0f - 4.0f * std::fabs(p - 0.5f); break;
            case 3: y = 2.0f * p - 1.0f; break;
            case 4: y = 1.0f - 2.0f * p; break;
            default: y = st.held; break; // random (sample & hold)
        }
        out[i] = bipolar ? y : 0.5f * (y + 1.0f);
        float np = p + dt;
        if (np >= 1.0f)
        {
            np -= 1.0f;
            st.held = xorshift(st.rng);
        }
        st.phase = np;
    }
}

// Topology-preserving state variable filter; outputs: 0 lowpass, 1 highpass, 2 bandpass.
void renderSvf(Ctx& c)
{
    constexpr uint32_t kControlRate = 16;
    const Param& freq = c.n.p[0];
    const Param& reso = c.n.p[1];
    const float* cvFreq = c.cv(freq);
    const float* cvReso = c.cv(reso);
    const float* in = c.in[0];
    float a1 = 0, a2 = 0, a3 = 0, k = 1.0f;
    float z1 = c.st.z1, z2 = c.st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if ((i % kControlRate) == 0)
        {
            const float fc = clampf(paramValueAt(freq, cvFreq, i), 20.0f, 0.45f * c.sr);
            const float r = clampf(paramValueAt(reso, cvReso, i) * 0.01f, 0.0f, 1.0f);
            k = 2.0f - 1.96f * r; // damping: 2 (Q 0.5) .. 0.04
            const float g = std::tan(3.14159265f * fc / c.sr);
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
        c.out[0][i] = v2;
        c.out[1][i] = x - k * v1 - v2;
        c.out[2][i] = v1;
    }
    if (!(std::fabs(z1) > 1e-15f) || !(std::fabs(z1) < 1e6f)) z1 = 0.0f;
    if (!(std::fabs(z2) > 1e-15f) || !(std::fabs(z2) < 1e6f)) z2 = 0.0f;
    c.st.z1 = z1;
    c.st.z2 = z2;
}

// Level control: 0..100 % is amplitude 0..1. With nothing connected it is a plain gain.
void renderVca(Ctx& c)
{
    const Param& level = c.n.p[0];
    const float* cvLevel = c.cv(level);
    const float* in = c.in[0];
    const float* in2 = c.in[1]; // second channel (Channels option); unconnected when hidden
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float g = clampf(paramValueAt(level, cvLevel, i) * 0.01f, 0.0f, 1.0f);
        c.out[0][i] = (in != nullptr ? in[i] : 0.0f) * g;
        c.out[1][i] = (in2 != nullptr ? in2[i] : 0.0f) * g;
    }
}

enum AdsrStage : uint8_t { kIdle = 0, kAttack, kDecay, kSustain, kRelease, kDelay };

// CV input is the gate (on above 0.5). Linear segments. Output 0..1. Optional blocks: Retrig (a
// rising edge restarts the envelope while the gate is held) and Delay (time between the gate and
// the start of the attack). Parameter slots follow block order: delay, attack, decay, sustain,
// release.
void renderAdsr(Ctx& c)
{
    const float* gateIn = c.in[0];
    const float* retrigIn = c.in[1];
    State& st = c.st;
    const float msToSamples = c.sr * 0.001f;
    const float delay = c.n.options[1] != 0
                          ? std::fmax(0.0f, paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) * msToSamples)
                          : 0.0f;
    const float attack = std::fmax(1.0f, paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0) * msToSamples);
    const float decay = std::fmax(1.0f, paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0) * msToSamples);
    const float sustain =
      clampf(paramValueAt(c.n.p[3], c.cv(c.n.p[3]), 0) * 0.01f, 0.0f, 1.0f);
    const float release = std::fmax(1.0f, paramValueAt(c.n.p[4], c.cv(c.n.p[4]), 0) * msToSamples);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const bool gate = gateIn != nullptr && gateIn[i] > 0.5f;
        bool retrig = false;
        if (retrigIn != nullptr)
        {
            retrig = retrigIn[i] > 0.5f && st.z1 <= 0.5f;
            st.z1 = retrigIn[i];
        }
        const bool start = gate && (st.stage == kIdle || st.stage == kRelease ||
                                    (retrig && st.stage != kDelay));
        if (start)
        {
            if (delay >= 1.0f)
            {
                st.stage = kDelay;
                st.z2 = delay;
            }
            else
            {
                st.stage = kAttack;
            }
        }
        else if (!gate && st.stage != kIdle && st.stage != kRelease)
        {
            st.stage = kRelease;
            st.aux = st.level / release;
        }
        switch (st.stage)
        {
            case kDelay:
                st.z2 -= 1.0f;
                if (st.z2 <= 0.0f)
                {
                    st.stage = kAttack;
                }
                break;
            case kAttack:
                st.level += 1.0f / attack;
                if (st.level >= 1.0f)
                {
                    st.level = 1.0f;
                    st.stage = kDecay;
                }
                break;
            case kDecay:
                st.level -= (1.0f - sustain) / decay;
                if (st.level <= sustain)
                {
                    st.level = sustain;
                    st.stage = kSustain;
                }
                break;
            case kSustain: st.level = sustain; break;
            case kRelease:
                st.level -= st.aux;
                if (st.level <= 0.0f)
                {
                    st.level = 0.0f;
                    st.stage = kIdle;
                }
                break;
            default: break;
        }
        c.out[0][i] = st.level;
    }
}

void renderNoise(Ctx& c)
{
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        c.out[0][i] = xorshift(c.st.rng);
    }
}

// Rectifying one-pole follower with separate rise and fall times (seconds).
void renderEnvFollower(Ctx& c)
{
    const float* in = c.in[0];
    const bool times = c.n.options[0] != 0; // Rise/Fall blocks shown; otherwise fixed 10 ms / 100 ms
    const float rise = times ? clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.0005f, 5.0f) : 0.01f;
    const float fall = times ? clampf(paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), 0.0005f, 5.0f) : 0.1f;
    const float cr = 1.0f - std::exp(-1.0f / (rise * c.sr));
    const float cf = 1.0f - std::exp(-1.0f / (fall * c.sr));
    float y = c.st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? std::fabs(in[i]) : 0.0f;
        y += (x > y ? cr : cf) * (x - y);
        c.out[0][i] = y;
    }
    c.st.z1 = (std::fabs(y) > 1e-15f) ? y : 0.0f;
}

// Value: the parameter is 0..100 % (plus CV); range option 0 gives 0..1, option 1 gives -1..1.
void renderValue(Ctx& c)
{
    const Param& v = c.n.p[0];
    const float* cv = c.cv(v);
    const bool bipolar = c.n.options[0] != 0;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float n = clampf(paramValueAt(v, cv, i) * 0.01f, 0.0f, 1.0f);
        c.out[0][i] = bipolar ? 2.0f * n - 1.0f : n;
    }
}

void renderInvert(Ctx& c)
{
    const float* in = c.in[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        c.out[0][i] = in != nullptr ? -in[i] : 0.0f;
    }
}

// ---------------------------------------------------------------- clock and sequencing blocks

inline bool risingEdge(float now, float& prev)
{
    const bool edge = now > 0.5f && prev <= 0.5f;
    prev = now;
    return edge;
}

// Clock Divider. Output: a 0/1 clock with 50 % duty at (input rate x dividend / divisor), where the
// input rate is the tempo in beats per minute (Tempo input) or the rate of the taps (Tap input).
// Reset: a rising edge restarts the cycle (output goes high). Parameter slots: tempo, dividend,
// divisor; inputs: tempo CV, tap, reset.
void renderClock(Ctx& c)
{
    const bool tap = c.n.options[0] != 0;
    const float* cvTempo = tap ? nullptr : c.cv(c.n.p[0]);
    const float* tapIn = c.in[1];
    const float* resetIn = c.in[2];
    const float dividend = std::round(clampf(paramValue(c.n.p[1], 0.0f), 1.0f, 32.0f));
    const float divisor = std::round(clampf(paramValue(c.n.p[2], 0.0f), 1.0f, 32.0f));
    const float mult = dividend / divisor;
    const float fixedHz = paramValue(c.n.p[0], 0.0f) / 60.0f;
    State& st = c.st; // stage: a tap has been seen; aux: samples since the last tap; held: tap period
    float prevReset = st.z1, prevTap = st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (resetIn != nullptr && risingEdge(resetIn[i], prevReset))
        {
            st.phase = 0.0f;
        }
        float hz = 0.0f;
        if (tap)
        {
            if (tapIn != nullptr && risingEdge(tapIn[i], prevTap))
            {
                if (st.stage != 0 && st.aux > 8.0f)
                {
                    st.held = st.aux;
                }
                st.stage = 1;
                st.aux = 0.0f;
            }
            st.aux += 1.0f;
            if (st.held > 0.0f)
            {
                hz = c.sr / st.held;
            }
        }
        else
        {
            hz = cvTempo != nullptr ? paramValue(c.n.p[0], cvTempo[i]) / 60.0f : fixedHz;
        }
        hz = clampf(hz * mult, 0.0f, 0.25f * c.sr);
        c.out[0][i] = (hz > 0.0f && st.phase < 0.5f) ? 1.0f : 0.0f;
        st.phase += hz / c.sr;
        if (st.phase >= 1.0f)
        {
            st.phase -= 1.0f;
        }
    }
    st.z1 = prevReset;
    st.z2 = prevTap;
}

// Sequencer: one track of up to eight steps. Each rising edge on Gate In (above 0.5) advances to
// the next step; the first edge after the start or a restart plays step 1. Restart (option) rewinds
// so the next clock plays step 1. Out: the step value (0..1, or -1..1 with the Range option). Gate
// (option): high while the clock is high on a step whose value is above 0, so a 0 % step is a rest.
// Parameter slots: steps 1..8; options: steps, restart, gate out, range.
void renderSeq(Ctx& c)
{
    const float* clk = c.in[0];
    const float* restart = c.in[1];
    State& st = c.st; // stage: position; reserved: started
    const int steps = static_cast<int>(clampf(static_cast<float>(c.n.options[0]) + 1.0f, 1.0f, 8.0f));
    const bool bipolar = c.n.options[3] != 0;
    float vals[8];
    for (int k = 0; k < 8; ++k)
    {
        vals[k] = clampf(paramValue(c.n.p[k], 0.0f) * 0.01f, 0.0f, 1.0f);
    }
    float prevClk = st.z1, prevRestart = st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float g = clk != nullptr ? clk[i] : 0.0f;
        if (restart != nullptr && risingEdge(restart[i], prevRestart))
        {
            st.reserved = 0;
            st.stage = 0;
        }
        if (risingEdge(g, prevClk))
        {
            if (st.reserved == 0)
            {
                st.reserved = 1;
                st.stage = 0;
            }
            else
            {
                st.stage = static_cast<uint8_t>((st.stage + 1) % steps);
            }
        }
        const float v = vals[st.stage % steps];
        c.out[0][i] = bipolar ? 2.0f * v - 1.0f : v;
        c.out[1][i] = (st.reserved != 0 && g > 0.5f && v > 0.0f) ? 1.0f : 0.0f;
    }
    st.z1 = prevClk;
    st.z2 = prevRestart;
}

// Trigger: a 5 ms pulse each time the input rises through 0.5.
void renderTrigger(Ctx& c)
{
    const float* in = c.in[0];
    State& st = c.st; // aux: samples of pulse left
    float prev = st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (in != nullptr && risingEdge(in[i], prev))
        {
            st.aux = 0.005f * c.sr;
        }
        else if (in == nullptr)
        {
            prev = 0.0f;
        }
        c.out[0][i] = st.aux > 0.0f ? 1.0f : 0.0f;
        st.aux -= 1.0f;
        if (st.aux < 0.0f)
        {
            st.aux = 0.0f;
        }
    }
    st.z1 = prev;
}

// Sample and Hold: takes the input value on each rising edge of the trigger.
void renderSampleHold(Ctx& c)
{
    const float* in = c.in[0];
    const float* trig = c.in[1];
    State& st = c.st;
    float prev = st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (trig != nullptr && risingEdge(trig[i], prev))
        {
            st.held = in != nullptr ? in[i] : 0.0f;
        }
        c.out[0][i] = st.held;
    }
    st.z1 = prev;
}

// Random: one random value, renewed on each rising edge of Trig (when the Trig In option is on).
void renderRandom(Ctx& c)
{
    const float* trig = c.in[0];
    const bool bipolar = c.n.options[0] != 0;
    State& st = c.st; // reserved: initialised; held: value -1..1
    if (st.reserved == 0)
    {
        st.reserved = 1;
        st.held = xorshift(st.rng);
    }
    float prev = st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (trig != nullptr && risingEdge(trig[i], prev))
        {
            st.held = xorshift(st.rng);
        }
        c.out[0][i] = bipolar ? st.held : 0.5f * (st.held + 1.0f);
    }
    st.z1 = prev;
}

inline float softClip(float x)
{
    x = clampf(x, -1.5f, 1.5f);
    return x - (4.0f / 27.0f) * x * x * x; // reaches exactly +-1 at +-1.5
}

// Output: in L, in R, gain (dB). Adds to the engine's stereo bus.
void renderOutput(Ctx& c, float* left, float* right)
{
    constexpr uint32_t kControlRate = 16;
    const Param& gain = c.n.p[0];
    const bool gainCtl = c.n.options[1] != 0; // Gain Ctl off: fixed 0 dB
    const float* cvGain = gainCtl ? c.cv(gain) : nullptr;
    float g = 0.0f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if ((i % kControlRate) == 0)
        {
            const float db = gainCtl ? paramValueAt(gain, cvGain, i) : 0.0f;
            g = db <= -99.5f ? 0.0f : kOutputCalibration * std::pow(10.0f, db * 0.05f);
        }
        if (c.in[0] != nullptr) left[i] += c.in[0][i] * g;
        if (c.in[1] != nullptr) right[i] += c.in[1][i] * g;
    }
}

bool kindFor(uint16_t typeId, NodeKind* kind)
{
    switch (typeId)
    {
        case kTypeOutput: *kind = NodeKind::kOutput; return true;
        case kTypeOsc: *kind = NodeKind::kOsc; return true;
        case kTypeLfo: *kind = NodeKind::kLfo; return true;
        case kTypeSvf: *kind = NodeKind::kSvf; return true;
        case kTypeVca: *kind = NodeKind::kVca; return true;
        case kTypeAdsr: *kind = NodeKind::kAdsr; return true;
        case kTypeNoise: *kind = NodeKind::kNoise; return true;
        case kTypeEnv: *kind = NodeKind::kEnvFollower; return true;
        case kTypeValue: *kind = NodeKind::kValue; return true;
        case kTypeInvert: *kind = NodeKind::kInvert; return true;
        case kTypeClock: *kind = NodeKind::kClock; return true;
        case kTypeSeq: *kind = NodeKind::kSeq; return true;
        case kTypeTrigger: *kind = NodeKind::kTrigger; return true;
        case kTypeSampleHold: *kind = NodeKind::kSampleHold; return true;
        case kTypeRandom: *kind = NodeKind::kRandom; return true;
        default: return false;
    }
}

} // namespace

// -------------------------------------------------------------------------------- PatchEngine

void PatchEngine::begin(Work* work, float sampleRate)
{
    work_ = work;
    sampleRate_ = sampleRate;
    std::memset(work_, 0, sizeof(Work));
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

    // Release state slots whose module is gone.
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

    // ---- nodes: one per module whose type has DSP
    ModuleId nodeIds[kMaxModules];
    const ModuleTypeDescriptor* nodeTypes[kMaxModules];
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch.moduleIdAtSlot(slot);
        if (id == kInvalidModuleId)
        {
            continue;
        }
        const ModuleRecord* rec = patch.findModule(id);
        const ModuleTypeDescriptor* type = rec ? findModuleType(rec->type) : nullptr;
        NodeKind kind;
        if (type == nullptr || !kindFor(type->typeId, &kind))
        {
            continue; // no DSP for this type
        }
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
        // parameter blocks in block order, options in value order
        uint8_t pi = 0;
        for (uint8_t b = 0; b < type->blockCount && pi < kMaxParams; ++b)
        {
            const BlockDescriptor& bd = type->blocks[b];
            if (bd.role != BlockRole::kParameter)
            {
                continue;
            }
            const ValueDescriptor* vd = findValue(*type, bd.key);
            if (vd == nullptr)
            {
                continue;
            }
            Param& p = n.p[pi++];
            p.norm = valueToNorm(*vd, valueOf(patch, id, *vd));
            p.lo = vd->minValue;
            p.exp = vd->law == ValueLaw::kExp;
            p.span = p.exp ? std::log2(vd->maxValue / vd->minValue) : vd->maxValue - vd->minValue;
            const int ord = bd.cvPort != 0 ? portOrdinal(*type, bd.cvPort) : -1;
            p.cvInput = (ord >= 0 && ord < kMaxInputs) ? static_cast<uint8_t>(ord) : kNoInput;
        }
        uint8_t oi = 0;
        for (uint8_t v = 0; v < type->valueCount && oi < kMaxOptions; ++v)
        {
            if (type->values[v].kind == ValueKind::kOption)
            {
                n.options[oi++] = static_cast<uint8_t>(
                  clampf(valueOf(patch, id, type->values[v]), 0.0f, type->values[v].maxValue));
            }
        }
        nodeIds[c.nodeCount] = id;
        nodeTypes[c.nodeCount] = type;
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
        const int out = portOrdinal(*nodeTypes[s], cr.srcPort);
        const int in = portOrdinal(*nodeTypes[d], cr.dstPort);
        if (out < 0 || out >= kMaxOutputs || in < 0 || in >= kMaxInputs)
        {
            continue;
        }
        Edge& e = c.edges[c.edgeCount++];
        e.src = static_cast<uint8_t>(s);
        e.srcOutput = static_cast<uint8_t>(out);
        e.dst = static_cast<uint8_t>(d);
        e.dstInput = static_cast<uint8_t>(in);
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
    for (uint8_t i = orderCount; i < kMaxModules; ++i)
    {
        c.order[i] = 0xFF;
    }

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

    for (uint8_t oi = 0; oi < kMaxModules && c.order[oi] != 0xFF; ++oi)
    {
        const uint8_t ni = c.order[oi];
        const Node& n = c.nodes[ni];
        State& st = work_->state[n.stateIndex];
        if (st.serial != n.stateSerial || st.rng == 0)
        {
            resetState(st, n.id, n.stateSerial);
            std::memset(work_->out[n.stateIndex], 0, sizeof(work_->out[0]));
        }

        Ctx ctx{ n, st, {}, {}, frames, sampleRate_ };
        bool have[kMaxInputs] = {};
        for (uint16_t ei = 0; ei < c.edgeCount; ++ei)
        {
            const Edge& e = c.edges[ei];
            if (e.dst != ni)
            {
                continue;
            }
            const float* src = work_->out[c.nodes[e.src].stateIndex][e.srcOutput];
            float* acc = work_->in[e.dstInput];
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
        for (uint8_t k = 0; k < kMaxInputs; ++k)
        {
            ctx.in[k] = have[k] ? work_->in[k] : nullptr;
        }
        for (uint8_t k = 0; k < kMaxOutputs; ++k)
        {
            ctx.out[k] = work_->out[n.stateIndex][k];
        }

        switch (static_cast<NodeKind>(n.kind))
        {
            case NodeKind::kOutput: renderOutput(ctx, left, right); break;
            case NodeKind::kOsc: renderOsc(ctx); break;
            case NodeKind::kLfo: renderLfo(ctx); break;
            case NodeKind::kSvf: renderSvf(ctx); break;
            case NodeKind::kVca: renderVca(ctx); break;
            case NodeKind::kAdsr: renderAdsr(ctx); break;
            case NodeKind::kNoise: renderNoise(ctx); break;
            case NodeKind::kEnvFollower: renderEnvFollower(ctx); break;
            case NodeKind::kValue: renderValue(ctx); break;
            case NodeKind::kInvert: renderInvert(ctx); break;
            case NodeKind::kClock: renderClock(ctx); break;
            case NodeKind::kSeq: renderSeq(ctx); break;
            case NodeKind::kTrigger: renderTrigger(ctx); break;
            case NodeKind::kSampleHold: renderSampleHold(ctx); break;
            case NodeKind::kRandom: renderRandom(ctx); break;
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
