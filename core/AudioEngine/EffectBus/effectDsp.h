#ifndef AUDIOENGINE_EFFECTBUS_EFFECTDSP_H_
#define AUDIOENGINE_EFFECTBUS_EFFECTDSP_H_

// Effect types, parameter tables and DSP for the Effect Bus. No firmware dependencies, so it is host tested
// by tests/host/test_effectDsp.cpp. Audio is float, full scale = 1.0.

#include <math.h>
#include <stdint.h>
#include <stdio.h>

namespace fxbus
{

enum FxType : uint8_t
{
    kBypass = 0,
    kComp,
    kEq,
    kDirt,
    kReverb, // stock reverb, send slots only
    kDelay,  // stock delay, send slots only
    kFxTypeCount
};

inline const char* fxName(uint8_t type)
{
    static const char* const kNames[kFxTypeCount] = { "Bypass", "Comp",   "EQ",
                                                      "Dirt",   "Reverb", "Delay" };
    return type < kFxTypeCount ? kNames[type] : kNames[0];
}

// True for the effects that are processed by this module (and have their own edit screen).
inline bool isRackFx(uint8_t type)
{
    return type == kComp || type == kEq || type == kDirt;
}

static constexpr int kMaxParams = 6;

struct ParamSpec
{
    const char* name;
    int16_t min;
    int16_t max;
    int16_t def;
};

enum CompParam { kCompThreshold, kCompRatio, kCompAttack, kCompRelease, kCompMakeup, kCompMix, kCompParams };
enum EqParam { kEqLowGain, kEqLowFreq, kEqHighGain, kEqHighFreq, kEqParams };
enum DirtParam { kDirtMode, kDirtDrive, kDirtBias, kDirtLevel, kDirtMix, kDirtParams };
enum DirtMode { kDirtSoft, kDirtHard, kDirtSaturate, kDirtAsym, kDirtFold, kDirtCrush, kDirtRate, kDirtModes };

inline int paramCount(uint8_t type)
{
    switch (type)
    {
        case kComp: return kCompParams;
        case kEq: return kEqParams;
        case kDirt: return kDirtParams;
        default: return 0;
    }
}

inline ParamSpec paramSpec(uint8_t type, int index)
{
    static const ParamSpec kCompSpec[kCompParams] = {
        { "Thresh", -40, 0, -18 }, { "Ratio", 1, 20, 4 },    { "Attack", 0, 60, 40 },
        { "Release", 0, 40, 20 },  { "Makeup", 0, 24, 0 },   { "Mix", 0, 100, 100 },
    };
    static const ParamSpec kEqSpec[kEqParams] = {
        { "Low", -12, 12, 0 },
        { "Low Freq", 0, 20, 9 },
        { "High", -12, 12, 0 },
        { "High Freq", 0, 20, 13 },
    };
    static const ParamSpec kDirtSpec[kDirtParams] = {
        { "Mode", 0, kDirtModes - 1, 0 }, { "Drive", 0, 100, 25 }, { "Bias", -50, 50, 0 },
        { "Level", -24, 12, 0 },          { "Mix", 0, 100, 100 },
    };
    static const ParamSpec kNone = { "", 0, 0, 0 };
    if (index < 0 || index >= paramCount(type))
        return kNone;
    if (type == kComp)
        return kCompSpec[index];
    if (type == kEq)
        return kEqSpec[index];
    return kDirtSpec[index];
}

inline int clampParam(uint8_t type, int index, int value)
{
    const ParamSpec spec = paramSpec(type, index);
    return value < spec.min ? spec.min : (value > spec.max ? spec.max : value);
}

inline float compAttackMs(int v) { return 0.1f * powf(1000.0f, v / 60.0f); }
inline float compReleaseMs(int v) { return 10.0f * powf(100.0f, v / 40.0f); }
inline float eqLowHz(int v) { return 40.0f * powf(12.5f, v / 20.0f); }
inline float eqHighHz(int v) { return 1500.0f * powf(8.0f, v / 20.0f); }

inline void formatParam(uint8_t type, int index, int value, char* out, int size)
{
    static const char* const kModes[kDirtModes] = { "Soft", "Hard",  "Saturate", "Asym",
                                                    "Fold", "Crush", "Rate" };
    if (type == kComp)
    {
        switch (index)
        {
            case kCompThreshold: snprintf(out, size, "%d dB", value); return;
            case kCompRatio: snprintf(out, size, "%d:1", value); return;
            case kCompAttack: snprintf(out, size, "%.1f ms", compAttackMs(value)); return;
            case kCompRelease: snprintf(out, size, "%.0f ms", compReleaseMs(value)); return;
            case kCompMakeup: snprintf(out, size, "%d dB", value); return;
            default: break;
        }
    }
    else if (type == kEq)
    {
        switch (index)
        {
            case kEqLowFreq: snprintf(out, size, "%.0f Hz", eqLowHz(value)); return;
            case kEqHighFreq: snprintf(out, size, "%.1f kHz", eqHighHz(value) / 1000.0f); return;
            default: snprintf(out, size, "%d dB", value); return;
        }
    }
    else if (type == kDirt)
    {
        if (index == kDirtMode)
        {
            snprintf(out, size, "%s", kModes[clampParam(type, index, value)]);
            return;
        }
        if (index == kDirtLevel)
        {
            snprintf(out, size, "%d dB", value);
            return;
        }
    }
    snprintf(out, size, "%d", value);
}

//==================================================================================================
// Coefficients are built outside the audio interrupt from the integer parameters.

struct Biquad
{
    float b0, b1, b2, a1, a2;
};

struct Coeffs
{
    uint8_t type;
    // compressor
    float thresholdDb, kneeStartLin, slope, attack, release, makeup;
    // EQ
    Biquad low, high;
    // dirt
    uint8_t mode;
    float drive, bias, level, holdPeriod, quantSteps;
    // all
    float mix;
};

static constexpr float kKneeDb = 6.0f;

inline float dbToLin(float db) { return powf(10.0f, db / 20.0f); }

// RBJ shelving filters, shelf slope 1.
inline Biquad shelf(float freq, float gainDb, float sampleRate, bool high)
{
    const float a = powf(10.0f, gainDb / 40.0f);
    const float w = 2.0f * 3.14159265f * freq / sampleRate;
    const float cw = cosf(w);
    const float k = 2.0f * sqrtf(a) * sinf(w) * 0.70710678f;
    const float s = high ? -1.0f : 1.0f; // high shelf mirrors the sign of the cosine terms
    const float a0 = (a + 1.0f) + s * (a - 1.0f) * cw + k;
    Biquad q;
    q.b0 = a * ((a + 1.0f) - s * (a - 1.0f) * cw + k) / a0;
    q.b1 = s * 2.0f * a * ((a - 1.0f) - s * (a + 1.0f) * cw) / a0;
    q.b2 = a * ((a + 1.0f) - s * (a - 1.0f) * cw - k) / a0;
    q.a1 = s * -2.0f * ((a - 1.0f) + s * (a + 1.0f) * cw) / a0;
    q.a2 = ((a + 1.0f) + s * (a - 1.0f) * cw - k) / a0;
    return q;
}

inline Coeffs makeCoeffs(uint8_t type, const int* params, float sampleRate)
{
    Coeffs c = {};
    c.type = type;
    c.mix = 1.0f;
    int p[kMaxParams] = {};
    for (int i = 0; i < paramCount(type); i++)
        p[i] = clampParam(type, i, params[i]);

    if (type == kComp)
    {
        c.thresholdDb = (float)p[kCompThreshold];
        c.kneeStartLin = dbToLin(c.thresholdDb - kKneeDb * 0.5f);
        c.slope = 1.0f - 1.0f / (float)p[kCompRatio];
        c.attack = expf(-1.0f / (compAttackMs(p[kCompAttack]) * 0.001f * sampleRate));
        c.release = expf(-1.0f / (compReleaseMs(p[kCompRelease]) * 0.001f * sampleRate));
        c.makeup = dbToLin((float)p[kCompMakeup]);
        c.mix = p[kCompMix] / 100.0f;
    }
    else if (type == kEq)
    {
        c.low = shelf(eqLowHz(p[kEqLowFreq]), (float)p[kEqLowGain], sampleRate, false);
        c.high = shelf(eqHighHz(p[kEqHighFreq]), (float)p[kEqHighGain], sampleRate, true);
    }
    else if (type == kDirt)
    {
        c.mode = (uint8_t)p[kDirtMode];
        c.drive = dbToLin(p[kDirtDrive] * 0.36f); // 0..36 dB
        c.bias = c.mode == kDirtAsym ? p[kDirtBias] / 50.0f * 0.8f : 0.0f;
        c.level = dbToLin((float)p[kDirtLevel]);
        c.holdPeriod = 1.0f + p[kDirtDrive] * 0.31f;                      // 1..32 samples
        c.quantSteps = powf(2.0f, 15.0f - p[kDirtDrive] * 0.13f);         // 16 bits .. 3 bits
        c.mix = p[kDirtMix] / 100.0f;
    }
    return c;
}

//==================================================================================================
// Processing state, one per slot.

struct State
{
    float env;
    float z[2][2][2]; // [channel][filter][delay]
    float prevIn[2], prevF[2];
    float dcIn[2], dcOut[2];
    float held[2], phase[2];
};

inline void resetState(State& s)
{
    s = State {};
    s.phase[0] = s.phase[1] = 1.0e9f; // take the first sample immediately
}

inline float fastLog2(float x)
{
    union
    {
        float f;
        uint32_t i;
    } v = { x };
    const int e = (int)((v.i >> 23) & 255) - 127;
    v.i = (v.i & 0x007FFFFF) | 0x3F800000;
    const float m = v.f;
    return e + (-2.153620718f + (3.047884161f + (-1.051875031f + 0.1581370969f * m) * m) * m);
}

inline float fastPow2(float x)
{
    if (x < -126.0f)
        return 0.0f;
    int i = (int)x;
    if (x < 0.0f && (float)i != x)
        i -= 1;
    const float f = x - (float)i;
    union
    {
        uint32_t u;
        float f;
    } v = { (uint32_t)(i + 127) << 23 };
    return v.f * (1.0f + f * (0.6958f + f * (0.2251f + f * 0.0791f)));
}

inline void processComp(State& s, const Coeffs& c, float* l, float* r, int n)
{
    float env = s.env;
    const float dbPerLog2 = 6.0205999f;
    for (int i = 0; i < n; i++)
    {
        float peak = fabsf(l[i]);
        if (r)
        {
            const float other = fabsf(r[i]);
            if (other > peak)
                peak = other;
        }
        const float coef = peak > env ? c.attack : c.release;
        env = peak + coef * (env - peak);

        float gain = c.makeup;
        if (env > c.kneeStartLin)
        {
            const float over = fastLog2(env) * dbPerLog2 - c.thresholdDb;
            float reduction;
            if (over >= kKneeDb * 0.5f)
                reduction = c.slope * over;
            else
            {
                const float k = over + kKneeDb * 0.5f;
                reduction = k > 0.0f ? c.slope * k * k / (2.0f * kKneeDb) : 0.0f;
            }
            gain *= fastPow2(-reduction / dbPerLog2);
        }
        const float total = 1.0f + c.mix * (gain - 1.0f);
        l[i] *= total;
        if (r)
            r[i] *= total;
    }
    s.env = env < 1.0e-9f ? 0.0f : env;
}

inline void processBiquad(const Biquad& q, float* z, float* x, int n)
{
    float z1 = z[0], z2 = z[1];
    for (int i = 0; i < n; i++)
    {
        const float in = x[i];
        const float out = q.b0 * in + z1;
        z1 = q.b1 * in - q.a1 * out + z2;
        z2 = q.b2 * in - q.a2 * out;
        x[i] = out;
    }
    z[0] = fabsf(z1) < 1.0e-12f ? 0.0f : z1;
    z[1] = fabsf(z2) < 1.0e-12f ? 0.0f : z2;
}

// Shapers and their antiderivatives, used for first order antiderivative anti-aliasing (ADAA).
inline float shape(uint8_t mode, float u)
{
    switch (mode)
    {
        case kDirtSoft: return u >= 1.0f ? 1.0f : (u <= -1.0f ? -1.0f : 1.5f * u - 0.5f * u * u * u);
        case kDirtHard: return u >= 1.0f ? 1.0f : (u <= -1.0f ? -1.0f : u);
        case kDirtFold:
        {
            float t = (u + 1.0f) * 0.25f;
            t -= floorf(t);
            return 1.0f - 4.0f * fabsf(t - 0.5f);
        }
        default: return u / sqrtf(1.0f + u * u); // Saturate and Asym
    }
}

inline float shapeIntegral(uint8_t mode, float u)
{
    const float a = fabsf(u);
    switch (mode)
    {
        case kDirtSoft: return a >= 1.0f ? a - 0.375f : 0.75f * u * u - 0.125f * u * u * u * u;
        case kDirtHard: return a >= 1.0f ? a - 0.5f : 0.5f * u * u;
        default: return sqrtf(1.0f + u * u);
    }
}

inline void processDirt(State& s, const Coeffs& c, int ch, float* x, int n)
{
    if (c.mode == kDirtCrush)
    {
        const float inv = 1.0f / c.quantSteps;
        for (int i = 0; i < n; i++)
        {
            const float y = floorf(x[i] * c.quantSteps + 0.5f) * inv * c.level;
            x[i] += c.mix * (y - x[i]);
        }
        return;
    }
    if (c.mode == kDirtRate)
    {
        float phase = s.phase[ch], held = s.held[ch];
        for (int i = 0; i < n; i++)
        {
            phase += 1.0f;
            if (phase >= c.holdPeriod)
            {
                phase = phase >= 2.0f * c.holdPeriod ? 0.0f : phase - c.holdPeriod;
                held = x[i];
            }
            x[i] += c.mix * (held * c.level - x[i]);
        }
        s.phase[ch] = phase;
        s.held[ch] = held;
        return;
    }

    const bool adaa = c.mode != kDirtFold;
    const float offset = c.mode == kDirtAsym ? shape(c.mode, c.bias) : 0.0f;
    float prevU = s.prevIn[ch];
    float prevF = adaa ? shapeIntegral(c.mode, prevU) : 0.0f;
    for (int i = 0; i < n; i++)
    {
        const float u = x[i] * c.drive + c.bias;
        float y;
        if (adaa)
        {
            const float f = shapeIntegral(c.mode, u);
            const float du = u - prevU;
            y = fabsf(du) > 0.001f ? (f - prevF) / du : shape(c.mode, 0.5f * (u + prevU));
            prevF = f;
        }
        else
            y = shape(c.mode, u);
        prevU = u;
        if (c.mode == kDirtAsym)
        {
            // remove the DC offset the bias creates
            const float raw = y - offset;
            y = raw - s.dcIn[ch] + 0.995f * s.dcOut[ch];
            s.dcIn[ch] = raw;
            s.dcOut[ch] = fabsf(y) < 1.0e-9f ? 0.0f : y;
        }
        x[i] += c.mix * (y * c.level - x[i]);
    }
    s.prevIn[ch] = prevU;
}

// Processes l (and r when not null) in place.
inline void process(State& s, const Coeffs& c, float* l, float* r, int n)
{
    if (c.type == kComp)
        processComp(s, c, l, r, n);
    else if (c.type == kEq)
    {
        float* ch[2] = { l, r };
        for (int i = 0; i < 2; i++)
        {
            if (!ch[i])
                continue;
            processBiquad(c.low, s.z[i][0], ch[i], n);
            processBiquad(c.high, s.z[i][1], ch[i], n);
        }
    }
    else if (c.type == kDirt)
    {
        processDirt(s, c, 0, l, n);
        if (r)
            processDirt(s, c, 1, r, n);
    }
}

} // namespace fxbus

#endif
