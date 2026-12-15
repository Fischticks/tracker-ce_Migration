// Host test for core/AudioEngine/EffectBus: parameter tables, DSP behaviour and project storage.
#include "effectBusLayout.h"
#include <cstdio>
#include <cstring>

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
    int p[kMaxParams] = {};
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
        CHECK(paramCount(type) <= kMaxParams);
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

    // EQ: flat by default, shelves move only their own end.
    CHECK(fabsf(toDb(runSine(defaults(kEq), 1000.0f, 0.1f, true) / 0.1f)) < 0.1f);
    CHECK(fabsf(toDb(runSine(defaults(kEq, kEqLowGain, 12), 30.0f, 0.1f, true) / 0.1f) - 12.0f) < 1.5f);
    CHECK(fabsf(toDb(runSine(defaults(kEq, kEqLowGain, 12), 8000.0f, 0.1f, true) / 0.1f)) < 0.3f);
    CHECK(fabsf(toDb(runSine(defaults(kEq, kEqHighGain, -12), 18000.0f, 0.1f, true) / 0.1f) + 12.0f) < 1.5f);

    // Dirt: every mode stays finite and bounded at the extremes, mono and stereo; mix 0 is dry.
    for (int mode = 0; mode < kDirtModes; mode++)
    {
        for (int drive = 0; drive <= 100; drive += 50)
        {
            for (int bias = -50; bias <= 50; bias += 50)
            {
                int p[kMaxParams] = { mode, drive, bias, 0, 100 };
                bool finite = true;
                const float peak = runSine(makeCoeffs(kDirt, p, kRate), 997.0f, 1.0f, mode % 2 == 0, &finite);
                CHECK(finite);
                CHECK(peak <= 2.5f);
            }
        }
        int dry[kMaxParams] = { mode, 100, 0, 0, 0 };
        CHECK(fabsf(runSine(makeCoeffs(kDirt, dry, kRate), 440.0f, 0.5f, true) - 0.5f) < 0.01f);
    }
}

// Mono sine in, stereo out through the Mod FX; returns RMS of the left, right and left-right difference.
static void modRun(const int* p, float freq, float amp, float* rmsL, float* rmsR, float* rmsDiff, bool* ok)
{
    static float mem[kModMemFloats];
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
                    int p[kMaxParams] = { type, rate, depth, fb, 100, 100 };
                    bool ok = true;
                    float a, b, d;
                    modRun(p, 440.0f, 0.8f, &a, &b, &d, &ok);
                    CHECK(ok);
                }
            }
        }
        // Mix 0 is the dry signal.
        int dry[kMaxParams] = { type, 40, 50, 50, 0, 100 };
        bool ok = true;
        float a, b, d;
        modRun(dry, 440.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(ok && fabsf(a - 0.5f / sqrtf(2.0f)) < 0.01f && d < 0.001f);

        // Width 0: both channels identical. Width 100 with a mono input: they differ.
        int narrow[kMaxParams] = { type, 60, 80, 0, 100, 0 };
        modRun(narrow, 1000.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(d < 0.001f);
        int wide[kMaxParams] = { type, 60, 80, 0, 100, 100 };
        modRun(wide, 1000.0f, 0.5f, &a, &b, &d, &ok);
        CHECK(d > 0.01f);
    }

    // Both feedback polarities must be audibly different from no feedback (flanger comb at 1 kHz).
    float level[3];
    const int fbs[3] = { -90, 0, 90 };
    for (int i = 0; i < 3; i++)
    {
        int p[kMaxParams] = { kModFlanger, 0, 0, fbs[i], 100, 0 };
        bool ok = true;
        float b, d;
        modRun(p, 1000.0f, 0.3f, &level[i], &b, &d, &ok);
    }
    CHECK(fabsf(level[0] - level[1]) > 0.02f);
    CHECK(fabsf(level[2] - level[1]) > 0.02f);
    CHECK(fabsf(level[0] - level[2]) > 0.02f);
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

    // Sends take no Dirt or EQ; buses and Master do. Mod FX goes anywhere.
    for (int slot = kSlotSend1; slot <= kSlotSend3; slot++)
    {
        CHECK(!typeAllowed(m, slot, kEq));
        CHECK(!typeAllowed(m, slot, kDirt));
        CHECK(typeAllowed(m, slot, kComp));
        CHECK(typeAllowed(m, slot, kMod));
    }
    for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
    {
        CHECK(typeAllowed(m, slot, kEq));
        CHECK(typeAllowed(m, slot, kDirt));
        CHECK(typeAllowed(m, slot, kMod));
    }
    // A project that holds EQ or Dirt in a send slot (older build) opens as Bypass there.
    m.bytes[kOffType + kSlotSend1] = kEq + 1;
    CHECK(slotType(m, kSlotSend1) == kBypass);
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
    CHECK(getParam(m, kSlotBus1, kEqLowFreq) == 9);
    setSlotType(m, kSlotBus1, kComp);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -7);
    setSlotType(m, kSlotBus1, kDirt);
    setParam(m, kSlotBus1, kDirtDrive, 60);
    setSlotType(m, kSlotBus1, kComp);
    CHECK(getParam(m, kSlotBus1, kCompThreshold) == -18);

    // Garbage in the reserved bytes cannot produce an invalid type or value.
    memset(m.bytes, 0xff, sizeof(m.bytes));
    for (int slot = 0; slot < kSlotCount; slot++)
    {
        CHECK(slotType(m, slot) < kFxTypeCount);
        for (int i = 0; i < kMaxParams; i++)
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

int main()
{
    testParamTables();
    testDsp();
    testMod();
    testLayout();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
