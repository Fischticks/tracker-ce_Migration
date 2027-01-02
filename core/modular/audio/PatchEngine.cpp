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
                   kTypeTrigger = 0x1C, kTypeSampleHold = 0x1D, kTypeRandom = 0x1E, kTypeTrkClk = 0x1F,
                   kTypeAudioIn = 0x20, kTypeDelay = 0x21, kTypeMixer = 0x22, kTypePanner = 0x23,
                   kTypeSlew = 0x24, kTypeMult = 0x25, kTypeComp = 0x26,
                   kTypeQuant = 0x27, kTypeCmp = 0x28, kTypeFlip = 0x29, kTypeRect = 0x2A, kTypeCvFilt = 0x2B, kTypeMidiNote = 0x2C,
                   kTypeSteps = 0x2D, kTypeCvMix = 0x2E, kTypeTapCv = 0x2F, kTypeCrush = 0x30, kTypeAudInv = 0x31,
                   kTypeBalance = 0x32, kTypeInSw = 0x33, kTypeOutSw = 0x34, kTypeAudInSw = 0x35,
                   kTypeAudOutSw = 0x36, kTypeMidiCc = 0x37, kTypeRingMod = 0x38, kTypeTremolo = 0x39,
                   kTypePhaser = 0x3A, kTypeChorus = 0x3B, kTypeFlanger = 0x3C, kTypeReverb = 0x3D,
                   kTypeVibrato = 0x3E, kTypeGate = 0x3F, kTypeEnvFilter = 0x40, kTypeFuzz = 0x41, kTypeOverdrive = 0x42,
                   kTypeCabinet = 0x43, kTypeModDelay = 0x44,
                   kTypeMultiFilter = 0x45, kTypeToneControl = 0x46, kTypeAllPass = 0x47, kTypeStereoSpread = 0x48,
                   kTypeBitMod = 0x49, kTypeDiffuser = 0x4A, kTypePitchShift = 0x4B, kTypeOnset = 0x4C,
                   kTypePitchDet = 0x4D, kTypeCvDelay = 0x4E, kTypeLooper = 0x4F, kTypeCvLoop = 0x50,
                   kTypeRhythm = 0x51, kTypeGranular = 0x52,
                   kTypeMidiBend = 0x53, kTypeMidiPress = 0x54, kTypeMidiCcOut = 0x55, kTypeMidiPcOut = 0x56,
                   kTypeMidiNoteOut = 0x57, kTypeMidiClockOut = 0x58, kTypeUiButton = 0x59, kTypeAliaser = 0x5A, kTypeSampler = 0x5B, kTypePatternNotes = 0x5C;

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
    const float n = clampf(p.norm + cv * p.cvScale, 0.0f, 1.0f);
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

// log2(x) for x > 0: exponent plus a quartic on the mantissa, |error| < 1e-4.
inline float fastLog2(float x)
{
    union { float f; uint32_t i; } u{ x };
    const float e = static_cast<float>(static_cast<int>(u.i >> 23) - 127);
    u.i = (u.i & 0x007FFFFFu) | 0x3F800000u;
    const float m = u.f;
    // the cubic approximates ln(m) on [1,2); scale to log2
    return e + 1.44269504f * (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}

// 2^x, relative error < 1e-4 for -100 < x < 100.
inline float fastExp2(float x)
{
    x = clampf(x, -100.0f, 100.0f);
    const float fi = static_cast<float>(static_cast<int>(x + 128.0f) - 128); // floor
    const float f = x - fi;
    const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    union { float f; uint32_t i; } u;
    u.i = static_cast<uint32_t>(static_cast<int>(fi) + 127) << 23;
    return p * u.f;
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
    uint32_t outMask = 0xFFFFFFFFu; // outputs that are connected
    const seq::PatternEvent* pattern = nullptr; // pattern sequencer note events of this block
    uint16_t patternCount = 0;
    const MidiEvent* events = nullptr; // MIDI note events of this block
    uint8_t eventCount = 0;
    int16_t* delay = nullptr;    // this module's delay slot
    float bpm = 120.0f;          // the Tracker's tempo
    bool running = false;        // the Tracker transport
    double tick = 0.0;           // Tracker Clock position in ticks (24 per quarter), wrapped at 288
    float tickRate = 0.0f;       // ticks per sample
    float resetLeft = 0.0f;      // samples left of the transport-start pulse
    Work* work = nullptr;        // mailboxes: MIDI output queue, held UI Buttons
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
    const float baseHz = paramValue(freq, 0.0f);
    const bool dutyOn = c.n.options[2] != 0; // Duty Ctl off = 50 %
    const float* cvDuty = dutyOn ? c.cv(duty) : nullptr;
    const float fixedPw = dutyOn ? clampf(paramValue(duty, 0.0f) * 0.01f, 0.05f, 0.95f) : 0.5f;
    State& st = c.st;
    float* out = c.out[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        // Pitch CV is 1.0 per octave: the Freq knob is the frequency at CV 0, CV 1.0 doubles it.
        float dt = (cvFreq ? baseHz * fastExp2(clampf(cvFreq[i], -10.0f, 10.0f)) : baseHz) / c.sr;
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
    const float baseHz = paramValue(freq, 0.0f); // CV adds to an internal 1.0: base * (1 + cv); cv -1 stops it
    const float fixedDt = clampf(baseHz / c.sr, 0.0f, 0.25f);
    const bool bipolar = c.n.options[1] != 0;
    const float* phaseIn = c.in[1]; // Phase In block (option): offset in cycles
    const float* resetIn = c.in[2]; // Reset In block (option): rising edge restarts the cycle
    const float* tapIn = c.in[3];   // Tap block (Source = Tap)
    const bool tapSource = c.n.options[4] != 0;
    const bool phaseCtl = c.n.options[5] != 0;
    const bool swingCtl = c.n.options[6] != 0;
    const Param& phasePar = c.n.p[1];
    const Param& swingPar = c.n.p[2];
    const float* cvPhase = phaseCtl ? c.cv(phasePar) : nullptr;
    const float* cvSwing = swingCtl ? c.cv(swingPar) : nullptr;
    const float phaseFixed = phaseCtl ? paramValue(phasePar, 0.0f) * 0.01f : 0.0f;
    const float swingFixed = swingCtl ? paramValue(swingPar, 0.0f) * 0.01f : 0.0f;
    State& st = c.st; // z1: reset edge, z2: tap edge, aux: samples since the last tap, level: tapped Hz
    float* out = c.out[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float dt;
        if (tapSource)
        {
            st.aux += 1.0f;
            if (tapIn != nullptr && tapIn[i] > 0.5f && st.z2 <= 0.5f)
            {
                if (st.reserved != 0 && st.aux > 0.002f * c.sr && st.aux < 30.0f * c.sr)
                {
                    st.level = c.sr / st.aux;
                }
                st.reserved = 1;
                st.aux = 0.0f;
                st.phase = 0.0f;
            }
            st.z2 = tapIn != nullptr ? tapIn[i] : 0.0f;
            dt = clampf(st.level / c.sr, 0.0f, 0.25f);
        }
        else
        {
            dt = cvFreq ? clampf(baseHz * clampf(1.0f + cvFreq[i], 0.0f, 100.0f) / c.sr, 0.0f, 0.25f) : fixedDt;
        }
        if (resetIn != nullptr)
        {
            if (resetIn[i] > 0.5f && st.z1 <= 0.5f)
            {
                st.phase = 0.0f;
            }
            st.z1 = resetIn[i];
        }
        float p = st.phase;
        if (phaseIn != nullptr || phaseCtl)
        {
            p += (phaseIn != nullptr ? phaseIn[i] : 0.0f) +
                 (cvPhase != nullptr ? paramValue(phasePar, cvPhase[i]) * 0.01f : phaseFixed);
            p -= std::floor(p);
        }
        const float swing = cvSwing != nullptr ? paramValue(swingPar, cvSwing[i]) * 0.01f : swingFixed;
        if (swing > 0.0f)
        {
            const float b = 0.5f + 0.4f * clampf(swing, 0.0f, 1.0f); // the first half lasts b of the cycle
            p = p < b ? 0.5f * p / b : 0.5f + 0.5f * (p - b) / (1.0f - b);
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
    const bool wantHp = (c.outMask & 2) != 0, wantBp = (c.outMask & 4) != 0;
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
        if (wantHp) c.out[1][i] = x - k * v1 - v2;
        if (wantBp) c.out[2][i] = v1;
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
    const bool wantOut2 = (c.outMask & 2) != 0;
    // The VCA is a multiplier whose second factor is the Level knob (0..100 % = 0..1, so the knob itself
    // stops at unity) plus the connected control: an ADSR peaking at 1.0 into a Level of 0 % gives a gain
    // of 1.0, a control scaled to 2.0 gives 2.0.
    const float knob = clampf(paramValue(level, 0.0f), 0.0f, 100.0f) * 0.01f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float g = knob + (cvLevel != nullptr ? clampf(cvLevel[i], -16.0f, 16.0f) : 0.0f);
        c.out[0][i] = (in != nullptr ? in[i] : 0.0f) * g;
        if (wantOut2) c.out[1][i] = (in2 != nullptr ? in2[i] : 0.0f) * g;
    }
}

enum AdsrStage : uint8_t { kIdle = 0, kAttack, kDecay, kSustain, kRelease, kDelay, kHold };

// CV input is the gate (on above 0.5). Linear segments. Output 0..1. Optional blocks: Retrig (a
// rising edge restarts the envelope while the gate is held) and Delay (time between the gate and
// the start of the attack). Parameter slots follow block order: delay, attack, decay, sustain,
// release.
void renderAdsr(Ctx& c)
{
    const float* gateIn = c.in[0];
    const float* retrigIn = c.in[1];
    State& st = c.st;
    static const float kScales[3] = { 1.0f, 10.0f, 0.1f };
    const float msToSamples = c.sr * 0.001f * kScales[c.n.options[4] > 2 ? 0 : c.n.options[4]];
    const bool sustainOn = c.n.options[3] != 0;
    const float delay = c.n.options[1] != 0
                          ? std::fmax(0.0f, paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) * msToSamples)
                          : 0.0f;
    const float attack = std::fmax(1.0f, paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0) * msToSamples);
    const float hold = c.n.options[2] != 0
                         ? std::fmax(0.0f, paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0) * msToSamples)
                         : 0.0f;
    const float decay = std::fmax(1.0f, paramValueAt(c.n.p[3], c.cv(c.n.p[3]), 0) * msToSamples);
    const float sustain =
      clampf(paramValueAt(c.n.p[4], c.cv(c.n.p[4]), 0) * 0.01f, 0.0f, 1.0f); // Sustain is a percentage of the peak
    const float release = std::fmax(1.0f, paramValueAt(c.n.p[5], c.cv(c.n.p[5]), 0) * msToSamples);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const bool gate = gateIn != nullptr && gateIn[i] > 0.5f;
        bool retrig = false;
        if (retrigIn != nullptr)
        {
            retrig = retrigIn[i] > 0.5f && st.z1 <= 0.5f;
            st.z1 = retrigIn[i];
        }
        // reserved: this gate pulse has already started the envelope (with Sustain off the release can run while
        // the gate is still high; it must not restart until the gate has fallen)
        const bool start = gate && ((st.reserved == 0 && (st.stage == kIdle || st.stage == kRelease)) ||
                                    (retrig && st.stage != kDelay));
        if (!gate)
        {
            st.reserved = 0;
        }
        if (start)
        {
            st.reserved = 1;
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
                    if (hold >= 1.0f)
                    {
                        st.stage = kHold;
                        st.z2 = hold;
                    }
                    else
                    {
                        st.stage = kDecay;
                    }
                }
                break;
            case kHold:
                st.z2 -= 1.0f;
                if (st.z2 <= 0.0f)
                {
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
            case kSustain:
                st.level = sustain;
                if (!sustainOn)
                {
                    st.stage = kRelease;
                    st.aux = st.level / release;
                }
                break;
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
    const bool logScale = c.n.options[1] != 0;
    const float rise = times ? clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.0005f, 5.0f) : 0.01f;
    const float fall = times ? clampf(paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), 0.0005f, 5.0f) : 0.1f;
    const float cr = 1.0f - std::exp(-1.0f / (rise * c.sr));
    const float cf = 1.0f - std::exp(-1.0f / (fall * c.sr));
    float y = c.st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? std::fabs(in[i]) : 0.0f;
        y += (x > y ? cr : cf) * (x - y);
        // Log scale: the level in dB mapped from -60..0 dB to 0..1
        c.out[0][i] = logScale ? clampf(1.0f + 0.016666667f * 6.0205999f * fastLog2(y + 1e-9f), 0.0f, 1.0f) : y;
    }
    c.st.z1 = (std::fabs(y) > 1e-15f) ? y : 0.0f;
}

// Value: the parameter is in volts, -10..10 V (10 V = CV 1.0, plus CV); range option 0 limits the output to
// 0..1, option 1 allows -1..1.
void renderValue(Ctx& c)
{
    const Param& v = c.n.p[0];
    const float* cv = c.cv(v);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        // The knob is the output level itself; a connected control adds to it.
        c.out[0][i] = paramValue(v, 0.0f) + (cv != nullptr ? cv[i] : 0.0f);
    }
}

// Inverter: out = bias - in.
void renderInvert(Ctx& c)
{
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        c.out[0][i] = (in != nullptr ? -in[i] : 0.0f) + paramValue(c.n.p[0], 0.0f) + (cv != nullptr && c.n.p[0].span != 0.0f ? cv[i] : 0.0f);
    }
}

// ---------------------------------------------------------------- clock and sequencing blocks

inline bool risingEdge(float now, float& prev)
{
    const bool edge = now > 0.5f && prev <= 0.5f;
    prev = now;
    return edge;
}

// Clock Divider. Output: a 0/1 clock at (input rate x dividend / divisor) with an adjustable duty
// cycle, where the input rate is the tempo in beats per minute (Tempo input) or the rate of the taps
// (Tap input). Dividend, divisor and duty are CV targets (sampled every 32 samples). Reset: a rising
// edge restarts the cycle (output goes high). Parameter slots: tempo, dividend, divisor, duty;
// inputs: tempo CV, tap, reset, dividend CV, divisor CV, duty CV.
void renderClock(Ctx& c)
{
    const bool tap = c.n.options[0] != 0;
    const float* cvTempo = tap ? nullptr : c.cv(c.n.p[0]);
    const float* tapIn = c.in[1];
    const float* resetIn = c.in[2];
    const float* cvDividend = c.cv(c.n.p[1]);
    const float* cvDivisor = c.cv(c.n.p[2]);
    const float* cvDuty = c.cv(c.n.p[3]);
    const float fixedHz = paramValue(c.n.p[0], 0.0f) / 60.0f;
    State& st = c.st; // stage: a tap has been seen; aux: samples since the last tap; held: tap period
    float prevReset = st.z1, prevTap = st.z2;
    float mult = 1.0f, duty = 0.5f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if ((i & 31u) == 0)
        {
            const float dividend = std::round(clampf(paramValueAt(c.n.p[1], cvDividend, i), 1.0f, 32.0f));
            const float divisor = std::round(clampf(paramValueAt(c.n.p[2], cvDivisor, i), 1.0f, 32.0f));
            mult = dividend / divisor;
            duty = clampf(paramValueAt(c.n.p[3], cvDuty, i) * 0.01f, 0.01f, 0.99f);
        }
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
        c.out[0][i] = (hz > 0.0f && st.phase < duty) ? 1.0f : 0.0f;
        st.phase += hz / c.sr;
        if (st.phase >= 1.0f)
        {
            st.phase -= 1.0f;
        }
    }
    st.z1 = prevReset;
    st.z2 = prevTap;
}

// Sequencer: one track of up to eight steps; step values are plain numbers (-10..10).
// Mode Gate: each rising edge on Gate In (above 0.5) advances to the next step; the first edge after the
// start or a restart plays step 1. Restart (option) rewinds so the next clock plays step 1.
// Mode Index: the Index input selects the step; 0..1 covers all steps. Output Stepped plays the step the
// index falls in, Interp blends linearly between neighbouring steps (step 1 at 0, the last step at 1; with
// Wrap the last step blends back into the first). Without Wrap the index is clamped to 0..1; with Wrap it
// is wrapped into it, so negative values run the sequence backwards.
// Gate (option): high while the step value is above 0 (Gate mode: and the clock is high), so 0 is a rest.
// Trig (option): a 5 ms pulse whenever the played step changes.
// Options (order): steps, restart, gate out, mode, output, wrap, trig out.
void renderSeq(Ctx& c)
{
    const float* clk = c.in[0];
    const float* restart = c.in[1];
    const float* index = c.in[2];
    State& st = c.st; // stage: position; reserved: started; aux: trigger samples left
    const int steps = static_cast<int>(clampf(static_cast<float>(c.n.options[0]) + 1.0f, 1.0f, 8.0f));
    const bool indexMode = c.n.options[3] != 0;
    const bool interp = c.n.options[4] != 0;
    const bool wrap = c.n.options[5] != 0;
    const bool wantGate = (c.outMask & 2) != 0;
    const bool wantTrig = (c.outMask & 4) != 0;
    float vals[8];
    for (int k = 0; k < 8; ++k)
    {
        vals[k] = paramValue(c.n.p[k], 0.0f);
    }
    float prevClk = st.z1, prevRestart = st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float g = clk != nullptr ? clk[i] : 0.0f;
        bool changed = false;
        float v;
        if (indexMode)
        {
            float x = index != nullptr ? index[i] : 0.0f;
            x = wrap ? x - std::floor(x) : clampf(x, 0.0f, 1.0f);
            int at = static_cast<int>(x * static_cast<float>(steps));
            at = at > steps - 1 ? steps - 1 : (at < 0 ? 0 : at);
            if (interp && steps > 1)
            {
                const float f = wrap ? x * static_cast<float>(steps) : x * static_cast<float>(steps - 1);
                int a = static_cast<int>(f);
                a = a > steps - 1 ? steps - 1 : a;
                const float frac = f - static_cast<float>(a);
                const int b = wrap ? (a + 1) % steps : (a + 1 > steps - 1 ? steps - 1 : a + 1);
                v = vals[a] + (vals[b] - vals[a]) * frac;
            }
            else
            {
                v = vals[at];
            }
            if (st.reserved != 0 && at != st.stage)
            {
                changed = true;
            }
            st.reserved = 1;
            st.stage = static_cast<uint8_t>(at);
        }
        else
        {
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
                changed = true;
            }
            v = vals[st.stage % steps];
        }
        c.out[0][i] = v;
        if (wantGate)
        {
            c.out[1][i] = (st.reserved != 0 && (indexMode || g > 0.5f) && v > 0.0f) ? 1.0f : 0.0f;
        }
        if (wantTrig)
        {
            if (changed)
            {
                st.aux = 0.005f * c.sr;
            }
            c.out[2][i] = st.aux > 0.0f ? 1.0f : 0.0f;
            st.aux = st.aux > 0.0f ? st.aux - 1.0f : 0.0f;
        }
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

// ------------------------------------------------------------------------------ new modules

// Tracker Clock (the ZOIA's MIDI Clock In layout). Follows the Tracker's tempo (its own BPM, or the
// tempo it measures from incoming MIDI clock). Outputs: 0 quarter (beat x modifier, 50 % duty), 1 clock
// (24 per beat), 2 reset (5 ms pulse when the transport starts), 3 run (high while playing). The clock
// follows one timeline per block (PatchEngine::advanceClock): free-running at the Tracker's tempo, and
// locked to the individual MIDI clock pulses (24 per quarter) while they arrive; it restarts from tick 0
// when the transport starts.
void renderTrackerClock(Ctx& c)
{
    static const float kBeat[11] = { 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 12.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 1.0f / 12.0f };
    const float mult = kBeat[c.n.options[3] > 10 ? 10 : c.n.options[3]];
    const float dtQuarter = c.tickRate * mult * (1.0f / 24.0f);
    const bool wantClock = (c.outMask & 2) != 0, wantReset = (c.outMask & 4) != 0, wantRun = (c.outMask & 8) != 0;
    float p = static_cast<float>(std::fmod(c.tick * static_cast<double>(mult) * (1.0 / 24.0), 1.0));
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        c.out[0][i] = p < 0.5f ? 1.0f : 0.0f;
        p += dtQuarter;
        if (p >= 1.0f) p -= 1.0f;
    }
    if (wantClock)
    {
        float q = static_cast<float>(std::fmod(c.tick, 1.0));
        for (uint32_t i = 0; i < c.frames; ++i)
        {
            c.out[1][i] = q < 0.5f ? 1.0f : 0.0f;
            q += c.tickRate;
            if (q >= 1.0f) q -= 1.0f;
        }
    }
    if (wantReset)
    {
        for (uint32_t i = 0; i < c.frames; ++i)
        {
            c.out[2][i] = static_cast<float>(i) < c.resetLeft ? 1.0f : 0.0f;
        }
    }
    if (wantRun)
    {
        const float v = c.running ? 1.0f : 0.0f;
        for (uint32_t i = 0; i < c.frames; ++i) c.out[3][i] = v;
    }
}

// Audio Input: the Tracker's line input (staged into Work::audioIn by the firmware).
void renderAudioIn(Ctx& c, const float* inL, const float* inR)
{
    std::memcpy(c.out[0], inL, c.frames * sizeof(float));
    if ((c.outMask & 2) != 0)
    {
        std::memcpy(c.out[1], inR, c.frames * sizeof(float));
    }
}

constexpr float kDelayMaxMs[8] = { 100.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 11800.0f };

// Delay Line. Options: max time, tap tempo, interpolation. With Interp on the delay time glides to
// its target (pitch slides, as on the ZOIA) and reads are linearly interpolated; off jumps and reads
// the nearest sample. Tap tempo: the delay time is the interval between taps (+ Mod, 1.0 = 100 ms).
// Samples are stored as 16-bit integers. Parameter slot 0 = time; inputs: in, time CV, mod, tap.
void renderDelay(Ctx& c)
{
    float* out = c.out[0];
    if (c.delay == nullptr)
    {
        std::memset(out, 0, c.frames * sizeof(float));
        return;
    }
    State& st = c.st; // pos/filled: ring state; z1: current delay (samples); z2: previous tap level;
                      // held: tap interval (samples); aux: samples since the last tap; reserved: init
    const float* in = c.in[0];
    const float* mod = c.in[3];
    const float* tapIn = c.in[4];
    const bool tap = c.n.options[1] != 0;
    const bool pitch = c.n.options[3] != 0; // Time Mode: delay = 1 / frequency, CV is 1.0 per octave
    const bool interp = c.n.options[2] != 0;
    const float maxDelay = std::fmin(kDelayMaxMs[c.n.options[0] > 7 ? 7 : c.n.options[0]] * 0.001f * c.sr,
                                     static_cast<float>(kDelayLength - 4));
    float target;
    if (tap)
    {
        target = st.held;
    }
    else if (pitch)
    {
        const float* pcv = c.cv(c.n.p[1]); // pitch CV: 1.0 per octave above the Pitch knob
        target = c.sr / clampf(paramValue(c.n.p[1], 0.0f) * fastExp2(clampf(pcv != nullptr ? pcv[0] : 0.0f, -10.0f, 10.0f)), 1.0f, 20000.0f);
    }
    else
    {
        target = paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) * 0.001f * c.sr;
    }
    if (st.reserved == 0)
    {
        st.reserved = 1;
        st.z1 = clampf(target, 1.0f, maxDelay);
    }
    const float glide = interp ? 0.0015f : 1.0f;
    const float modScale = 0.1f * c.sr;
    int16_t* buf = c.delay;
    constexpr uint32_t kMask = kDelayLength - 1;
    uint32_t wp = st.pos;
    float cur = st.z1, prevTap = st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (tap)
        {
            if (tapIn != nullptr && risingEdge(tapIn[i], prevTap))
            {
                if (st.aux > 8.0f && st.stage != 0)
                {
                    st.held = st.aux;
                }
                st.stage = 1;
                st.aux = 0.0f;
            }
            st.aux += 1.0f;
            target = st.held + (mod != nullptr ? mod[i] * modScale : 0.0f);
        }
        const float tgt = clampf(target, 1.0f, maxDelay);
        cur += (tgt - cur) * glide;
        const float x = in != nullptr ? clampf(in[i], -1.0f, 1.0f) : 0.0f;
        buf[wp] = static_cast<int16_t>(x * 32767.0f);
        const uint32_t di = static_cast<uint32_t>(cur);
        float y = 0.0f;
        if (di < st.filled)
        {
            const float a = static_cast<float>(buf[(wp - di) & kMask]);
            if (interp)
            {
                const float b = static_cast<float>(buf[(wp - di - 1) & kMask]);
                y = (a + (b - a) * (cur - static_cast<float>(di))) * (1.0f / 32768.0f);
            }
            else
            {
                y = a * (1.0f / 32768.0f);
            }
        }
        out[i] = y;
        wp = (wp + 1) & kMask;
        if (st.filled < kDelayLength)
        {
            ++st.filled;
        }
    }
    st.pos = wp;
    st.z1 = cur;
    st.z2 = prevTap;
}

// Audio Mixer: 2-4 channels, mono or stereo (L and R inputs per channel), optional pan (a balance for
// stereo channels: unity at centre, the far side falls away). Gains in dB are applied in 16-sample
// segments. Parameter slots: gain 1..4, pan 1..4. Inputs: audio (L1, R1, L2, ...), gain CVs, pan CVs.
void renderMixer(Ctx& c)
{
    const int n = c.n.options[0] + 2;
    const bool stereo = c.n.options[1] != 0;
    const bool pan = stereo && c.n.options[2] != 0;
    float* oL = c.out[0];
    float* oR = c.out[1];
    std::memset(oL, 0, c.frames * sizeof(float));
    if (stereo)
    {
        std::memset(oR, 0, c.frames * sizeof(float));
    }
    for (int k = 0; k < n; ++k)
    {
        const float* l = c.in[2 * k];
        const float* r = stereo ? c.in[2 * k + 1] : nullptr;
        if (l == nullptr && r == nullptr)
        {
            continue;
        }
        const Param& g = c.n.p[k];
        const Param& pn = c.n.p[4 + k];
        const float* cvG = c.cv(g);
        const float* cvP = pan ? c.cv(pn) : nullptr;
        for (uint32_t seg = 0; seg < c.frames; seg += 16)
        {
            const float db = paramValueAt(g, cvG, seg);
            const float gain = db <= -99.5f ? 0.0f : fastExp2(db * 0.16609640f);
            float gl = gain, gr = gain;
            if (pan)
            {
                const float p = clampf(paramValueAt(pn, cvP, seg) * 0.01f, 0.0f, 1.0f);
                gl *= std::fmin(1.0f, 1.41421356f * sineOfPhase(0.25f - 0.25f * p));
                gr *= std::fmin(1.0f, 1.41421356f * sineOfPhase(0.25f * p));
            }
            const uint32_t end = seg + 16 < c.frames ? seg + 16 : c.frames;
            if (l != nullptr)
            {
                for (uint32_t i = seg; i < end; ++i) oL[i] += l[i] * gl;
            }
            if (r != nullptr)
            {
                for (uint32_t i = seg; i < end; ++i) oR[i] += r[i] * gr;
            }
        }
    }
}

// Audio Panner. Pan 0..100 % (0 = all to Out 1, 100 = all to Out 2). One source feeds both outputs;
// with two sources In 1 goes to Out 1 and In 2 to Out 2 (so pan acts as a balance). Pan types: equal
// power, linear, and -4.5 dB at the centre (the geometric mean of the two).
void renderPanner(Ctx& c)
{
    const bool two = c.n.options[0] != 0;
    const int type = c.n.options[1];
    const float* in1 = c.in[0];
    const float* in2 = two ? c.in[1] : c.in[0];
    const Param& pan = c.n.p[0];
    const float* cvPan = c.cv(pan);
    for (uint32_t seg = 0; seg < c.frames; seg += 16)
    {
        const float p = clampf(paramValueAt(pan, cvPan, seg) * 0.01f, 0.0f, 1.0f);
        float g1, g2;
        if (type == 1)
        {
            g1 = 1.0f - p;
            g2 = p;
        }
        else
        {
            g1 = sineOfPhase(0.25f - 0.25f * p);
            g2 = sineOfPhase(0.25f * p);
            if (type == 2)
            {
                g1 = std::sqrt(g1 * (1.0f - p));
                g2 = std::sqrt(g2 * p);
            }
        }
        const uint32_t end = seg + 16 < c.frames ? seg + 16 : c.frames;
        for (uint32_t i = seg; i < end; ++i)
        {
            c.out[0][i] = in1 != nullptr ? in1[i] * g1 : 0.0f;
            c.out[1][i] = in2 != nullptr ? in2[i] * g2 : 0.0f;
        }
    }
}

// Slew Limiter: linear slew, the seconds a full 1.0 swing takes. Linked: one rate; separate: rising
// and falling. Parameter slots: rate, rising, falling (read once per block).
void renderCvFilter(Ctx& c);

// Mode option (options[1]): 0 = linear slew, 1 = logarithmic one-pole filter (the ZOIA CV Filter).
void renderSlew(Ctx& c)
{
    if (c.n.options[1] != 0)
    {
        renderCvFilter(c);
        return;
    }
    const bool separate = c.n.options[0] != 0;
    const float* in = c.in[0];
    const float tUp = clampf(paramValueAt(c.n.p[separate ? 1 : 0], c.cv(c.n.p[separate ? 1 : 0]), 0), 0.001f, 10.0f);
    const float tDown = separate ? clampf(paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0), 0.001f, 10.0f) : tUp;
    const float up = 1.0f / (tUp * c.sr), down = 1.0f / (tDown * c.sr);
    float y = c.st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float d = (in != nullptr ? in[i] : 0.0f) - y;
        y += d > up ? up : (d < -down ? -down : d);
        c.out[0][i] = y;
    }
    c.st.z1 = y;
}


// Quantizer: the pitch CV is 1.0 per octave (1 semitone = 1/12). Key (A..G#) and Scale are parameters with
// CV. The output is the nearest note that is in the scale.
void renderQuantizer(Ctx& c)
{
    static const uint16_t kScaleMask[5] = {
        0xFFF,                                                   // chromatic
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),  // major
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),  // natural minor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),  // harmonic minor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11) }; // melodic minor (up)
    const int key = static_cast<int>(clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.0f, 11.0f) + 0.5f);
    const int scale = static_cast<int>(clampf(paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), 0.0f, 4.0f) + 0.5f);
    const int root = key; // the note CV has A = 0, and the key choices start at A
    uint16_t mask = 0;
    for (int d = 0; d < 12; ++d)
    {
        if (kScaleMask[scale] & (1 << d)) mask |= static_cast<uint16_t>(1 << ((d + root) % 12));
    }
    const float* in = c.in[0];
    float last = 1e9f, lastOut = 0.0f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        if (x != last)
        {
            const float semis = x * 12.0f;
            const int n0 = static_cast<int>(std::floor(semis + 0.5f));
            int best = n0;
            for (int k = 0; k <= 6; ++k)
            {
                const int lo = n0 - k, hi = n0 + k;
                const bool okLo = (mask >> (((lo % 12) + 12) % 12)) & 1;
                const bool okHi = (mask >> (((hi % 12) + 12) % 12)) & 1;
                if (okLo && okHi) { best = (semis - static_cast<float>(lo) <= static_cast<float>(hi) - semis) ? lo : hi; break; }
                if (okLo) { best = lo; break; }
                if (okHi) { best = hi; break; }
            }
            last = x;
            lastOut = static_cast<float>(best) * (1.0f / 12.0f);
        }
        c.out[0][i] = lastOut;
    }
}

// Comparator: high while In + is above In -.
void renderComparator(Ctx& c)
{
    const float* a = c.in[0];
    const float* b = c.in[1];
    const float low = c.n.options[0] != 0 ? -1.0f : 0.0f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        c.out[0][i] = (a != nullptr ? a[i] : 0.0f) > (b != nullptr ? b[i] : 0.0f) ? 1.0f : low;
    }
}

// Flip Flop: toggles on every rising edge of the input. State: z1 previous input, z2 output.
void renderFlipFlop(Ctx& c)
{
    const float* in = c.in[0];
    float prev = c.st.z1, y = c.st.z2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (in != nullptr && risingEdge(in[i], prev))
        {
            y = y > 0.5f ? 0.0f : 1.0f;
        }
        c.out[0][i] = y;
    }
    c.st.z1 = prev;
    c.st.z2 = y;
}

void renderRectify(Ctx& c)
{
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    for (uint32_t i = 0; i < c.frames; ++i) c.out[0][i] = std::fabs((in != nullptr ? in[i] : 0.0f) - (paramValue(c.n.p[0], 0.0f) + (cv != nullptr && c.n.p[0].span != 0.0f ? cv[i] : 0.0f)));
}

// CV Filter: one-pole low-pass, time constant in seconds (linked, or separate rise and fall).
void renderCvFilter(Ctx& c)
{
    const bool separate = c.n.options[0] != 0;
    const float* in = c.in[0];
    const float tUp = clampf(paramValueAt(c.n.p[separate ? 1 : 0], c.cv(c.n.p[separate ? 1 : 0]), 0), 0.001f, 10.0f);
    const float tDown = separate ? clampf(paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0), 0.001f, 10.0f) : tUp;
    const float up = 1.0f - std::exp(-1.0f / (tUp * c.sr)), down = 1.0f - std::exp(-1.0f / (tDown * c.sr));
    float y = c.st.z1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        y += (x - y) * (x > y ? up : down);
        c.out[0][i] = y;
    }
    if (!(std::fabs(y) > 1e-15f) || !(std::fabs(y) < 1e6f)) y = 0.0f;
    c.st.z1 = y;
}

// MIDI Notes In. Options (value order): 0 channel (0 = Omni), 1 voices - 1, 2 priority (newest, oldest,
// highest, lowest, round robin), 3 velocity out, 4 low note, 5 high note, 6 trigger out. Outputs:
// note k = 2k, gate k = 2k + 1 (k = 0..7), 16 velocity, 17 trigger. Note CV = (note - 69) / 12 (A4 = 0, 1.0 per octave: an oscillator at 440 Hz plays concert pitch).
// Events take effect at the start of the block. A voice that is taken over while held drops its gate
// for 16 samples so that envelopes retrigger.
void renderMidiNotes(Ctx& c)
{
    State& st = c.st;
    const uint8_t channel = c.n.options[0];
    const uint8_t voices = static_cast<uint8_t>(c.n.options[1] + 1);
    const uint8_t prio = c.n.options[2];
    const uint8_t low = c.n.options[4], high = c.n.options[5];
    const float trigSamples = 0.005f * c.sr;
    for (uint8_t e = 0; e < c.eventCount; ++e)
    {
        const MidiEvent& ev = c.events[e];
        if (ev.kind != 0 || (channel != 0 && ev.channel != channel) || ev.note < low || ev.note > high)
        {
            continue;
        }
        if (!ev.on)
        {
            for (uint8_t v = 0; v < voices; ++v)
            {
                if ((st.vgate & (1u << v)) && st.vnote[v] == ev.note)
                {
                    st.vgate = static_cast<uint8_t>(st.vgate & ~(1u << v));
                }
            }
            continue;
        }
        int pick = -1;
        for (uint8_t v = 0; v < voices; ++v) // the same note again: retrigger its voice
        {
            if ((st.vgate & (1u << v)) && st.vnote[v] == ev.note)
            {
                pick = v;
                break;
            }
        }
        if (pick < 0)
        {
            for (uint8_t k = 0; k < voices && pick < 0; ++k) // a free voice (round robin starts after the last)
            {
                const uint8_t v = static_cast<uint8_t>(prio == 4 ? (st.vrr + k) % voices : k);
                if (!(st.vgate & (1u << v)))
                {
                    pick = v;
                }
            }
        }
        if (pick < 0) // all voices held: the priority decides who is given up
        {
            int oldest = 0, lowest = 0, highest = 0;
            for (uint8_t v = 1; v < voices; ++v)
            {
                if (st.vage[v] < st.vage[oldest]) oldest = v;
                if (st.vnote[v] < st.vnote[lowest]) lowest = v;
                if (st.vnote[v] > st.vnote[highest]) highest = v;
            }
            switch (prio)
            {
                case 0: pick = oldest; break;                                   // newest notes win
                case 1: pick = -1; break;                                       // oldest notes win
                case 2: pick = ev.note > st.vnote[lowest] ? lowest : -1; break; // highest notes win
                case 3: pick = ev.note < st.vnote[highest] ? highest : -1; break; // lowest notes win
                default: pick = st.vrr % voices; break;
            }
            if (pick < 0)
            {
                continue;
            }
            st.vretrig = static_cast<uint8_t>(st.vretrig | (1u << pick));
        }
        else if (st.vgate & (1u << pick))
        {
            st.vretrig = static_cast<uint8_t>(st.vretrig | (1u << pick)); // same note struck again
        }
        st.vnote[pick] = ev.note;
        st.vage[pick] = ++st.vseq;
        st.vgate = static_cast<uint8_t>(st.vgate | (1u << pick));
        st.vvel = static_cast<float>(ev.velocity) * (1.0f / 127.0f);
        st.vtrig = trigSamples;
        st.vrr = static_cast<uint8_t>((pick + 1) % voices);
    }
    const uint32_t retrigLen = c.frames < 16u ? c.frames : 16u;
    // Greedy: idle voices double up the held notes, oldest first, so that every output plays.
    uint8_t heldOrder[8];
    uint8_t heldCount = 0;
    for (uint8_t v = 0; v < voices; ++v)
    {
        if (st.vgate & (1u << v)) heldOrder[heldCount++] = v;
    }
    for (uint8_t a = 1; a < heldCount; ++a) // insertion sort by age
    {
        const uint8_t key = heldOrder[a];
        int b = a - 1;
        while (b >= 0 && st.vage[heldOrder[b]] > st.vage[key])
        {
            heldOrder[b + 1] = heldOrder[b];
            --b;
        }
        heldOrder[b + 1] = key;
    }
    const bool greedy = c.n.options[7] != 0 && heldCount > 0 && heldCount < voices;
    uint8_t idleIndex = 0;
    for (uint8_t v = 0; v < 8; ++v)
    {
        if (v >= voices)
        {
            continue;
        }
        uint8_t src = v; // the voice whose note and gate this output plays
        if (greedy && !(st.vgate & (1u << v)))
        {
            src = heldOrder[idleIndex++ % heldCount];
        }
        if (c.outMask & (1u << (2 * v)))
        {
            const float cv = (static_cast<float>(st.vnote[src]) - 69.0f) * (1.0f / 12.0f);
            for (uint32_t i = 0; i < c.frames; ++i) c.out[2 * v][i] = cv;
        }
        if (c.outMask & (1u << (2 * v + 1)))
        {
            const bool on = (st.vgate & (1u << src)) != 0;
            const uint32_t drop = (on && (st.vretrig & (1u << src))) ? retrigLen : 0;
            for (uint32_t i = 0; i < c.frames; ++i) c.out[2 * v + 1][i] = (on && i >= drop) ? 1.0f : 0.0f;
        }
    }
    st.vretrig = 0;
    if (c.outMask & (1u << 16))
    {
        for (uint32_t i = 0; i < c.frames; ++i) c.out[16][i] = st.vvel;
    }
    if (c.outMask & (1u << 17))
    {
        for (uint32_t i = 0; i < c.frames; ++i) c.out[17][i] = static_cast<float>(i) < st.vtrig ? 1.0f : 0.0f;
    }
    st.vtrig = st.vtrig > static_cast<float>(c.frames) ? st.vtrig - static_cast<float>(c.frames) : 0.0f;
}

// Steps: an input quantised to 2..63 evenly spaced levels across 0..1 (or -1..1).
void renderSteps(Ctx& c)
{
    const float* in = c.in[0];
    const bool bipolar = c.n.options[0] != 0;
    const float* cv = c.cv(c.n.p[0]);
    float n = clampf(std::floor(paramValueAt(c.n.p[0], cv, 0) + 0.5f), 2.0f, 63.0f);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (cv != nullptr && (i & 15) == 0)
        {
            n = clampf(std::floor(paramValueAt(c.n.p[0], cv, i) + 0.5f), 2.0f, 63.0f);
        }
        float x = in != nullptr ? in[i] : 0.0f;
        const float u = bipolar ? clampf((x + 1.0f) * 0.5f, 0.0f, 1.0f) : clampf(x, 0.0f, 1.0f);
        const float q = std::fmin(std::floor(u * n), n - 1.0f) / (n - 1.0f);
        c.out[0][i] = bipolar ? 2.0f * q - 1.0f : q;
    }
}

// CV Mixer: up to 5 inputs with attenuators (-100..100 %); summed, or divided by the channel count.
void renderCvMixer(Ctx& c)
{
    const int n = c.n.options[0] + 1;
    const float norm = c.n.options[1] != 0 ? 1.0f / static_cast<float>(n) : 1.0f;
    std::memset(c.out[0], 0, c.frames * sizeof(float));
    for (int k = 0; k < n; ++k)
    {
        const float* x = c.in[k];
        if (x == nullptr)
        {
            continue;
        }
        const float* cv = c.cv(c.n.p[k]);
        if (cv == nullptr)
        {
            const float g = clampf(paramValueAt(c.n.p[k], nullptr, 0) * 0.01f, -1.0f, 1.0f) * norm;
            for (uint32_t i = 0; i < c.frames; ++i) c.out[0][i] += x[i] * g;
        }
        else
        {
            for (uint32_t i = 0; i < c.frames; ++i)
            {
                c.out[0][i] += x[i] * clampf(paramValueAt(c.n.p[k], cv, i) * 0.01f, -1.0f, 1.0f) * norm;
            }
        }
    }
}

// Tap to CV: the interval between two rising edges mapped to 0..1 over a min..max time range.
// State: z1 previous input, aux samples since the last tap, stage 1 once a tap has been seen, level output.
void renderTapCv(Ctx& c)
{
    State& st = c.st;
    const float* in = c.in[0];
    const bool range = c.n.options[0] != 0;
    const bool expo = c.n.options[1] != 0;
    const float tMin = range ? clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.01f, 10.0f) : 0.05f;
    float tMax = range ? clampf(paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), 0.01f, 10.0f) : 2.0f;
    if (tMax <= tMin * 1.001f) tMax = tMin * 1.001f;
    float prev = st.z1, level = st.level, since = st.aux;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        since += 1.0f;
        if (in != nullptr && risingEdge(in[i], prev))
        {
            if (st.stage != 0)
            {
                const float t = since / c.sr;
                level = expo ? std::log(clampf(t, tMin, tMax) / tMin) / std::log(tMax / tMin)
                             : clampf((t - tMin) / (tMax - tMin), 0.0f, 1.0f);
            }
            st.stage = 1;
            since = 0.0f;
        }
        c.out[0][i] = level;
    }
    st.z1 = prev;
    st.level = level;
    st.aux = since > 1.0e7f ? 1.0e7f : since;
}

// Bit Crusher: rounds the signal to 2^bits levels across -1..1 (0 bits: silence below full scale).
void renderBitCrusher(Ctx& c)
{
    const float* in = c.in[0];
    const bool fractions = c.n.options[0] != 0;
    const float* cv = c.cv(c.n.p[0]);
    float step = 0.0f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (i == 0 || (cv != nullptr && (i & 15) == 0))
        {
            float bits = clampf(paramValueAt(c.n.p[0], cv, i), 0.0f, 31.0f);
            if (!fractions) bits = std::floor(bits + 0.5f);
            step = 2.0f / std::exp2(bits);
        }
        const float x = in != nullptr ? in[i] : 0.0f;
        c.out[0][i] = step < 1.0e-6f ? x : std::floor(x / step + 0.5f) * step;
    }
}

// Audio Balance: a linear crossfade between source 1 and source 2, mono or stereo (L/R pairs).
void renderBalance(Ctx& c)
{
    const bool stereo = c.n.options[0] != 0;
    const float* cv = c.cv(c.n.p[0]);
    const float* a[2] = { c.in[0], stereo ? c.in[1] : nullptr };
    const float* b[2] = { c.in[2], stereo ? c.in[3] : nullptr };
    const int chans = stereo ? 2 : 1;
    for (int ch = 0; ch < chans; ++ch)
    {
        if (ch == 1 && (c.outMask & 2) == 0)
        {
            break;
        }
        for (uint32_t i = 0; i < c.frames; ++i)
        {
            const float m = clampf(paramValueAt(c.n.p[0], cv, cv != nullptr ? i : 0) * 0.01f, 0.0f, 1.0f);
            const float x = a[ch] != nullptr ? a[ch][i] : 0.0f;
            const float y = b[ch] != nullptr ? b[ch][i] : 0.0f;
            c.out[ch][i] = x + (y - x) * m;
        }
    }
}

// Selection of an In/Out Switch: the index from Select (0..100 %, split evenly), per sample.
inline int switchIndex(float selectPercent, int n)
{
    const int idx = static_cast<int>(clampf(selectPercent * 0.01f, 0.0f, 0.99999f) * static_cast<float>(n));
    return idx >= n ? n - 1 : idx;
}

// In Switch: passes one of 2-8 inputs. The audio version cross-fades over 32 samples (state: sw[k] gains).
void renderInSwitch(Ctx& c, bool audio)
{
    State& st = c.st;
    const int n = c.n.options[0] + 2;
    const float* cv = c.cv(c.n.p[0]);
    const float rate = audio ? 1.0f / 32.0f : 1.0f;
    int idx = switchIndex(paramValueAt(c.n.p[0], cv, 0), n);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (cv != nullptr)
        {
            idx = switchIndex(paramValueAt(c.n.p[0], cv, i), n);
        }
        float y = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            float& g = st.sw[k];
            const float target = k == idx ? 1.0f : 0.0f;
            g += g < target ? (target - g < rate ? target - g : rate) : -(g - target < rate ? g - target : rate);
            if (g != 0.0f && c.in[k] != nullptr) y += c.in[k][i] * g;
        }
        c.out[0][i] = y;
    }
}

// Out Switch: routes the input to one of 2-8 outputs; the others are 0.
void renderOutSwitch(Ctx& c, bool audio)
{
    State& st = c.st;
    const int n = c.n.options[0] + 2;
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    const float rate = audio ? 1.0f / 32.0f : 1.0f;
    int idx = switchIndex(paramValueAt(c.n.p[0], cv, 0), n);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (cv != nullptr)
        {
            idx = switchIndex(paramValueAt(c.n.p[0], cv, i), n);
        }
        const float x = in != nullptr ? in[i] : 0.0f;
        for (int k = 0; k < n; ++k)
        {
            float& g = st.sw[k];
            const float target = k == idx ? 1.0f : 0.0f;
            g += g < target ? (target - g < rate ? target - g : rate) : -(g - target < rate ? g - target : rate);
            if (c.outMask & (1u << k)) c.out[k][i] = x * g;
        }
    }
}

// MIDI CC In: the value of one controller as a CV, ramped across the block. Options: channel
// (0 = Omni), controller, range (0 to 1 or -1 to 1). State: sw[0] the last value (0..1), z1 the last output.
void renderMidiCc(Ctx& c)
{
    State& st = c.st;
    const uint8_t channel = c.n.options[0], controller = c.n.options[1];
    const bool bipolar = c.n.options[2] != 0;
    float target = st.sw[0];
    for (uint8_t e = 0; e < c.eventCount; ++e)
    {
        const MidiEvent& ev = c.events[e];
        if (ev.kind == 1 && ev.note == controller && (channel == 0 || ev.channel == channel))
        {
            target = static_cast<float>(ev.velocity) * (1.0f / 127.0f);
        }
    }
    st.sw[0] = target;
    const float from = st.z1;
    const float to = bipolar ? 2.0f * target - 1.0f : target;
    const float inc = (to - from) / static_cast<float>(c.frames);
    float y = from;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        y += inc;
        c.out[0][i] = y;
    }
    st.z1 = to;
}

// Multiplier: the product of the connected inputs (0 when none is connected).
void renderMultiply(Ctx& c)
{
    const float* first = nullptr;
    float* out = c.out[0];
    for (uint8_t k = 0; k < 8; ++k)
    {
        const float* x = c.in[k];
        if (x == nullptr)
        {
            continue;
        }
        if (first == nullptr)
        {
            first = x;
            std::memcpy(out, x, c.frames * sizeof(float));
        }
        else
        {
            for (uint32_t i = 0; i < c.frames; ++i) out[i] *= x[i];
        }
    }
    if (first == nullptr)
    {
        std::memset(out, 0, c.frames * sizeof(float));
    }
}

// Compressor: feed-forward peak compressor. The detector is a one-pole rise/fall follower on the
// rectified key (the input, or the sidechain; stereo uses the larger of L and R); the gain computer
// (hard knee, threshold in dB, ratio X:1) runs every 8 samples and the gain is interpolated between.
// Without the Attack/Release/Ratio controls the values are fixed at 5 ms, 1.05 s and 10.5:1.
// Parameter slots: threshold, attack, release, ratio. Options: attack ctl, release ctl, ratio ctl,
// channels, sidechain. Inputs: in, in R, threshold CV, attack CV, release CV, ratio CV, sidechain.
void renderCompressor(Ctx& c)
{
    const bool stereo = c.n.options[3] != 0;
    const float* inL = c.in[0];
    const float* inR = stereo ? c.in[1] : nullptr;
    const float* key = (c.n.options[4] != 0 && c.in[6] != nullptr) ? c.in[6] : nullptr;
    const float thr = paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0);
    const float attackMs = c.n.options[0] ? paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0) : 5.0f;
    const float releaseS = c.n.options[1] ? paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0) : 1.05f;
    const float ratio = c.n.options[2] ? paramValueAt(c.n.p[3], c.cv(c.n.p[3]), 0) : 10.5f;
    const float ca = 1.0f - std::exp(-1.0f / (std::fmax(0.05f, attackMs) * 0.001f * c.sr));
    const float cr = 1.0f - std::exp(-1.0f / (std::fmax(0.005f, releaseS) * c.sr));
    const float slope = 1.0f - 1.0f / std::fmax(1.0f, ratio);
    float env = c.st.z1, gain = c.st.z2 > 0.0f ? c.st.z2 : 1.0f;
    float* outL = c.out[0];
    float* outR = c.out[1];
    const bool wantR = stereo && (c.outMask & 2) != 0;
    for (uint32_t seg = 0; seg < c.frames; seg += 8)
    {
        const uint32_t end = seg + 8 < c.frames ? seg + 8 : c.frames;
        for (uint32_t i = seg; i < end; ++i)
        {
            float det;
            if (key != nullptr)
            {
                det = std::fabs(key[i]);
            }
            else
            {
                det = inL != nullptr ? std::fabs(inL[i]) : 0.0f;
                if (inR != nullptr) det = std::fmax(det, std::fabs(inR[i]));
            }
            env += (det > env ? ca : cr) * (det - env);
        }
        const float levelDb = 6.0205999f * fastLog2(env + 1e-9f);
        const float over = levelDb - thr;
        const float target = over > 0.0f ? fastExp2(-over * slope * 0.16609640f) : 1.0f;
        const float step = (target - gain) * 0.125f;
        for (uint32_t i = seg; i < end; ++i)
        {
            gain += step;
            outL[i] = inL != nullptr ? inL[i] * gain : 0.0f;
            if (wantR) outR[i] = inR != nullptr ? inR[i] * gain : 0.0f;
        }
        gain = target;
    }
    c.st.z1 = std::fabs(env) > 1e-12f ? env : 0.0f;
    c.st.z2 = gain;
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
    // Group option: 0 = the master bus, 1..8 = a group bus (mixed into the master after its gain, see render()).
    const uint8_t groupOpt = c.n.options[2];
    if (groupOpt > 0 && groupOpt <= kGroups && c.work != nullptr)
    {
        left = c.work->group[groupOpt - 1][0];
        right = c.work->group[groupOpt - 1][1];
        __atomic_fetch_or(&c.work->groupUsed, static_cast<uint8_t>(1u << (groupOpt - 1)), __ATOMIC_RELAXED);
    }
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

// ------------------------------------------------------------------------------------- effects
//
// The modulation effects share one modulation source. Control option: 0 = rate (the rate parameter,
// a CV-driven frequency in Hz), 1 = tap tempo (the rate is the interval between taps on the control
// input, and a tap restarts the cycle), 2 = CV direct (the control input is the modulation, -1..1).
// Modulation memory lives in State::phase / aux / held / stage / z2; filter memories in State::fx.

inline float wrap01(float p)
{
    p -= std::floor(p);
    return p;
}

// Advances the modulation phase by one sample and returns it (0..1). Not used in CV-direct mode.
inline float modPhase(const Ctx& c, int mode, const Param& rate, const float* rateCv, const float* ctl,
                      uint32_t i)
{
    State& st = c.st;
    float dt;
    if (mode == 1)
    {
        if (ctl != nullptr && risingEdge(ctl[i], st.z2))
        {
            if (st.aux > 64.0f && st.stage != 0)
            {
                st.held = st.aux;
            }
            st.stage = 1;
            st.aux = 0.0f;
            st.phase = 0.0f;
        }
        st.aux += 1.0f;
        dt = st.held > 0.0f ? 1.0f / st.held : 2.0f / c.sr;
    }
    else
    {
        dt = paramValue(rate, rateCv != nullptr ? rateCv[i] : 0.0f) / c.sr;
    }
    dt = clampf(dt, 0.0f, 0.2f);
    float p = st.phase + dt;
    if (p >= 1.0f)
    {
        p -= 1.0f;
    }
    st.phase = p;
    return p;
}

inline float tanApprox(float x)
{
    const float x2 = x * x;
    return x * (1.0f + x2 * (0.33333334f + x2 * (0.13333334f + x2 * 0.053968254f)));
}

inline int16_t toS16(float x, float scale)
{
    const float v = x * scale + (x >= 0.0f ? 0.5f : -0.5f); // round to nearest: no bias toward zero
    return static_cast<int16_t>(v > 32767.0f ? 32767 : (v < -32768.0f ? -32768 : static_cast<int>(v)));
}

// Stores `x * scale` as 16 bits, carrying the rounding error into the next write to the same line
// (first-order error feedback). Plain rounding would hold small feedback values in a dead band and
// plain truncation would silence quiet tails early; this tracks the decay down to the noise floor.
inline int16_t toS16Fb(float x, float scale, float& err)
{
    float t = x * scale + err;
    t = t > 32767.0f ? 32767.0f : (t < -32768.0f ? -32768.0f : t);
    const float q = std::floor(t + 0.5f);
    err = clampf(t - q, -1.0f, 1.0f);
    return static_cast<int16_t>(q);
}

// Ring Modulator. Inputs: audio in, ext in, CV of frequency / duty / mix. Parameter slots: frequency,
// duty, mix. Options: waveform (sine, square, triangle, saw), duty control, ext audio in. The
// carrier is the module's own oscillator or, with Ext on, the signal on the ext input.
void renderRingMod(Ctx& c)
{
    const float* in = c.in[0];
    const float* ext = c.in[1];
    const Param& freq = c.n.p[0];
    const Param& duty = c.n.p[1];
    const Param& mix = c.n.p[2];
    const float* cvF = c.cv(freq);
    const float* cvD = c.cv(duty);
    const float* cvM = c.cv(mix);
    const int wave = c.n.options[0];
    const bool dutyOn = c.n.options[1] != 0;
    const bool useExt = c.n.options[2] != 0;
    State& st = c.st;
    float* out = c.out[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        float car;
        if (useExt)
        {
            car = ext != nullptr ? ext[i] : 0.0f;
        }
        else
        {
            const float dt = clampf(paramValue(freq, cvF != nullptr ? cvF[i] : 0.0f) / c.sr, 0.0f, 0.45f);
            const float pw = dutyOn ? clampf(paramValue(duty, cvD != nullptr ? cvD[i] : 0.0f) * 0.01f, 0.05f, 0.95f)
                                    : 0.5f;
            const float p = st.phase;
            switch (wave)
            {
                case 0: car = sineOfPhase(p); break;
                case 1:
                {
                    float p2 = p - pw;
                    if (p2 < 0.0f) p2 += 1.0f;
                    car = (p < pw ? 1.0f : -1.0f) + polyBlep(p, dt) - polyBlep(p2, dt);
                    break;
                }
                case 2: car = 1.0f - 4.0f * std::fabs(p - 0.5f); break;
                default: car = 2.0f * p - 1.0f - polyBlep(p, dt); break;
            }
            float np = p + dt;
            if (np >= 1.0f) np -= 1.0f;
            st.phase = np;
        }
        const float m = clampf(paramValue(mix, cvM != nullptr ? cvM[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        out[i] = x + (x * car - x) * m;
    }
}

// Tremolo shapes: unipolar gain curve (0 = quietest, 1 = loudest) from the phase. Options: fender'ish
// (a sine with flattened peaks), vox'ish (a raised sine squared: brief peaks, long dips), triangle,
// sine, square (smoothed by the caller).
inline float tremoloShape(int wave, float p)
{
    switch (wave)
    {
        case 0: return 0.5f + 0.5f * clampf(1.3f * sineOfPhase(p), -1.0f, 1.0f);
        case 1:
        {
            const float u = 0.5f + 0.5f * sineOfPhase(p);
            return u * u;
        }
        case 2: return p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
        case 3: return 0.5f + 0.5f * sineOfPhase(p);
        default: return p < 0.5f ? 1.0f : 0.0f;
    }
}

// Tremolo. Inputs: in L, in R, control, CV of rate / depth. Parameter slots: rate, depth. Options:
// channels (mono, mono to stereo = the right output is the opposite phase, stereo), control, waveform.
void renderTremolo(Ctx& c)
{
    const int chans = c.n.options[0];
    const int mode = c.n.options[1];
    const int wave = c.n.options[2];
    const float* inL = c.in[0];
    const float* inR = chans == 2 ? c.in[1] : nullptr;
    const float* ctl = c.in[2];
    const Param& rate = c.n.p[0];
    const Param& depth = c.n.p[1];
    const float* cvR = c.cv(rate);
    const float* cvD = c.cv(depth);
    State& st = c.st; // z1 / z2 (tap edge in z2 is used by modPhase): smoothed gains in fx[0], fx[1]
    float gl = st.fx[0], gr = st.fx[1];
    const bool smooth = wave == 4 && mode != 2;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float u, u2;
        if (mode == 2)
        {
            u = 0.5f + 0.5f * clampf(ctl != nullptr ? ctl[i] : 0.0f, -1.0f, 1.0f);
            u2 = 1.0f - u;
        }
        else
        {
            const float p = modPhase(c, mode, rate, cvR, ctl, i);
            u = tremoloShape(wave, p);
            u2 = chans == 1 ? tremoloShape(wave, wrap01(p + 0.5f)) : u;
        }
        const float d = clampf(paramValue(depth, cvD != nullptr ? cvD[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float tl = 1.0f - d * (1.0f - u);
        const float tr = 1.0f - d * (1.0f - u2);
        if (smooth)
        {
            gl += (tl - gl) * 0.05f;
            gr += (tr - gr) * 0.05f;
        }
        else
        {
            gl = tl;
            gr = tr;
        }
        const float xl = inL != nullptr ? inL[i] : 0.0f;
        c.out[0][i] = xl * gl;
        if (chans != 0)
        {
            const float xr = chans == 2 ? (inR != nullptr ? inR[i] : 0.0f) : xl;
            c.out[1][i] = xr * gr;
        }
    }
    st.fx[0] = gl;
    st.fx[1] = gr;
}

// Phaser. Inputs: in L, in R, control, CV of rate / resonance / width / mix. Parameter slots: rate,
// resonance, width, mix. Options: channels, control, stages (2, 4 ... 12). A chain of first-order
// all-pass filters is swept exponentially around 600 Hz by the modulation; width is the sweep depth
// (100 % = +-3 octaves). Mono to stereo: the right chain is swept in the opposite direction.
void renderPhaser(Ctx& c)
{
    const int chans = c.n.options[0];
    const int mode = c.n.options[1];
    const int stages = 2 * (c.n.options[2] + 1) > 12 ? 12 : 2 * (c.n.options[2] + 1);
    const float* in[2] = { c.in[0], chans == 2 ? c.in[1] : nullptr };
    const float* ctl = c.in[2];
    const Param& rate = c.n.p[0];
    const Param& res = c.n.p[1];
    const Param& width = c.n.p[2];
    const Param& mix = c.n.p[3];
    const float* cvRate = c.cv(rate);
    const float* cvRes = c.cv(res);
    const float* cvWidth = c.cv(width);
    const float* cvMix = c.cv(mix);
    State& st = c.st; // fx[0..11]: left all-pass memories, fx[12..23]: right, fx[24/25]: feedback
    const int sides = chans == 0 ? 1 : 2;
    const float pi = 3.14159265f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float s0, s1;
        if (mode == 2)
        {
            s0 = clampf(ctl != nullptr ? ctl[i] : 0.0f, -1.0f, 1.0f);
            s1 = -s0;
        }
        else
        {
            const float p = modPhase(c, mode, rate, cvRate, ctl, i);
            s0 = sineOfPhase(p);
            s1 = chans == 1 ? sineOfPhase(wrap01(p + 0.5f)) : s0;
        }
        const float fb = clampf(paramValue(res, cvRes != nullptr ? cvRes[i] : 0.0f) * 0.01f, 0.0f, 1.0f) * 0.92f;
        const float oct = clampf(paramValue(width, cvWidth != nullptr ? cvWidth[i] : 0.0f) * 0.03f, 0.0f, 3.0f);
        const float m = clampf(paramValue(mix, cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        for (int side = 0; side < sides; ++side)
        {
            const float s = side == 0 ? s0 : s1;
            const float f = clampf(600.0f * fastExp2(oct * s), 20.0f, 7000.0f);
            const float w = tanApprox(pi * f / c.sr);
            const float a = (1.0f - w) / (1.0f + w);
            float* z = st.fx + side * 12;
            const float dry = in[side] != nullptr ? in[side][i] : (side == 1 && in[0] != nullptr ? in[0][i] : 0.0f);
            float x = dry + fb * st.fx[24 + side];
            for (int k = 0; k < stages; ++k)
            {
                const float y = a * x + z[k];
                z[k] = x - a * y;
                x = y;
            }
            x = clampf(x, -4.0f, 4.0f);
            st.fx[24 + side] = x;
            c.out[side][i] = dry + (x - dry) * m;
        }
    }
}

// Chorus and Flanger: short modulated delay lines kept in one pool unit (two 4096-sample rings, left
// and right). Chorus parameter slots: rate, width, tone, mix; flanger: rate, regeneration, width, tone,
// mix. Inputs: in L, in R, control, then the CVs in parameter order. Options: channels (mono, mono to
// stereo, stereo), control (rate, tap, CV), type (chorus: single, dual voice; flanger: 1960s, 1970s,
// thru-zero). Tone is a tilt EQ on the wet signal in dB (0 = flat; the lows move by -dB/2 and the highs by +dB/2).
void renderModDelay(Ctx& c, bool flanger)
{
    const int chans = c.n.options[0];
    const int mode = c.n.options[1];
    const int type = c.n.options[2];
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 4096, kMask = kRing - 1;
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, 2 * kRing * sizeof(int16_t));
    }
    const float* in[2] = { c.in[0], chans == 2 ? c.in[1] : nullptr };
    const float* ctl = c.in[2];
    const Param& rate = c.n.p[0];
    const Param* regen = flanger ? &c.n.p[1] : nullptr;
    const Param& width = c.n.p[flanger ? 2 : 1];
    const Param& tone = c.n.p[flanger ? 3 : 2];
    const Param& mix = c.n.p[flanger ? 4 : 3];
    const float* cvRate = c.cv(rate);
    const float* cvRegen = regen != nullptr ? c.cv(*regen) : nullptr;
    const float* cvWidth = c.cv(width);
    const float* cvMix = c.cv(mix);
    const float* cvTone = c.cv(tone);
    const int sides = chans == 0 ? 1 : 2;
    // Delay law in samples: centre and sweep depth per 100 % width, per type.
    float centre, depthMax, dryDelay = 0.0f, regenSign = 1.0f;
    if (!flanger)
    {
        centre = 0.014f * c.sr;
        depthMax = 0.008f * c.sr;
    }
    else if (type == 0)
    {
        centre = 0.003f * c.sr;
        depthMax = 0.0024f * c.sr;
    }
    else if (type == 1)
    {
        centre = 0.0018f * c.sr;
        depthMax = 0.0015f * c.sr;
        regenSign = -1.0f;
    }
    else
    {
        dryDelay = 0.002f * c.sr;
        centre = dryDelay;
        depthMax = 0.0019f * c.sr;
    }
    const float tiltDb = paramValue(tone, cvTone != nullptr ? cvTone[0] : 0.0f); // negative: warmth, positive: highs
    const float gLo = fastExp2(-tiltDb * 0.08305f), gHi = fastExp2(tiltDb * 0.08305f);
    uint32_t wp = st.fxi[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float s0, s1, q0, q1; // modulation of each side; q = the second (quadrature) voice
        if (mode == 2)
        {
            s0 = clampf(ctl != nullptr ? ctl[i] : 0.0f, -1.0f, 1.0f);
            s1 = -s0;
            q0 = s1;
            q1 = s0;
        }
        else
        {
            const float p = modPhase(c, mode, rate, cvRate, ctl, i);
            s0 = sineOfPhase(p);
            s1 = chans == 1 ? -s0 : s0;
            q0 = -s0;
            q1 = chans == 1 ? sineOfPhase(wrap01(p + 0.25f)) : q0;
        }
        const float wv = clampf(paramValue(width, cvWidth != nullptr ? cvWidth[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float m = clampf(paramValue(mix, cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float fb = flanger ? clampf(paramValue(*regen, cvRegen != nullptr ? cvRegen[i] : 0.0f) * 0.01f, 0.0f, 1.0f) *
                                     0.9f * regenSign
                                 : 0.0f;
        const float x0 = in[0] != nullptr ? clampf(in[0][i], -1.0f, 1.0f) : 0.0f;
        const float x1 = in[1] != nullptr ? clampf(in[1][i], -1.0f, 1.0f) : x0;
        float wet[2] = { 0.0f, 0.0f }, drySig[2] = { 0.0f, 0.0f };
        for (int side = 0; side < sides; ++side)
        {
            // Stereo input keeps two rings; mono and mono-to-stereo read the left ring for both sides.
            int16_t* ring = buf + (chans == 2 ? side : 0) * kRing;
            const float sm = side == 0 ? s0 : s1;
            const float qm = side == 0 ? q0 : q1;
            auto tap = [&](float d) {
                d = clampf(d, 1.0f, static_cast<float>(kRing - 4));
                const uint32_t di = static_cast<uint32_t>(d);
                const float fr = d - static_cast<float>(di);
                const float a = static_cast<float>(ring[(wp - di) & kMask]);
                const float b = static_cast<float>(ring[(wp - di - 1) & kMask]);
                return (a + (b - a) * fr) * (1.0f / 32768.0f);
            };
            float w = tap(centre + sm * depthMax * wv);
            if (!flanger && type == 1)
            {
                w = 0.5f * (w + tap(centre + qm * depthMax * wv));
            }
            wet[side] = w;
            drySig[side] = flanger && type == 2 ? tap(dryDelay) : (side == 0 ? x0 : (chans == 2 ? x1 : x0));
        }
        // write this sample (plus regeneration) into each ring
        for (int ring = 0; ring < (chans == 2 ? 2 : 1); ++ring)
        {
            const float x = ring == 0 ? x0 : x1;
            buf[ring * kRing + wp] = toS16(clampf(x + fb * wet[ring], -1.0f, 1.0f), 32767.0f);
        }
        wp = (wp + 1) & kMask;
        for (int side = 0; side < sides; ++side)
        {
            // tilt EQ on the wet signal: one-pole split near 1 kHz
            float& lp = st.fx[side];
            lp += (wet[side] - lp) * 0.13f;
            const float tw = lp * gLo + (wet[side] - lp) * gHi;
            c.out[side][i] = drySig[side] + (tw - drySig[side]) * m;
        }
    }
    st.fxi[0] = static_cast<uint16_t>(wp);
}

void renderChorus(Ctx& c) { renderModDelay(c, false); }
void renderFlanger(Ctx& c) { renderModDelay(c, true); }

// Reverb: a Freeverb-style network (eight damped feedback combs into four all-pass filters per side),
// all in one pool unit of 16-bit samples. Options: channels, type (room, hall, plate: delay lengths
// and all-pass gain). Parameter slots: decay time (RT60, s), low eq (low shelf, dB), high eq (damping
// low pass, Hz; Room and Hall), high eq (high shelf, dB; Plate), mix. The combs' feedback is set from their length so every one decays by 60 dB in the
// decay time. The right side uses slightly longer lines for a stereo image.
constexpr uint16_t kRevComb[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
constexpr uint16_t kRevAp[4] = { 556, 441, 341, 225 };

void renderReverb(Ctx& c)
{
    const int chans = c.n.options[0];
    const int type = c.n.options[1] > 2 ? 2 : c.n.options[1];
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    if (st.reserved == 0 || st.stage != static_cast<uint8_t>(type + 1))
    {
        st.reserved = 1;
        st.stage = static_cast<uint8_t>(type + 1);
        std::memset(buf, 0, kUnitLength * sizeof(int16_t));
        std::memset(st.fxi, 0, sizeof(st.fxi));
        std::memset(st.fx, 0, sizeof(st.fx));
    }
    static const float kScale[3] = { 0.55f, 1.15f, 0.8f };
    static const float kApGain[3] = { 0.5f, 0.5f, 0.65f };
    const float scale = kScale[type];
    const float apGain = kApGain[type];
    const int sides = chans == 0 ? 1 : ((c.outMask & 2) != 0 ? 2 : 1);
    const float* inL = c.in[0];
    const float* inR = chans == 2 ? c.in[1] : nullptr;
    const Param& decay = c.n.p[0];
    const Param& low = c.n.p[1];
    const Param& high = c.n.p[2];
    const Param& highDb = c.n.p[3];
    const Param& mixP = c.n.p[4];
    const float t60 = clampf(paramValue(decay, c.cv(decay) != nullptr ? c.cv(decay)[0] : 0.0f), 0.05f, 60.0f);
    // Low EQ (dB): a low shelf on the wet signal. High EQ: Room and Hall damp with a low-pass at the set
    // frequency; Plate damps at a fixed 9 kHz and its High EQ is a high shelf in dB.
    const float lowDb = clampf(paramValue(low, c.cv(low) != nullptr ? c.cv(low)[0] : 0.0f), -12.0f, 12.0f);
    const float fHigh = type == 2 ? 9000.0f : paramValue(high, c.cv(high) != nullptr ? c.cv(high)[0] : 0.0f);
    const float highShelfDb = type == 2 ? clampf(paramValue(highDb, c.cv(highDb) != nullptr ? c.cv(highDb)[0] : 0.0f), -12.0f, 12.0f) : 0.0f;
    const float damp = std::exp(-6.2831853f * clampf(fHigh, 200.0f, 18000.0f) / c.sr);
    const float hpc = std::exp(-6.2831853f * 20.0f / c.sr); // fixed 20 Hz input high-pass
    const float gLowShelf = fastExp2(lowDb * 0.16609640f) - 1.0f;
    const float gHighShelf = fastExp2(highShelfDb * 0.16609640f) - 1.0f;
    const float aLow = 1.0f - std::exp(-6.2831853f * 250.0f / c.sr);
    const float aHigh = 1.0f - std::exp(-6.2831853f * 3000.0f / c.sr);
    const float* cvMix = c.cv(mixP);
    // layout: offsets and lengths of the 12 lines of each side, back to back in the unit
    uint32_t off[2][12], len[2][12];
    float g[2][8];
    uint32_t at = 0;
    for (int side = 0; side < 2; ++side)
    {
        for (int k = 0; k < 12; ++k)
        {
            const uint32_t base = k < 8 ? kRevComb[k] : kRevAp[k - 8];
            len[side][k] = static_cast<uint32_t>((base + (side == 1 ? 23 : 0)) * scale);
            off[side][k] = at;
            at += len[side][k];
        }
        for (int k = 0; k < 8; ++k)
        {
            g[side][k] = clampf(fastExp2(-9.9658f * static_cast<float>(len[side][k]) / (t60 * c.sr)), 0.0f, 0.985f);
        }
    }
    uint16_t* pos = st.fxi;          // [side * 12 + line]
    constexpr float kIn = 0.08f, kOut = 0.5625f;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float xl = inL != nullptr ? inL[i] : 0.0f;
        const float xr = inR != nullptr ? inR[i] : xl;
        const float mono = chans == 2 ? 0.5f * (xl + xr) : xl;
        st.fx[16] = st.fx[16] * hpc + mono * (1.0f - hpc); // input high-pass (low cut)
        const float feed = (mono - st.fx[16]) * kIn;
        const float m = clampf(paramValue(mixP, cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        for (int side = 0; side < sides; ++side)
        {
            float sum = 0.0f;
            for (int k = 0; k < 8; ++k)
            {
                uint16_t& p = pos[side * 12 + k];
                int16_t* cell = buf + off[side][k] + p;
                const float y = static_cast<float>(*cell) * (1.0f / 8192.0f);
                float& lp = st.fx[side * 8 + k]; // damping low-pass
                lp = y * (1.0f - damp) + lp * damp;
                *cell = toS16Fb(feed + lp * g[side][k], 8192.0f, st.fx[20 + side * 12 + k]);
                if (++p >= len[side][k]) p = 0;
                sum += y;
            }
            float x = sum;
            for (int k = 8; k < 12; ++k)
            {
                uint16_t& p = pos[side * 12 + k];
                int16_t* cell = buf + off[side][k] + p;
                const float held = static_cast<float>(*cell) * (1.0f / 8192.0f);
                *cell = toS16Fb(x + held * apGain, 8192.0f, st.fx[20 + side * 12 + k]);
                x = held - x;
                if (++p >= len[side][k]) p = 0;
            }
            float wet = x * kOut;
            float& lsLow = st.fx[17 + side];
            lsLow += (wet - lsLow) * aLow;
            wet += lsLow * gLowShelf;
            float& lsHigh = st.fx[44 + side];
            lsHigh += (wet - lsHigh) * aHigh;
            wet += (wet - lsHigh) * gHighShelf;
            const float dry = side == 1 && chans == 2 ? xr : xl;
            c.out[side][i] = dry + (wet - dry) * m;
        }
    }
}

// ---------------------------------------------------------------------- effects, second batch

inline float fastTanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Second-order section, transposed direct form II. Coefficients follow the RBJ cookbook.
struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
};
inline float bqRun(const Biquad& q, float x, float& z1, float& z2)
{
    const float y = q.b0 * x + z1;
    z1 = q.b1 * x - q.a1 * y + z2;
    z2 = q.b2 * x - q.a2 * y;
    return y;
}
enum class BqType : uint8_t { kLowPass, kHighPass, kBandPass, kPeak, kLowShelf, kHighShelf };
Biquad bqDesign(BqType t, float f, float q, float gainDb, float sr)
{
    f = clampf(f, 10.0f, sr * 0.45f);
    q = clampf(q, 0.1f, 30.0f);
    const float w = 6.2831853f * f / sr;
    const float cw = std::cos(w), sw = std::sin(w);
    const float alpha = sw / (2.0f * q);
    const float A = std::pow(10.0f, gainDb / 40.0f);
    float b0, b1, b2, a0, a1, a2;
    switch (t)
    {
        case BqType::kLowPass:
            b0 = (1.0f - cw) * 0.5f; b1 = 1.0f - cw; b2 = b0; a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha; break;
        case BqType::kHighPass:
            b0 = (1.0f + cw) * 0.5f; b1 = -(1.0f + cw); b2 = b0; a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha; break;
        case BqType::kBandPass:
            b0 = alpha; b1 = 0.0f; b2 = -alpha; a0 = 1.0f + alpha; a1 = -2.0f * cw; a2 = 1.0f - alpha; break;
        case BqType::kPeak:
            b0 = 1.0f + alpha * A; b1 = -2.0f * cw; b2 = 1.0f - alpha * A;
            a0 = 1.0f + alpha / A; a1 = -2.0f * cw; a2 = 1.0f - alpha / A; break;
        case BqType::kLowShelf:
        {
            const float s = 2.0f * std::sqrt(A) * alpha;
            b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + s); b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - s); a0 = (A + 1.0f) + (A - 1.0f) * cw + s;
            a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw); a2 = (A + 1.0f) + (A - 1.0f) * cw - s; break;
        }
        default:
        {
            const float s = 2.0f * std::sqrt(A) * alpha;
            b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + s); b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
            b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - s); a0 = (A + 1.0f) - (A - 1.0f) * cw + s;
            a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw); a2 = (A + 1.0f) - (A - 1.0f) * cw - s; break;
        }
    }
    Biquad r;
    r.b0 = b0 / a0; r.b1 = b1 / a0; r.b2 = b2 / a0; r.a1 = a1 / a0; r.a2 = a2 / a0;
    return r;
}

inline float vibShape(int wave, float p)
{
    const bool swung = wave >= 2;
    if (swung) p += 0.1f * sineOfPhase(p); // warps the cycle so the rise and fall differ in length
    if (wave == 0 || wave == 2) return sineOfPhase(p);
    return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
}

// Vibrato: the wet-only core of the chorus: a 5.5 ms delay swept by up to +-5 ms (width). Parameter
// slots: rate, width. Options: channels, control, waveform (sine, triangle, swung sine, swung triangle).
void renderVibrato(Ctx& c)
{
    const int chans = c.n.options[0];
    const int mode = c.n.options[1];
    const int wave = c.n.options[2];
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 4096, kMask = kRing - 1;
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, 2 * kRing * sizeof(int16_t));
    }
    const float* in[2] = { c.in[0], chans == 2 ? c.in[1] : nullptr };
    const float* ctl = c.in[2];
    const Param& rate = c.n.p[0];
    const Param& width = c.n.p[1];
    const float* cvRate = c.cv(rate);
    const float* cvWidth = c.cv(width);
    const int sides = chans == 0 ? 1 : 2;
    const float centre = 0.0055f * c.sr, depthMax = 0.005f * c.sr;
    uint32_t wp = st.fxi[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float s0, s1;
        if (mode == 2)
        {
            s0 = clampf(ctl != nullptr ? ctl[i] : 0.0f, -1.0f, 1.0f);
            s1 = -s0;
        }
        else
        {
            const float p = modPhase(c, mode, rate, cvRate, ctl, i);
            s0 = vibShape(wave, p);
            s1 = chans == 1 ? vibShape(wave, wrap01(p + 0.5f)) : s0;
        }
        const float wv = clampf(paramValue(width, cvWidth != nullptr ? cvWidth[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float x0 = in[0] != nullptr ? clampf(in[0][i], -1.0f, 1.0f) : 0.0f;
        const float x1 = in[1] != nullptr ? clampf(in[1][i], -1.0f, 1.0f) : x0;
        buf[wp] = toS16(x0, 32767.0f);
        if (chans == 2) buf[kRing + wp] = toS16(x1, 32767.0f);
        for (int side = 0; side < sides; ++side)
        {
            const int16_t* ring = buf + (chans == 2 ? side : 0) * kRing;
            float d = clampf(centre + (side == 0 ? s0 : s1) * depthMax * wv, 1.0f, static_cast<float>(kRing - 4));
            const uint32_t di = static_cast<uint32_t>(d);
            const float fr = d - static_cast<float>(di);
            const float a = static_cast<float>(ring[(wp - di) & kMask]);
            const float b = static_cast<float>(ring[(wp - di - 1) & kMask]);
            c.out[side][i] = (a + (b - a) * fr) * (1.0f / 32768.0f);
        }
        wp = (wp + 1) & kMask;
    }
    st.fxi[0] = static_cast<uint16_t>(wp);
}

// Gate: opens when the level (the input or the sidechain; stereo uses the louder side) is above the
// threshold (3 dB of hysteresis), closes below it. The gain glides with the attack time while opening
// and the release time while closing. Without the Attack / Release controls: 50.5 ms and 1.03 s.
// Parameter slots: threshold, attack, release. Options: attack ctl, release ctl, channels, sidechain.
// Inputs: in L, in R, threshold CV, attack CV, release CV, sidechain.
void renderGate(Ctx& c)
{
    const int chans = c.n.options[2];
    const float* inL = c.in[0];
    const float* inR = chans == 2 ? c.in[1] : nullptr;
    const float* key = (c.n.options[3] != 0 && c.in[5] != nullptr) ? c.in[5] : nullptr;
    const float thr = paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0);
    const float attackMs = c.n.options[0] ? paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0) : 50.5f;
    const float releaseS = c.n.options[1] ? paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0) : 1.03f;
    const float opening = 1.0f - std::exp(-1.0f / (std::fmax(0.05f, attackMs) * 0.001f * c.sr));
    const float closing = 1.0f - std::exp(-1.0f / (std::fmax(0.005f, releaseS) * c.sr));
    const float detUp = 1.0f - std::exp(-1.0f / (0.0005f * c.sr)), detDown = 1.0f - std::exp(-1.0f / (0.03f * c.sr));
    State& st = c.st;
    float env = st.z1, gain = st.z2;
    bool open = st.stage != 0;
    for (uint32_t seg = 0; seg < c.frames; seg += 8)
    {
        const uint32_t end = seg + 8 < c.frames ? seg + 8 : c.frames;
        for (uint32_t i = seg; i < end; ++i)
        {
            float det = key != nullptr ? std::fabs(key[i]) : (inL != nullptr ? std::fabs(inL[i]) : 0.0f);
            if (key == nullptr && inR != nullptr) det = std::fmax(det, std::fabs(inR[i]));
            env += (det > env ? detUp : detDown) * (det - env);
        }
        const float levelDb = 6.0205999f * fastLog2(env + 1e-9f);
        if (levelDb > thr) open = true;
        else if (levelDb < thr - 3.0f) open = false;
        const float target = open ? 1.0f : 0.0f, k = open ? opening : closing;
        for (uint32_t i = seg; i < end; ++i)
        {
            gain += (target - gain) * k;
            const float xl = inL != nullptr ? inL[i] : 0.0f;
            c.out[0][i] = xl * gain;
            if (chans != 0) c.out[1][i] = (chans == 2 ? (c.in[1] != nullptr ? c.in[1][i] : 0.0f) : xl) * gain;
        }
    }
    st.z1 = std::fabs(env) > 1e-12f ? env : 0.0f;
    st.z2 = std::fabs(gain) > 1e-9f ? gain : 0.0f;
    st.stage = open ? 1 : 0;
}

// Envelope filter: the input level (louder of L and R) sweeps a state-variable filter between the
// minimum and maximum frequency (exponentially). Direction up: louder = higher; down: louder = lower.
// Parameter slots: sensitivity, min freq, max freq, Q. Options: channels, type (high, low, band
// pass), direction. Inputs: in L, in R, four parameter CVs.
void renderEnvFilter(Ctx& c)
{
    const int chans = c.n.options[0];
    const int ftype = c.n.options[1];
    const bool down = c.n.options[2] != 0;
    const float* in[2] = { c.in[0], chans == 2 ? c.in[1] : nullptr };
    State& st = c.st; // fx[0] envelope; fx[2 + 2 ch], fx[3 + 2 ch]: integrators
    const float* cvS = c.cv(c.n.p[0]);
    const float* cvMin = c.cv(c.n.p[1]);
    const float* cvMax = c.cv(c.n.p[2]);
    const float* cvQ = c.cv(c.n.p[3]);
    const float up = 1.0f - std::exp(-1.0f / (0.003f * c.sr)), dn = 1.0f - std::exp(-1.0f / (0.12f * c.sr));
    const int sides = chans == 2 ? 2 : 1;
    float env = st.fx[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x0 = in[0] != nullptr ? in[0][i] : 0.0f;
        const float x1 = in[1] != nullptr ? in[1][i] : 0.0f;
        const float det = std::fmax(std::fabs(x0), std::fabs(x1));
        env += (det > env ? up : dn) * (det - env);
        const float sens = paramValue(c.n.p[0], cvS != nullptr ? cvS[i] : 0.0f) * 0.01f;
        float pos = 1.0f - fastExp2(-env * (0.5f + sens * 12.0f));
        if (down) pos = 1.0f - pos;
        const float fmin = paramValue(c.n.p[1], cvMin != nullptr ? cvMin[i] : 0.0f);
        const float fmax = paramValue(c.n.p[2], cvMax != nullptr ? cvMax[i] : 0.0f);
        const float f = clampf(fmin * fastExp2(pos * fastLog2(std::fmax(fmax, fmin) / fmin)), 20.0f, 7500.0f);
        const float q = paramValue(c.n.p[3], cvQ != nullptr ? cvQ[i] : 0.0f);
        const float g = tanApprox(3.14159265f * f / c.sr), k = 1.0f / q;
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        for (int side = 0; side < sides; ++side)
        {
            const float x = side == 0 ? x0 : x1;
            float& ic1 = st.fx[2 + 2 * side];
            float& ic2 = st.fx[3 + 2 * side];
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            const float y = ftype == 0 ? x - k * v1 - v2 : (ftype == 1 ? v2 : 1.5f * k * v1);
            c.out[side][i] = y;
        }
        if (chans == 1) c.out[1][i] = c.out[0][i];
    }
    st.fx[0] = env;
}

// Distortions share a shape: high-pass and low-pass one-poles around a waveshaper, a DC blocker, and
// input / output gain in dB. Overdrive models: plexi (asymmetric tube clip), germ (soft, low gain),
// classic (treble-boosted symmetric clip), pushed (hard). Fuzz models: efuzzy (asymmetric, spitty),
// burly (two cascaded clippers), scoopy (mid-scooped), ugly (octave-up rectified). Parameter slots:
// input gain, output gain. Inputs: in, gain CVs. Option: model.
void renderDistortion(Ctx& c, bool fuzz)
{
    const float* in = c.in[0];
    const int model = c.n.options[0] > 3 ? 3 : c.n.options[0];
    State& st = c.st; // fx[0]: DC blocker memory x, fx[1]: y; fx[2]: pre LP; fx[3]: post LP; fx[4], fx[5]: scoop
    const float* cvIn = c.cv(c.n.p[0]);
    const float* cvOut = c.cv(c.n.p[1]);
    const float preHp = std::exp(-6.2831853f * (fuzz ? 40.0f : (model == 2 ? 700.0f : 90.0f)) / c.sr);
    const float postLp = std::exp(-6.2831853f * (fuzz ? 5500.0f : 6500.0f) / c.sr);
    const float scoopLo = std::exp(-6.2831853f * 400.0f / c.sr), scoopHi = std::exp(-6.2831853f * 1600.0f / c.sr);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        const float gi = fastExp2(paramValue(c.n.p[0], cvIn != nullptr ? cvIn[i] : 0.0f) * 0.16609640f);
        const float go = fastExp2(paramValue(c.n.p[1], cvOut != nullptr ? cvOut[i] : 0.0f) * 0.16609640f);
        st.fx[2] = st.fx[2] * preHp + x * (1.0f - preHp); // low part of the input
        float s = x * gi;
        float y;
        if (!fuzz)
        {
            switch (model)
            {
                case 0: y = fastTanh(s + 0.2f * gi * 0.3f) - fastTanh(0.2f * gi * 0.3f); y *= 0.9f; break;
                case 1: { const float b = s * 0.6f + 0.1f; y = (b / (1.0f + std::fabs(b)) - 0.1f / 1.1f) * 1.2f; break; }
                case 2: y = fastTanh(s + (x - st.fx[2]) * gi * 0.8f) * 0.9f; break;
                default: y = fastTanh(s * 2.5f); break;
            }
        }
        else
        {
            switch (model)
            {
                case 0: y = s >= 0.0f ? 1.0f - fastExp2(-s * 2.5f) : -0.8f * (1.0f - fastExp2(s * 2.5f)); break;
                case 1: y = fastTanh(4.0f * fastTanh(s)); break;
                case 2:
                {
                    const float h = fastTanh(3.0f * s);
                    st.fx[4] = st.fx[4] * scoopLo + h * (1.0f - scoopLo);
                    st.fx[5] = st.fx[5] * scoopHi + h * (1.0f - scoopHi);
                    y = h - 0.9f * (st.fx[5] - st.fx[4]); // remove the band between 400 Hz and 1.6 kHz
                    break;
                }
                default: y = 1.6f * std::fabs(fastTanh(1.2f * s)) + 0.4f * fastTanh(8.0f * s); break; // rectified octave plus fuzz
            }
        }
        st.fx[3] = st.fx[3] * postLp + y * (1.0f - postLp);
        const float lp = st.fx[3];
        const float dc = lp - st.fx[0] + 0.995f * st.fx[1]; // DC blocker
        st.fx[0] = lp;
        st.fx[1] = dc;
        c.out[0][i] = dc * go;
    }
}
void renderOverdrive(Ctx& c) { renderDistortion(c, false); }
void renderFuzz(Ctx& c) { renderDistortion(c, true); }

// Cabinet simulator: four second-order sections (high-pass, low-pass and two peaks) voiced per type.
// The voicings are approximations of the named cabinets. Options: channels, type.
struct CabVoice { float hp, lp, f1, g1, q1, f2, g2, q2; };
constexpr CabVoice kCabs[7] = {
    { 80.0f, 5500.0f, 120.0f, 3.0f, 1.0f, 2500.0f, 4.0f, 1.2f },   // 4x12 full
    { 90.0f, 4200.0f, 150.0f, 2.0f, 1.0f, 1800.0f, 2.0f, 1.0f },   // 2x12 dark
    { 100.0f, 6500.0f, 200.0f, 1.0f, 1.0f, 3000.0f, 5.0f, 1.0f },  // 2x12 modern
    { 110.0f, 5200.0f, 180.0f, 2.0f, 1.0f, 2200.0f, 4.0f, 1.4f },  // 1x12
    { 250.0f, 3800.0f, 1200.0f, 5.0f, 2.0f, 2800.0f, 2.0f, 1.0f }, // 1x8 lofi
    { 100.0f, 4800.0f, 1500.0f, 3.5f, 1.3f, 3500.0f, -2.0f, 1.0f }, // 1x12 vintage
    { 70.0f, 8500.0f, 100.0f, 2.0f, 1.0f, 3200.0f, 3.0f, 1.0f } }; // 4x12 hifi

void renderCabinet(Ctx& c)
{
    const int chans = c.n.options[0];
    const CabVoice& v = kCabs[c.n.options[1] > 6 ? 6 : c.n.options[1]];
    Biquad q[4] = { bqDesign(BqType::kHighPass, v.hp, 0.707f, 0.0f, c.sr), bqDesign(BqType::kLowPass, v.lp, 0.707f, 0.0f, c.sr),
                    bqDesign(BqType::kPeak, v.f1, v.q1, v.g1, c.sr), bqDesign(BqType::kPeak, v.f2, v.q2, v.g2, c.sr) };
    State& st = c.st; // fx[ch * 8 + section * 2], +1: memories
    const int sides = chans == 2 ? 2 : 1;
    for (int side = 0; side < sides; ++side)
    {
        const float* in = c.in[side];
        for (uint32_t i = 0; i < c.frames; ++i)
        {
            float x = in != nullptr ? in[i] : 0.0f;
            for (int s = 0; s < 4; ++s) x = bqRun(q[s], x, st.fx[side * 8 + s * 2], st.fx[side * 8 + s * 2 + 1]);
            c.out[side][i] = x;
        }
    }
    if (chans == 1) std::memcpy(c.out[1], c.out[0], c.frames * sizeof(float));
}

// Mod Delay (ZOIA Delay w/Mod and Ping Pong Delay in one): a feedback delay of up to 1.4 s per side with
// a dry / wet mix, a flutter modulation, and a repeat colour (clean, tape, old tape, BBD: a low-pass, a
// little saturation and a low cut in the feedback path). Mode normal: each side repeats on its own;
// ping pong: the input enters the left line, the left line feeds the right, and the right feeds back to
// the left. Control: time knob (CV) or tap tempo. The right time is the left time times the ratio.
// Parameter slots: time, feedback, mod rate, mod depth, mix. Options: channels, mode, type, control,
// tap ratio. Inputs: in L, in R, tap, then the five parameter CVs. The pool memory is 4 units (two 65,536
// sample rings).
constexpr float kTapRatios[10] = { 1.0f, 0.6666667f, 0.5f, 0.33333334f, 0.375f, 0.25f, 0.1875f, 0.125f, 0.0625f, 0.03125f };
void renderModDelayLine(Ctx& c)
{
    const int chans = c.n.options[0];
    const bool pingPong = c.n.options[1] != 0;
    const int type = c.n.options[2];
    const bool tap = c.n.options[3] != 0;
    const float ratio = kTapRatios[c.n.options[4] > 9 ? 9 : c.n.options[4]];
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 65536, kMask = kRing - 1;
    const float* inL = c.in[0];
    const float* inR = chans == 2 ? c.in[1] : nullptr;
    const float* tapIn = c.in[2];
    const Param& timeP = c.n.p[0];
    const Param& fbP = c.n.p[1];
    const Param& rateP = c.n.p[2];
    const Param& depthP = c.n.p[3];
    const Param& mixP = c.n.p[4];
    const float* cvTime = c.cv(timeP);
    const float* cvFb = c.cv(fbP);
    const float* cvRate = c.cv(rateP);
    const float* cvDepth = c.cv(depthP);
    const float* cvMix = c.cv(mixP);
    const int sides = chans == 0 ? 1 : 2;
    const float maxD = static_cast<float>(kRing - 8);
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, 2 * kRing * sizeof(int16_t));
        st.held = 0.3f * c.sr;
        st.z1 = tap ? st.held : clampf(paramValue(timeP, cvTime != nullptr ? cvTime[0] : 0.0f) * 0.001f * c.sr, 16.0f, maxD);
    }
    // repeat colour
    float lpHz = 20000.0f, sat = 0.0f, hpHz = 10.0f;
    if (type == 1) { lpHz = 4500.0f; sat = 0.5f; hpHz = 60.0f; }
    else if (type == 2) { lpHz = 2500.0f; sat = 1.0f; hpHz = 100.0f; }
    else if (type == 3) { lpHz = 3500.0f; sat = 0.3f; hpHz = 150.0f; }
    const float lpC = std::exp(-6.2831853f * lpHz / c.sr), hpC = std::exp(-6.2831853f * hpHz / c.sr);
    uint32_t wp = st.pos;
    float cur = st.z1 > 0.0f ? st.z1 : st.held; // smoothed left delay in samples
    float fL = st.fx[6], fR = st.fx[7];         // feedback signals of the last sample
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        float target;
        if (tap)
        {
            if (tapIn != nullptr && risingEdge(tapIn[i], st.z2))
            {
                if (st.aux > 64.0f && st.stage != 0) st.held = st.aux;
                st.stage = 1;
                st.aux = 0.0f;
            }
            st.aux += 1.0f;
            target = st.held;
        }
        else
        {
            target = paramValue(timeP, cvTime != nullptr ? cvTime[i] : 0.0f) * 0.001f * c.sr;
        }
        cur += (clampf(target, 16.0f, maxD) - cur) * 0.001f;
        const float rate = paramValue(rateP, cvRate != nullptr ? cvRate[i] : 0.0f);
        st.phase += rate / c.sr;
        if (st.phase >= 1.0f) st.phase -= 1.0f;
        const float depth = clampf(paramValue(depthP, cvDepth != nullptr ? cvDepth[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float mod = sineOfPhase(st.phase) * depth * 0.004f * c.sr * (type == 2 ? 2.0f : 1.0f);
        const float fb = clampf(paramValue(fbP, cvFb != nullptr ? cvFb[i] : 0.0f) * 0.01f, 0.0f, 0.95f);
        const float m = clampf(paramValue(mixP, cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float xl = inL != nullptr ? inL[i] : 0.0f;
        const float xr = inR != nullptr ? inR[i] : xl;
        auto readRing = [&](const int16_t* ring, float d) {
            d = clampf(d, 1.0f, maxD);
            const uint32_t di = static_cast<uint32_t>(d);
            const float fr = d - static_cast<float>(di);
            const float a = static_cast<float>(ring[(wp - di) & kMask]);
            const float b = static_cast<float>(ring[(wp - di - 1) & kMask]);
            return (a + (b - a) * fr) * (1.0f / 32768.0f);
        };
        const float rl = readRing(buf, cur + mod);
        const float rr = sides == 2 ? readRing(buf + kRing, cur * ratio + mod * ratio) : 0.0f;
        // colour the repeats
        auto colour = [&](float x, int k) {
            st.fx[8 + k] = st.fx[8 + k] * lpC + x * (1.0f - lpC);      // low-pass memory
            float y = st.fx[8 + k];
            st.fx[10 + k] = st.fx[10 + k] * hpC + y * (1.0f - hpC);    // low cut memory
            y -= st.fx[10 + k];
            if (sat > 0.0f) y += sat * (fastTanh(y * 1.5f) / 1.5f - y) * 0.6f;
            return y;
        };
        const float cl = colour(rl, 0);
        const float cr = sides == 2 ? colour(rr, 1) : 0.0f;
        float wl, wr = 0.0f;
        if (pingPong && sides == 2)
        {
            wl = clampf(0.5f * (xl + xr) + fb * cr, -1.0f, 1.0f);
            wr = clampf(cl, -1.0f, 1.0f);
        }
        else
        {
            wl = clampf(xl + fb * cl, -1.0f, 1.0f);
            wr = clampf(xr + fb * cr, -1.0f, 1.0f);
        }
        buf[wp] = toS16(wl, 32767.0f);
        if (sides == 2) buf[kRing + wp] = toS16(wr, 32767.0f);
        wp = (wp + 1) & kMask;
        c.out[0][i] = xl + (rl - xl) * m;
        if (sides == 2) c.out[1][i] = xr + (rr - xr) * m;
        fL = cl; fR = cr;
    }
    st.pos = wp;
    st.z1 = cur;
    st.fx[6] = fL; st.fx[7] = fR;
}

// ------------------------------------------------------------------ filters, dynamics, loopers

// Multi-Filter: one biquad. Parameter slots: gain (bell and shelves only), frequency, Q. Option: shape
// (high pass, low pass, band pass, bell, high shelf, low shelf). Coefficients are set once per block.
void renderMultiFilter(Ctx& c)
{
    const int shape = c.n.options[0] > 5 ? 5 : c.n.options[0];
    static const BqType kShapes[6] = { BqType::kHighPass, BqType::kLowPass, BqType::kBandPass, BqType::kPeak,
                                       BqType::kHighShelf, BqType::kLowShelf };
    const float gain = shape >= 3 ? paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) : 0.0f;
    const float f = paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0);
    const float q = paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0);
    const Biquad bq = bqDesign(kShapes[shape], f, q, gain, c.sr);
    const float* in = c.in[0];
    float z1 = c.st.fx[0], z2 = c.st.fx[1];
    for (uint32_t i = 0; i < c.frames; ++i) c.out[0][i] = bqRun(bq, in != nullptr ? in[i] : 0.0f, z1, z2);
    c.st.fx[0] = std::fabs(z1) > 1e-20f ? z1 : 0.0f;
    c.st.fx[1] = std::fabs(z2) > 1e-20f ? z2 : 0.0f;
}

// Tone Control: low shelf (100 Hz), one or two bells, high shelf (6 kHz). Parameter slots: low, mid gain
// 1, mid freq 1, mid gain 2, mid freq 2, high. Options: channels (1, 2), mid bands (1, 2).
void renderToneControl(Ctx& c)
{
    const int chans = c.n.options[0] != 0 ? 2 : 1;
    const int mids = c.n.options[1] != 0 ? 2 : 1;
    Biquad q[4];
    int sections = 0;
    q[sections++] = bqDesign(BqType::kLowShelf, 100.0f, 0.7f, paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), c.sr);
    q[sections++] = bqDesign(BqType::kPeak, paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0), 1.0f,
                             paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), c.sr);
    if (mids == 2)
    {
        q[sections++] = bqDesign(BqType::kPeak, paramValueAt(c.n.p[4], c.cv(c.n.p[4]), 0), 1.0f,
                                 paramValueAt(c.n.p[3], c.cv(c.n.p[3]), 0), c.sr);
    }
    q[sections++] = bqDesign(BqType::kHighShelf, 6000.0f, 0.7f, paramValueAt(c.n.p[5], c.cv(c.n.p[5]), 0), c.sr);
    for (int side = 0; side < chans; ++side)
    {
        const float* in = c.in[side];
        for (uint32_t i = 0; i < c.frames; ++i)
        {
            float x = in != nullptr ? in[i] : 0.0f;
            for (int s = 0; s < sections; ++s) x = bqRun(q[s], x, c.st.fx[side * 8 + s * 2], c.st.fx[side * 8 + s * 2 + 1]);
            c.out[side][i] = x;
        }
    }
}

// All Pass Filter: 1 to 8 first-order all-pass sections at one frequency (each adds up to 180 degrees
// of phase shift). Parameter slot: frequency. Option: poles.
void renderAllPass(Ctx& c)
{
    const int poles = c.n.options[0] + 1 > 8 ? 8 : c.n.options[0] + 1;
    const float f = clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 20.0f, c.sr * 0.45f);
    const float w = std::tan(3.14159265f * f / c.sr);
    const float a = (w - 1.0f) / (1.0f + w); // pole at +|a|: the phase passes -90 degrees at the set frequency
    const float* in = c.in[0];
    const float* cvGain = c.cv(c.n.p[1]);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float dry = in != nullptr ? in[i] : 0.0f;
        float x = dry;
        for (int k = 0; k < poles; ++k)
        {
            const float y = a * x + c.st.fx[k];
            c.st.fx[k] = x - a * y;
            x = y;
        }
        // Gain (dB): how much of the phase-shifted signal replaces the dry one (0 dB = all of it)
        const float w = fastExp2(clampf(paramValue(c.n.p[1], cvGain != nullptr ? cvGain[i] : 0.0f), -60.0f, 0.0f) * 0.16609640f);
        c.out[0][i] = dry + (x - dry) * w;
    }
}

// Stereo Spread: widens a signal. Haas: the right output is the input delayed by up to 20 ms (width);
// mid-side: the side signal is scaled (0 % = mono, 50 % = unchanged, 100 % = double side).
// Parameter slot: width. Option: method. Inputs: in L, in R (falls back to L), width CV.
void renderStereoSpread(Ctx& c)
{
    const bool haas = c.n.options[0] == 0;
    const float* inL = c.in[0];
    const float* inR = c.in[1];
    const float* cvDelay = c.cv(c.n.p[0]);
    const float* cvSide = c.cv(c.n.p[1]);
    int16_t* buf = c.delay;
    constexpr uint32_t kRing = 2048, kMask = kRing - 1;
    if (haas && buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    if (haas && c.st.reserved == 0)
    {
        c.st.reserved = 1;
        std::memset(buf, 0, kRing * sizeof(int16_t));
    }
    uint32_t wp = c.st.fxi[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float l = inL != nullptr ? inL[i] : 0.0f;
        if (haas)
        {
            buf[wp] = toS16(clampf(l, -1.0f, 1.0f), 32767.0f);
            const float ms = paramValue(c.n.p[0], cvDelay != nullptr ? cvDelay[i] : 0.0f);
            const float d = clampf(ms * 0.001f * c.sr, 1.0f, static_cast<float>(kRing - 4));
            const uint32_t di = static_cast<uint32_t>(d);
            const float fr = d - static_cast<float>(di);
            const float a = static_cast<float>(buf[(wp - di) & kMask]), b = static_cast<float>(buf[(wp - di - 1) & kMask]);
            c.out[0][i] = l;
            c.out[1][i] = (a + (b - a) * fr) * (1.0f / 32768.0f);
            wp = (wp + 1) & kMask;
        }
        else
        {
            const float r = inR != nullptr ? inR[i] : 0.0f;
            const float db = paramValue(c.n.p[1], cvSide != nullptr ? cvSide[i] : 0.0f);
            const float gain = db <= -39.9f ? 0.0f : fastExp2(db * 0.16609640f);
            c.out[0][i] = 0.5f * (l + r);
            c.out[1][i] = 0.5f * (l - r) * gain;
        }
    }
    c.st.fxi[0] = static_cast<uint16_t>(wp);
}

// Bit Modulator: both inputs become 16-bit integers that are combined bitwise. Option: AND, OR, XOR.
void renderBitModulator(Ctx& c)
{
    const int op = c.n.options[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const int a = static_cast<int16_t>(clampf(c.in[0] != nullptr ? c.in[0][i] : 0.0f, -1.0f, 1.0f) * 32767.0f);
        const int b = static_cast<int16_t>(clampf(c.in[1] != nullptr ? c.in[1][i] : 0.0f, -1.0f, 1.0f) * 32767.0f);
        const int r = op == 0 ? (a & b) : (op == 1 ? (a | b) : (a ^ b));
        c.out[0][i] = static_cast<float>(static_cast<int16_t>(r)) * (1.0f / 32768.0f);
    }
}

// Diffuser: four all-pass filters in series whose delays are slowly modulated, with feedback around
// the chain. Parameter slots: size, feedback, modulation, mix. Memory: one pool unit.
void renderDiffuser(Ctx& c)
{
    // Four modulated all-pass stages in a loop. Size = the largest delay gap in samples (the others are fixed
    // fractions of it), Gain (dB) = level of the delayed audio fed back to the input, Width = modulation depth
    // in samples, Rate = modulation period in seconds (0 = unmodulated), Mix. Slots: size, gain, width, rate, mix.
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        return;
    }
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, kUnitLength * sizeof(int16_t));
    }
    static const float kRatio[4] = { 142.0f / 379.0f, 107.0f / 379.0f, 1.0f, 277.0f / 379.0f };
    const float size = clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 80.0f, 4999.0f);
    const float fb = clampf(fastExp2(clampf(paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0), -60.0f, 0.0f) * 0.16609640f), 0.0f, 0.95f);
    const float width = clampf(paramValueAt(c.n.p[2], c.cv(c.n.p[2]), 0), 3.0f, 499.0f);
    const float period = clampf(paramValueAt(c.n.p[3], c.cv(c.n.p[3]), 0), 0.0f, 5.9f);
    const float phaseStep = period > 0.01f ? 1.0f / (period * c.sr) : 0.0f;
    const float* cvMix = c.cv(c.n.p[4]);
    const float* in = c.in[0];
    uint32_t len[4], off[4];
    uint32_t at = 0;
    for (int k = 0; k < 4; ++k) // fixed ring lengths for the largest size and width, so a parameter change never moves them
    {
        len[k] = static_cast<uint32_t>(kRatio[k] * 4999.0f + 499.0f) + 24;
        off[k] = at;
        at += len[k];
    }
    uint16_t* pos = st.fxi;
    float fbMem = st.fx[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        st.phase += phaseStep;
        if (st.phase >= 1.0f) st.phase -= 1.0f;
        const float m = clampf(paramValue(c.n.p[4], cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float dry = in != nullptr ? in[i] : 0.0f;
        float x = dry + fb * fbMem;
        for (int k = 0; k < 4; ++k)
        {
            int16_t* ring = buf + off[k];
            const uint32_t n = len[k];
            const float modulation = phaseStep > 0.0f ? width * sineOfPhase(wrap01(st.phase + 0.23f * k)) : 0.0f;
            const float d = clampf(kRatio[k] * size + modulation, 2.0f, static_cast<float>(n - 2));
            const uint32_t di = static_cast<uint32_t>(d);
            const float fr = d - static_cast<float>(di);
            const uint32_t i0 = (pos[k] + n - di) % n, i1 = (pos[k] + n - di - 1) % n;
            const float held = (static_cast<float>(ring[i0]) + (static_cast<float>(ring[i1]) - static_cast<float>(ring[i0])) * fr) * (1.0f / 8192.0f);
            const float w = x + 0.6f * held;
            ring[pos[k]] = toS16(clampf(w, -3.9f, 3.9f), 8192.0f);
            x = held - 0.6f * w;
            if (++pos[k] >= n) pos[k] = 0;
        }
        fbMem = clampf(x, -4.0f, 4.0f);
        c.out[0][i] = dry + (x - dry) * m;
    }
    st.fx[0] = fbMem;
}

// Pitch Shifter: two read taps half a window apart sweep through a short delay line at the rate that
// shifts the pitch; a squared-sine window hides each tap's jump. Parameter slot: shift in semitones.
void renderPitchShifter(Ctx& c)
{
    State& st = c.st;
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 4096, kMask = kRing - 1;
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, kRing * sizeof(int16_t));
    }
    const float W = 0.05f * c.sr;
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    uint32_t wp = st.fxi[0];
    float ph = st.phase;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float semis = paramValue(c.n.p[0], cv != nullptr ? cv[i] : 0.0f);
        const float ratio = fastExp2(semis * (1.0f / 12.0f));
        buf[wp] = toS16(clampf(in != nullptr ? in[i] : 0.0f, -1.0f, 1.0f), 32767.0f);
        float y = 0.0f;
        for (int t = 0; t < 2; ++t)
        {
            const float p = wrap01(ph + 0.5f * t);
            const float d = p * W + 2.0f;
            const uint32_t di = static_cast<uint32_t>(d);
            const float fr = d - static_cast<float>(di);
            const float a = static_cast<float>(buf[(wp - di) & kMask]), b = static_cast<float>(buf[(wp - di - 1) & kMask]);
            const float s = sineOfPhase(0.5f * p);
            y += (a + (b - a) * fr) * (1.0f / 32768.0f) * s * s;
        }
        c.out[0][i] = y;
        ph = wrap01(ph + (1.0f - ratio) / W);
        wp = (wp + 1) & kMask;
    }
    st.phase = ph;
    st.fxi[0] = static_cast<uint16_t>(wp);
}

// Onset Detector: a fast and a slow level follower; a trigger (5 ms pulse) fires when the fast one
// rises 6 dB above the slow one and is above the threshold, then the detector holds off for the hold
// time. Parameter slots: threshold (dB), hold (ms).
void renderOnset(Ctx& c)
{
    State& st = c.st; // z1 fast, z2 slow, aux samples of pulse left, held samples of hold-off left
    const float thr = std::pow(10.0f, paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) * 0.05f);
    const float hold = paramValueAt(c.n.p[1], c.cv(c.n.p[1]), 0) * 0.001f * c.sr;
    const float fa = 1.0f - std::exp(-1.0f / (0.0005f * c.sr)), fr = 1.0f - std::exp(-1.0f / (0.004f * c.sr));
    const float sa = 1.0f - std::exp(-1.0f / (0.02f * c.sr)), sr2 = 1.0f - std::exp(-1.0f / (0.12f * c.sr));
    const float* in = c.in[0];
    float fast = st.z1, slow = st.z2, pulse = st.aux, wait = st.held;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float d = std::fabs(in != nullptr ? in[i] : 0.0f);
        fast += (d > fast ? fa : fr) * (d - fast);
        slow += (d > slow ? sa : sr2) * (d - slow);
        if (wait > 0.0f) wait -= 1.0f;
        else if (fast > thr && fast > 2.0f * slow)
        {
            pulse = 0.005f * c.sr;
            wait = hold;
        }
        c.out[0][i] = pulse > 0.0f ? 1.0f : 0.0f;
        if (pulse > 0.0f) pulse -= 1.0f;
    }
    st.z1 = fast > 1e-12f ? fast : 0.0f;
    st.z2 = slow > 1e-12f ? slow : 0.0f;
    st.aux = pulse;
    st.held = wait;
}

// Pitch Detector: a low-passed copy is measured between rising zero crossings (with hysteresis);
// the last four periods are averaged. Outputs: pitch CV (A4 = 440 Hz = 0, 1.0 per octave, held while
// the signal is below the threshold) and a gate that is high while it is above. Parameter slot:
// threshold (dB).
void renderPitchDetector(Ctx& c)
{
    State& st = c.st; // fx[0], fx[1]: low-pass states; fx[2] peak; fx[3] previous sample; fx[4] samples since
                      // the last crossing; fx[8..11] last periods; fx[12] output; stage: 1 = armed
    const float thr = std::pow(10.0f, paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0) * 0.05f);
    const float lp = 1.0f - std::exp(-6.2831853f * 1500.0f / c.sr);
    const float* in = c.in[0];
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        st.fx[0] += (x - st.fx[0]) * lp;
        st.fx[1] += (st.fx[0] - st.fx[1]) * lp;
        const float y = st.fx[1];
        st.fx[2] = std::fmax(std::fabs(y), st.fx[2] * 0.9995f);
        st.fx[4] += 1.0f;
        const float h = 0.15f * st.fx[2];
        if (st.stage == 0 && y < -h) st.stage = 1; // armed once the wave has gone negative
        if (st.stage == 1 && y > h * 0.0f && st.fx[3] <= 0.0f && y > 0.0f && st.fx[2] > thr)
        {
            const float frac = y / (y - st.fx[3] + 1e-20f);
            const float period = st.fx[4] - frac;
            st.fx[4] = frac;
            st.stage = 0;
            const float hz = c.sr / period;
            if (hz >= 30.0f && hz <= 3000.0f)
            {
                st.fx[8 + (st.fxi[0] & 3)] = period;
                ++st.fxi[0];
                if (st.fxi[0] >= 4)
                {
                    const float avg = 0.25f * (st.fx[8] + st.fx[9] + st.fx[10] + st.fx[11]);
                    const float target = fastLog2((c.sr / avg) / 440.0f);
                    st.fx[12] = st.fx[12] == 0.0f ? target : st.fx[12] + (target - st.fx[12]) * 0.5f;
                }
            }
        }
        if (st.fx[4] > 0.05f * c.sr) { st.fxi[0] = 0; st.stage = 0; } // silence or too low: forget
        st.fx[3] = y;
        c.out[0][i] = st.fx[12];
        if (c.outMask & 2) c.out[1][i] = st.fx[2] > thr ? 1.0f : 0.0f;
    }
}


// ---- MIDI input modules beyond notes and controllers: pitch bend and channel pressure. Parameter-free.
// Option 0 is the channel (0 = omni). Events take effect at the start of the block and the output ramps.
void renderMidiBend(Ctx& c)
{
    State& st = c.st; // sw[0]: latest bend, -1..1
    const uint8_t channel = c.n.options[0];
    float target = st.sw[0];
    for (uint8_t e = 0; e < c.eventCount; ++e)
    {
        const MidiEvent& ev = c.events[e];
        if (ev.kind == 2 && (channel == 0 || ev.channel == channel))
        {
            target = clampf((static_cast<float>(ev.note | (ev.velocity << 7)) - 8192.0f) * (1.0f / 8192.0f), -1.0f, 1.0f);
        }
    }
    st.sw[0] = target;
    float y = st.z1;
    const float inc = (target - y) / static_cast<float>(c.frames);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        y += inc;
        c.out[0][i] = y;
    }
    st.z1 = target;
}

void renderMidiPressure(Ctx& c)
{
    State& st = c.st; // sw[0]: latest pressure, 0..1
    const uint8_t channel = c.n.options[0];
    float target = st.sw[0];
    for (uint8_t e = 0; e < c.eventCount; ++e)
    {
        const MidiEvent& ev = c.events[e];
        if (ev.kind == 3 && (channel == 0 || ev.channel == channel))
        {
            target = static_cast<float>(ev.velocity) * (1.0f / 127.0f);
        }
    }
    st.sw[0] = target;
    float y = st.z1;
    const float inc = (target - y) / static_cast<float>(c.frames);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        y += inc;
        c.out[0][i] = y;
    }
    st.z1 = target;
}

// ---- MIDI output modules. The audio thread queues messages; the main loop sends them (popMidiOut).
inline void pushMidiOut(Ctx& c, uint8_t kind, uint8_t channel, uint8_t d1, uint8_t d2)
{
    Work* w = c.work;
    if (w == nullptr)
    {
        return;
    }
    const uint8_t head = w->midiOutHead;
    const uint8_t next = static_cast<uint8_t>((head + 1) & (kMidiOutRing - 1));
    if (next == __atomic_load_n(&w->midiOutTail, __ATOMIC_ACQUIRE))
    {
        return; // full: drop
    }
    w->midiOutRing[head] = MidiOut{ kind, channel, d1, d2 };
    __atomic_store_n(&w->midiOutHead, next, __ATOMIC_RELEASE);
}

// MIDI CC Out: sends the value parameter (0..127, CV driven) as a controller change whenever the whole
// number changes, at most once per block. Options: 0 channel (value + 1), 1 controller.
void renderMidiCcOut(Ctx& c)
{
    State& st = c.st; // fxi[0]: last value sent + 1 (0 = nothing yet)
    const float v = clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.0f, 127.0f);
    const uint16_t val = static_cast<uint16_t>(v + 0.5f);
    if (st.fxi[0] == 0)
    {
        st.fxi[0] = static_cast<uint16_t>(val + 1); // the first block only records the value
        return;
    }
    if (st.fxi[0] != val + 1)
    {
        st.fxi[0] = static_cast<uint16_t>(val + 1);
        pushMidiOut(c, 2, static_cast<uint8_t>(c.n.options[0] + 1), c.n.options[1], static_cast<uint8_t>(val));
    }
}

// MIDI PC Out: a program change (the Program parameter) on every rising edge of the trigger input.
// Options: 0 channel (value + 1).
void renderMidiPcOut(Ctx& c)
{
    State& st = c.st; // sw[0]: previous trigger level (1 = high)
    const float* trig = c.in[1]; // in[0] is the Program parameter's CV
    bool high = st.sw[0] > 0.5f;
    bool fire = false;
    for (uint32_t i = 0; trig != nullptr && i < c.frames; ++i)
    {
        const bool now = trig[i] > 0.5f;
        fire = fire || (now && !high);
        high = now;
    }
    st.sw[0] = high ? 1.0f : 0.0f;
    if (fire)
    {
        const float v = clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 0.0f, 127.0f);
        pushMidiOut(c, 3, static_cast<uint8_t>(c.n.options[0] + 1), static_cast<uint8_t>(v + 0.5f), 0);
    }
}

// MIDI Note Out: inputs note CV (1.0 per octave, A0 = 0), gate, velocity (0..1, when the option is on).
// A rising gate sends a note on, a falling gate the note off; a new note while the gate stays high
// sends off and on. One decision per block. Options: 0 channel (value + 1), 1 velocity input.
void renderMidiNoteOut(Ctx& c)
{
    State& st = c.st; // vgate bit 0: a note is sounding; vnote[0]: its number
    const uint8_t channel = static_cast<uint8_t>(c.n.options[0] + 1);
    const float* note = c.in[0];
    const float* gate = c.in[1];
    const float* vel = c.n.options[1] != 0 ? c.in[2] : nullptr;
    if (gate == nullptr)
    {
        if (st.vgate & 1)
        {
            pushMidiOut(c, 1, channel, st.vnote[0], 0);
            st.vgate = 0;
        }
        return;
    }
    int firstHigh = -1;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        if (gate[i] > 0.5f)
        {
            firstHigh = static_cast<int>(i);
            break;
        }
    }
    const bool highEnd = gate[c.frames - 1] > 0.5f;
    auto noteAt = [&](uint32_t i) {
        const float cv = note != nullptr ? note[i] : 0.0f;
        return static_cast<uint8_t>(clampf(cv * 12.0f + 69.0f + 0.5f, 0.0f, 127.0f));
    };
    auto velAt = [&](uint32_t i) {
        return vel != nullptr ? static_cast<uint8_t>(clampf(vel[i] * 127.0f + 0.5f, 1.0f, 127.0f)) : static_cast<uint8_t>(100);
    };
    if (!(st.vgate & 1))
    {
        if (firstHigh >= 0)
        {
            const uint8_t n = noteAt(static_cast<uint32_t>(firstHigh));
            pushMidiOut(c, 0, channel, n, velAt(static_cast<uint32_t>(firstHigh)));
            if (highEnd)
            {
                st.vgate = 1;
                st.vnote[0] = n;
            }
            else
            {
                pushMidiOut(c, 1, channel, n, 0); // a pulse shorter than a block
            }
        }
    }
    else if (!highEnd)
    {
        pushMidiOut(c, 1, channel, st.vnote[0], 0);
        st.vgate = 0;
    }
    else
    {
        const uint8_t n = noteAt(c.frames - 1);
        if (n != st.vnote[0])
        {
            pushMidiOut(c, 1, channel, st.vnote[0], 0);
            pushMidiOut(c, 0, channel, n, velAt(c.frames - 1));
            st.vnote[0] = n;
        }
    }
}

// MIDI Clock Out: 24 clocks per quarter note at the Tempo parameter (or the tapped tempo). Run In: the
// clock runs while the input is high (a rising edge sends Start, or Continue after a stop; a falling
// edge sends Stop). Reset In: a rising edge sends Stop then Start. Without Run In the clock always
// runs and no transport messages are sent. Options: 0 input (BPM, Tap), 1 run in, 2 reset in.
// Timing is block-granular: clocks leave in the block in which they fall due (about 3 ms of jitter).
void renderMidiClockOut(Ctx& c)
{
    State& st = c.st; // phase: clock ticks owed; fx[0]: tapped BPM; fx[1]: samples since last tap;
                      // sw[0]: run level; sw[1]: tap level; sw[2]: reset level; stage: 1 = has started
    const bool tapMode = c.n.options[0] != 0, runIn = c.n.options[1] != 0, resetIn = c.n.options[2] != 0;
    // inputs: 0 is the Tempo parameter's CV, 1 tap, 2 run, 3 reset (unconnected when their option is off)
    const float* tap = tapMode ? c.in[1] : nullptr;
    const float* run = runIn ? c.in[2] : nullptr;
    const float* reset = resetIn ? c.in[3] : nullptr;
    float bpm = clampf(paramValueAt(c.n.p[0], c.cv(c.n.p[0]), 0), 20.0f, 300.0f);
    if (tapMode)
    {
        float since = st.fx[1] + static_cast<float>(c.frames);
        bool prev = st.sw[1] > 0.5f;
        for (uint32_t i = 0; tap != nullptr && i < c.frames; ++i)
        {
            const bool now = tap[i] > 0.5f;
            if (now && !prev)
            {
                const float interval = st.fx[1] + static_cast<float>(i);
                if (st.fx[1] > 0.0f && interval > 0.2f * c.sr && interval < 3.0f * c.sr)
                {
                    st.fx[0] = clampf(60.0f * c.sr / interval, 20.0f, 300.0f);
                }
                st.fx[1] = -static_cast<float>(i);
                since = static_cast<float>(c.frames - i);
            }
            prev = now;
        }
        st.sw[1] = prev ? 1.0f : 0.0f;
        st.fx[1] = since;
        bpm = st.fx[0] > 0.0f ? st.fx[0] : bpm;
    }
    bool running = !runIn;
    if (runIn)
    {
        const bool was = st.sw[0] > 0.5f;
        bool now = was;
        for (uint32_t i = 0; run != nullptr && i < c.frames; ++i)
        {
            now = run[i] > 0.5f;
        }
        if (now && !was)
        {
            pushMidiOut(c, 4, 0, st.stage ? 0xFB : 0xFA, 0);
            st.stage = 1;
        }
        else if (!now && was)
        {
            pushMidiOut(c, 4, 0, 0xFC, 0);
        }
        st.sw[0] = now ? 1.0f : 0.0f;
        running = now;
    }
    if (resetIn)
    {
        const bool was = st.sw[2] > 0.5f;
        bool now = was, edge = false;
        for (uint32_t i = 0; reset != nullptr && i < c.frames; ++i)
        {
            const bool h = reset[i] > 0.5f;
            edge = edge || (h && !now);
            now = h;
        }
        st.sw[2] = now ? 1.0f : 0.0f;
        if (edge)
        {
            pushMidiOut(c, 4, 0, 0xFC, 0);
            pushMidiOut(c, 4, 0, 0xFA, 0);
            st.stage = 1;
            st.phase = 0.0f;
        }
    }
    if (running)
    {
        st.phase += bpm * (1.0f / 60.0f) * 24.0f * static_cast<float>(c.frames) / c.sr;
        while (st.phase >= 1.0f)
        {
            st.phase -= 1.0f;
            pushMidiOut(c, 4, 0, 0xF8, 0);
        }
    }
}

// UI Button: the output is 1 while the button is pressed (Momentary), or each press toggles it (Latched).
// A press is only delivered while the Patcher is in Interaction mode. The input (colour and brightness on a
// ZOIA) is accepted but not displayed yet. State: fx[0] = was held, fx[1] = latched.
void renderUiButton(Ctx& c)
{
    State& st = c.st;
    bool held = false;
    if (c.work != nullptr)
    {
        for (uint8_t k = 0; k < kUiButtons; ++k)
        {
            if (c.work->uiHeld[k] == c.n.id)
            {
                held = true;
            }
        }
    }
    float v;
    if (c.n.options[0] == 1)
    {
        if (held && st.fx[0] < 0.5f) st.fx[1] = st.fx[1] > 0.5f ? 0.0f : 1.0f;
        v = st.fx[1];
    }
    else
    {
        st.fx[1] = 0.0f; // leaving Latched mode clears the latch
        v = held ? 1.0f : 0.0f;
    }
    st.fx[0] = held ? 1.0f : 0.0f;
    for (uint32_t i = 0; i < c.frames; ++i) c.out[0][i] = v;
}

// Aliaser (an interpretation: Empress only says it compares samples of the input against each other
// and the differences become the output). The output is half the difference between each sample and
// the one `amount` samples earlier: a comb whose notches thicken as the amount grows. 1..512 samples.
// Memory: one pool unit.
void renderAliaser(Ctx& c)
{
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 1024, kMask = kRing - 1;
    State& st = c.st;
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, kRing * sizeof(int16_t));
    }
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    uint32_t wp = st.pos & kMask;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float amount = paramValue(c.n.p[0], cv != nullptr ? cv[i] : 0.0f);
        const uint32_t d = static_cast<uint32_t>(clampf(amount + 0.5f, 1.0f, 512.0f));
        const float x = clampf(in != nullptr ? in[i] : 0.0f, -3.99f, 3.99f);
        buf[wp] = toS16(x, 8192.0f);
        const float past = static_cast<float>(buf[(wp - d) & kMask]) * (1.0f / 8192.0f);
        c.out[0][i] = 0.5f * (x - past);
        wp = (wp + 1) & kMask;
    }
    st.pos = wp;
}

// CV Delay: delays a control signal by up to 1.5 s (16-bit storage, range +-4). Parameter: time (ms).
void renderCvDelay(Ctx& c)
{
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 2 * kUnitLength, kMask = kRing - 1;
    State& st = c.st;
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, kRing * sizeof(int16_t));
    }
    const float* in = c.in[0];
    const float* cv = c.cv(c.n.p[0]);
    uint32_t wp = st.pos;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float ms = paramValue(c.n.p[0], cv != nullptr ? cv[i] : 0.0f);
        const uint32_t d = static_cast<uint32_t>(clampf(ms * 0.001f * c.sr, 0.0f, static_cast<float>(kRing - 2)));
        buf[wp] = toS16(clampf(in != nullptr ? in[i] : 0.0f, -3.99f, 3.99f), 8192.0f);
        c.out[0][i] = static_cast<float>(buf[(wp - d) & kMask]) * (1.0f / 8192.0f);
        wp = (wp + 1) & kMask;
    }
    st.pos = wp;
}

// Looper (audio) and CV Loop. Inputs: in, rec gate, play gate, reverse gate, clear trigger, restart* trigger,
// stop/play* trigger. While rec is high on an empty loop the first pass records and sets the loop length when
// rec falls; on a loop that exists, rec overdubs (adds to what is stored) or replaces it (Overdub off). Play
// low stops the playhead (output silent); reverse high plays backwards; a clear trigger empties the loop.
// Options (order): length (max record time), playback (Loop / Once), hear while rec, overdub, speed control
// (Speed parameter: playback rate, 100 % = as recorded; CV multiplies it by 2^cv), length edit (Start and
// Length parameters in seconds of stored audio; Length 0 = to the end of the recording), restart input,
// stop/play trigger (replaces the Play gate: each rising edge toggles playback).
// The CV version stores every 8th sample and interpolates.
constexpr uint8_t kLooperUnits[6] = { 2, 4, 8, 16, 16, 16 };
constexpr uint8_t kLooperStep[6] = { 1, 1, 1, 1, 2, 3 }; // the 24 s and 32 s lengths store every 2nd / 3rd sample (averaged)
constexpr uint8_t kCvLoopUnits[3] = { 1, 2, 4 };
void renderLoop(Ctx& c, bool cvMode)
{
    State& st = c.st; // pos: record position (stored samples), phase: playhead inside the window, filled: loop length,
                      // stage: 0 empty, 1 recording, 2 loop; fx[0] restart, fx[1] stop/play, fx[3] clear: previous gate
                      // values; fx[2]: toggled play state; fx[4]: decimation counter; fx[6]: once-playback finished;
                      // fx[7]: previous play state; fx[8]: last stored index written
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        return;
    }
    const uint32_t lengthOption = c.n.options[0] > (cvMode ? 2 : 5) ? (cvMode ? 2 : 5) : c.n.options[0];
    const uint32_t units = cvMode ? kCvLoopUnits[lengthOption] : kLooperUnits[lengthOption];
    const uint32_t cap = units * kUnitLength;
    const float scale = cvMode ? 8192.0f : 32767.0f;
    const bool once = c.n.options[1] != 0;
    const bool hearRec = c.n.options[2] != 0;
    const bool overdub = c.n.options[3] != 0;
    const int speedUnit = c.n.options[4] > 3 ? 3 : c.n.options[4]; // 0 off, 1 %, 2 semitones, 3 cents
    const bool fixedLength = c.n.options[8] != 0;
    const bool lenEdit = c.n.options[5] != 0;
    const bool stopPlay = c.n.options[7] != 0;
    const float* in = c.in[0];
    const float* rec = c.in[1];
    const float* play = c.in[2];
    const float* rev = c.in[3];
    const float* clr = c.in[4];
    const float* restart = c.in[5];
    const float* toggle = c.in[6];
    // Speed: the p[0] block in %, p[1] in semitones, p[2] in cents (speed and pitch change together)
    const float* cvSpeed = speedUnit != 0 ? c.cv(c.n.p[speedUnit - 1]) : nullptr;
    auto speedAt = [&](float cvValue) {
        const float v = paramValue(c.n.p[speedUnit - 1], cvValue);
        return speedUnit == 1 ? v * 0.01f : (speedUnit == 2 ? fastExp2(v * (1.0f / 12.0f)) : fastExp2(v * (1.0f / 1200.0f)));
    };
    const float speedFixed = speedUnit != 0 ? speedAt(0.0f) : 1.0f;
    const float startSec = lenEdit ? paramValue(c.n.p[3], 0.0f) : 0.0f;
    const float lenSec = lenEdit ? paramValue(c.n.p[4], 0.0f) : 0.0f;
    // A loop loaded from a project: keep the memory the firmware is filling, then adopt it as the recorded loop.
    if (c.work != nullptr)
    {
        for (uint8_t k = 0; k < kLoopRestores; ++k)
        {
            LoopRestore& r = c.work->loopRestore[k];
            if (r.id != c.n.id || r.phase == 0)
            {
                continue;
            }
            if (st.reserved == 0)
            {
                st.reserved = 1;
                st.stage = 0;
                st.pos = 0;
                st.filled = 0;
                st.phase = 0.0f;
                st.fx[2] = 1.0f;
                st.fx[6] = 0.0f;
                st.fx[7] = 0.0f;
                st.fx[8] = -1.0f;
            }
            if (r.phase == 2)
            {
                const uint32_t f = r.filled > cap ? cap : r.filled;
                if (f > 1)
                {
                    st.stage = 2;
                    st.pos = f;
                    st.filled = f;
                    st.phase = 0.0f;
                    st.fx[4] = 0.0f;
                    st.fx[6] = 0.0f;
                    st.fx[8] = -1.0f;
                    st.fx[9] = 0.0f;
                    st.fx[10] = 0.0f;
                }
                r.phase = 0;
                r.id = 0;
            }
        }
    }
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, cap * sizeof(int16_t));
        st.stage = 0;
        st.pos = 0;
        st.filled = 0;
        st.phase = 0.0f;
        st.fx[2] = 1.0f;
        st.fx[6] = 0.0f;
        st.fx[7] = 0.0f;
        st.fx[8] = -1.0f;
    }
    const int step = cvMode ? 8 : kLooperStep[lengthOption];
    const float storedPerSec = c.sr / static_cast<float>(step);
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const bool recOn = rec != nullptr && rec[i] > 0.5f;
        const bool back = rev != nullptr && rev[i] > 0.5f;
        if (toggle != nullptr && risingEdge(toggle[i], st.fx[1]) && stopPlay)
        {
            st.fx[2] = st.fx[2] > 0.5f ? 0.0f : 1.0f;
        }
        const bool playOn = stopPlay ? st.fx[2] > 0.5f : (play != nullptr && play[i] > 0.5f);
        if (clr != nullptr && risingEdge(clr[i], st.fx[3]))
        {
            std::memset(buf, 0, cap * sizeof(int16_t));
            st.stage = 0;
            st.pos = 0;
            st.filled = 0;
            st.phase = 0.0f;
            st.fx[6] = 0.0f;
            st.fx[8] = -1.0f;
        }
        const float x = in != nullptr ? clampf(in[i], cvMode ? -3.99f : -1.0f, cvMode ? 3.99f : 1.0f) : 0.0f;
        const bool tick = (static_cast<int>(st.fx[4]) % step) == 0;
        st.fx[4] = static_cast<float>((static_cast<int>(st.fx[4]) + 1) % step);
        // reduced-rate storage (the longest looper times): average the samples of each group
        float stored = x;
        if (!cvMode && step > 1)
        {
            if (tick)
            {
                stored = st.fx[10] / static_cast<float>(step); // the group that just ended
                st.fx[10] = x;
            }
            else
            {
                st.fx[10] += x;
            }
        }
        float y = 0.0f;
        if (st.stage == 0 && recOn)
        {
            st.stage = 1;
            st.pos = 0;
            st.filled = 0;
        }
        if (st.stage == 1)
        {
            if (tick)
            {
                buf[st.pos] = toS16(stored, scale);
                ++st.pos;
                st.filled = st.pos;
            }
            if (hearRec)
            {
                y = x;
            }
            if (!recOn || st.pos >= cap)
            {
                st.stage = st.filled > 1 ? 2 : 0;
                st.phase = 0.0f;
                st.fx[6] = 0.0f;
                st.fx[8] = -1.0f;
            }
        }
        else if (st.stage == 2)
        {
            // Playback window inside the stored audio.
            const uint32_t s0 = static_cast<uint32_t>(clampf(startSec * storedPerSec, 0.0f, static_cast<float>(st.filled - 1)));
            const uint32_t avail = st.filled - s0;
            uint32_t wlen = lenSec > 0.0f ? static_cast<uint32_t>(clampf(lenSec * storedPerSec, 1.0f, static_cast<float>(avail))) : avail;
            wlen = wlen < 1 ? 1 : wlen;
            const bool wasPlaying = st.fx[7] > 0.5f;
            st.fx[7] = playOn ? 1.0f : 0.0f;
            const bool restartNow = (restart != nullptr && risingEdge(restart[i], st.fx[0])) || (playOn && !wasPlaying && once);
            if (restartNow)
            {
                st.phase = back ? static_cast<float>(wlen - 1) : 0.0f;
                st.fx[6] = 0.0f;
                st.fx[9] = 0.0f;
            }
            if (fixedLength && !once && playOn)
            {
                // Fixed: the loop restarts after its original duration, whatever the speed
                st.fx[9] += 1.0f;
                if (st.fx[9] >= static_cast<float>(wlen) * static_cast<float>(step))
                {
                    st.fx[9] = 0.0f;
                    st.phase = back ? static_cast<float>(wlen - 1) : 0.0f;
                    st.fx[6] = 0.0f;
                }
            }
            float pos = st.phase < static_cast<float>(wlen) ? st.phase : 0.0f;
            const bool finished = st.fx[6] > 0.5f;
            if ((playOn || recOn) && !finished)
            {
                const uint32_t i0 = static_cast<uint32_t>(pos);
                const float frac = pos - static_cast<float>(i0);
                const uint32_t i1 = i0 + 1 < wlen ? i0 + 1 : (once ? i0 : 0);
                const float a = static_cast<float>(buf[s0 + i0]) * (1.0f / scale);
                const float b = static_cast<float>(buf[s0 + i1]) * (1.0f / scale);
                y = a + (b - a) * frac;
                if (cvMode) st.fx[5] = y;
                if (recOn)
                {
                    const uint32_t wi = s0 + (static_cast<uint32_t>(pos + 0.5f) < wlen ? static_cast<uint32_t>(pos + 0.5f) : wlen - 1);
                    if (static_cast<float>(wi) != st.fx[8])
                    {
                        const float old = static_cast<float>(buf[wi]) * (1.0f / scale);
                        buf[wi] = toS16(clampf(overdub ? old + x : x, cvMode ? -3.99f : -1.0f, cvMode ? 3.99f : 1.0f), scale);
                        st.fx[8] = static_cast<float>(wi);
                    }
                }
                if (playOn)
                {
                    const float speed = cvSpeed != nullptr ? speedAt(cvSpeed[i]) : speedFixed;
                    const float adv = clampf(speed, 0.0f, 16.0f) / static_cast<float>(step);
                    pos += back ? -adv : adv;
                    const bool stopAtEnd = once || fixedLength; // Fixed: wait (a gap) for the next restart
                    if (pos >= static_cast<float>(wlen))
                    {
                        pos = stopAtEnd ? static_cast<float>(wlen - 1) : pos - static_cast<float>(wlen);
                        st.fx[6] = stopAtEnd ? 1.0f : 0.0f;
                    }
                    else if (pos < 0.0f)
                    {
                        pos = stopAtEnd ? 0.0f : pos + static_cast<float>(wlen);
                        st.fx[6] = stopAtEnd ? 1.0f : 0.0f;
                    }
                    pos = pos < 0.0f ? 0.0f : (pos >= static_cast<float>(wlen) ? 0.0f : pos);
                    st.phase = pos;
                }
            }
        }
        c.out[0][i] = y;
    }
}
void renderLooper(Ctx& c) { renderLoop(c, false); }
void renderCvLoop(Ctx& c) { renderLoop(c, true); }

// Rhythm: records the triggers that arrive while recording is on (up to 32, with their times) and plays
// the pattern back. While recording the input passes through.
// Inputs: trigger in, rec, play*. Outputs: trigger (5 ms pulses), done*.
// Options (order): play in, done out, rec mode. Rec mode Gate: recording while the rec input is high;
// Toggle: each rising edge of rec starts or stops recording. Without the Play input the recording loops
// forever; with it, each rising edge on Play plays the pattern once from the start, and Done (option) is high
// from the end of that pass until the next Play.
void renderRhythm(Ctx& c)
{
    State& st = c.st; // stage: 0 empty, 1 recording, 2 recorded; pos: time in the loop; filled: loop length;
                      // vage[0]: event count; ev[]: event times; aux: pulse left; fx[0], fx[1], fx[2]: trigger, rec
                      // and play edge memories; fx[3]: toggled rec state; fx[4]: playing (Play In); fx[5]: done
    const float* trig = c.in[0];
    const float* rec = c.in[1];
    const float* playIn = c.in[2];
    const bool playMode = c.n.options[0] != 0;
    const bool wantDone = (c.outMask & 2) != 0;
    const bool toggleRec = c.n.options[2] != 0;
    const float pulseLen = 0.005f * c.sr;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        bool recOn;
        if (toggleRec)
        {
            float prevRec = st.fx[1];
            if (rec != nullptr && risingEdge(rec[i], prevRec))
            {
                st.fx[3] = st.fx[3] > 0.5f ? 0.0f : 1.0f;
            }
            st.fx[1] = prevRec;
            recOn = st.fx[3] > 0.5f;
        }
        else
        {
            recOn = rec != nullptr && rec[i] > 0.5f;
        }
        const bool edge = trig != nullptr && risingEdge(trig[i], st.fx[0]);
        const bool playEdge = playIn != nullptr && risingEdge(playIn[i], st.fx[2]);
        if (recOn && st.stage != 1)
        {
            st.stage = 1;
            st.pos = 0;
            st.vage[0] = 0;
            st.fx[4] = 0.0f;
            st.fx[5] = 0.0f;
        }
        bool fire = false;
        if (st.stage == 1)
        {
            if (edge)
            {
                if (st.vage[0] < 32) st.ev[st.vage[0]++] = st.pos;
                fire = true;
            }
            ++st.pos;
            if (!recOn)
            {
                st.filled = st.pos;
                st.stage = (st.vage[0] > 0 && st.filled > 64) ? 2 : 0;
                st.pos = 0;
            }
        }
        else if (st.stage == 2)
        {
            if (playMode)
            {
                if (playEdge)
                {
                    st.fx[4] = 1.0f;
                    st.fx[5] = 0.0f;
                    st.pos = 0;
                }
                if (st.fx[4] > 0.5f)
                {
                    for (uint32_t k = 0; k < st.vage[0]; ++k)
                    {
                        if (st.ev[k] == st.pos) fire = true;
                    }
                    if (++st.pos >= st.filled)
                    {
                        st.pos = 0;
                        st.fx[4] = 0.0f;
                        st.fx[5] = 1.0f;
                    }
                }
            }
            else
            {
                for (uint32_t k = 0; k < st.vage[0]; ++k)
                {
                    if (st.ev[k] == st.pos) fire = true;
                }
                if (++st.pos >= st.filled) st.pos = 0;
            }
        }
        if (fire) st.aux = pulseLen;
        c.out[0][i] = st.aux > 0.0f ? 1.0f : 0.0f;
        if (wantDone) c.out[1][i] = st.fx[5];
        if (st.aux > 0.0f) st.aux -= 1.0f;
    }
}

// Sampler: plays a sample of the sample pool (see the registry entry for the options). The slot's sample is
// read through the firmware-supplied lookup; an empty slot gives silence. Playback position is kept as a
// frame index (st.pos) plus a fraction (fx[0]), read with linear interpolation. Starts and stops fade over
// 64 samples (1.5 ms) to avoid clicks. The pool's sample rate is assumed to be the engine's (44.1 kHz).
// Inputs: play, reverse*. Outputs: out L, out R, position*, loop end* (5 ms pulse).
// Parameter slots: speed %, pitch st, cents, start, length. Options: play, direction, speed unit, CV outs,
// slot, root note. State: stage = playing, fx[1] = play edge memory, fx[2] = fade gain, aux = end pulse left.
SampleLookup gSampleLookup = nullptr;

void renderSampler(Ctx& c)
{
    State& st = c.st;
    const float* playIn = c.in[0];
    const float* revIn = c.in[1];
    const int mode = c.n.options[0];    // 0 trigger, 1 gate, 2 loop
    const int dirMode = c.n.options[1]; // 0 forward, 1 reverse, 2 CV
    const int unit = c.n.options[2] > 2 ? 2 : c.n.options[2];
    const bool cvOuts = c.n.options[3] != 0;
    const uint8_t slot = c.n.options[4];
    const float rootOffset = (static_cast<float>(c.n.options[5]) - 69.0f) * (1.0f / 12.0f);
    float* outL = c.out[0];
    float* outR = (c.outMask & 2) != 0 ? c.out[1] : nullptr;
    float* posOut = (cvOuts && (c.outMask & 4) != 0) ? c.out[2] : nullptr;
    float* endOut = (cvOuts && (c.outMask & 8) != 0) ? c.out[3] : nullptr;
    const uint32_t n = c.frames;

    SampleRef ref{};
    const bool have = gSampleLookup != nullptr && gSampleLookup(slot, &ref) && ref.left != nullptr && ref.frames >= 2;
    const double len = have ? static_cast<double>(ref.frames) : 0.0;
    double a = 0.0, b = 0.0;
    if (have)
    {
        const float* cvStart = c.cv(c.n.p[3]);
        const float* cvLen = c.cv(c.n.p[4]);
        const float startN = clampf(paramValue(c.n.p[3], cvStart != nullptr ? cvStart[0] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float lenN = clampf(paramValue(c.n.p[4], cvLen != nullptr ? cvLen[0] : 0.0f) * 0.01f, 0.0f, 1.0f);
        a = static_cast<double>(startN) * len;
        b = a + static_cast<double>(lenN) * len;
        if (b > len) b = len;
    }
    const bool region = have && (b - a) >= 2.0;

    // Speed: the knob in the chosen unit, and the CV jack (octaves relative to the root note).
    const Param& sp = c.n.p[unit];
    const float raw = paramValue(sp, 0.0f);
    const float base = unit == 0 ? raw * 0.01f : (unit == 1 ? fastExp2(raw * (1.0f / 12.0f)) : fastExp2(raw * (1.0f / 1200.0f)));
    const float* cvSpeed = c.cv(sp);

    double pos = static_cast<double>(st.pos) + static_cast<double>(st.fx[0]);
    bool playing = st.stage != 0 && region;
    float gain = st.fx[2];
    const float pulseLen = 0.005f * c.sr;
    const float scale = 1.0f / 32768.0f;
    for (uint32_t i = 0; i < n; ++i)
    {
        const bool edge = playIn != nullptr && risingEdge(playIn[i], st.fx[1]);
        const bool high = playIn != nullptr && playIn[i] > 0.5f;
        const bool reverse = dirMode == 1 || (dirMode == 2 && revIn != nullptr && revIn[i] > 0.5f);
        if (!region)
        {
            playing = false;
        }
        else if (edge)
        {
            playing = true;
            pos = reverse ? b - 1.0 : a;
        }
        else if (playing && mode != 0 && !high)
        {
            playing = false; // gate / loop released
        }
        gain += clampf((playing ? 1.0f : 0.0f) - gain, -1.0f / 64.0f, 1.0f / 64.0f);
        float l = 0.0f, r = 0.0f;
        if (have && gain > 0.0f)
        {
            double p = pos < 0.0 ? 0.0 : (pos > len - 1.0 ? len - 1.0 : pos);
            const uint32_t i0 = static_cast<uint32_t>(p);
            const uint32_t i1 = i0 + 1 < ref.frames ? i0 + 1 : i0;
            const float f = static_cast<float>(p - static_cast<double>(i0));
            const float l0 = static_cast<float>(ref.left[i0]);
            l = (l0 + (static_cast<float>(ref.left[i1]) - l0) * f) * scale * gain;
            if (ref.right != nullptr)
            {
                const float r0 = static_cast<float>(ref.right[i0]);
                r = (r0 + (static_cast<float>(ref.right[i1]) - r0) * f) * scale * gain;
            }
            else
            {
                r = l;
            }
        }
        if (playing)
        {
            const float cvv = cvSpeed != nullptr ? fastExp2(clampf(cvSpeed[i], -10.0f, 10.0f) - rootOffset) : 1.0f;
            const double adv = static_cast<double>(clampf(base * cvv, 0.0f, 64.0f));
            pos += reverse ? -adv : adv;
            const double span = b - a;
            if (!reverse && pos >= b)
            {
                st.aux = pulseLen;
                if (mode == 2 && high) pos = a + std::fmod(pos - b, span);
                else { playing = false; pos = b - 1.0; }
            }
            else if (reverse && pos < a)
            {
                st.aux = pulseLen;
                if (mode == 2 && high) pos = b - std::fmod(a - pos, span);
                else { playing = false; pos = a; }
            }
        }
        outL[i] = l;
        if (outR != nullptr) outR[i] = r;
        if (posOut != nullptr)
        {
            posOut[i] = playing && region ? static_cast<float>(clampf(static_cast<float>((pos - a) / (b - a)), 0.0f, 1.0f)) : 0.0f;
        }
        if (endOut != nullptr) endOut[i] = st.aux > 0.0f ? 1.0f : 0.0f;
        if (st.aux > 0.0f) st.aux -= 1.0f;
    }
    st.stage = playing ? 1 : 0;
    st.fx[2] = gain;
    if (pos < 0.0) pos = 0.0;
    st.pos = static_cast<uint32_t>(pos);
    st.fx[0] = static_cast<float>(pos - static_cast<double>(st.pos));
}

// Pattern Notes: the notes that the pattern sequencer sends to one instrument slot (option Slot), on up to four
// voices (option Voices). Each voice has a pitch CV (0 = A4), a gate and a velocity (0..1). A new note takes the first
// free voice, else the oldest one (an interpretation; the allocation is local to the module). Events carry their sample
// offset, so gates rise and fall at the right sample. A note that starts in the same sample as another ends on the same
// voice gets a one-sample gate gap, so envelopes retrigger. State: fx[4v] pitch, fx[4v+1] gate, fx[4v+2] velocity,
// fx[4v+3] held note (-1 none); fxi[v] track, fxi[4+v] age, fxi[8+v] rise on the next sample, fxi[12+v] last fall sample + 1.
void renderPatternNotes(Ctx& c)
{
    State& st = c.st;
    const uint8_t slot = static_cast<uint8_t>(c.n.options[0]);
    int voices = c.n.options[1] + 1;
    voices = voices < 1 ? 1 : (voices > 4 ? 4 : voices);
    if (st.reserved == 0)
    {
        st.reserved = 1;
        for (int v = 0; v < 4; ++v)
        {
            st.fx[4 * v] = 0.0f;
            st.fx[4 * v + 1] = 0.0f;
            st.fx[4 * v + 2] = 0.0f;
            st.fx[4 * v + 3] = -1.0f;
            st.fxi[v] = 255;
            st.fx[16 + v] = 0.0f;
            st.fxi[8 + v] = 0;
            st.fxi[12 + v] = 0;
        }
        st.pos = 0;
    }
    for (int v = 0; v < 4; ++v) st.fxi[12 + v] = 0;
    uint16_t e = 0;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        while (e < c.patternCount && c.pattern[e].offset <= i)
        {
            const seq::PatternEvent& ev = c.pattern[e++];
            if (ev.slot != slot)
            {
                continue;
            }
            if (ev.on == 0)
            {
                for (int v = 0; v < voices; ++v)
                {
                    if (static_cast<int>(st.fx[4 * v + 3]) == ev.note && st.fxi[v] == ev.track)
                    {
                        st.fx[4 * v + 1] = 0.0f;
                        st.fx[4 * v + 3] = -1.0f;
                        st.fxi[8 + v] = 0;
                        st.fxi[12 + v] = i + 1;
                        break;
                    }
                }
                continue;
            }
            int pick = -1;
            for (int v = 0; v < voices && pick < 0; ++v)
            {
                if (st.fx[4 * v + 3] < 0.0f) pick = v; // free (released)
            }
            if (pick < 0)
            {
                pick = 0;
                for (int v = 1; v < voices; ++v)
                {
                    if (st.fx[16 + v] < st.fx[16 + pick]) pick = v; // the oldest
                }
            }
            const bool wasHigh = st.fx[4 * pick + 1] > 0.5f;
            const bool fellNow = st.fxi[12 + pick] == i + 1;
            st.fx[4 * pick] = (static_cast<float>(ev.note) - 69.0f) * (1.0f / 12.0f);
            st.fx[4 * pick + 2] = static_cast<float>(ev.velocity) * (1.0f / 127.0f);
            st.fx[4 * pick + 3] = static_cast<float>(ev.note);
            st.fxi[pick] = ev.track;
            st.fx[16 + pick] = static_cast<float>(++st.pos);
            if (wasHigh || fellNow)
            {
                st.fx[4 * pick + 1] = 0.0f; // a gap of one sample so that an envelope retriggers
                st.fxi[8 + pick] = 1;
            }
            else
            {
                st.fx[4 * pick + 1] = 1.0f;
            }
        }
        for (int v = 0; v < voices; ++v)
        {
            if (c.outMask & (1u << (3 * v))) c.out[3 * v][i] = st.fx[4 * v];
            if (c.outMask & (1u << (3 * v + 1))) c.out[3 * v + 1][i] = st.fx[4 * v + 1];
            if (c.outMask & (1u << (3 * v + 2))) c.out[3 * v + 2][i] = st.fx[4 * v + 2];
            if (st.fxi[8 + v] != 0)
            {
                st.fxi[8 + v] = 0;
                st.fx[4 * v + 1] = 1.0f; // high from the next sample
            }
        }
    }
}

// Granular: the input is written continuously into a 1.5 s buffer (unless Freeze is high) and up to 12
// overlapping grains read from it. Each grain is a squared-sine windowed piece at the set size, pitch
// (semitones) and a start position that is random within the spread (% of the buffer). Density is the
// grains per second. Parameter slots: size, density, pitch, spread, mix. Inputs: in, freeze, CVs.
void renderGranular(Ctx& c)
{
    State& st = c.st; // fx[3 v], fx[3 v + 1], fx[3 v + 2]: read position, age, length of voice v (length 0 = idle)
    int16_t* buf = c.delay;
    if (buf == nullptr)
    {
        std::memset(c.out[0], 0, c.frames * sizeof(float));
        if (c.outMask & 2) std::memset(c.out[1], 0, c.frames * sizeof(float));
        return;
    }
    constexpr uint32_t kRing = 2 * kUnitLength, kMask = kRing - 1;
    const int voices = static_cast<int>(clampf(static_cast<float>(c.n.options[0]) + 1.0f, 1.0f, 8.0f));
    const bool stereo = c.n.options[1] != 0;
    int16_t* bufR = buf + kRing; // the right channel's ring follows the left one (4 pool units in stereo)
    if (st.reserved == 0)
    {
        st.reserved = 1;
        std::memset(buf, 0, kRing * (stereo ? 2 : 1) * sizeof(int16_t));
        std::memset(st.fx, 0, sizeof(st.fx));
    }
    const float* in = c.in[0];
    const float* freeze = c.in[1];
    const float* inR = stereo ? c.in[2] : nullptr;
    const float* cvSize = c.cv(c.n.p[0]);
    const float* cvPos = c.cv(c.n.p[1]);
    const float* cvDens = c.cv(c.n.p[2]);
    const float* cvTex = c.cv(c.n.p[3]);
    const float* cvPitch = c.cv(c.n.p[4]);
    const float* cvSpread = c.cv(c.n.p[5]);
    const float* cvMix = c.cv(c.n.p[6]);
    const bool wantR = stereo && (c.outMask & 2) != 0;
    const bool posTap = c.n.options[2] != 0, sizeTap = c.n.options[3] != 0;
    const float* tapPosIn = posTap ? c.in[3] : nullptr;
    const float* tapSizeIn = sizeTap ? c.in[4] : nullptr;
    uint32_t wp = st.pos;
    for (uint32_t i = 0; i < c.frames; ++i)
    {
        const float x = in != nullptr ? clampf(in[i], -1.0f, 1.0f) : 0.0f;
        const float xr = stereo ? (inR != nullptr ? clampf(inR[i], -1.0f, 1.0f) : x) : x;
        const bool frozen = freeze != nullptr && freeze[i] > 0.5f;
        // Tap control: the time between the last two taps sets position or size (fx[30..33] position, fx[34..37] size:
        // previous tap input, samples since the last tap, tapped interval, a tap has been seen)
        float sizeMs = paramValue(c.n.p[0], cvSize != nullptr ? cvSize[i] : 0.0f);
        float posMs = paramValue(c.n.p[1], cvPos != nullptr ? cvPos[i] : 0.0f);
        if (posTap)
        {
            st.fx[31] += 1.0f;
            if (tapPosIn != nullptr && risingEdge(tapPosIn[i], st.fx[30]))
            {
                if (st.fx[33] > 0.5f && st.fx[31] > 0.002f * c.sr) st.fx[32] = st.fx[31];
                st.fx[33] = 1.0f;
                st.fx[31] = 0.0f;
            }
            if (st.fx[32] > 0.0f) posMs = clampf(st.fx[32] * 1000.0f / c.sr, 0.0f, 1400.0f);
        }
        if (sizeTap)
        {
            st.fx[35] += 1.0f;
            if (tapSizeIn != nullptr && risingEdge(tapSizeIn[i], st.fx[34]))
            {
                if (st.fx[37] > 0.5f && st.fx[35] > 0.002f * c.sr) st.fx[36] = st.fx[35];
                st.fx[37] = 1.0f;
                st.fx[35] = 0.0f;
            }
            if (st.fx[36] > 0.0f) sizeMs = clampf(st.fx[36] * 1000.0f / c.sr, 10.0f, 1000.0f);
        }
        if (!frozen)
        {
            buf[wp] = toS16(x, 32767.0f);
            if (stereo) bufR[wp] = toS16(xr, 32767.0f);
            wp = (wp + 1) & kMask;
        }
        if ((i & 7) == 0)
        {
            st.aux -= 8.0f;
            if (st.aux <= 0.0f)
            {
                const float dens = paramValue(c.n.p[2], cvDens != nullptr ? cvDens[i] : 0.0f);
                const float semis = paramValue(c.n.p[4], cvPitch != nullptr ? cvPitch[i] : 0.0f);
                const float spread = clampf(paramValue(c.n.p[5], cvSpread != nullptr ? cvSpread[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
                const float len = std::fmax(64.0f, sizeMs * 0.001f * c.sr);
                const float rate = fastExp2(semis * (1.0f / 12.0f));
                const float minOff = std::fmax(len * std::fmax(1.0f, rate) + 8.0f, posMs * 0.001f * c.sr);
                const float maxOff = std::fmax(minOff, static_cast<float>(kRing) * 0.95f);
                const float off = minOff + (maxOff - minOff) * spread * (0.5f * xorshift(st.rng) + 0.5f);
                for (int v = 0; v < voices; ++v)
                {
                    if (st.fx[3 * v + 2] <= 0.0f)
                    {
                        st.fx[3 * v] = static_cast<float>(wp) - off;
                        st.fx[3 * v + 1] = 0.0f;
                        st.fx[3 * v + 2] = len;
                        break;
                    }
                }
                st.aux += c.sr / std::fmax(0.5f, dens) * (0.75f + 0.5f * (0.5f * xorshift(st.rng) + 0.5f));
            }
        }
        const float semisNow = paramValue(c.n.p[4], cvPitch != nullptr ? cvPitch[i] : 0.0f);
        const float rateNow = fastExp2(semisNow * (1.0f / 12.0f));
        const float overlap = std::fmax(1.0f, paramValue(c.n.p[2], cvDens != nullptr ? cvDens[i] : 0.0f) *
                                                  sizeMs * 0.001f);
        const float texture = clampf(paramValue(c.n.p[3], cvTex != nullptr ? cvTex[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float edge = 0.5f * (1.0f - 0.8f * texture); // fade length at each end, as a fraction of the grain
        float sum = 0.0f, sumR = 0.0f;
        for (int v = 0; v < 8; ++v)
        {
            float& len = st.fx[3 * v + 2];
            if (len <= 0.0f) continue;
            float& pos = st.fx[3 * v];
            float& age = st.fx[3 * v + 1];
            const float ph = age / len;
            float w;
            if (ph < edge)
            {
                w = sineOfPhase(0.25f * ph / edge);
            }
            else if (ph > 1.0f - edge)
            {
                w = sineOfPhase(0.25f * (1.0f - ph) / edge);
            }
            else
            {
                w = 1.0f;
            }
            w *= w;
            const float fp = std::floor(pos);
            const uint32_t i0 = static_cast<uint32_t>(static_cast<int32_t>(fp)) & kMask;
            const float fr = pos - fp;
            const float a = static_cast<float>(buf[i0]), b = static_cast<float>(buf[(i0 + 1) & kMask]);
            sum += (a + (b - a) * fr) * (1.0f / 32768.0f) * w;
            if (stereo)
            {
                const float ar = static_cast<float>(bufR[i0]), br = static_cast<float>(bufR[(i0 + 1) & kMask]);
                sumR += (ar + (br - ar) * fr) * (1.0f / 32768.0f) * w;
            }
            pos += rateNow;
            age += 1.0f;
            if (age >= len) len = 0.0f;
        }
        const float m = clampf(paramValue(c.n.p[6], cvMix != nullptr ? cvMix[i] : 0.0f) * 0.01f, 0.0f, 1.0f);
        const float norm = 1.0f / std::sqrt(overlap);
        c.out[0][i] = x + (sum * norm - x) * m;
        if (wantR) c.out[1][i] = xr + (sumR * norm - xr) * m;
    }
    st.pos = wp;
}


// Output buffer pool: first-fit runs of contiguous buffers per state slot.
void releaseOutBuffers(Work* w, uint8_t s)
{
    if (w->outCount[s] != 0)
    {
        for (uint8_t k = 0; k < w->outCount[s]; ++k) w->outUsed[w->outBase[s] + k] = 0;
        w->outCount[s] = 0;
    }
}

// Makes sure state slot `s` holds exactly `n` buffers (zeroed when newly taken). False when the pool is full.
bool ensureOutBuffers(Work* w, uint8_t s, uint8_t n)
{
    if (w->outCount[s] == n)
    {
        return true;
    }
    releaseOutBuffers(w, s);
    for (uint16_t b = 0; b + n <= kOutBuffers; ++b)
    {
        bool free = true;
        for (uint8_t k = 0; k < n && free; ++k) free = w->outUsed[b + k] == 0;
        if (free)
        {
            for (uint8_t k = 0; k < n; ++k)
            {
                w->outUsed[b + k] = 1;
                std::memset(w->outPool[b + k], 0, sizeof(w->outPool[0]));
            }
            w->outBase[s] = b;
            w->outCount[s] = n;
            return true;
        }
    }
    return false;
}

inline float* outBuffer(Work* w, uint8_t s, uint8_t k)
{
    return k < w->outCount[s] ? w->outPool[w->outBase[s] + k] : w->outScratch;
}

// Modules that act on the outside world are rendered even when nothing they feed reaches an Output.
inline bool isEndpoint(uint8_t kind)
{
    return kind == static_cast<uint8_t>(NodeKind::kOutput) || kind == static_cast<uint8_t>(NodeKind::kMidiCcOut) ||
           kind == static_cast<uint8_t>(NodeKind::kMidiPcOut) || kind == static_cast<uint8_t>(NodeKind::kMidiNoteOut) ||
           kind == static_cast<uint8_t>(NodeKind::kMidiClockOut);
}

inline uint8_t poolUnitsFor(NodeKind k, const uint8_t* options)
{
    switch (k)
    {
        case NodeKind::kDelay: return kUnitsPerDelay;
        case NodeKind::kChorus:
        case NodeKind::kFlanger:
        case NodeKind::kReverb:
        case NodeKind::kVibrato:
        case NodeKind::kDiffuser:
        case NodeKind::kPitchShifter:
        case NodeKind::kAliaser: return 1;
        case NodeKind::kStereoSpread: return options[0] == 0 ? 1 : 0;
        case NodeKind::kGranular: return options[1] != 0 ? 4 : 2;
        case NodeKind::kModDelay:
        case NodeKind::kCvDelay: return k == NodeKind::kModDelay ? 4 : 2;
        case NodeKind::kLooper: return kLooperUnits[options[0] > 5 ? 5 : options[0]];
        case NodeKind::kCvLoop: return kCvLoopUnits[options[0] > 2 ? 2 : options[0]];
        default: return 0;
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
        case kTypeTrkClk: *kind = NodeKind::kTrackerClock; return true;
        case kTypeAudioIn: *kind = NodeKind::kAudioIn; return true;
        case kTypeDelay: *kind = NodeKind::kDelay; return true;
        case kTypeMixer: *kind = NodeKind::kMixer; return true;
        case kTypePanner: *kind = NodeKind::kPanner; return true;
        case kTypeSlew: *kind = NodeKind::kSlew; return true;
        case kTypeMult: *kind = NodeKind::kMultiply; return true;
        case kTypeComp: *kind = NodeKind::kCompressor; return true;
        case kTypeQuant: *kind = NodeKind::kQuantizer; return true;
        case kTypeCmp: *kind = NodeKind::kComparator; return true;
        case kTypeFlip: *kind = NodeKind::kFlipFlop; return true;
        case kTypeRect: *kind = NodeKind::kRectify; return true;
        case kTypeCvFilt: *kind = NodeKind::kCvFilter; return true;
        case kTypeMidiNote: *kind = NodeKind::kMidiNotes; return true;
        case kTypeSteps: *kind = NodeKind::kSteps; return true;
        case kTypeCvMix: *kind = NodeKind::kCvMixer; return true;
        case kTypeTapCv: *kind = NodeKind::kTapCv; return true;
        case kTypeCrush: *kind = NodeKind::kBitCrusher; return true;
        case kTypeAudInv: *kind = NodeKind::kInvert; return true;
        case kTypeBalance: *kind = NodeKind::kBalance; return true;
        case kTypeInSw: *kind = NodeKind::kInSwitch; return true;
        case kTypeOutSw: *kind = NodeKind::kOutSwitch; return true;
        case kTypeAudInSw: *kind = NodeKind::kAudInSwitch; return true;
        case kTypeAudOutSw: *kind = NodeKind::kAudOutSwitch; return true;
        case kTypeMidiCc: *kind = NodeKind::kMidiCc; return true;
        case kTypeRingMod: *kind = NodeKind::kRingMod; return true;
        case kTypeTremolo: *kind = NodeKind::kTremolo; return true;
        case kTypePhaser: *kind = NodeKind::kPhaser; return true;
        case kTypeChorus: *kind = NodeKind::kChorus; return true;
        case kTypeFlanger: *kind = NodeKind::kFlanger; return true;
        case kTypeReverb: *kind = NodeKind::kReverb; return true;
        case kTypeVibrato: *kind = NodeKind::kVibrato; return true;
        case kTypeGate: *kind = NodeKind::kGate; return true;
        case kTypeEnvFilter: *kind = NodeKind::kEnvFilter; return true;
        case kTypeFuzz: *kind = NodeKind::kFuzz; return true;
        case kTypeOverdrive: *kind = NodeKind::kOverdrive; return true;
        case kTypeCabinet: *kind = NodeKind::kCabinet; return true;
        case kTypeModDelay: *kind = NodeKind::kModDelay; return true;
        case kTypeMultiFilter: *kind = NodeKind::kMultiFilter; return true;
        case kTypeToneControl: *kind = NodeKind::kToneControl; return true;
        case kTypeAllPass: *kind = NodeKind::kAllPass; return true;
        case kTypeStereoSpread: *kind = NodeKind::kStereoSpread; return true;
        case kTypeBitMod: *kind = NodeKind::kBitModulator; return true;
        case kTypeDiffuser: *kind = NodeKind::kDiffuser; return true;
        case kTypePitchShift: *kind = NodeKind::kPitchShifter; return true;
        case kTypeOnset: *kind = NodeKind::kOnset; return true;
        case kTypePitchDet: *kind = NodeKind::kPitchDetector; return true;
        case kTypeCvDelay: *kind = NodeKind::kCvDelay; return true;
        case kTypeLooper: *kind = NodeKind::kLooper; return true;
        case kTypeCvLoop: *kind = NodeKind::kCvLoop; return true;
        case kTypeRhythm: *kind = NodeKind::kRhythm; return true;
        case kTypeGranular: *kind = NodeKind::kGranular; return true;
        case kTypeMidiBend: *kind = NodeKind::kMidiBend; return true;
        case kTypeMidiPress: *kind = NodeKind::kMidiPressure; return true;
        case kTypeMidiCcOut: *kind = NodeKind::kMidiCcOut; return true;
        case kTypeMidiPcOut: *kind = NodeKind::kMidiPcOut; return true;
        case kTypeMidiNoteOut: *kind = NodeKind::kMidiNoteOut; return true;
        case kTypeMidiClockOut: *kind = NodeKind::kMidiClockOut; return true;
        case kTypeUiButton: *kind = NodeKind::kUiButton; return true;
        case kTypeAliaser: *kind = NodeKind::kAliaser; return true;
        case kTypeSampler: *kind = NodeKind::kSampler; return true;
        case kTypePatternNotes: *kind = NodeKind::kPatternNotes; return true;
        default: return false;
    }
}

} // namespace

void setSampleLookup(SampleLookup lookup)
{
    gSampleLookup = lookup;
}

// -------------------------------------------------------------------------------- PatchEngine

void PatchEngine::begin(Work* work, float sampleRate, int16_t* delayPool)
{
    work_ = work;
    sampleRate_ = sampleRate;
    delayPool_ = delayPool;
    std::memset(work_, 0, sizeof(Work));
    work_->extBpm = 120.0f;
    work_->limGain = 1.0f;
    for (uint8_t g = 0; g < kGroups; ++g)
    {
        work_->groupGain[g] = 1.0f;
        work_->groupGainNow[g] = 1.0f;
    }
}

bool PatchEngine::loopInfo(model::ModuleId id, LoopInfo* out) const
{
    const Compiled* c = published();
    if (c == nullptr || out == nullptr || delayPool_ == nullptr)
    {
        return false;
    }
    for (uint8_t i = 0; i < c->nodeCount; ++i)
    {
        const Node& n = c->nodes[i];
        if (n.id != id || (n.kind != static_cast<uint8_t>(NodeKind::kLooper) && n.kind != static_cast<uint8_t>(NodeKind::kCvLoop)) ||
            n.slot == 0xFF)
        {
            continue;
        }
        const bool cv = n.kind == static_cast<uint8_t>(NodeKind::kCvLoop);
        const uint8_t option = n.options[0] > (cv ? 2 : 5) ? (cv ? 2 : 5) : n.options[0];
        const uint32_t units = cv ? kCvLoopUnits[option] : kLooperUnits[option];
        const uint32_t step = cv ? 8u : kLooperStep[option];
        const State& st = work_->state[n.stateIndex];
        out->data = delayPool_ + static_cast<size_t>(n.slot) * kUnitLength;
        out->capacity = units * kUnitLength;
        out->cv = cv;
        out->sampleRate = static_cast<uint32_t>(sampleRate_ / static_cast<float>(step) + 0.5f);
        out->count = (st.serial == n.stateSerial && st.reserved != 0 && st.stage == 2) ? (st.filled < out->capacity ? st.filled : out->capacity) : 0;
        return true;
    }
    return false;
}

bool PatchEngine::loopRestoreBegin(model::ModuleId id)
{
    if (work_ == nullptr || id == model::kInvalidModuleId) return false;
    for (uint8_t k = 0; k < kLoopRestores; ++k)
    {
        if (work_->loopRestore[k].id == 0 || work_->loopRestore[k].id == id)
        {
            work_->loopRestore[k].filled = 0;
            work_->loopRestore[k].phase = 1;
            __atomic_store_n(&work_->loopRestore[k].id, id, __ATOMIC_RELEASE);
            return true;
        }
    }
    return false;
}

void PatchEngine::loopRestoreApply(model::ModuleId id, uint32_t filled)
{
    if (work_ == nullptr) return;
    for (uint8_t k = 0; k < kLoopRestores; ++k)
    {
        if (work_->loopRestore[k].id == id)
        {
            work_->loopRestore[k].filled = filled;
            __atomic_store_n(&work_->loopRestore[k].phase, static_cast<uint8_t>(2), __ATOMIC_RELEASE);
            return;
        }
    }
}

void PatchEngine::midiNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on)
{
    if (work_ == nullptr)
    {
        return;
    }
    const uint8_t head = work_->midiHead;
    const uint8_t next = static_cast<uint8_t>((head + 1) & (kMidiRing - 1));
    if (next == __atomic_load_n(&work_->midiTail, __ATOMIC_ACQUIRE))
    {
        return; // full
    }
    work_->midiRing[head] = MidiEvent{ channel, note, velocity, static_cast<uint8_t>(on ? 1 : 0), 0 };
    __atomic_store_n(&work_->midiHead, next, __ATOMIC_RELEASE);
}

void PatchEngine::midiCc(uint8_t channel, uint8_t controller, uint8_t value)
{
    if (work_ == nullptr)
    {
        return;
    }
    const uint8_t head = work_->midiHead;
    const uint8_t next = static_cast<uint8_t>((head + 1) & (kMidiRing - 1));
    if (next == __atomic_load_n(&work_->midiTail, __ATOMIC_ACQUIRE))
    {
        return; // full
    }
    work_->midiRing[head] = MidiEvent{ channel, controller, value, 1, 1 };
    __atomic_store_n(&work_->midiHead, next, __ATOMIC_RELEASE);
}

void PatchEngine::midiPitchBend(uint8_t channel, uint16_t value)
{
    if (work_ == nullptr)
    {
        return;
    }
    const uint8_t head = work_->midiHead;
    const uint8_t next = static_cast<uint8_t>((head + 1) & (kMidiRing - 1));
    if (next == __atomic_load_n(&work_->midiTail, __ATOMIC_ACQUIRE))
    {
        return; // full
    }
    work_->midiRing[head] = MidiEvent{ channel, static_cast<uint8_t>(value & 0x7F), static_cast<uint8_t>((value >> 7) & 0x7F), 1, 2 };
    __atomic_store_n(&work_->midiHead, next, __ATOMIC_RELEASE);
}

void PatchEngine::midiPressure(uint8_t channel, uint8_t value)
{
    if (work_ == nullptr)
    {
        return;
    }
    const uint8_t head = work_->midiHead;
    const uint8_t next = static_cast<uint8_t>((head + 1) & (kMidiRing - 1));
    if (next == __atomic_load_n(&work_->midiTail, __ATOMIC_ACQUIRE))
    {
        return; // full
    }
    work_->midiRing[head] = MidiEvent{ channel, 0, static_cast<uint8_t>(value & 0x7F), 1, 3 };
    __atomic_store_n(&work_->midiHead, next, __ATOMIC_RELEASE);
}

bool PatchEngine::popMidiOut(MidiOut* out)
{
    if (work_ == nullptr)
    {
        return false;
    }
    const uint8_t tail = work_->midiOutTail;
    if (tail == __atomic_load_n(&work_->midiOutHead, __ATOMIC_ACQUIRE))
    {
        return false;
    }
    *out = work_->midiOutRing[tail];
    __atomic_store_n(&work_->midiOutTail, static_cast<uint8_t>((tail + 1) & (kMidiOutRing - 1)), __ATOMIC_RELEASE);
    return true;
}

void PatchEngine::uiButton(model::ModuleId id, bool down)
{
    if (work_ == nullptr || id == 0)
    {
        return;
    }
    for (uint8_t k = 0; k < kUiButtons; ++k)
    {
        if (work_->uiHeld[k] == id)
        {
            if (!down)
            {
                work_->uiHeld[k] = 0;
            }
            return;
        }
    }
    if (down)
    {
        for (uint8_t k = 0; k < kUiButtons; ++k)
        {
            if (work_->uiHeld[k] == 0)
            {
                work_->uiHeld[k] = id;
                return;
            }
        }
    }
}

void PatchEngine::setTransport(float bpm, bool running, uint32_t pulses, uint8_t startSerial)
{
    if (work_ != nullptr)
    {
        work_->extBpm = bpm;
        work_->extRunning = running ? 1 : 0;
        work_->extPulses = pulses;
        work_->extStartSerial = startSerial;
    }
}

// One clock timeline for every Tracker Clock module. It free-runs at the Tracker's tempo; when MIDI
// clock pulses arrive it is pinned to the pulse count (tick = pulses since the last Start - 1, plus
// half a block for the unknown arrival time inside the previous block) and never runs ahead of the
// next pulse, so a module locks to the individual pulses with at most one block (2.9 ms) of jitter.
// The position is published wrapped at 288 ticks, a whole number of periods of every beat modifier.
void PatchEngine::advanceClock(uint32_t frames)
{
    const float bpm = clampf(work_->extBpm, 20.0f, 400.0f);
    tickRate_ = bpm * (24.0f / 60.0f) / sampleRate_;
    const bool running = work_->extRunning != 0;
    const uint32_t pulses = work_->extPulses;
    const uint8_t serial = work_->extStartSerial;
    if (!clockInit_)
    {
        clockInit_ = true;
        lastPulses_ = pulseBase_ = pulses;
        lastSerial_ = serial;
    }
    if ((running && !lastRunning_) || serial != lastSerial_)
    {
        tick_ = 0.0;
        pulseTick_ = 0.0;
        pulseBase_ = pulses;
        resetLeft_ = 0.005f * sampleRate_;
    }
    lastRunning_ = running;
    lastSerial_ = serial;
    if (pulses != lastPulses_)
    {
        lastPulses_ = pulses;
        extActive_ = true;
        idleBlocks_ = 0;
        const uint32_t since = pulses - pulseBase_;
        pulseTick_ = since >= 1 ? static_cast<double>(since - 1) : 0.0;
        tick_ = pulseTick_ + 0.5 * tickRate_ * static_cast<double>(frames);
    }
    else if (extActive_ && ++idleBlocks_ * frames > sampleRate_ * 0.5f)
    {
        extActive_ = false;
    }
    // the blocks below see the tick at the start of this block
    publishedTick_ = std::fmod(tick_, 288.0);
    publishedReset_ = resetLeft_;
    // advance to the next block
    tick_ += static_cast<double>(tickRate_) * frames;
    if (extActive_ && tick_ > pulseTick_ + 0.999)
    {
        tick_ = pulseTick_ + 0.999;
    }
    if (!extActive_ && tick_ > 1.0e9)
    {
        tick_ = std::fmod(tick_, 288.0);
    }
    resetLeft_ = resetLeft_ > static_cast<float>(frames) ? resetLeft_ - static_cast<float>(frames) : 0.0f;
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
            releaseOutBuffers(work_, s);
        }
    }

    // Release pool units whose module is gone.
    for (uint8_t d = 0; d < kPoolUnits; ++d)
    {
        if (work_->delayOwner[d] != kInvalidModuleId && patch.findModule(work_->delayOwner[d]) == nullptr)
        {
            work_->delayOwner[d] = kInvalidModuleId;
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
        {
            uint8_t outs = 0;
            for (uint8_t pi2 = 0; pi2 < type->portCount; ++pi2) outs += type->ports[pi2].direction == PortDirection::kOutput;
            if (!ensureOutBuffers(work_, static_cast<uint8_t>(s), outs))
            {
                work_->stateOwner[s] = kInvalidModuleId;
                continue; // the output pool is full: this module is not rendered
            }
        }
        Node& n = c.nodes[c.nodeCount];
        n.id = id;
        n.kind = static_cast<uint8_t>(kind);
        n.stateIndex = static_cast<uint8_t>(s);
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
            p.cvScale = (p.exp && vd->cvOctaves > 0.0f && p.span > 0.0f) ? vd->cvOctaves / p.span : 1.0f;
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
        n.slot = 0xFF;
        {
            const uint8_t units = poolUnitsFor(kind, n.options);
            uint8_t first = 0xFF, owned = 0;
            for (uint8_t d = 0; d < kPoolUnits; ++d)
            {
                if (work_->delayOwner[d] == id)
                {
                    if (first == 0xFF) first = d;
                    ++owned;
                }
            }
            if (units != 0 && owned == units)
            {
                n.slot = first;
            }
            else
            {
                for (uint8_t d = 0; d < kPoolUnits; ++d)
                {
                    if (work_->delayOwner[d] == id) work_->delayOwner[d] = kInvalidModuleId;
                }
                // A Delay takes an aligned run (one slot); the others take the first free run.
                const uint8_t step = units == kUnitsPerDelay ? kUnitsPerDelay : 1;
                for (uint8_t d = 0; units != 0 && d + units <= kPoolUnits && n.slot == 0xFF; d = static_cast<uint8_t>(d + step))
                {
                    bool freeRun = true;
                    for (uint8_t k = 0; k < units; ++k)
                    {
                        freeRun = freeRun && work_->delayOwner[d + k] == kInvalidModuleId;
                    }
                    if (freeRun)
                    {
                        for (uint8_t k = 0; k < units; ++k) work_->delayOwner[d + k] = id;
                        n.slot = d;
                        ++work_->stateOwnerSerial[s]; // fresh, empty memory
                    }
                }
                if (units == 0 || n.slot == 0xFF)
                {
                    // nothing allocated; a module that lost its memory restarts clean when it gets some
                    if (owned != 0) ++work_->stateOwnerSerial[s];
                }
            }
        }
        n.stateSerial = work_->stateOwnerSerial[s];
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
        c.nodes[s].outMask = c.nodes[s].outMask | (1u << out);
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
        if (!isEndpoint(c.nodes[root].kind) || color[root] != 0)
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

    // Generation: lets constant nodes re-render exactly once after every sync.
    c.generation = static_cast<uint16_t>(++syncGeneration_ == 0 ? ++syncGeneration_ : syncGeneration_);

    // ---- per-node incoming edge lists, and the inputs that can be read in place (no copy): an input
    // ---- fed by exactly one edge that has unity gain and is not a feedback edge
    {
        uint16_t fill = 0;
        for (uint8_t n = 0; n < c.nodeCount; ++n)
        {
            c.edgeFirst[n] = fill;
            c.edgeCountOf[n] = 0;
            for (uint16_t ei = 0; ei < c.edgeCount; ++ei)
            {
                if (c.edges[ei].dst == n)
                {
                    c.edgeIndex[fill++] = ei;
                    ++c.edgeCountOf[n];
                }
            }
        }
        // a Value module with nothing driving it is a constant
        for (uint8_t n = 0; n < c.nodeCount; ++n)
        {
            c.nodes[n].constant = (c.nodes[n].kind == static_cast<uint8_t>(NodeKind::kValue) && c.edgeCountOf[n] == 0) ? 1 : 0;
        }
        for (uint16_t ei = 0; ei < c.edgeCount; ++ei)
        {
            Edge& e = c.edges[ei];
            uint8_t same = 0;
            for (uint16_t ej = 0; ej < c.edgeCount; ++ej)
            {
                same = static_cast<uint8_t>(same + (c.edges[ej].dst == e.dst && c.edges[ej].dstInput == e.dstInput));
            }
            e.direct = (same == 1 && e.delayed == 0 && e.gain == 1.0f) ? 1 : 0;
        }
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
    const seq::PatternEvent* patternEvents = patEvents_; // valid for this block only
    const uint16_t patternCount = patCount_;
    patEvents_ = nullptr;
    patCount_ = 0;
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

    {
        // group buses: clear the ones the previous block used; the Output modules mark the ones they feed
        const uint8_t used = work_->groupUsed;
        work_->groupUsed = 0;
        for (uint8_t g = 0; g < kGroups; ++g)
        {
            if ((used & (1u << g)) != 0)
            {
                std::memset(work_->group[g], 0, sizeof(work_->group[g]));
            }
        }
    }
    advanceClock(frames);
    MidiEvent events[kMidiRing];
    uint8_t eventCount = 0;
    {
        uint8_t tail = work_->midiTail;
        const uint8_t head = __atomic_load_n(&work_->midiHead, __ATOMIC_ACQUIRE);
        while (tail != head && eventCount < kMidiRing)
        {
            events[eventCount++] = work_->midiRing[tail];
            tail = static_cast<uint8_t>((tail + 1) & (kMidiRing - 1));
        }
        __atomic_store_n(&work_->midiTail, tail, __ATOMIC_RELEASE);
    }

    for (uint8_t oi = 0; oi < kMaxModules && c.order[oi] != 0xFF; ++oi)
    {
        const uint8_t ni = c.order[oi];
        const Node& n = c.nodes[ni];
        State& st = work_->state[n.stateIndex];
        if (st.serial != n.stateSerial || st.rng == 0)
        {
            resetState(st, n.id, n.stateSerial);
            for (uint8_t k = 0; k < work_->outCount[n.stateIndex]; ++k) std::memset(outBuffer(work_, n.stateIndex, k), 0, sizeof(work_->outScratch));
        }

        if (n.constant && st.cfg == c.generation)
        {
            continue; // its output buffer still holds the value
        }
        st.cfg = n.constant ? c.generation : st.cfg;
        Ctx ctx{ n, st, {}, {}, frames, sampleRate_ };
        ctx.outMask = n.outMask;
        ctx.delay = (n.slot != 0xFF && delayPool_ != nullptr) ? delayPool_ + static_cast<uint32_t>(n.slot) * kUnitLength : nullptr;
        ctx.events = events;
        ctx.pattern = patternEvents;
        ctx.patternCount = patternCount;
        ctx.work = work_;
        ctx.eventCount = eventCount;
        ctx.tick = publishedTick_;
        ctx.tickRate = tickRate_;
        ctx.resetLeft = publishedReset_;
        ctx.bpm = work_->extBpm;
        ctx.running = work_->extRunning != 0;
        const float* inPtr[kMaxInputs] = {};
        for (uint8_t k = 0; k < c.edgeCountOf[ni]; ++k)
        {
            const Edge& e = c.edges[c.edgeIndex[c.edgeFirst[ni] + k]];
            const float* src = outBuffer(work_, c.nodes[e.src].stateIndex, e.srcOutput);
            if (e.direct)
            {
                inPtr[e.dstInput] = src; // read in place
                continue;
            }
            float* acc = work_->in[e.dstInput];
            if (inPtr[e.dstInput] == nullptr)
            {
                for (uint32_t i = 0; i < frames; ++i) acc[i] = src[i] * e.gain;
                inPtr[e.dstInput] = acc;
            }
            else
            {
                for (uint32_t i = 0; i < frames; ++i) acc[i] += src[i] * e.gain;
            }
        }
        for (uint8_t k = 0; k < kMaxInputs; ++k)
        {
            ctx.in[k] = inPtr[k];
        }
        for (uint8_t k = 0; k < kMaxOutputs; ++k)
        {
            ctx.out[k] = outBuffer(work_, n.stateIndex, k);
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
            case NodeKind::kQuantizer: renderQuantizer(ctx); break;
            case NodeKind::kComparator: renderComparator(ctx); break;
            case NodeKind::kFlipFlop: renderFlipFlop(ctx); break;
            case NodeKind::kRectify: renderRectify(ctx); break;
            case NodeKind::kCvFilter: renderCvFilter(ctx); break;
            case NodeKind::kMidiNotes: renderMidiNotes(ctx); break;
            case NodeKind::kSteps: renderSteps(ctx); break;
            case NodeKind::kCvMixer: renderCvMixer(ctx); break;
            case NodeKind::kTapCv: renderTapCv(ctx); break;
            case NodeKind::kBitCrusher: renderBitCrusher(ctx); break;
            case NodeKind::kBalance: renderBalance(ctx); break;
            case NodeKind::kInSwitch: renderInSwitch(ctx, true); break;
            case NodeKind::kAudInSwitch: renderInSwitch(ctx, true); break;
            case NodeKind::kOutSwitch: renderOutSwitch(ctx, true); break;
            case NodeKind::kAudOutSwitch: renderOutSwitch(ctx, true); break;
            case NodeKind::kMidiCc: renderMidiCc(ctx); break;
            case NodeKind::kRingMod: renderRingMod(ctx); break;
            case NodeKind::kTremolo: renderTremolo(ctx); break;
            case NodeKind::kPhaser: renderPhaser(ctx); break;
            case NodeKind::kChorus: renderChorus(ctx); break;
            case NodeKind::kFlanger: renderFlanger(ctx); break;
            case NodeKind::kReverb: renderReverb(ctx); break;
            case NodeKind::kVibrato: renderVibrato(ctx); break;
            case NodeKind::kGate: renderGate(ctx); break;
            case NodeKind::kEnvFilter: renderEnvFilter(ctx); break;
            case NodeKind::kFuzz: renderFuzz(ctx); break;
            case NodeKind::kOverdrive: renderOverdrive(ctx); break;
            case NodeKind::kCabinet: renderCabinet(ctx); break;
            case NodeKind::kModDelay: renderModDelayLine(ctx); break;
            case NodeKind::kMultiFilter: renderMultiFilter(ctx); break;
            case NodeKind::kToneControl: renderToneControl(ctx); break;
            case NodeKind::kAllPass: renderAllPass(ctx); break;
            case NodeKind::kStereoSpread: renderStereoSpread(ctx); break;
            case NodeKind::kBitModulator: renderBitModulator(ctx); break;
            case NodeKind::kDiffuser: renderDiffuser(ctx); break;
            case NodeKind::kPitchShifter: renderPitchShifter(ctx); break;
            case NodeKind::kOnset: renderOnset(ctx); break;
            case NodeKind::kPitchDetector: renderPitchDetector(ctx); break;
            case NodeKind::kMidiBend: renderMidiBend(ctx); break;
            case NodeKind::kMidiPressure: renderMidiPressure(ctx); break;
            case NodeKind::kMidiCcOut: renderMidiCcOut(ctx); break;
            case NodeKind::kMidiPcOut: renderMidiPcOut(ctx); break;
            case NodeKind::kMidiNoteOut: renderMidiNoteOut(ctx); break;
            case NodeKind::kMidiClockOut: renderMidiClockOut(ctx); break;
            case NodeKind::kUiButton: renderUiButton(ctx); break;
            case NodeKind::kAliaser: renderAliaser(ctx); break;
            case NodeKind::kSampler: renderSampler(ctx); break;
            case NodeKind::kPatternNotes: renderPatternNotes(ctx); break;
            case NodeKind::kCvDelay: renderCvDelay(ctx); break;
            case NodeKind::kLooper: renderLooper(ctx); break;
            case NodeKind::kCvLoop: renderCvLoop(ctx); break;
            case NodeKind::kRhythm: renderRhythm(ctx); break;
            case NodeKind::kGranular: renderGranular(ctx); break;
            case NodeKind::kTrackerClock: renderTrackerClock(ctx); break;
            case NodeKind::kAudioIn: renderAudioIn(ctx, work_->audioIn[0], work_->audioIn[1]); break;
            case NodeKind::kDelay: renderDelay(ctx); break;
            case NodeKind::kMixer: renderMixer(ctx); break;
            case NodeKind::kPanner: renderPanner(ctx); break;
            case NodeKind::kSlew: renderSlew(ctx); break;
            case NodeKind::kMultiply: renderMultiply(ctx); break;
            case NodeKind::kCompressor: renderCompressor(ctx); break;
        }
    }
    {
        // groups: gain (ramped over the block, so a change does not click) and level, then into the master bus
        const uint8_t used = work_->groupUsed;
        const float invFrames = frames > 0 ? 1.0f / static_cast<float>(frames) : 0.0f;
        for (uint8_t g = 0; g < kGroups; ++g)
        {
            if ((used & (1u << g)) == 0)
            {
                work_->groupLevel[g] = 0.0f;
                continue;
            }
            const float target = work_->groupGain[g];
            const float from = work_->groupGainNow[g];
            const float step = (target - from) * invFrames;
            float gain = from;
            float sum = 0.0f;
            const float* gl = work_->group[g][0];
            const float* gr = work_->group[g][1];
            for (uint32_t i = 0; i < frames; ++i)
            {
                gain += step;
                const float l = gl[i] * gain;
                const float r = gr[i] * gain;
                left[i] += l;
                right[i] += r;
                sum += l * l + r * r;
            }
            work_->groupGainNow[g] = target;
            work_->groupLevel[g] = std::sqrt(sum * 0.5f * invFrames);
        }
    }
    masterCompressor(left, right, frames);
    masterSaturateLimit(left, right, frames);
    for (uint32_t i = 0; i < frames; ++i)
    {
        left[i] = softClip(left[i]);
        right[i] = softClip(right[i]);
    }
    if (work_->scopeOn != 0)
    {
        captureScope(left, right, frames);
    }
    __atomic_store_n(&work_->blocksRendered, work_->blocksRendered + 1, __ATOMIC_RELAXED);
}

// The compressor of the master chain: stereo-linked peak detector, soft gain changes every 8 samples (as the
// Compressor module), parallel mix with the dry signal. Nothing at all happens while the mix is 0.
void PatchEngine::masterCompressor(float* left, float* right, uint32_t frames)
{
    const float mix = work_->mcMix;
    if (!(mix > 0.0005f))
    {
        mcEnv_ = 0.0f;
        mcGain_ = 1.0f;
        return;
    }
    const float thr = work_->mcThresholdDb;
    const float ratio = work_->mcRatio;
    const float makeup = work_->mcMakeup;
    const float ca = 1.0f - std::exp(-1.0f / (std::fmax(0.05f, work_->mcAttackMs) * 0.001f * sampleRate_));
    const float cr = 1.0f - std::exp(-1.0f / (std::fmax(1.0f, work_->mcReleaseMs) * 0.001f * sampleRate_));
    const float slope = 1.0f - 1.0f / std::fmax(1.0f, ratio);
    float env = mcEnv_, gain = mcGain_;
    for (uint32_t seg = 0; seg < frames; seg += 8)
    {
        const uint32_t end = seg + 8 < frames ? seg + 8 : frames;
        for (uint32_t i = seg; i < end; ++i)
        {
            const float det = std::fmax(std::fabs(left[i]), std::fabs(right[i]));
            env += (det > env ? ca : cr) * (det - env);
        }
        const float levelDb = 6.0205999f * fastLog2(env + 1e-9f);
        const float over = levelDb - thr;
        const float target = over > 0.0f ? fastExp2(-over * slope * 0.16609640f) : 1.0f;
        const float step = (target - gain) * 0.125f;
        for (uint32_t i = seg; i < end; ++i)
        {
            gain += step;
            const float wet = gain * makeup;
            left[i] += (wet - 1.0f) * mix * left[i];
            right[i] += (wet - 1.0f) * mix * right[i];
        }
        gain = target;
    }
    mcEnv_ = std::fabs(env) > 1e-12f ? env : 0.0f;
    mcGain_ = gain;
}

// Saturation (the shapes of the Tracker's mixer, on +-1.0) and the limiter (a peak limiter with a short look-ahead, the
// gain smoothed by an attack and a release coefficient; what still overshoots is caught by the output soft clip).
namespace
{
inline float saturateShape(float x, uint8_t type)
{
    const float a = std::fabs(x);
    switch (type)
    {
        case 1: // soft clip: x - x^3 / 6.72 (its peak, 1.0, is at x = 1.497)
        {
            const float c = x > 1.497f ? 1.497f : (x < -1.497f ? -1.497f : x);
            return c - c * c * c * (1.0f / 6.72f);
        }
        case 2: // saturate: 1.5 x - 0.5 x^3
            return a >= 1.0f ? (x > 0 ? 1.0f : -1.0f) : 1.5f * x - 0.5f * x * x * x;
        case 3: // overdrive
        {
            float y;
            if (a > 2.0f / 3.0f) y = 1.0f;
            else if (a > 1.0f / 3.0f) { const float t = 2.0f - 3.0f * a; y = (3.0f - t * t) / 3.0f; }
            else y = 2.0f * a;
            return x < 0 ? -y : y;
        }
        case 4: // drive+
        {
            float y;
            if (a > 0.5f) y = 1.0f;
            else if (a > 0.25f) { const float t = 2.0f - 4.0f * a; y = (4.0f - t * t * t) / 4.0f; }
            else y = 3.0f * a;
            return x < 0 ? -y : y;
        }
        default: return x; // hard clip: the output soft clip and the limiter take care of the peaks
    }
}
} // namespace

void PatchEngine::masterSaturateLimit(float* left, float* right, uint32_t frames)
{
    const uint8_t sat = work_->satType;
    if (sat != 0)
    {
        for (uint32_t i = 0; i < frames; ++i)
        {
            left[i] = saturateShape(left[i], sat);
            right[i] = saturateShape(right[i], sat);
        }
    }
    const float thr = work_->limThreshold;
    if (!(thr < 0.9999f) || !(thr > 0.0f))
    {
        limGainState_ = 1.0f;
        work_->limGain = 1.0f;
        return;
    }
    const float ca = work_->limAttack, cr = work_->limRelease;
    float g = limGainState_, sum = 0.0f;
    uint8_t pos = work_->limPos;
    float* dl = work_->limDelay[0];
    float* dr = work_->limDelay[1];
    for (uint32_t i = 0; i < frames; ++i)
    {
        const float inL = left[i], inR = right[i];
        const float peak = std::fmax(std::fabs(inL), std::fabs(inR));
        const float target = peak > thr ? thr / peak : 1.0f;
        g += (target < g ? ca : cr) * (target - g);
        const float outL = dl[pos], outR = dr[pos];
        dl[pos] = inL;
        dr[pos] = inR;
        pos = static_cast<uint8_t>(pos + 1 >= kLimiterLookahead ? 0 : pos + 1);
        left[i] = outL * g;
        right[i] = outR * g;
        sum += g;
    }
    work_->limPos = pos;
    limGainState_ = g;
    work_->limGain = frames > 0 ? sum / static_cast<float>(frames) : 1.0f;
}

// Oscilloscope: one point per `scopeDecimate` samples (the largest excursion of the bucket), as -127..127.
void PatchEngine::captureScope(const float* left, const float* right, uint32_t frames)
{
    const uint8_t decimate = work_->scopeDecimate < 1 ? 1 : work_->scopeDecimate;
    const uint8_t source = work_->scopeSource;
    uint16_t w = work_->scopeWrite;
    for (uint32_t i = 0; i < frames; ++i)
    {
        const float v = source == 0 ? left[i] : (source == 1 ? right[i] : 0.5f * (left[i] + right[i]));
        if (std::fabs(v) >= std::fabs(scopeAcc_)) scopeAcc_ = v;
        if (++scopeCount_ >= decimate)
        {
            int q = static_cast<int>(scopeAcc_ * 127.0f);
            q = q > 127 ? 127 : (q < -127 ? -127 : q);
            work_->scope[w] = static_cast<int8_t>(q);
            w = static_cast<uint16_t>((w + 1) % kScopeSamples);
            scopeAcc_ = 0.0f;
            scopeCount_ = 0;
        }
    }
    work_->scopeWrite = w;
}

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
