#ifndef AUDIOENGINE_EFFECTBUS_REVERBDSP_H_
#define AUDIOENGINE_EFFECTBUS_REVERBDSP_H_

// Send-only reverbs for the Effect Bus: Plate, Spring, Room, Hall and Gated. No firmware dependencies (host
// tested). Mono in, stereo out: the send input is mono, so every algorithm builds its own stereo image.
// All delay memory comes from one block handed in by the rack (kRevMemFloats floats per send slot).

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace fxbus
{

static constexpr int kRevMemFloats = 40960; // 160 KB per send slot
static constexpr int kRevPreMax = 4410;     // 100 ms pre-delay at 44.1 kHz
static constexpr int kRevLines = 16;
static constexpr int kRevSpringStages = 36;

enum RevAlgo : uint8_t { kRevPlate, kRevSpring, kRevRoom, kRevHall, kRevGated, kRevAlgos };

struct RevCoeffs
{
    uint8_t algo;
    float size;      // 0..1
    float rt60;      // seconds
    float damp;      // 0..0.92, one-pole coefficient (higher = darker)
    float pre;       // samples
    float width;     // 0..1
    float hold;      // samples (Gated)
};

struct RevLine
{
    float* b;
    int n;
    int w;
    float cur; // smoothed delay length
};

struct RevState
{
    bool laid;
    uint8_t algo;
    RevLine pre;
    RevLine d[kRevLines];
    float lp[8];
    float lpTank[2];
    float inLp;
    float lfo;
    float spring[2][kRevSpringStages];
    float dcx[2], dcy[2];
    float env, gate;
    int holdLeft;
};

// Sine from a 0..1 phase, parabolic approximation (about 1 % error, plenty for an LFO).
inline float lfoSine(float phase)
{
    const float x = (phase * 2.0f - 1.0f) * 3.14159265f;
    const float y = 1.27323954f * x - 0.405284735f * x * fabsf(x);
    return 0.225f * (y * fabsf(y) - y) + y;
}

inline float lineRead(const RevLine& l, float delay)
{
    if (delay < 1.0f)
        delay = 1.0f;
    if (delay > (float)(l.n - 2))
        delay = (float)(l.n - 2);
    float pos = (float)l.w - delay;
    if (pos < 0.0f)
        pos += (float)l.n;
    if (pos >= (float)l.n) // a tiny negative pos rounds up to exactly n
        pos -= (float)l.n;
    const int i = (int)pos;
    const float f = pos - (float)i;
    const int j = i + 1 >= l.n ? 0 : i + 1;
    return l.b[i] + (l.b[j] - l.b[i]) * f;
}

inline void lineWrite(RevLine& l, float v)
{
    l.b[l.w] = fabsf(v) < 1.0e-15f ? 0.0f : v;
    if (++l.w >= l.n)
        l.w = 0;
}

// Gerzon allpass on a delay line. Returns the output; 'delay' may be fractional.
inline float allpass(RevLine& l, float in, float g, float delay)
{
    const float v = lineRead(l, delay);
    const float w = in + g * v;
    lineWrite(l, w);
    return v - g * w;
}

struct RevAlloc
{
    float* base;
    int total;
    int used;
    bool failed;

    RevLine line(int n)
    {
        RevLine l = {};
        n += 4;
        if (used + n > total)
        {
            failed = true;
            n = 8;
            if (used + n > total)
                return l;
        }
        l.b = base + used;
        l.n = n;
        memset(l.b, 0, sizeof(float) * n);
        used += n;
        return l;
    }
};

static constexpr float kUnit = 44100.0f / 29761.0f; // Dattorro's plate is specified at 29761 Hz

// Delay lengths (samples) at size = 1 for the feedback delay network reverbs.
static constexpr int kRoomLens[4] = { 337, 449, 587, 739 };
static constexpr int kRoomDiffuse[3] = { 151, 211, 277 };
static constexpr int kHallLens[8] = { 1051, 1237, 1429, 1663, 1913, 2131, 2377, 2647 };
static constexpr int kHallDiffuse[4] = { 173, 257, 347, 431 };
static constexpr float kRoomMaxScale = 2.4f;
static constexpr float kHallMaxScale = 1.5f;
static constexpr int kPlateInput[4] = { 142, 107, 379, 277 };
// left/right tank: mod allpass, delay, allpass, delay
static constexpr int kPlateTank[8] = { 672, 4453, 1800, 3720, 908, 4217, 2656, 3163 };

// Line indexes in RevState::d for each algorithm.
//   Plate:      0-3 input allpasses, 4-11 tank
//   Room/Gated: 0-2 input allpasses, 4-7 FDN
//   Hall:       0-3 input allpasses, 4-11 FDN
//   Spring:     0-1 loops
inline bool revLayout(RevState& r, float* mem, int memFloats, uint8_t algo)
{
    RevAlloc a = { mem, memFloats, 0, false };
    r = RevState {};
    r.pre = a.line(kRevPreMax + 2);
    switch (algo)
    {
        case kRevPlate:
            for (int i = 0; i < 4; i++)
                r.d[i] = a.line((int)(kPlateInput[i] * kUnit) + 4);
            for (int i = 0; i < 8; i++)
                r.d[4 + i] = a.line((int)(kPlateTank[i] * kUnit) + 24);
            break;
        case kRevRoom:
        case kRevGated:
            for (int i = 0; i < 3; i++)
                r.d[i] = a.line(kRoomDiffuse[i] + 4);
            for (int i = 0; i < 4; i++)
                r.d[4 + i] = a.line((int)(kRoomLens[i] * kRoomMaxScale) + 8);
            break;
        case kRevHall:
            for (int i = 0; i < 4; i++)
                r.d[i] = a.line(kHallDiffuse[i] + 4);
            for (int i = 0; i < 8; i++)
                r.d[4 + i] = a.line((int)(kHallLens[i] * kHallMaxScale) + 8);
            break;
        case kRevSpring:
            r.d[0] = a.line(2600);
            r.d[1] = a.line(2600);
            break;
        default: break;
    }
    r.algo = algo;
    r.laid = !a.failed;
    r.gate = 1.0f;
    return r.laid;
}

inline float loopGain(float seconds, float rt60)
{
    const float g = powf(10.0f, -3.0f * seconds / rt60);
    return g > 0.985f ? 0.985f : g;
}

inline void widen(float& l, float& r, float width)
{
    const float m = 0.5f * (l + r);
    const float s = 0.5f * (l - r) * width;
    l = m + s;
    r = m - s;
}

inline void revPlate(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    const float f = (0.5f + 0.5f * c.size) * kUnit;
    const float tankTime = (672 + 4453 + 1800 + 3720) * f / 44100.0f;
    const float decay = loopGain(tankTime, c.rt60);
    const float dampK = c.damp;
    float lfo = r.lfo;
    for (int i = 0; i < n; i++)
    {
        float in = l[i];
        lineWrite(r.pre, in);
        in = lineRead(r.pre, c.pre + 1.0f);
        r.inLp += 0.8f * (in - r.inLp);
        float x = r.inLp;
        x = allpass(r.d[0], x, 0.75f, kPlateInput[0] * kUnit);
        x = allpass(r.d[1], x, 0.75f, kPlateInput[1] * kUnit);
        x = allpass(r.d[2], x, 0.625f, kPlateInput[2] * kUnit);
        x = allpass(r.d[3], x, 0.625f, kPlateInput[3] * kUnit);

        lfo += 1.0f / 44100.0f; // 1 Hz
        if (lfo >= 1.0f)
            lfo -= 1.0f;
        const float m = lfoSine(lfo) * 6.0f;

        // Tank. Lines 4-7 are the left half, 8-11 the right half; each feeds the other.
        const float leftEnd = lineRead(r.d[7], kPlateTank[3] * f);
        const float rightEnd = lineRead(r.d[11], kPlateTank[7] * f);

        float a = allpass(r.d[4], x + decay * rightEnd, 0.7f, kPlateTank[0] * f + m);
        lineWrite(r.d[5], a);
        float t = lineRead(r.d[5], kPlateTank[1] * f);
        r.lpTank[0] = (1.0f - dampK) * t + dampK * r.lpTank[0];
        a = allpass(r.d[6], r.lpTank[0] * decay, 0.5f, kPlateTank[2] * f);
        lineWrite(r.d[7], a);

        float b = allpass(r.d[8], x + decay * leftEnd, 0.7f, kPlateTank[4] * f - m);
        lineWrite(r.d[9], b);
        t = lineRead(r.d[9], kPlateTank[5] * f);
        r.lpTank[1] = (1.0f - dampK) * t + dampK * r.lpTank[1];
        b = allpass(r.d[10], r.lpTank[1] * decay, 0.5f, kPlateTank[6] * f);
        lineWrite(r.d[11], b);

        // Output taps (Dattorro), scaled to this size.
        const float s = f;
        float outL = lineRead(r.d[5], 266 * s) + lineRead(r.d[5], 2974 * s) - lineRead(r.d[7], 1913 * s) +
                     lineRead(r.d[7], 2400 * s) - lineRead(r.d[9], 1990 * s) - lineRead(r.d[10], 187 * s) -
                     lineRead(r.d[11], 1066 * s);
        float outR = lineRead(r.d[9], 353 * s) + lineRead(r.d[9], 3627 * s) - lineRead(r.d[10], 1228 * s) +
                     lineRead(r.d[11], 2673 * s) - lineRead(r.d[5], 2111 * s) - lineRead(r.d[6], 335 * s) -
                     lineRead(r.d[7], 121 * s);
        outL *= 0.5f;
        outR *= 0.5f;
        widen(outL, outR, c.width);
        l[i] = outL;
        rr[i] = outR;
    }
    r.lfo = lfo;
}

// Feedback delay network with a Householder mixing matrix: Room (4 lines), Hall (8) and Gated (Room + gate).
inline void revFdn(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    const bool hall = c.algo == kRevHall;
    const int lines = hall ? 8 : 4;
    const int diffusers = hall ? 4 : 3;
    const float scale = hall ? 0.5f + c.size : 0.6f + 1.8f * c.size;
    const int* base = hall ? kHallLens : kRoomLens;
    const int* diff = hall ? kHallDiffuse : kRoomDiffuse;
    float target[8], gain[8];
    for (int i = 0; i < lines; i++)
    {
        target[i] = base[i] * scale;
        gain[i] = loopGain(target[i] / 44100.0f, c.rt60);
        if (r.d[4 + i].cur < 1.0f)
            r.d[4 + i].cur = target[i];
    }
    const float dampK = c.damp;
    const float mix = 2.0f / lines;
    const float outScale = 1.0f / sqrtf(lines * 0.5f);
    const float inScale = 1.0f / sqrtf((float)lines);
    float lfo = r.lfo;
    for (int i = 0; i < n; i++)
    {
        float in = l[i];
        lineWrite(r.pre, in);
        in = lineRead(r.pre, c.pre + 1.0f);
        float x = in;
        for (int a = 0; a < diffusers; a++)
            x = allpass(r.d[a], x, 0.6f, (float)diff[a]);

        lfo += (hall ? 0.4f : 0.0f) / 44100.0f;
        if (lfo >= 1.0f)
            lfo -= 1.0f;

        float y[8];
        float sum = 0.0f;
        for (int k = 0; k < lines; k++)
        {
            RevLine& line = r.d[4 + k];
            line.cur += (target[k] - line.cur) * 0.0003f;
            float len = line.cur;
            if (hall)
                len += 2.5f * lfoSine(lfo + (float)k / lines);
            float v = lineRead(line, len);
            r.lp[k] = (1.0f - dampK) * v + dampK * r.lp[k];
            y[k] = r.lp[k] * gain[k];
            sum += y[k];
        }
        float outL = 0.0f, outR = 0.0f;
        for (int k = 0; k < lines; k++)
        {
            lineWrite(r.d[4 + k], y[k] - mix * sum + x * inScale);
            if (k & 1)
                outR += y[k];
            else
                outL += y[k];
        }
        outL *= outScale;
        outR *= outScale;

        if (c.algo == kRevGated)
        {
            const float a = fabsf(in);
            r.env = a > r.env ? a : r.env * 0.995f;
            if (r.env > 0.02f)
                r.holdLeft = (int)c.hold;
            const float goal = r.holdLeft > 0 ? 1.0f : 0.0f;
            if (r.holdLeft > 0)
                r.holdLeft--;
            r.gate += (goal - r.gate) * (goal > r.gate ? 0.01f : 0.002f);
            outL *= r.gate;
            outR *= r.gate;
        }
        widen(outL, outR, c.width);
        l[i] = outL;
        rr[i] = outR;
    }
    r.lfo = lfo;
}

// Spring: two loops of delay plus a chain of first-order allpasses (the dispersion that makes the "drip"),
// one per channel, with slightly different lengths.
inline void revSpring(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    const float scale = 0.6f + 0.8f * c.size;
    const float len[2] = { 1300.0f * scale, 1480.0f * scale };
    const float chainDelay = 4.0f * kRevSpringStages; // low frequency group delay of the chain, samples
    float g[2];
    for (int ch = 0; ch < 2; ch++)
        g[ch] = loopGain((len[ch] + chainDelay) / 44100.0f, c.rt60);
    const float a = 0.62f;
    for (int i = 0; i < n; i++)
    {
        float in = l[i];
        lineWrite(r.pre, in);
        in = lineRead(r.pre, c.pre + 1.0f) * 0.5f;
        float out[2];
        for (int ch = 0; ch < 2; ch++)
        {
            float v = lineRead(r.d[ch], len[ch]);
            r.lp[ch] = (1.0f - c.damp) * v + c.damp * r.lp[ch];
            float x = r.lp[ch] * g[ch];
            for (int st = 0; st < kRevSpringStages; st++)
            {
                const float y = a * x + r.spring[ch][st];
                r.spring[ch][st] = x - a * y;
                x = y;
            }
            // remove DC so the loop cannot drift
            const float dc = x - r.dcx[ch] + 0.995f * r.dcy[ch];
            r.dcx[ch] = x;
            r.dcy[ch] = fabsf(dc) < 1.0e-15f ? 0.0f : dc;
            lineWrite(r.d[ch], in + r.dcy[ch]);
            out[ch] = r.dcy[ch];
        }
        float outL = out[0], outR = out[1];
        widen(outL, outR, c.width);
        l[i] = outL;
        rr[i] = outR;
    }
}

// Mono in on l, stereo out on l/r.
inline void revProcess(RevState& r, float* mem, int memFloats, const RevCoeffs& c, float* l, float* rr, int n)
{
    if (mem == nullptr || rr == nullptr)
        return;
    if (!r.laid || r.algo != c.algo)
    {
        if (!revLayout(r, mem, memFloats, c.algo))
        {
            for (int i = 0; i < n; i++)
                l[i] = rr[i] = 0.0f;
            return;
        }
    }
    switch (c.algo)
    {
        case kRevPlate: revPlate(r, c, l, rr, n); break;
        case kRevSpring: revSpring(r, c, l, rr, n); break;
        default: revFdn(r, c, l, rr, n); break;
    }
}

} // namespace fxbus

#endif
