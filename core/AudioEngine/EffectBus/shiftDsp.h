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
};

inline float hilbertChain(HilSection* sec, const float* coef, float x)
{
    for (int k = 0; k < 4; k++)
    {
        const float y = coef[k] * (x + sec[k].y2) - sec[k].x2;
        sec[k].x2 = sec[k].x1;
        sec[k].x1 = x;
        sec[k].y2 = sec[k].y1;
        sec[k].y1 = fabsf(y) < 1.0e-15f ? 0.0f : y;
        x = y;
    }
    return x;
}

inline void fsProcess(FsState& s, const FsCoeffs& c, float* l, float* r, int n)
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
            prev = fabsf(out) < 1.0e-15f ? 0.0f : out;
            io[ch][i] = in + c.mix * (out - in);
        }
        const float mag = sqrtf(co * co + si * si);
        s.cosPhase[ch] = co / mag;
        s.sinPhase[ch] = si / mag;
        s.prev[ch] = prev;
    }
}

//==================================================================================================
// Pitch shifter: two read taps on a delay line, each sweeping through the line at (ratio - 1) samples per
// sample and crossfaded with complementary raised-cosine windows so the jump of one tap is inaudible. Latency
// is between 2 samples and one window; transients are smeared and a slow warble is audible at large shifts.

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

inline void pitchProcess(PitchState& s, float* mem, int memFloats, const PitchCoeffs& c, float* l, float* r, int n)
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
    for (int i = 0; i < n; i++)
    {
        p += inc;
        if (p >= 1.0f)
            p -= 1.0f;
        else if (p < 0.0f)
            p += 1.0f;
        float p2 = p + 0.5f;
        if (p2 >= 1.0f)
            p2 -= 1.0f;
        // 0.5 - 0.5 cos(2 pi p), and its complement at the other tap
        float q = p + 0.25f;
        if (q >= 1.0f)
            q -= 1.0f;
        const float g1 = 0.5f + 0.5f * lfoSine(q); // lfoSine(x) = -sin(2 pi x), so this is 0.5 - 0.5 cos
        const float g2 = 1.0f - g1;
        const float d1 = 2.0f + c.window * (1.0f - p);
        const float d2 = 2.0f + c.window * (1.0f - p2);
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
        case kRingTriangle: return 4.0f * fabsf(phase - 0.5f) - 1.0f;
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

inline void ringProcess(RingState& s, const RingCoeffs& c, float* l, float* r, int n)
{
    float phase = s.phase;
    for (int i = 0; i < n; i++)
    {
        phase += c.inc;
        if (phase >= 1.0f)
            phase -= 1.0f;
        l[i] += c.mix * (l[i] * ringCarrier(c.wave, phase, c.inc) - l[i]);
        if (r)
        {
            float pr = phase + 0.25f * c.width;
            if (pr >= 1.0f)
                pr -= 1.0f;
            r[i] += c.mix * (r[i] * ringCarrier(c.wave, pr, c.inc) - r[i]);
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

inline void gateProcess(GateState& s, const GateCoeffs& c, float* l, float* r, int n)
{
    float env = s.env, gain = s.gain, holdLeft = s.holdLeft;
    bool open = s.open;
    for (int i = 0; i < n; i++)
    {
        float a = fabsf(l[i]);
        if (r)
        {
            const float b = fabsf(r[i]);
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
