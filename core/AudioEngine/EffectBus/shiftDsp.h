#ifndef AUDIOENGINE_EFFECTBUS_SHIFTDSP_H_
#define AUDIOENGINE_EFFECTBUS_SHIFTDSP_H_

// Frequency Shifter, Pitch Shifter, Ring Modulator and Gate for the Effect Bus. No firmware dependencies
// (host tested). Each process function works in place on l and, when not null, r.

#include "reverbDsp.h" // lfoSine

namespace fxbus
{

static constexpr int kPitchLine = 4096;                 // 93 ms per channel
static constexpr int kPitchMemFloats = 2 * kPitchLine;  // both channels
static constexpr float kShiftRate = 44100.0f;

//==================================================================================================
// Frequency shifter: a Hilbert transformer (two allpass chains, 90 degrees apart over the audio band,
// Niemitalo's 8 pole design) gives the analytic signal, which is rotated by a complex oscillator. That moves
// every partial by the same number of Hz, so harmonic sounds turn inharmonic.

struct HilSection
{
    float x1, x2, y1, y2;
};

struct FsCoeffs
{
    float hz[2]; // left, right
    float fb;    // 0..0.9
    float mix;
};

struct FsState
{
    HilSection a[2][4], b[2][4];
    float iDelay[2];
    float cosPhase[2], sinPhase[2];
    float prev[2];
    bool started;
    bool rightRunning; // the right channel's state is live (it is not run while the rack calls with one channel)
};

// The sections are allpasses fed by one signal, so their state can only decay towards zero slowly (poles at 0.99 or
// below); flushing tiny values once per block keeps them out of the denormal range without a test per sample.
inline float hilbertChain(HilSection* sec, const float* coef, float x)
{
#pragma GCC unroll 4
    for (int k = 0; k < 4; k++)
    {
        const float y = coef[k] * (x + sec[k].y2) - sec[k].x2;
        sec[k].x2 = sec[k].x1;
        sec[k].x1 = x;
        sec[k].y2 = sec[k].y1;
        sec[k].y1 = y;
        x = y;
    }
    return x;
}

inline void hilbertFlush(HilSection* sec)
{
    for (int k = 0; k < 4; k++)
    {
        sec[k].x1 = fxAbs(sec[k].x1) < 1.0e-15f ? 0.0f : sec[k].x1;
        sec[k].x2 = fxAbs(sec[k].x2) < 1.0e-15f ? 0.0f : sec[k].x2;
        sec[k].y1 = fxAbs(sec[k].y1) < 1.0e-15f ? 0.0f : sec[k].y1;
        sec[k].y2 = fxAbs(sec[k].y2) < 1.0e-15f ? 0.0f : sec[k].y2;
    }
}

static FXBUS_FAST void fsProcess(FsState& s, const FsCoeffs& c, float* l, float* r, int n)
{
    static constexpr float kA[4] = { 0.6923878f * 0.6923878f, 0.9360654322959f * 0.9360654322959f,
                                     0.9882295226860f * 0.9882295226860f, 0.9987488452737f * 0.9987488452737f };
    static constexpr float kB[4] = { 0.4021921162426f * 0.4021921162426f, 0.8561710882420f * 0.8561710882420f,
                                     0.9722909545651f * 0.9722909545651f, 0.9952884791278f * 0.9952884791278f };
    if (!s.started)
    {
        s.cosPhase[0] = s.cosPhase[1] = 1.0f;
        s.started = true;
    }
    if (r && !s.rightRunning)
    {
        // Coming from one channel processing (a send with no Spread): start the right side where the left is.
        for (int k = 0; k < 4; k++)
        {
            s.a[1][k] = s.a[0][k];
            s.b[1][k] = s.b[0][k];
        }
        s.iDelay[1] = s.iDelay[0];
        s.cosPhase[1] = s.cosPhase[0];
        s.sinPhase[1] = s.sinPhase[0];
        s.prev[1] = s.prev[0];
    }
    s.rightRunning = r != nullptr;
    float* const io[2] = { l, r };
    const int channels = r ? 2 : 1;
    for (int ch = 0; ch < channels; ch++)
    {
        const float w = 2.0f * 3.14159265f * c.hz[ch] / kShiftRate;
        const float cd = cosf(w), sd = sinf(w);
        float co = s.cosPhase[ch], si = s.sinPhase[ch];
        float prev = s.prev[ch];
        for (int i = 0; i < n; i++)
        {
            const float in = io[ch][i];
            float x = in + c.fb * prev;
            x = x > 4.0f ? 4.0f : (x < -4.0f ? -4.0f : x);
            const float ya = hilbertChain(s.a[ch], kA, x);
            const float q = hilbertChain(s.b[ch], kB, x);
            const float re = s.iDelay[ch]; // the first path carries a one sample delay
            s.iDelay[ch] = ya;
            const float out = re * co + q * si; // sign verified by host test: positive shift moves partials up
            const float nc = co * cd - si * sd;
            si = si * cd + co * sd;
            co = nc;
            prev = out;
            io[ch][i] = in + c.mix * (out - in);
        }
        const float mag = fxSqrt(co * co + si * si);
        s.cosPhase[ch] = co / mag;
        s.sinPhase[ch] = si / mag;
        s.prev[ch] = fxAbs(prev) < 1.0e-15f ? 0.0f : prev;
        s.iDelay[ch] = fxAbs(s.iDelay[ch]) < 1.0e-15f ? 0.0f : s.iDelay[ch];
        hilbertFlush(s.a[ch]);
        hilbertFlush(s.b[ch]);
    }
}

//==================================================================================================
// Pitch shifter: two read taps on a delay line, each sweeping through the line at (ratio - 1) samples per
// sample and crossfaded with complementary raised-cosine windows. The taps are not simply 180 degrees apart: every
// time a tap restarts (its window is zero) it is moved to the position, within +-kPitchSearch samples, where its
// next few milliseconds best match what the other tap is playing (a waveform-similarity overlap-add, WSOLA, step).
// Periodic material then crossfades in phase instead of combing, which is what made the plain version warble.
// Latency is kPitchBase plus up to one window. Chords and noise are still only approximately aligned.

static constexpr int kPitchSearch = 256; // search range, samples either side
static constexpr int kPitchBase = 2 + kPitchSearch + 196; // minimum delay: room for the search and its look-ahead
static constexpr int kPitchSpan = 96;    // samples of the other tap compared
static constexpr int kPitchLook = 190;   // look-ahead limit of the comparison, always behind the write head

struct PitchCoeffs
{
    float ratio;
    float window; // samples
    float mix;
};

struct PitchState
{
    int w;
    float phase;
    float off[2]; // alignment offset of each tap, samples
    bool cleared;
};

inline float pitchRead(const float* line, int w, float delay)
{
    float pos = (float)w - delay;
    if (pos < 0.0f)
        pos += (float)kPitchLine;
    if (pos >= (float)kPitchLine)
        pos -= (float)kPitchLine;
    const int i = (int)pos;
    const float f = pos - (float)i;
    const int j = i + 1 >= kPitchLine ? 0 : i + 1;
    return line[i] + (line[j] - line[i]) * f;
}

// How well the next samples read at delay dm match the next samples read at delay dOther (normalised, larger is better).
inline float pitchMatch(const float* mem, int w, int dOther, int dm, float ratio, int span, int step, bool stereo)
{
    float dot = 0.0f, en = 1.0e-9f;
    for (int j = 0; j < span; j += step)
    {
        const int jj = (int)((float)j * ratio);
        const int ia = (w - dOther + jj) & (kPitchLine - 1);
        const int ib = (w - dm + jj) & (kPitchLine - 1);
        const float a = stereo ? mem[ia] + mem[ia + kPitchLine] : mem[ia];
        const float b = stereo ? mem[ib] + mem[ib + kPitchLine] : mem[ib];
        dot += a * b;
        en += b * b;
    }
    return dot > 0.0f ? dot * dot / en : 0.0f;
}

// Offset, in samples, to add to the nominal delay dNom of a restarting tap. Coarse search, then a fine one.
inline float pitchAlign(const float* mem, int w, int dOther, int dNom, float ratio, bool stereo)
{
    int span = (int)((float)kPitchLook / ratio);
    span = span > kPitchSpan ? kPitchSpan : (span < 8 ? 8 : span);
    float best = -1.0f;
    int bestK = 0;
    for (int k = -kPitchSearch; k <= kPitchSearch; k += 4)
    {
        const float sc = pitchMatch(mem, w, dOther, dNom + k, ratio, span, 4, stereo);
        if (sc > best)
        {
            best = sc;
            bestK = k;
        }
    }
    int fineK = bestK;
    for (int k = bestK - 3; k <= bestK + 3; k++)
    {
        if (k < -kPitchSearch || k > kPitchSearch || k == bestK)
            continue;
        const float sc = pitchMatch(mem, w, dOther, dNom + k, ratio, span, 2, stereo);
        if (sc > best)
        {
            best = sc;
            fineK = k;
        }
    }
    return best > 0.0f ? (float)fineK : 0.0f;
}

static FXBUS_FAST void pitchProcess(PitchState& s, float* mem, int memFloats, const PitchCoeffs& c, float* l, float* r, int n)
{
    if (mem == nullptr || memFloats < kPitchMemFloats)
        return;
    if (!s.cleared)
    {
        memset(mem, 0, sizeof(float) * kPitchMemFloats);
        s.cleared = true;
    }
    float* const io[2] = { l, r };
    float* const line[2] = { mem, mem + kPitchLine };
    const int channels = r ? 2 : 1;
    const float inc = (c.ratio - 1.0f) / c.window;
    int w = s.w;
    float p = s.phase;
    float off1 = s.off[0], off2 = s.off[1];
    for (int i = 0; i < n; i++)
    {
        const float pPrev = p;
        p += inc;
        bool wrap1 = false;
        if (p >= 1.0f)
        {
            p -= 1.0f;
            wrap1 = true;
        }
        else if (p < 0.0f)
        {
            p += 1.0f;
            wrap1 = true;
        }
        float p2 = p + 0.5f;
        if (p2 >= 1.0f)
            p2 -= 1.0f;
        float p2Prev = pPrev + 0.5f;
        if (p2Prev >= 1.0f)
            p2Prev -= 1.0f;
        const bool wrap2 = inc > 0.0f ? p2 < p2Prev : p2 > p2Prev;
        if (wrap1)
            off1 = pitchAlign(mem, w, (int)((float)kPitchBase + off2 + c.window * (1.0f - p2)),
                              (int)((float)kPitchBase + c.window * (1.0f - p)), c.ratio, r != nullptr);
        if (wrap2)
            off2 = pitchAlign(mem, w, (int)((float)kPitchBase + off1 + c.window * (1.0f - p)),
                              (int)((float)kPitchBase + c.window * (1.0f - p2)), c.ratio, r != nullptr);
        // 0.5 - 0.5 cos(2 pi p), and its complement at the other tap
        float q = p + 0.25f;
        if (q >= 1.0f)
            q -= 1.0f;
        const float g1 = 0.5f + 0.5f * lfoSine(q); // lfoSine(x) = -sin(2 pi x), so this is 0.5 - 0.5 cos
        const float g2 = 1.0f - g1;
        const float d1 = (float)kPitchBase + off1 + c.window * (1.0f - p);
        const float d2 = (float)kPitchBase + off2 + c.window * (1.0f - p2);
        for (int ch = 0; ch < channels; ch++)
        {
            const float in = io[ch][i];
            const float shifted = g1 * pitchRead(line[ch], w, d1) + g2 * pitchRead(line[ch], w, d2);
            line[ch][w] = in;
            io[ch][i] = in + c.mix * (shifted - in);
        }
        w = (w + 1) & (kPitchLine - 1);
    }
    s.w = w;
    s.phase = p;
    s.off[0] = off1;
    s.off[1] = off2;
}

//==================================================================================================
// Ring modulator: the input times a carrier (sine, triangle or band limited square).

enum RingWave : uint8_t { kRingSine, kRingTriangle, kRingSquare, kRingWaves };

struct RingCoeffs
{
    float inc; // carrier phase step per sample
    uint8_t wave;
    float mix;
    float width; // right channel carrier phase offset, 0..1 of a quarter cycle
};

struct RingState
{
    float phase;
};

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

inline float ringCarrier(uint8_t wave, float phase, float dt)
{
    switch (wave)
    {
        case kRingTriangle: return 4.0f * fxAbs(phase - 0.5f) - 1.0f;
        case kRingSquare:
        {
            float v = phase < 0.5f ? 1.0f : -1.0f;
            v += polyBlep(phase, dt);
            float p2 = phase + 0.5f;
            if (p2 >= 1.0f)
                p2 -= 1.0f;
            v -= polyBlep(p2, dt);
            return v;
        }
        default: return -lfoSine(phase); // sin(2 pi phase)
    }
}

static FXBUS_FAST void ringProcess(RingState& s, const RingCoeffs& c, float* l, float* r, int n)
{
    float phase = s.phase;
    for (int i = 0; i < n; i++)
    {
        phase += c.inc;
        if (phase >= 1.0f)
            phase -= 1.0f;
        const float carrier = ringCarrier(c.wave, phase, c.inc);
        l[i] += c.mix * (l[i] * carrier - l[i]);
        if (r)
        {
            float cr = carrier;
            if (c.width != 0.0f)
            {
                float pr = phase + 0.25f * c.width;
                if (pr >= 1.0f)
                    pr -= 1.0f;
                cr = ringCarrier(c.wave, pr, c.inc);
            }
            r[i] += c.mix * (r[i] * cr - r[i]);
        }
    }
    s.phase = phase;
}

//==================================================================================================
// Gate: peak detector with hysteresis, hold, and separate attack and release slews. Stereo linked.

struct GateCoeffs
{
    float threshold; // linear
    float attack, release; // one pole slew coefficients per sample
    float hold;      // samples
    float floor;     // linear gain when closed
};

struct GateState
{
    float env, gain;
    float holdLeft;
    bool open;
};

static FXBUS_FAST void gateProcess(GateState& s, const GateCoeffs& c, float* l, float* r, int n)
{
    float env = s.env, gain = s.gain, holdLeft = s.holdLeft;
    bool open = s.open;
    for (int i = 0; i < n; i++)
    {
        float a = fxAbs(l[i]);
        if (r)
        {
            const float b = fxAbs(r[i]);
            a = a > b ? a : b;
        }
        env = a > env ? a : env * 0.998f;
        if (env > c.threshold)
        {
            open = true;
            holdLeft = c.hold;
        }
        else if (env < c.threshold * 0.7f)
        {
            if (holdLeft > 0.0f)
                holdLeft -= 1.0f;
            else
                open = false;
        }
        const float target = open ? 1.0f : c.floor;
        gain += (target - gain) * (target > gain ? c.attack : c.release);
        l[i] *= gain;
        if (r)
            r[i] *= gain;
    }
    s.env = env < 1.0e-9f ? 0.0f : env;
    s.gain = gain;
    s.holdLeft = holdLeft;
    s.open = open;
}

} // namespace fxbus

#endif
