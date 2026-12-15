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
    State s;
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

static void testLayout()
{
    MemStore m;
    // An all-zero project is stock routing.
    CHECK(slotType(m, kSlotSend1) == kBypass);
    CHECK(slotType(m, kSlotSend2) == kReverb);
    CHECK(slotType(m, kSlotSend3) == kDelay);
    for (int slot = kSlotBus1; slot <= kSlotMaster; slot++)
        CHECK(slotType(m, slot) == kBypass);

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
    testLayout();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
