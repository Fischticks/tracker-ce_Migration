#ifndef FXBUS_TAPEDSP_H
#define FXBUS_TAPEDSP_H

// Tape Echo (send effect). A stereo delay that does not sound like the stock Delay: the delay time glides when it is
// changed (like moving a tape head), wow and flutter modulate it, and every repeat goes through a saturator and a
// band-limiting filter so repeats get darker and rounder instead of staying a clean copy. Width turns the two
// channels into a ping-pong.
//
// Memory: the send slot's reverb block (kRevMemFloats floats) as two 16 bit delay lines of kTapeLine samples (453 ms).

#include "reverbDsp.h"

namespace fxbus
{

static constexpr int kTapeLine = kRevMemFloats; // samples per channel: two int16 lines fill kRevMemFloats floats
static constexpr int kTapeMaxSamples = 17700;   // 401 ms, below the line length even with the wow added

struct TapeCoeffs
{
    float time;      // samples
    float fb;        // 0 .. 0.95
    float lpA;       // feedback low-pass coefficient
    float satK;      // saturation amount
    float wowDepth;  // samples
    float flutDepth; // samples
    float width;     // 0 = two parallel echoes, 1 = ping-pong
};

struct TapeState
{
    bool laid;
    RevLine d[2];
    float cur;       // the delay time after the glide
    float wowPhase, flutPhase;
    float lp[2];
    float hpx[2], hpy[2];
};

static FXBUS_FAST void tapeProcess(TapeState& s, float* mem, int memFloats, const TapeCoeffs& c, float* l, float* r, int n)
{
    if (mem == nullptr || r == nullptr || memFloats < kRevMemFloats)
        return;
    if (!s.laid)
    {
        int16_t* const b = reinterpret_cast<int16_t*>(mem);
        __builtin_memset(b, 0, sizeof(int16_t) * 2 * kTapeLine);
        for (int ch = 0; ch < 2; ch++)
        {
            s.d[ch].b = b + ch * kTapeLine;
            s.d[ch].n = kTapeLine;
            s.d[ch].w = 0;
            s.d[ch].cur = 0.0f;
        }
        s.cur = c.time;
        s.laid = true;
    }
    const float glide = 0.0006f;       // about 40 ms: a change of Time slides the pitch instead of clicking
    const float hpR = 0.9872f;         // 90 Hz low cut in the loop, keeps rumble and DC from building up
    const float wowInc = 0.53f / 44100.0f, flutInc = 6.7f / 44100.0f;
    const float wide = c.width, narrow = 1.0f - c.width;
    float cur = s.cur, wp = s.wowPhase, fp = s.flutPhase;
    float lp0 = s.lp[0], lp1 = s.lp[1];
    float hx0 = s.hpx[0], hx1 = s.hpx[1], hy0 = s.hpy[0], hy1 = s.hpy[1];
    for (int i = 0; i < n; i++)
    {
        cur += (c.time - cur) * glide;
        wp += wowInc;
        wp -= wp >= 1.0f ? 1.0f : 0.0f;
        fp += flutInc;
        fp -= fp >= 1.0f ? 1.0f : 0.0f;
        const float mod = c.wowDepth * lfoSine(wp) + c.flutDepth * lfoSine(fp);
        float fq = fp + 0.25f; // the right channel flutters a little out of step
        fq -= fq >= 1.0f ? 1.0f : 0.0f;
        const float modR = c.wowDepth * lfoSine(wp) + c.flutDepth * lfoSine(fq);
        const float outL = lineRead(s.d[0], cur + mod);
        const float outR = lineRead(s.d[1], cur + modR);

        // the repeat: saturate, round off the top, cut the bottom
        float a = outL / (1.0f + c.satK * fxAbs(outL));
        float b = outR / (1.0f + c.satK * fxAbs(outR));
        lp0 += c.lpA * (a - lp0);
        lp1 += c.lpA * (b - lp1);
        const float fl = lp0 - hx0 + hpR * hy0;
        const float fr = lp1 - hx1 + hpR * hy1;
        hx0 = lp0;
        hx1 = lp1;
        hy0 = fl;
        hy1 = fr;

        const float in = 0.5f * (l[i] + r[i]);
        lineWrite(s.d[0], in + c.fb * (narrow * fl + wide * fr));
        lineWrite(s.d[1], in * narrow + c.fb * (narrow * fr + wide * fl));
        l[i] = outL;
        r[i] = outR;
    }
    s.cur = cur;
    s.wowPhase = wp;
    s.flutPhase = fp;
    s.lp[0] = flushTiny(lp0);
    s.lp[1] = flushTiny(lp1);
    s.hpx[0] = flushTiny(hx0);
    s.hpx[1] = flushTiny(hx1);
    s.hpy[0] = flushTiny(hy0);
    s.hpy[1] = flushTiny(hy1);
}

} // namespace fxbus

#endif
