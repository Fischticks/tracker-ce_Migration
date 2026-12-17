// Host test for core/AudioEngine/EffectBus: parameter tables, DSP behaviour and project storage.
#include "effectBusLayout.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int checks = 0;
static int failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

using namespace fxbus;

struct MemStore
{
    uint8_t bytes[kProjectBytes] = {};
    uint8_t get(int offset) const { return bytes[offset]; }
    void set(int offset, uint8_t value) { bytes[offset] = value; }
};

static constexpr int kBlock = 128;
static constexpr float kRate = 44100.0f;

// Runs a sine through one effect and returns the output peak of the last 20 blocks.
static float runSine(const Coeffs& c, float freq, float amp, bool stereo, bool* finite = nullptr)
{
    static float mem[kModMemFloats];
    State s = {};
    s.mem = mem;
    resetState(s);
    float l[kBlock], r[kBlock];
    float peak = 0.0f;
    int n = 0;
    for (int block = 0; block < 400; block++)
    {
        for (int i = 0; i < kBlock; i++, n++)
            l[i] = r[i] = amp * sinf(2.0f * 3.14159265f * freq * n / kRate);
        process(s, c, l, stereo ? r : nullptr, kBlock);
        for (int i = 0; i < kBlock; i++)
        {
            if (finite && (!std::isfinite(l[i]) || (stereo && !std::isfinite(r[i]))))
                *finite = false;
            if (block >= 380 && fabsf(l[i]) > peak)
                peak = fabsf(l[i]);
        }
    }
    return peak;
}

static Coeffs defaults(uint8_t type, int override = -1, int value = 0)
{
    int p[kAllParams] = {};
    for (int i = 0; i < paramCount(type); i++)
        p[i] = paramSpec(type, i).def;
    if (override >= 0)
        p[override] = value;
    return makeCoeffs(type, p, kRate);
}

static float toDb(float x) { return 20.0f * log10f(x); }

static void testParamTables()
{
    for (int type = 0; type < kFxTypeCount; type++)
    {
        CHECK(paramCount(type) <= kAllParams);
        for (int i = 0; i < paramCount(type); i++)
        {
            const ParamSpec s = paramSpec(type, i);
            CHECK(s.min <= s.def && s.def <= s.max);
            CHECK(s.max - s.min + 1 <= 255); // one stored byte, zero reserved for default
        }
    }
}

static void testDsp()
{
    // Compressor: quiet signal untouched, loud signal reduced.
    CHECK(fabsf(runSine(defaults(kComp), 440.0f, 0.02f, true) - 0.02f) < 0.001f);
    CHECK(runSine(defaults(kComp), 440.0f, 0.9f, true) < 0.4f);
    CHECK(fabsf(runSine(defaults(kComp, kCompMix, 0), 440.0f, 0.9f, true) - 0.9f) < 0.01f);

    // EQ: three bands with fixed crossovers; flat by default, each band kills its own range only.
    {
        auto eq = [](int lo, int mid, int hi, int lf = 50, int hf = 44) {
            int p[kAllParams] = { lo, mid, hi, lf, hf };
            return makeCoeffs(kEq, p, kRate);
        };
        auto db = [&](const Coeffs& c, float hz) { return toDb(runSine(c, hz, 0.1f, true) / 0.1f); };
        const Coeffs flat = eq(0, 0, 0);
        for (float hz : { 40.0f, 120.0f, 250.0f, 700.0f, 2500.0f, 6000.0f, 15000.0f })
            CHECK(fabsf(db(flat, hz)) < 0.2f); // all-pass sum: flat magnitude, no crossover dip or peak
        const Coeffs killLow = eq(kEqKill, 0, 0), killMid = eq(0, kEqKill, 0), killHigh = eq(0, 0, kEqKill);
        CHECK(db(killLow, 40.0f) < -40.0f);
        CHECK(fabsf(db(killLow, 1000.0f)) < 1.0f && fabsf(db(killLow, 8000.0f)) < 0.3f);
        CHECK(db(killMid, 700.0f) < -25.0f);
        CHECK(fabsf(db(killMid, 40.0f)) < 0.5f && fabsf(db(killMid, 12000.0f)) < 0.5f);
        CHECK(db(killHigh, 12000.0f) < -40.0f);
        CHECK(fabsf(db(killHigh, 700.0f)) < 1.0f && fabsf(db(killHigh, 40.0f)) < 0.3f);
        CHECK(fabsf(db(eq(6, 0, 0), 40.0f) - 6.0f) < 0.5f);
        CHECK(fabsf(db(eq(0, 0, 6), 12000.0f) - 6.0f) < 0.5f);
        CHECK(fabsf(db(eq(-12, 0, 0), 40.0f) + 12.0f) < 0.5f);
        CHECK(db(eq(kEqKill, kEqKill, kEqKill), 1000.0f) < -100.0f);
        // The crossovers move: a high kill with the High Freq at 8 kHz keeps 4 kHz and removes 14 kHz; a low kill with
        // the Low Freq at 800 Hz removes 400 Hz that the default 253 Hz crossover leaves alone.
        CHECK(fabsf(db(eq(0, 0, kEqKill, 50, 100), 4000.0f)) < 1.0f);
        CHECK(db(eq(0, 0, kEqKill, 50, 100), 15000.0f) < -25.0f);
        CHECK(db(eq(kEqKill, 0, 0, 100, 44), 400.0f) < -12.0f);
        CHECK(fabsf(db(eq(kEqKill, 0, 0, 0, 44), 400.0f)) < 1.5f);
        for (int lf : { 0, 50, 100 })
            for (int hf : { 0, 44, 100 })
                for (float hz : { 60.0f, 500.0f, 3000.0f, 12000.0f })
                    CHECK(fabsf(db(eq(0, 0, 0, lf, hf), hz)) < 0.3f); // flat at unity for every crossover pair
        // Stereo and mono stay finite, and a gain change is ramped (no step larger than the signal itself).
        {
            State st = {};
            resetState(st);
            const Coeffs a = eq(0, 0, 0), b = eq(kEqKill, kEqKill, kEqKill);
            float l[128], r[128];
            for (int i = 0; i < 128; i++)
                l[i] = r[i] = 0.5f;
            process(st, a, l, r, 128);
            for (int i = 0; i < 128; i++)
                l[i] = r[i] = 0.5f;
            process(st, b, l, r, 128);
            float maxStep = 0.0f;
            bool finite = true;
            for (int i = 1; i < 128; i++)
            {
                maxStep = fmaxf(maxStep, fabsf(l[i] - l[i - 1]));
                finite = finite && std::isfinite(l[i]) && l[i] == r[i];
            }
            CHECK(finite);
            CHECK(maxStep < 0.1f);
        }
    }

    // Compressor knee: 6 dB (the default) matches the old fixed knee; hard knee starts exactly at the threshold.
    {
        int hard[kAllParams] = { -18, 4, 40, 20, 0, 100, 0 };
        int soft[kAllParams] = { -18, 4, 40, 20, 0, 100, 24 };
        const float peakHard = runSine(makeCoeffs(kComp, hard, kRate), 440.0f, 0.1259f, true); // -18 dB
        const float peakSoft = runSine(makeCoeffs(kComp, soft, kRate), 440.0f, 0.1259f, true);
        CHECK(peakHard > 0.1259f * 0.97f);   // at the threshold a hard knee has not started to reduce
        CHECK(peakSoft < peakHard * 0.995f); // a wide knee is already reducing there
        CHECK(isfinite(runSine(makeCoeffs(kComp, hard, kRate), 440.0f, 1.0f, true)));
    }

    // PitchShift: a harmonic tone shifted up or down keeps a steady level (the unaligned version warbled by 4-8 dB).
    for (int semis : { 7, -5, 12 })
    {
        int p[kAllParams] = { semis, 0, 100, 100 };
        const Coeffs c = makeCoeffs(kPitchShift, p, kRate);
        static float mem[kPitchMemFloats];
        State st = {};
        st.mem = mem;
        st.memFloats = kPitchMemFloats;
        resetState(st);
        float l[kBlock], r[kBlock];
        float lo = 1.0e9f, hi = 0.0f;
        int n = 0;
        for (int b = 0; b < 500; b++)
        {
            for (int i = 0; i < kBlock; i++, n++)
            {
                float v = 0.0f;
                for (int h = 1; h <= 8; h++)
                    v += sinf(2.0f * 3.14159265f * 330.0f * h * n / kRate) / h;
                l[i] = r[i] = 0.3f * v;
            }
            process(st, c, l, r, kBlock);
            // level over 8 blocks (about 23 ms), longer than the signal's own period
            static float acc;
            for (int i = 0; i < kBlock; i++)
                acc += l[i] * l[i];
            if ((b & 7) == 7)
            {
                const float e = sqrtf(acc / (8 * kBlock));
                acc = 0.0f;
                if (b >= 250)
                {
                    lo = fminf(lo, e);
                    hi = fmaxf(hi, e);
                }
            }
        }
        CHECK(lo > 0.0f && 20.0f * log10f(hi / lo) < 3.5f);
    }

    // Tape Echo: an impulse comes back after Time, then as darker repeats; Width 100 is a ping-pong; stable at full feedback.
    {
        auto run = [](int time, int fb, int tone, int wow, int width, int drive, int blocks, float* peakL, float* peakR,
                      int* firstL, int* firstR) {
            int p[kAllParams] = { time, fb, tone, wow, width, drive };
            const Coeffs c = makeCoeffs(kTape, p, kRate);
            static float mem[kRevMemFloats];
            State st = {};
            st.mem = mem;
            st.memFloats = kRevMemFloats;
            resetState(st);
            float l[kBlock], r[kBlock];
            bool finite = true;
            *peakL = *peakR = 0.0f;
            *firstL = *firstR = -1;
            for (int b = 0; b < blocks; b++)
            {
                for (int i = 0; i < kBlock; i++)
                    l[i] = r[i] = (b == 0 && i == 0) ? 1.0f : 0.0f;
                process(st, c, l, r, kBlock);
                for (int i = 0; i < kBlock; i++)
                {
                    finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]) && fabsf(l[i]) < 4.0f && fabsf(r[i]) < 4.0f;
                    *peakL = fmaxf(*peakL, fabsf(l[i]));
                    *peakR = fmaxf(*peakR, fabsf(r[i]));
                    if (*firstL < 0 && fabsf(l[i]) > 0.05f) *firstL = b * kBlock + i;
                    if (*firstR < 0 && fabsf(r[i]) > 0.05f) *firstR = b * kBlock + i;
                }
            }
            return finite;
        };
        float pl, pr;
        int fl, fr;
        // Time 50 = 126 ms = 5567 samples; no wow, no drive, dual mono
        CHECK(run(50, 0, 0, 0, 0, 0, 80, &pl, &pr, &fl, &fr));
        CHECK(abs(fl - 5567) < 40 && abs(fr - 5567) < 40 && pl > 0.5f);
        // ping-pong: the first echo is on the left, the second one (at twice the time) is on the right only
        CHECK(run(50, 60, 0, 0, 100, 0, 200, &pl, &pr, &fl, &fr));
        CHECK(fl > 0 && fr > fl + 4000);
        // full feedback, full drive, full wow: finite and bounded for 20 s
        for (int width : { 0, 100 })
            CHECK(run(100, 100, 50, 100, width, 100, 7000, &pl, &pr, &fl, &fr));
        // repeats get darker: a bright click loses more high frequencies than level over the repeats
        {
            int p[kAllParams] = { 20, 70, -20, 0, 0, 0 };
            const Coeffs c = makeCoeffs(kTape, p, kRate);
            static float mem[kRevMemFloats];
            State st = {};
            st.mem = mem;
            st.memFloats = kRevMemFloats;
            resetState(st);
            float l[kBlock], r[kBlock];
            const int period = (int)c.tape.time;
            double firstHf = 0, thirdHf = 0, firstLf = 0, thirdLf = 0;
            float prevL = 0;
            for (int b = 0; b < 120; b++)
            {
                for (int i = 0; i < kBlock; i++)
                    l[i] = r[i] = (b == 0 && i == 0) ? 1.0f : 0.0f;
                process(st, c, l, r, kBlock);
                for (int i = 0; i < kBlock; i++)
                {
                    const int n = b * kBlock + i;
                    const int rep = (n + period / 2) / period; // repeat number
                    const float hf = l[i] - prevL; // first difference: emphasises the top
                    prevL = l[i];
                    if (rep == 1) { firstHf += hf * hf; firstLf += l[i] * l[i]; }
                    if (rep == 3) { thirdHf += hf * hf; thirdLf += l[i] * l[i]; }
                }
            }
            CHECK(firstLf > 0 && thirdLf > 0);
            CHECK(thirdHf / thirdLf < firstHf / firstLf * 0.8); // proportionally less top on the later repeat
        }
    }

    // Chorus feedback reaches 90%: full feedback stays finite and its resonant peaks stay near the input level.
    for (int fb : { -100, 100 })
        for (float hz : { 150.0f, 480.0f, 1300.0f, 4000.0f })
        {
            int p[kAllParams] = { kModChorus, 0, 50, fb, 100, 100 };
            bool finite = true;
            const float peak = runSine(makeCoeffs(kMod, p, kRate), hz, 0.9f, true, &finite);
            CHECK(finite);
            CHECK(peak < 0.9f * 2.2f);
        }
    {
        // the effective chorus feedback is 0.9 and the flanger and phaser scales are unchanged
        int p[kAllParams] = { kModChorus, 0, 0, 100, 100, 0 };
        float l[kBlock], r[kBlock];
        State st = {};
        static float mem[kModMemFloats];
        st.mem = mem;
        resetState(st);
        const Coeffs c = makeCoeffs(kMod, p, kRate);
        float maxTail = 0.0f;
        for (int b = 0; b < 200; b++)
        {
            for (int i = 0; i < kBlock; i++)
                l[i] = r[i] = (b == 0 && i == 0) ? 1.0f : 0.0f; // impulse
            process(st, c, l, r, kBlock);
            if (b >= 90 && b < 110)
                for (int i = 0; i < kBlock; i++)
                    maxTail = fmaxf(maxTail, fabsf(l[i]));
        }
        CHECK(maxTail > 1.0e-3f); // 0.9 per 12 ms still rings after about 0.3 s, 0.6 would be gone
    }

    // Dirt: every mode stays finite and bounded at the extremes, mono and stereo; mix 0 is dry.
    for (int mode = 0; mode < kDirtModes; mode++)
    {
        for (int drive = 0; drive <= 100; drive += 50)
        {
            for (int bias = -50; bias <= 50; bias += 50)
            {
                int p[kAllParams] = { mode, drive, bias, 0, 100 };
                bool finite = true;
                const float peak = runSine(makeCoeffs(kDirt, p, kRate), 997.0f, 1.0f, mode % 2 == 0, &finite);
                CHECK(finite);
                CHECK(peak <= 2.5f);
            }
        }
        int dry[kAllParams] = { mode, 100, 0, 0, 0 };
        CHECK(fabsf(runSine(makeCoeffs(kDirt, dry, kRate), 440.0f, 0.5f, true) - 0.5f) < 0.01f);
    }

    // Dirt Tone: each mode has its own voice, and the extremes stay finite and bounded.
    {
        auto dirt = [](int mode, int drive, int tone, float hz, float amp, float* rms, float* dc) {
            int p[kAllParams] = { mode, drive, tone, 0, 100 };
            const Coeffs c = makeCoeffs(kDirt, p, kRate);
            State st = {};
            resetState(st);
            float l[kBlock];
            double sum = 0, sq = 0;
            int count = 0, n = 0;
            bool finite = true;
            for (int block = 0; block < 300; block++)
            {
                for (int i = 0; i < kBlock; i++, n++)
                    l[i] = amp * sinf(2.0f * 3.14159265f * hz * n / kRate);
                process(st, c, l, nullptr, kBlock);
                for (int i = 0; i < kBlock; i++)
                {
                    finite = finite && std::isfinite(l[i]) && fabsf(l[i]) < 4.0f;
                    if (block >= 200)
                    {
                        sum += l[i];
                        sq += (double)l[i] * l[i];
                        count++;
                    }
                }
            }
            if (rms) *rms = (float)sqrt(sq / count);
            if (dc) *dc = (float)(sum / count);
            return finite;
        };
        for (int mode = 0; mode < kDirtModes; mode++)
            for (int tone : { -50, -25, 0, 25, 50 })
                for (int drive : { 0, 50, 100 })
                {
                    float r, d;
                    CHECK(dirt(mode, drive, tone, 997.0f, 1.0f, &r, &d));
                    CHECK(dirt(mode, drive, tone, 60.0f, 0.05f, &r, &d));
                }
        float a, b, c0, d0;
        // Soft: positive Tone passes more of a high tone (relative to a low one) than negative Tone
        dirt(kDirtSoft, 40, -50, 6000.0f, 0.3f, &a, nullptr);
        dirt(kDirtSoft, 40, 50, 6000.0f, 0.3f, &b, nullptr);
        CHECK(b > a * 1.5f);
        // Hard: positive Tone cuts bass before clipping, negative adds it
        dirt(kDirtHard, 40, -50, 80.0f, 0.3f, &a, nullptr);
        dirt(kDirtHard, 40, 50, 80.0f, 0.3f, &b, nullptr);
        CHECK(a > b * 1.3f);
        // Saturate: positive Tone sags a loud tone, negative removes quiet signal (dead zone)
        dirt(kDirtSaturate, 60, 0, 440.0f, 0.8f, &a, nullptr);
        dirt(kDirtSaturate, 60, 50, 440.0f, 0.8f, &b, nullptr);
        CHECK(b < a * 0.9f);
        dirt(kDirtSaturate, 60, 0, 440.0f, 0.01f, &a, nullptr);
        dirt(kDirtSaturate, 60, -50, 440.0f, 0.01f, &b, nullptr);
        CHECK(b < a * 0.7f);
        // Asym and Fold: Tone changes the waveform but the DC is removed
        dirt(kDirtAsym, 15, 0, 440.0f, 0.5f, &a, &d0);
        dirt(kDirtAsym, 15, 40, 440.0f, 0.5f, &b, &c0);
        CHECK(fabsf(a - b) > 0.005f && fabsf(c0) < 0.02f && fabsf(d0) < 0.02f);
        dirt(kDirtFold, 50, 0, 440.0f, 0.5f, &a, &d0);
        dirt(kDirtFold, 50, 40, 440.0f, 0.5f, &b, &c0);
        CHECK(fabsf(a - b) > 0.01f && fabsf(c0) < 0.03f);
        // Crush: Tone is a sample rate reducer in both directions; 0 is the former Crush
        {
            int p0[kAllParams] = { kDirtCrush, 50, 0, 0, 100 }, pp[kAllParams] = { kDirtCrush, 50, 40, 0, 100 },
                pm[kAllParams] = { kDirtCrush, 50, -40, 0, 100 };
            const Coeffs c0c = makeCoeffs(kDirt, p0, kRate), cpp = makeCoeffs(kDirt, pp, kRate), cm = makeCoeffs(kDirt, pm, kRate);
            CHECK(c0c.holdPeriod == 1.0f && cpp.holdPeriod > 10.0f && cpp.holdPeriod == cm.holdPeriod);
            State s0 = {}, s1 = {};
            resetState(s0);
            resetState(s1);
            float x0[kBlock], x1[kBlock];
            for (int i = 0; i < kBlock; i++)
                x0[i] = x1[i] = 0.7f * sinf(0.05f * i);
            process(s0, c0c, x0, nullptr, kBlock);
            process(s1, cpp, x1, nullptr, kBlock);
            int steps = 0, steps0 = 0;
            for (int i = 1; i < kBlock; i++)
            {
                steps += x1[i] != x1[i - 1];
                steps0 += x0[i] != x0[i - 1];
            }
            CHECK(steps < steps0 / 4); // held samples: far fewer changes than the plain bit crusher
        }
    }
}

// Mono sine in, stereo out through the Mod FX; returns RMS of the left, right and left-right difference.
static void modRun(const int* p, float freq, float amp, float* rmsL, float* rmsR, float* rmsDiff, bool* ok)
{
    static float mem[kPitchMemFloats];
    const Coeffs c = makeCoeffs(kMod, p, kRate);
    State s = {};
    s.mem = mem;
    resetState(s);
    float l[kBlock], r[kBlock];
    double sl = 0, sr = 0, sd = 0;
    int count = 0, n = 0;
    for (int block = 0; block < 600; block++)
    {
        for (int i = 0; i < kBlock; i++, n++)
            l[i] = r[i] = amp * sinf(2.0f * 3.14159265f * freq * n / kRate);
        process(s, c, l, r, kBlock);
        for (int i = 0; i < kBlock; i++)
        {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]) || fabsf(l[i]) > 8.0f || fabsf(r[i]) > 8.0f)
                *ok = false;
            if (block >= 300)
            {
                sl += l[i] * l[i];
                sr += r[i] * r[i];
                sd += (l[i] - r[i]) * (l[i] - r[i]);
                count++;
            }
        }
    }
    *rmsL = sqrtf(sl / count);
    *rmsR = sqrtf(sr / count);
    *rmsDiff = sqrtf(sd / count);
}

static void testMod()
{
    CHECK(paramCount(kMod) == kModParams);
    CHECK(isRackFx(kMod));
    CHECK(fabsf(modRateHz(0) - 0.02f) < 1.0e-4f);
    CHECK(fabsf(modRateHz(100) - 50.0f) < 0.01f);
    for (int v = 1; v <= 100; v++)
        CHECK(modRateHz(v) > modRateHz(v - 1)); // monotonic
    CHECK(paramSpec(kMod, kModFeedback).min < 0 && paramSpec(kMod, kModFeedback).max > 0);

    // Every algorithm at its extremes: finite, bounded, mono-compatible.
    for (int type = 0; type < kModTypes; type++)
    {
        for (int rate = 0; rate <= 100; rate += 50)
        {
            for (int fb = -100; fb <= 100; fb += 100)
            {
                for (int depth = 0; depth <= 100; depth += 100)
                {
                    int p[kAllParams] = { type, rate, depth, fb, 100, 100 };
                    bool ok = true;
                    float a, b, d;
                    modRun(p, 440.0f, 0.8f, &a, &b, &d, &ok);
                    CHECK(ok);
                }
            }
        }
        // Mix 0 is the dry signal.
        int dry[kAllParams] = { type, 40, 50, 50, 0, 100 };
        bool ok = true;
        float a, b, d;
        modRun(dry, 440.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(ok && fabsf(a - 0.5f / sqrtf(2.0f)) < 0.01f && d < 0.001f);

        // Width 0: both channels identical. Width 100 with a mono input: they differ.
        int narrow[kAllParams] = { type, 60, 80, 0, 100, 0 };
        modRun(narrow, 1000.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(d < 0.001f);
        int wide[kAllParams] = { type, 60, 80, 0, 100, 100 };
        modRun(wide, 1000.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(d > 0.01f);
    }

    // Both feedback polarities must be audibly different from no feedback (flanger comb at 1 kHz).
    float level[3];
    const int fbs[3] = { -90, 0, 90 };
    for (int i = 0; i < 3; i++)
    {
        int p[kAllParams] = { kModFlanger, 0, 0, fbs[i], 100, 0 };
        bool ok = true;
        float b, d;
        modRun(p, 1000.0f, 0.3f, &level[i], &b, &d, &ok);
    }
    CHECK(fabsf(level[0] - level[1]) > 0.02f);
    CHECK(fabsf(level[2] - level[1]) > 0.02f);
    CHECK(fabsf(level[0] - level[2]) > 0.02f);
}

// Feeds an impulse (then silence) to a reverb on a mono input, returns energy in windows of the left/right output.
struct RevResult
{
    bool ok = true;
    double early = 0, late = 0, tail = 0, diff = 0;
    float peak = 0;
};

static RevResult revRun(uint8_t type, const int* p, float impulse, int blocks)
{
    static float memory[kRevMemFloats + 2 * 64];
    for (int i = 0; i < kRevMemFloats + 128; i++)
        memory[i] = 12345.0f; // canary: the effect must not touch outside its share
    State s = {};
    s.mem = memory + 64;
    s.memFloats = kRevMemFloats;
    resetState(s);
    const Coeffs c = makeCoeffs(type, p, kRate);
    RevResult res;
    float l[kBlock], r[kBlock];
    for (int block = 0; block < blocks; block++)
    {
        for (int i = 0; i < kBlock; i++)
            l[i] = r[i] = (block == 0 && i == 0) ? impulse : 0.0f;
        process(s, c, l, r, kBlock);
        for (int i = 0; i < kBlock; i++)
        {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                res.ok = false;
            res.peak = fmaxf(res.peak, fmaxf(fabsf(l[i]), fabsf(r[i])));
            const double e = (double)l[i] * l[i] + (double)r[i] * r[i];
            res.diff += (double)(l[i] - r[i]) * (l[i] - r[i]);
            if (block < 40)
                res.early += e;
            else if (block < 80)
                res.late += e;
            else if (block >= blocks - 40)
                res.tail += e;
        }
    }
    for (int i = 0; i < 64; i++)
        if (memory[i] != 12345.0f || memory[64 + kRevMemFloats + i] != 12345.0f)
            res.ok = false;
    return res;
}

static void testReverbs()
{
    const uint8_t types[5] = { kPlate, kSpring, kRoom, kHall, kGated };
    for (uint8_t type : types)
    {
        CHECK(isRevFx(type) && isRackFx(type) && isSendOnly(type));
        CHECK(paramCount(type) == kRevParams);
        for (int i = 0; i < kRevParams; i++)
        {
            const ParamSpec sp = paramSpec(type, i);
            CHECK(sp.min <= sp.def && sp.def <= sp.max);
        }
        // Defaults: sound, bounded, stereo, decaying.
        int def[kAllParams];
        for (int i = 0; i < kRevParams; i++)
            def[i] = paramSpec(type, i).def;
        RevResult r = revRun(type, def, 1.0f, 600);
        CHECK(r.ok);
        CHECK(r.early > 1.0e-4);
        CHECK(r.peak < 4.0f);
        CHECK(r.diff > 1.0e-5); // left and right differ for a mono input
        CHECK(r.tail < r.early * 0.1);

        // Extremes in every parameter stay finite and inside the memory share.
        for (int param = 0; param < kRevParams; param++)
        {
            for (int extreme = 0; extreme < 2; extreme++)
            {
                int p[kAllParams];
                for (int i = 0; i < kRevParams; i++)
                    p[i] = paramSpec(type, i).def;
                p[param] = extreme ? paramSpec(type, param).max : paramSpec(type, param).min;
                RevResult x = revRun(type, p, 1.0f, 500);
                CHECK(x.ok);
                CHECK(x.peak < 8.0f);
            }
        }
        // Silence in, silence out.
        RevResult z = revRun(type, def, 0.0f, 100);
        CHECK(z.ok && z.peak == 0.0f);
        // Width 0 collapses to mono.
        int narrow[kAllParams];
        for (int i = 0; i < kRevParams; i++)
            narrow[i] = def[i];
        narrow[kRevWidth] = 0;
        CHECK(revRun(type, narrow, 1.0f, 200).diff < 1.0e-9);
    }
    // A longer Decay leaves more energy later (not for Gated, where the same control is Hold).
    for (uint8_t type : { kPlate, kSpring, kRoom, kHall })
    {
        int shortP[kAllParams], longP[kAllParams];
        for (int i = 0; i < kRevParams; i++)
            shortP[i] = longP[i] = paramSpec(type, i).def;
        shortP[kRevDecay] = 10;
        longP[kRevDecay] = 90;
        CHECK(revRun(type, longP, 1.0f, 600).late > 2.0 * revRun(type, shortP, 1.0f, 600).late);
    }
    // Gated: the tail is cut shortly after the hold time, so a sustained decay stays quiet.
    int gated[kAllParams];
    for (int i = 0; i < kRevParams; i++)
        gated[i] = paramSpec(kGated, i).def;
    gated[kRevDecay] = 0; // 20 ms hold
    const RevResult g = revRun(kGated, gated, 1.0f, 600);
    gated[kRevDecay] = 100; // 400 ms hold
    const RevResult gl = revRun(kGated, gated, 1.0f, 600);
    CHECK(g.late < gl.late * 0.2);
    CHECK(g.ok && gl.ok);
    CHECK(revHoldMs(0) < revHoldMs(100));

    // Layout memory fits for every algorithm, in the share the rack provides.
    static float mem[kRevMemFloats];
    for (uint8_t algo = 0; algo < kRevAlgos; algo++)
    {
        RevState rs = {};
        CHECK(revLayout(rs, mem, kRevMemFloats, algo));
    }
}

// Level of one frequency in a buffer (Goertzel), as an amplitude.
static float toneLevel(const float* x, int n, float freq)
{
    const float w = 2.0f * 3.14159265f * freq / kRate;
    const float coeff = 2.0f * cosf(w);
    float s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++)
    {
        const float s0 = x[i] + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const float re = s1 - s2 * cosf(w), im = s2 * sinf(w);
    return 2.0f * sqrtf(re * re + im * im) / n;
}

// Runs a sine through any effect on both channels and keeps the left output of the last 8192 samples.
static void sineThrough(uint8_t type, const int* p, float freq, float amp, float* out, int count, bool* finite)
{
    static float mem[kPitchMemFloats];
    State s = {};
    s.mem = mem;
    s.memFloats = kPitchMemFloats;
    resetState(s);
    const Coeffs c = makeCoeffs(type, p, kRate);
    float l[kBlock], r[kBlock];
    int n = 0, kept = 0;
    const int blocks = 400 + count / kBlock;
    for (int block = 0; block < blocks; block++)
    {
        for (int i = 0; i < kBlock; i++, n++)
            l[i] = r[i] = amp * sinf(2.0f * 3.14159265f * freq * n / kRate);
        process(s, c, l, r, kBlock);
        for (int i = 0; i < kBlock; i++)
        {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i]))
                *finite = false;
            if (block >= 400 && kept < count)
                out[kept++] = l[i];
        }
    }
}

static void testShifters()
{
    static float out[8192];
    bool finite = true;

    // Frequency shifter: +/- shift moves the partial by the shift in Hz, and only that way.
    for (int sign = -1; sign <= 1; sign += 2)
    {
        int p[kAllParams] = { sign * 63, 0, 0, 100 }; // 0.5 * 2000^(62/99) = about 58 Hz... measured below
        const float hz = fsShiftHz(p[kFsShift]);
        sineThrough(kFreqShift, p, 1000.0f, 0.5f, out, 8192, &finite);
        const float want = toneLevel(out, 8192, 1000.0f + hz);
        const float mirror = toneLevel(out, 8192, 1000.0f - hz);
        CHECK(want > 0.3f);
        CHECK(mirror < 0.05f); // the other sideband is suppressed
        CHECK(toneLevel(out, 8192, 1000.0f) < 0.05f);
    }
    {
        int p[kAllParams] = { 100, 0, 0, 100 }; // 1 kHz up
        sineThrough(kFreqShift, p, 600.0f, 0.5f, out, 8192, &finite);
        CHECK(toneLevel(out, 8192, 1600.0f) > 0.3f);
        CHECK(toneLevel(out, 8192, 400.0f) < 0.08f);
    }
    CHECK(fsShiftHz(0) == 0.0f && fabsf(fsShiftHz(1) - 0.5f) < 1.0e-4f && fabsf(fsShiftHz(100) - 1000.0f) < 1.0f);
    CHECK(fsShiftHz(-50) == -fsShiftHz(50));
    for (int fb = 0; fb <= 90; fb += 90)
    {
        int p[kAllParams] = { 100, fb, 100, 100 };
        sineThrough(kFreqShift, p, 220.0f, 0.9f, out, 8192, &finite);
    }

    // Pitch shifter: octave up, octave down, unity.
    {
        int up[kAllParams] = { 12, 0, 50, 100 };
        sineThrough(kPitchShift, up, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(toneLevel(out, 8192, 2000.0f) > 0.2f);
        CHECK(toneLevel(out, 8192, 2000.0f) > 3.0f * toneLevel(out, 8192, 1000.0f));
        int down[kAllParams] = { -12, 0, 50, 100 };
        sineThrough(kPitchShift, down, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(toneLevel(out, 8192, 500.0f) > 0.2f);
        CHECK(toneLevel(out, 8192, 500.0f) > 3.0f * toneLevel(out, 8192, 1000.0f));
        int same[kAllParams] = { 0, 0, 50, 100 };
        sineThrough(kPitchShift, same, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(fabsf(toneLevel(out, 8192, 1000.0f) - 0.5f) < 0.03f);
        int dry[kAllParams] = { 12, 0, 50, 0 };
        sineThrough(kPitchShift, dry, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(fabsf(toneLevel(out, 8192, 1000.0f) - 0.5f) < 0.01f);
        for (int semis = -24; semis <= 24; semis += 12)
            for (int grain = 0; grain <= 100; grain += 100)
            {
                int p[kAllParams] = { semis, 50, grain, 100 };
                sineThrough(kPitchShift, p, 330.0f, 0.9f, out, 8192, &finite);
            }
    }

    // Ring modulator: sidebands at f +/- carrier, no component at f.
    {
        const float carrier = ringFreqHz(40);
        int p[kAllParams] = { 40, kRingSine, 100, 0 };
        sineThrough(kRingMod, p, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(toneLevel(out, 8192, 1000.0f + carrier) > 0.1f);
        CHECK(toneLevel(out, 8192, 1000.0f - carrier) > 0.1f);
        CHECK(toneLevel(out, 8192, 1000.0f) < 0.02f);
        for (int wave = 0; wave < kRingWaves; wave++)
        {
            int q[kAllParams] = { 100, wave, 100, 100 };
            sineThrough(kRingMod, q, 440.0f, 0.9f, out, 8192, &finite);
            for (int i = 0; i < 8192; i++)
                CHECK(fabsf(out[i]) <= 1.2f);
        }
        int dry[kAllParams] = { 40, kRingSine, 0, 0 };
        sineThrough(kRingMod, dry, 1000.0f, 0.5f, out, 8192, &finite);
        CHECK(fabsf(toneLevel(out, 8192, 1000.0f) - 0.5f) < 0.01f);
    }

    // Gate: loud passes, quiet is cut by the range, hold keeps it open briefly.
    {
        int p[kAllParams] = { -30, 10, 40, 30, 60 };
        sineThrough(kGate, p, 440.0f, 0.5f, out, 8192, &finite); // -6 dB, above the threshold
        CHECK(fabsf(toneLevel(out, 8192, 440.0f) - 0.5f) < 0.02f);
        sineThrough(kGate, p, 440.0f, 0.005f, out, 8192, &finite); // -46 dB, below it
        CHECK(toneLevel(out, 8192, 440.0f) < 0.005f * 0.02f);
        int shallow[kAllParams] = { -30, 10, 40, 30, 6 };
        sineThrough(kGate, shallow, 440.0f, 0.005f, out, 8192, &finite);
        CHECK(fabsf(toneLevel(out, 8192, 440.0f) - 0.005f * 0.5f) < 0.0005f); // 6 dB down
        int range0[kAllParams] = { -30, 10, 40, 30, 0 };
        sineThrough(kGate, range0, 440.0f, 0.005f, out, 8192, &finite);
        CHECK(fabsf(toneLevel(out, 8192, 440.0f) - 0.005f) < 0.0003f); // range 0 = no gating
    }
    CHECK(finite);
}

// Output energy of default-parameter runs. The values were recorded from the Stage 3 implementation (hardware tested);
// Stage 4 and 5 must stay within 0.1 % of them, except the Spring, whose dispersion chain was shortened from 36 to 24
// stages in Stage 5 (its reference is the new value). The Hall modulation fix does not show at default settings in
// this short run.
static void testOptimisationRegression()
{
    struct Ref
    {
        int type;
        double left, right;
    };
    const Ref refs[] = {
        { kPlate, 1.515445e+01, 1.549794e+01 }, { kSpring, 1.399466e+01, 1.253761e+01 },
        { kRoom, 1.347602e+01, 1.271641e+01 },  { kHall, 8.625175e+00, 8.919069e+00 },
        { kGated, 1.565441e+01, 1.502060e+01 }, { kMod, 6.544150e+01, 7.185403e+01 },
        { kFreqShift, 4.070446e+01, 4.070446e+01 },
    };
    static float mem[kRevMemFloats];
    for (const Ref& ref : refs)
    {
        const int type = ref.type;
        int p[kAllParams] = {};
        for (int i = 0; i < paramCount(type); i++)
            p[i] = paramSpec(type, i).def;
        if (type == kMod)
            p[0] = kModPhaser;
        State s = {};
        s.mem = mem;
        s.memFloats = (type >= kPlate && type <= kGated) ? kRevMemFloats : kPitchMemFloats;
        resetState(s);
        const Coeffs c = makeCoeffs(type, p, kRate);
        uint32_t seed = 12345;
        double el = 0, er = 0;
        float l[128], r[128];
        for (int b = 0; b < 200; b++)
        {
            for (int i = 0; i < 128; i++)
            {
                seed = seed * 1664525u + 1013904223u;
                const float n = ((seed >> 8) & 0xFFFF) / 32768.0f - 1.0f;
                l[i] = r[i] = b < 20 ? 0.3f * n : 0.0f;
            }
            process(s, c, l, r, 128);
            for (int i = 0; i < 128; i++)
            {
                el += l[i] * l[i];
                er += r[i] * r[i];
            }
        }
        CHECK(fabs(el / ref.left - 1.0) < 1.0e-3);
        CHECK(fabs(er / ref.right - 1.0) < 1.0e-3);
    }
}

// A send with no Spread / Width is processed on one channel only; that must equal the left channel of the
// two channel path, and switching to two channels afterwards must not glitch.
static void testMonoPaths()
{
    static float mem[kPitchMemFloats];
    {
        int p[kAllParams] = { 40, 20, 0, 70 }; // shift, feedback, spread 0, mix
        const Coeffs c = makeCoeffs(kFreqShift, p, kRate);
        CHECK(!makesStereo(c));
        State a = {}, b = {};
        a.mem = b.mem = mem;
        a.memFloats = b.memFloats = kPitchMemFloats;
        resetState(a);
        resetState(b);
        float la[128], ra[128], lb[128];
        for (int blk = 0; blk < 30; blk++)
        {
            for (int i = 0; i < 128; i++)
                la[i] = ra[i] = lb[i] = 0.4f * sinf(0.05f * (blk * 128 + i));
            process(a, c, la, ra, 128);
            process(b, c, lb, nullptr, 128);
            for (int i = 0; i < 128; i++)
                CHECK(la[i] == lb[i]);
        }
        // now give b a right channel: the first block must continue smoothly (no jump from a cold start)
        float lc[128], rc[128];
        for (int i = 0; i < 128; i++)
            lc[i] = rc[i] = 0.4f * sinf(0.05f * (30 * 128 + i));
        process(b, c, lc, rc, 128);
        float la2[128], ra2[128];
        for (int i = 0; i < 128; i++)
            la2[i] = ra2[i] = 0.4f * sinf(0.05f * (30 * 128 + i));
        process(a, c, la2, ra2, 128);
        for (int i = 0; i < 128; i++)
            CHECK(fabsf(rc[i] - ra2[i]) < 1.0e-5f);
    }
    {
        int p[kAllParams] = { 40, 20, 50, 0 };
        CHECK(makesStereo(makeCoeffs(kFreqShift, p, kRate))); // Spread 50
        int q[kAllParams] = { 50, kRingSine, 100, 0 };
        CHECK(!makesStereo(makeCoeffs(kRingMod, q, kRate)));
        q[kRingWidth] = 30;
        CHECK(makesStereo(makeCoeffs(kRingMod, q, kRate)));
        CHECK(makesStereo(makeCoeffs(kMod, p, kRate)));
    }
}

// The Hall's modulation must stay within +/-2.5 samples of each line's target length over a whole LFO cycle (before
// Stage 5 the phase was not wrapped and lines 2-7 swung by hundreds of samples).
static void testHallModulationRange()
{
    static float mem[kRevMemFloats];
    int p[kAllParams] = {};
    for (int i = 0; i < paramCount(kHall); i++)
        p[i] = paramSpec(kHall, i).def;
    State s = {};
    s.mem = mem;
    s.memFloats = kRevMemFloats;
    resetState(s);
    const Coeffs c = makeCoeffs(kHall, p, kRate);
    float l[128], r[128];
    float worst = 0;
    for (int b = 0; b < 1200; b++) // 3.5 seconds, more than a 0.4 Hz cycle
    {
        for (int i = 0; i < 128; i++)
            l[i] = r[i] = b < 4 ? 0.5f : 0.0f;
        process(s, c, l, r, 128);
        const float scale = 0.5f + c.rev.size;
        for (int k = 0; k < 8; k++)
        {
            const float dev = fabsf(s.rv.fdnLen[k] - kHallLens[k] * scale);
            if (dev > worst)
                worst = dev;
        }
    }
    CHECK(worst <= 2.6f);
    CHECK(worst > 1.0f); // and it really modulates
}

static void testLayout()
{
    MemStore m;
    // An all-zero project is stock routing.
    CHECK(slotType(m, kSlotSend1) == kBypass);
    CHECK(slotType(m, kSlotSend2) == kReverb);
    CHECK(slotType(m, kSlotSend3) == kDelay);
    for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
        CHECK(slotType(m, slot) == kBypass);

    // The Send FX screen builds all three lists together. The default project has
    // 12, 13 and 13 allowed entries respectively; the UI row must hold the full
    // effect registry, not an arbitrary smaller fixed count.
    const uint8_t expectedSendEntries[kSends] = { 12, 13, 13 }; // Compressor is no longer offered in sends, Tape Echo added
    for (int slot = kSlotSend1; slot <= kSlotSend3; slot++)
    {
        uint8_t allowed = 0;
        for (uint8_t type = 0; type < kFxTypeCount; type++)
            if (typeAllowed(m, slot, type))
                ++allowed;
        CHECK(allowed == expectedSendEntries[slot - kSlotSend1]);
        CHECK(allowed <= kFxTypeCount);
    }

    // Sends take no Dirt or EQ; buses and Master do. Mod FX goes anywhere.
    for (int slot = kSlotSend1; slot <= kSlotSend3; slot++)
    {
        CHECK(!typeAllowed(m, slot, kEq));
        CHECK(!typeAllowed(m, slot, kDirt));
        CHECK(!typeAllowed(m, slot, kComp));
        CHECK(typeAllowed(m, slot, kMod));
    }
    for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
    {
        CHECK(typeAllowed(m, slot, kEq));
        CHECK(typeAllowed(m, slot, kDirt));
        CHECK(typeAllowed(m, slot, kMod));
    }
    // Compressor stays available on buses and Master, and one already stored in a send keeps working there.
    for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
        CHECK(typeAllowed(m, slot, kComp));
    m.bytes[kOffType + kSlotSend1] = kComp + 1;
    CHECK(slotType(m, kSlotSend1) == kComp);
    CHECK(stepType(m, kSlotSend1, -1) == kBypass);
    CHECK(stepType(m, kSlotSend1, +1) == kGate); // next offered type after Comp in the display order
    m.bytes[kOffType + kSlotSend1] = 0;
    // Display order covers every type once and keeps the groups together
    {
        bool seen[kFxTypeCount] = {};
        for (int i = 0; i < kDisplayCount; i++)
            seen[kDisplayOrder[i]] = true;
        for (int t = 0; t < kFxTypeCount; t++)
            CHECK(seen[t]);
        CHECK(displayIndex(kRingMod) == displayIndex(kMod) + 1);
        CHECK(displayIndex(kPitchShift) == displayIndex(kFreqShift) + 1);
        CHECK(displayIndex(kGated) == kDisplayCount - 1);
    }
    // A project that holds EQ or Dirt in a send slot (older build) opens as Bypass there.
    m.bytes[kOffType + kSlotSend1] = kEq + 1;
    CHECK(slotType(m, kSlotSend1) == kBypass);
    m.bytes[kOffType + kSlotSend1] = 0;

    // The new reverbs: send slots only, several sends may hold one.
    for (uint8_t type : { kPlate, kSpring, kRoom, kHall, kGated })
    {
        for (int slot = kSlotSend1; slot <= kSlotSend3; slot++)
            CHECK(typeAllowed(m, slot, type));
        for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
            CHECK(!typeAllowed(m, slot, type));
        m.bytes[kOffType + kSlotBus2] = type + 1; // an older or edited project cannot put one on a bus
        CHECK(slotType(m, kSlotBus2) == kBypass);
        m.bytes[kOffType + kSlotBus2] = 0;
    }
    setSlotType(m, kSlotSend1, kPlate);
    CHECK(typeAllowed(m, kSlotSend2, kPlate));
    m.bytes[kOffType + kSlotSend1] = 0;

    // Reverb and Delay: send slots only, one instance each.
    CHECK(!typeAllowed(m, kSlotBus1, kReverb));
    CHECK(!typeAllowed(m, kSlotMaster, kDelay));
    CHECK(!typeAllowed(m, kSlotSend1, kReverb));
    setSlotType(m, kSlotSend2, kBypass);
    CHECK(typeAllowed(m, kSlotSend1, kReverb));
    setSlotType(m, kSlotSend1, kReverb);
    CHECK(slotType(m, kSlotSend1) == kReverb);
    for (int i = 0; i < 20; i++)
    {
        setSlotType(m, kSlotSend2, cycleType(m, kSlotSend2));
        CHECK(slotType(m, kSlotSend2) != kReverb);
        CHECK(slotType(m, kSlotSend2) != kDelay);
    }

    // Parameters: default until edited, clamped, kept across a type change until another effect is edited.
    setSlotType(m, kSlotBus1, kComp);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -18);
    setParam(m, kSlotBus1, kCompThreshold, -100);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -40);
    setParam(m, kSlotBus1, kCompThreshold, -7);
    setSlotType(m, kSlotBus1, kEq);
    CHECK(getParam(m, kSlotBus1, kEqMid) == 0);
    setSlotType(m, kSlotBus1, kComp);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -7);
    setSlotType(m, kSlotBus1, kDirt);
    setParam(m, kSlotBus1, kDirtDrive, 60);
    setSlotType(m, kSlotBus1, kComp);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -18);

    // The Compressor's 7th parameter (Knee) is stored in the appended block and leaves the original block alone.
    setSlotType(m, kSlotBus2, kComp);
    CHECK(getParam(m, kSlotBus2, kCompKnee) == 6);
    setParam(m, kSlotBus2, kCompMix, 40);
    setParam(m, kSlotBus2, kCompKnee, 20);
    CHECK(getParam(m, kSlotBus2, kCompKnee) == 20 && getParam(m, kSlotBus2, kCompMix) == 40);
    setParam(m, kSlotBus2, kCompKnee, 99);
    CHECK(getParam(m, kSlotBus2, kCompKnee) == 24);
    // An EQ saved by the older two-shelf layout reads as flat defaults rather than as reinterpreted values.
    m.bytes[kOffType + kSlotBus3] = kEq + 1;
    m.bytes[kOffOwner + kSlotBus3] = kEq;
    m.bytes[kOffParams + kSlotBus3 * kMaxParams] = 20;
    CHECK(getParam(m, kSlotBus3, kEqLow) == 0);
    setParam(m, kSlotBus3, kEqLow, -5);
    CHECK(getParam(m, kSlotBus3, kEqLow) == -5 && getParam(m, kSlotBus3, kEqMid) == 0);
    m.bytes[kOffType + kSlotBus3] = 0;

    // Garbage in the reserved bytes cannot produce an invalid type or value.
    memset(m.bytes, 0xff, sizeof(m.bytes));
    for (int slot = 0; slot < kSlotCount; slot++)
    {
        CHECK(slotType(m, slot) < kFxTypeCount);
        for (int i = 0; i < kAllParams; i++)
        {
            const ParamSpec s = paramSpec(slotType(m, slot), i);
            CHECK(getParam(m, slot, i) >= s.min && getParam(m, slot, i) <= s.max);
        }
    }

    // Volumes: zero means unity.
    CHECK(decodeVolume(0) == kUnityVolume);
    CHECK(encodeVolume(kUnityVolume) == 0);
    for (int v = 0; v <= 100; v++)
        CHECK(decodeVolume(encodeVolume(v)) == v);
}

static void testSendRouting()
{
    MemStore m;
    static const uint8_t expected[fxbus::kSendRoutingCount][fxbus::kSends] = {
        { fxbus::kSendDestinationMaster, fxbus::kSendDestinationMaster, fxbus::kSendDestinationMaster },
        { fxbus::kSendDestination2, fxbus::kSendDestination3, fxbus::kSendDestinationMaster },
        { fxbus::kSendDestination3, fxbus::kSendDestinationMaster, fxbus::kSendDestinationMaster },
        { fxbus::kSendDestinationMaster, fxbus::kSendDestination3, fxbus::kSendDestinationMaster },
        { fxbus::kSendDestination3, fxbus::kSendDestination3, fxbus::kSendDestinationMaster },
        { fxbus::kSendDestination2, fxbus::kSendDestinationMaster, fxbus::kSendDestinationMaster },
    };

    CHECK(fxbus::kOffEnd <= fxbus::kProjectBytes);
    CHECK(fxbus::sendRouting(m) == fxbus::kSendAllToMaster);
    CHECK(fxbus::sendReturns(m) == fxbus::kSendReturnsPreMaster);
    for (int routing = 0; routing < fxbus::kSendRoutingCount; routing++)
    {
        for (int send = 0; send < fxbus::kSends; send++)
        {
            const uint8_t destination = fxbus::sendDestination(routing, send);
            CHECK(destination == expected[routing][send]);
            CHECK(destination == fxbus::kSendDestinationMaster || destination > send);
        }
    }

    fxbus::setSendRouting(m, fxbus::kSend1And2To3);
    fxbus::setSendReturns(m, fxbus::kSendReturnsPostMaster);
    CHECK(fxbus::sendRouting(m) == fxbus::kSend1And2To3);
    CHECK(fxbus::sendReturns(m) == fxbus::kSendReturnsPostMaster);
    m.set(fxbus::kOffSendRouting, 255);
    m.set(fxbus::kOffSendReturns, 255);
    CHECK(fxbus::sendRouting(m) == fxbus::kSendAllToMaster);
    CHECK(fxbus::sendReturns(m) == fxbus::kSendReturnsPreMaster);
}

int main()
{
    testParamTables();
    testDsp();
    testMod();
    testReverbs();
    testShifters();
    testOptimisationRegression();
    testMonoPaths();
    testHallModulationRange();
    testLayout();
    testSendRouting();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
