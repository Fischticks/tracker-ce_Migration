// Host checks for the Master page settings (compressor storage, oscilloscope extraction). Host only.
#include "MasterChain.h"
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace modular::master;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

int main()
{
    uint8_t store[8] = { 0 };
    char t[16];
    // all zeros = the defaults, compressor off
    CompressorValues d = compressorValues(store);
    CHECK(d.mix == 0.0f && d.thresholdDb == -18.0f && d.ratio == 4.0f && d.attackMs == 5.0f && d.releaseMs == 160.0f && d.makeup == 1.0f);
    compressorText(store, kThreshold, t, sizeof t); CHECK(std::strcmp(t, "-18dB") == 0);
    compressorText(store, kRatio, t, sizeof t); CHECK(std::strcmp(t, "4:1") == 0);
    compressorText(store, kMix, t, sizeof t); CHECK(std::strcmp(t, "0%") == 0);
    // changes clamp; discrete parameters move one step however fast the encoder turns
    compressorChange(store, kThreshold, 100); CHECK(compressorValue(store, kThreshold) == 36);
    compressorChange(store, kThreshold, -500); CHECK(compressorValue(store, kThreshold) == 0);
    compressorChange(store, kRatio, 9); CHECK(compressorValue(store, kRatio) == 2);
    compressorChange(store, kRatio, 9); compressorChange(store, kRatio, 9); CHECK(compressorValue(store, kRatio) == 3);
    compressorText(store, kRatio, t, sizeof t); CHECK(std::strcmp(t, "Limit") == 0);
    compressorChange(store, kMix, 150); CHECK(compressorValue(store, kMix) == 100);
    compressorChange(store, kGain, 7); compressorText(store, kGain, t, sizeof t); CHECK(std::strcmp(t, "+7dB") == 0);
    CompressorValues v = compressorValues(store);
    CHECK(v.mix == 1.0f && v.thresholdDb == -36.0f && v.ratio == 20.0f && std::fabs(v.makeup - 2.2387f) < 0.001f);
    CHECK(compressorBar(store, kMix) == 100 && compressorBar(store, kThreshold) == 0);
    // Delete restores the default, which is the stored zero
    for (uint8_t p = 0; p < kCompressorParams; ++p) compressorDefault(store, p);
    for (uint8_t i = 0; i < 8; ++i) CHECK(store[i] == 0);
    // settings survive as plain bytes
    compressorSetValue(store, kAttack, 0); compressorSetValue(store, kRelease, 5);
    uint8_t copy[8]; std::memcpy(copy, store, 8);
    CHECK(compressorValue(copy, kAttack) == 0 && compressorValue(copy, kRelease) == 5);
    CHECK(compressorValues(copy).attackMs == 1.0f && compressorValues(copy).releaseMs == 1280.0f);

    // oscilloscope: a 100-sample sawtooth with rising zero crossings every 100 samples in a 2048 ring
    constexpr uint16_t N = 2048;
    static int8_t ring[N];
    for (int i = 0; i < N; ++i) ring[i] = (int8_t)((i % 100) - 50);
    int8_t out[300];
    const uint16_t wp = 777;
    uint16_t s0 = scopeExtract(ring, N, wp, 300, 0, 1, out);
    CHECK(s0 == (uint16_t)(wp - 300));                       // free-running: the newest 300
    uint16_t s1 = scopeExtract(ring, N, wp, 300, 1, 1, out);
    CHECK(s1 % 100 == 50 && out[0] == 0 && out[1] == 1);      // starts at the rising zero crossing (ring value 0 at i%100==50)
    CHECK(s1 + 300 <= wp);                                    // the trigger is older than the picture
    uint16_t s2 = scopeExtract(ring, N, wp, 300, 2, 1, out);
    (void)s2;
    scopeExtract(ring, N, wp, 300, 0, 4, out);                // gain x4 clamps at 127
    CHECK(out[299] == 127 || out[299] == -127 || std::abs(out[299]) <= 127);
    int clamp = 0; for (int i = 0; i < 300; ++i) clamp += std::abs(out[i]) == 127;
    CHECK(clamp > 0);
    CHECK(scopeDecimation(0) == 1 && scopeDecimation(1) == 1 && scopeDecimation(2) == 1 && scopeDecimation(5) == 8 &&
          scopeDecimation(8) == 64);
    CHECK(scopeGainFactor(4) == 16 && scopeGainFactor(5) == 32);
    CHECK(scopePointCount(0) == 150 && scopePointCount(1) == 300 && scopePointCount(2) == 600 && scopePointCount(8) == 600);
    CHECK(std::fabs(scopeMsPerScreen(2, 600, 44100.0f) - 13.6054f) < 0.01f);
    CHECK(std::fabs(scopeMsPerScreen(0, 600, 44100.0f) - 3.4014f) < 0.01f);
    CHECK(ScopeSettings().time == 5);
    std::printf("master check: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
