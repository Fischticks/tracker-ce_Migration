#ifndef AUDIOENGINE_EFFECTBUS_REVERBDSP_H_
#define AUDIOENGINE_EFFECTBUS_REVERBDSP_H_

// Send-only reverbs for the Effect Bus: Plate, Spring, Room, Hall and Gated. No firmware dependencies (host
// tested). Mono in, stereo out: the send input is mono, so every algorithm builds its own stereo image.
// All delay memory comes from one block handed in by the rack (kRevMemFloats floats = twice as many 16 bit samples,
// per send slot). The delay lines are stored as 16 bit integers (range +/-2, about -90 dB resolution): half the memory
// of float, no denormals possible in the lines, at a small cost for the conversions.

#include "effectBusConfig.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace fxbus
{

// The firmware builds with -ffreestanding -fno-builtin, which turns fabsf/sqrtf into real library calls (about 10x
// the cost of the single FPU instruction). These wrappers force the instruction.
inline float fxAbs(float x)
{
    return __builtin_fabsf(x);
}
inline float fxSqrt(float x)
{
    return __builtin_sqrtf(x);
}

static constexpr int kRevMemFloats = 19968; // 78 KB per send slot, holds 39,936 16 bit samples
static constexpr int kRevPreMax = 4410;     // 100 ms pre-delay at 44.1 kHz
static constexpr int kRevLines = 16;
static constexpr int kRevSpringStages = 24;
static constexpr float kSpringA = 0.72f; // dispersion allpass coefficient
static constexpr float kLineScale = 16384.0f;     // delay line storage: +/-2.0 full scale
static constexpr float kLineInv = 1.0f / 16384.0f;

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
    int16_t* b;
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
    float gainKeyA, gainKeyB; // the loopGain inputs the cached gains belong to
    float gainCache[8];
    float fdnLen[8];          // FDN line lengths at the end of the last step
    bool fdnInit;
};

// Sine from a 0..1 phase, parabolic approximation (about 1 % error, plenty for an LFO).
inline float lfoSine(float phase)
{
    const float x = (phase * 2.0f - 1.0f) * 3.14159265f;
    const float y = 1.27323954f * x - 0.405284735f * x * fxAbs(x);
    return 0.225f * (y * fxAbs(y) - y) + y;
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
    const float x = (float)l.b[i];
    return (x + ((float)l.b[j] - x) * f) * kLineInv;
}

// A read position that stays fixed for a block: the integer and fractional part of the delay are worked out once, so
// the per sample read is two loads and a lerp. Same result as lineRead(l, delay) up to float rounding.
struct Tap
{
    int d;   // whole samples, 1..n-2
    float f; // fraction
};

inline Tap makeTap(const RevLine& l, float delay)
{
    if (delay < 1.0f)
        delay = 1.0f;
    if (delay > (float)(l.n - 2))
        delay = (float)(l.n - 2);
    const int d = (int)delay;
    return Tap { d, delay - (float)d };
}

// For per sample delays that are known to stay inside 1..n-2 (the modulated lines, whose ranges the layout covers).
inline Tap makeTapFast(float delay)
{
    const int d = (int)delay;
    return Tap { d, delay - (float)d };
}

inline float tapRead(const RevLine& l, const Tap t)
{
    int i0 = l.w - t.d;
    if (i0 < 0)
        i0 += l.n;
    int i1 = i0 - 1;
    if (i1 < 0)
        i1 += l.n;
    const float a = (float)l.b[i0];
    return (a + ((float)l.b[i1] - a) * t.f) * kLineInv;
}

inline void lineWrite(RevLine& l, float v)
{
#if defined(__arm__) && defined(__ARM_FP) && !defined(FXBUS_PORTABLE_ROUNDING)
    // float -> int with round-to-nearest (FPSCR default) and saturation to 16 bit: three instructions
    float t = v * kLineScale;
    int32_t q;
    __asm("vcvtr.s32.f32 %0, %0" : "+t"(t));
    __builtin_memcpy(&q, &t, sizeof q);
    __asm("ssat %0, #16, %0" : "+r"(q));
#else
    // round to nearest (the offset keeps the argument positive), then saturate
    int q = (int)(v * kLineScale + 32768.5f) - 32768;
    if (q > 32767)
        q = 32767;
    else if (q < -32768)
        q = -32768;
#endif
    l.b[l.w] = (int16_t)q;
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

inline float allpassT(RevLine& l, float in, float g, const Tap t)
{
    const float v = tapRead(l, t);
    const float w = in + g * v;
    lineWrite(l, w);
    return v - g * w;
}

struct RevAlloc
{
    int16_t* base;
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
        memset(l.b, 0, sizeof(int16_t) * n);
        used += n;
        return l;
    }
};

// (1 - 0.0003)^16: the per sample length glide of the FDN, taken once per 16 sample step
static constexpr float kKeepStep = 0.99521078f;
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
    RevAlloc a = { (int16_t*)mem, memFloats * 2, 0, false };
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

static FXBUS_FAST void revPlate(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    const float f = (0.5f + 0.5f * c.size) * kUnit;
    const float tankTime = (672 + 4453 + 1800 + 3720) * f / 44100.0f;
    const float decay = loopGain(tankTime, c.rt60);
    const float dampK = c.damp;
    float lfo = r.lfo;

    // Every delay except the two modulated allpasses is fixed for the block.
    Tap inTap[4];
    for (int i = 0; i < 4; i++)
        inTap[i] = makeTap(r.d[i], kPlateInput[i] * kUnit);
    const Tap preTap = makeTap(r.pre, c.pre + 1.0f);
    const Tap leftEndTap = makeTap(r.d[7], kPlateTank[3] * f);
    const Tap rightEndTap = makeTap(r.d[11], kPlateTank[7] * f);
    const Tap t5 = makeTap(r.d[5], kPlateTank[1] * f);
    const Tap t9 = makeTap(r.d[9], kPlateTank[5] * f);
    const Tap ap6 = makeTap(r.d[6], kPlateTank[2] * f);
    const Tap ap10 = makeTap(r.d[10], kPlateTank[6] * f);
    // Output taps (Dattorro), scaled to this size.
    const Tap o5a = makeTap(r.d[5], 266 * f), o5b = makeTap(r.d[5], 2974 * f), o5c = makeTap(r.d[5], 2111 * f);
    const Tap o7a = makeTap(r.d[7], 1913 * f), o7b = makeTap(r.d[7], 2400 * f), o7c = makeTap(r.d[7], 121 * f);
    const Tap o9a = makeTap(r.d[9], 1990 * f), o9b = makeTap(r.d[9], 353 * f), o9c = makeTap(r.d[9], 3627 * f);
    const Tap o10a = makeTap(r.d[10], 187 * f), o10b = makeTap(r.d[10], 1228 * f);
    const Tap o11a = makeTap(r.d[11], 1066 * f), o11b = makeTap(r.d[11], 2673 * f);
    const Tap o6a = makeTap(r.d[6], 335 * f);

    for (int i = 0; i < n; i++)
    {
        float in = l[i];
        lineWrite(r.pre, in);
        in = tapRead(r.pre, preTap);
        r.inLp += 0.8f * (in - r.inLp);
        float x = r.inLp;
        x = allpassT(r.d[0], x, 0.75f, inTap[0]);
        x = allpassT(r.d[1], x, 0.75f, inTap[1]);
        x = allpassT(r.d[2], x, 0.625f, inTap[2]);
        x = allpassT(r.d[3], x, 0.625f, inTap[3]);

        lfo += 1.0f / 44100.0f; // 1 Hz
        if (lfo >= 1.0f)
            lfo -= 1.0f;
        const float m = lfoSine(lfo) * 6.0f;

        // Tank. Lines 4-7 are the left half, 8-11 the right half; each feeds the other.
        const float leftEnd = tapRead(r.d[7], leftEndTap);
        const float rightEnd = tapRead(r.d[11], rightEndTap);

        float a = allpassT(r.d[4], x + decay * rightEnd, 0.7f, makeTapFast(kPlateTank[0] * f + m));
        lineWrite(r.d[5], a);
        float t = tapRead(r.d[5], t5);
        r.lpTank[0] = (1.0f - dampK) * t + dampK * r.lpTank[0];
        a = allpassT(r.d[6], r.lpTank[0] * decay, 0.5f, ap6);
        lineWrite(r.d[7], a);

        float b = allpassT(r.d[8], x + decay * leftEnd, 0.7f, makeTapFast(kPlateTank[4] * f - m));
        lineWrite(r.d[9], b);
        t = tapRead(r.d[9], t9);
        r.lpTank[1] = (1.0f - dampK) * t + dampK * r.lpTank[1];
        b = allpassT(r.d[10], r.lpTank[1] * decay, 0.5f, ap10);
        lineWrite(r.d[11], b);

        float outL = tapRead(r.d[5], o5a) + tapRead(r.d[5], o5b) - tapRead(r.d[7], o7a) + tapRead(r.d[7], o7b) -
                     tapRead(r.d[9], o9a) - tapRead(r.d[10], o10a) - tapRead(r.d[11], o11a);
        float outR = tapRead(r.d[9], o9b) + tapRead(r.d[9], o9c) - tapRead(r.d[10], o10b) + tapRead(r.d[11], o11b) -
                     tapRead(r.d[5], o5c) - tapRead(r.d[6], o6a) - tapRead(r.d[7], o7c);
        outL *= 0.5f;
        outR *= 0.5f;
        widen(outL, outR, c.width);
        l[i] = outL;
        rr[i] = outR;
    }
    r.lfo = lfo;
}

// Feedback delay network with a Householder mixing matrix: Room (4 lines), Hall (8) and Gated (Room + gate).
// The line lengths (glide towards the size setting, plus the Hall's slow modulation) are evaluated once per kCtl
// samples and ramped linearly in between, which is indistinguishable from evaluating every sample. A Room that has
// finished gliding has fixed taps and skips even the ramp.
static FXBUS_FAST void revFdn(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    static constexpr int kCtl = 16;
    const bool hall = c.algo == kRevHall;
    const int lines = hall ? 8 : 4;
    const int diffusers = hall ? 4 : 3;
    const float scale = hall ? 0.5f + c.size : 0.6f + 1.8f * c.size;
    const int* base = hall ? kHallLens : kRoomLens;
    const int* diff = hall ? kHallDiffuse : kRoomDiffuse;
    float target[8];
    // loopGain needs a powf per line; its inputs only change when a knob moves.
    const float keyB = c.rt60 + (hall ? 1000.0f : 0.0f);
    const bool gainsValid = r.gainKeyA == scale && r.gainKeyB == keyB;
    for (int i = 0; i < lines; i++)
    {
        target[i] = base[i] * scale;
        if (!gainsValid)
            r.gainCache[i] = loopGain(target[i] / 44100.0f, c.rt60);
        if (r.d[4 + i].cur < 1.0f)
            r.d[4 + i].cur = target[i];
    }
    r.gainKeyA = scale;
    r.gainKeyB = keyB;
    const float* gain = r.gainCache;
    const float dampK = c.damp;
    const float mix = 2.0f / lines;
    const float outScale = 1.0f / fxSqrt(lines * 0.5f);
    const float inScale = 1.0f / fxSqrt((float)lines);
    const float lfoStep = (hall ? 0.4f : 0.0f) / 44100.0f;
    float lfo = r.lfo;
    Tap diffTap[4];
    for (int a = 0; a < diffusers; a++)
        diffTap[a] = makeTap(r.d[a], (float)diff[a]);
    const Tap preTap = makeTap(r.pre, c.pre + 1.0f);

    // Length of line k right after 'count' more samples, given the current glide position and LFO phase.
    auto lengthAt = [&](int k, float cur, float phase)
    {
        float len = cur;
        if (hall)
        {
            // (Before Stage 5 the phase was not wrapped here, so lines 2-7 were modulated by up to +/-245 samples.)
            float ph = phase + (float)k / lines;
            ph -= (float)(int)ph;
            len += 2.5f * lfoSine(ph);
        }
        return len;
    };
    if (!r.fdnInit)
    {
        for (int k = 0; k < lines; k++)
            r.fdnLen[k] = lengthAt(k, r.d[4 + k].cur, lfo);
        r.fdnInit = true;
    }

    Tap tap[8];
    float start[8], slope[8];
    bool tapsFixed = false;
    for (int blockStart = 0; blockStart < n; blockStart += kCtl)
    {
        const int count = n - blockStart < kCtl ? n - blockStart : kCtl;
        const float keep = count == kCtl ? kKeepStep : powf(1.0f - 0.0003f, (float)count);
        float lfoEnd = lfo + lfoStep * (float)count;
        if (lfoEnd >= 1.0f)
            lfoEnd -= 1.0f;
        bool moving = hall;
        for (int k = 0; k < lines; k++)
        {
            RevLine& line = r.d[4 + k];
            const float curEnd = target[k] + (line.cur - target[k]) * keep;
            if (!hall && fxAbs(curEnd - line.cur) > 2.0e-4f)
                moving = true;
            line.cur = curEnd;
            const float endLen = lengthAt(k, curEnd, lfoEnd);
            start[k] = r.fdnLen[k];
            slope[k] = (endLen - start[k]) / (float)count;
            r.fdnLen[k] = endLen;
        }
        if (!moving)
        {
            // settled Room: one set of taps for the step (re-made only when the glide just ended)
            if (!tapsFixed)
                for (int k = 0; k < lines; k++)
                    tap[k] = makeTap(r.d[4 + k], r.fdnLen[k]);
            tapsFixed = true;
        }
        else
            tapsFixed = false;

        for (int j = 0; j < count; j++)
        {
            const int i = blockStart + j;
            if (!tapsFixed)
            {
                const float t = (float)(j + 1);
                for (int k = 0; k < lines; k++)
                    tap[k] = makeTapFast(start[k] + slope[k] * t);
            }
            float in = l[i];
            lineWrite(r.pre, in);
            in = tapRead(r.pre, preTap);
            float x = in;
            for (int a = 0; a < diffusers; a++)
                x = allpassT(r.d[a], x, 0.6f, diffTap[a]);

            float y[8];
            float sum = 0.0f;
            for (int k = 0; k < lines; k++)
            {
                const float v = tapRead(r.d[4 + k], tap[k]);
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
                const float a = fxAbs(in);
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
        lfo = lfoEnd;
    }
    r.lfo = lfo;
}

// Spring: two loops of delay plus a chain of first-order allpasses (the dispersion that makes the "drip"),
// one per channel, with slightly different lengths.
static FXBUS_FAST void revSpring(RevState& r, const RevCoeffs& c, float* l, float* rr, int n)
{
    static_assert(kRevSpringStages % 4 == 0, "the chain is unrolled by four");
    const float scale = 0.6f + 0.8f * c.size;
    const float len[2] = { 1300.0f * scale, 1480.0f * scale };
    const float chainDelay = (1.0f + kSpringA) / (1.0f - kSpringA) * kRevSpringStages; // low frequency group delay of the chain, samples
    float g[2];
    if (r.gainKeyA == scale && r.gainKeyB == c.rt60)
    {
        g[0] = r.gainCache[0];
        g[1] = r.gainCache[1];
    }
    else
    {
        for (int ch = 0; ch < 2; ch++)
            g[ch] = r.gainCache[ch] = loopGain((len[ch] + chainDelay) / 44100.0f, c.rt60);
        r.gainKeyA = scale;
        r.gainKeyB = c.rt60;
    }
    const float a = kSpringA;
    const Tap preTap = makeTap(r.pre, c.pre + 1.0f);
    const Tap loopTap[2] = { makeTap(r.d[0], len[0]), makeTap(r.d[1], len[1]) };
    for (int i = 0; i < n; i++)
    {
        float in = l[i];
        lineWrite(r.pre, in);
        in = tapRead(r.pre, preTap) * 0.5f;
        float out[2];
        for (int ch = 0; ch < 2; ch++)
        {
            float v = tapRead(r.d[ch], loopTap[ch]);
            r.lp[ch] = (1.0f - c.damp) * v + c.damp * r.lp[ch];
            float x = r.lp[ch] * g[ch];
            float* st = r.spring[ch];
            for (int k = 0; k < kRevSpringStages; k += 4)
            {
                float y = a * x + st[k];
                st[k] = x - a * y;
                x = y;
                y = a * x + st[k + 1];
                st[k + 1] = x - a * y;
                x = y;
                y = a * x + st[k + 2];
                st[k + 2] = x - a * y;
                x = y;
                y = a * x + st[k + 3];
                st[k + 3] = x - a * y;
                x = y;
            }
            // remove DC so the loop cannot drift
            const float dc = x - r.dcx[ch] + 0.995f * r.dcy[ch];
            r.dcx[ch] = x;
            r.dcy[ch] = dc;
            lineWrite(r.d[ch], in + r.dcy[ch]);
            out[ch] = r.dcy[ch];
        }
        float outL = out[0], outR = out[1];
        widen(outL, outR, c.width);
        l[i] = outL;
        rr[i] = outR;
    }
}

// The delay lines are integers, so only the filter states can decay into the denormal range; flush them once a block
// instead of testing every sample.
inline float flushTiny(float v)
{
    return fxAbs(v) < 1.0e-15f ? 0.0f : v;
}

inline void revFlush(RevState& r)
{
    for (int k = 0; k < 8; k++)
        r.lp[k] = flushTiny(r.lp[k]);
    r.lpTank[0] = flushTiny(r.lpTank[0]);
    r.lpTank[1] = flushTiny(r.lpTank[1]);
    r.inLp = flushTiny(r.inLp);
    for (int ch = 0; ch < 2; ch++)
    {
        r.dcx[ch] = flushTiny(r.dcx[ch]);
        r.dcy[ch] = flushTiny(r.dcy[ch]);
        for (int k = 0; k < kRevSpringStages; k++)
            r.spring[ch][k] = flushTiny(r.spring[ch][k]);
    }
    r.env = flushTiny(r.env);
}

// Mono in on l, stereo out on l/r.
static FXBUS_FAST void revProcess(RevState& r, float* mem, int memFloats, const RevCoeffs& c, float* l, float* rr, int n)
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
    revFlush(r);
}

} // namespace fxbus

#endif
