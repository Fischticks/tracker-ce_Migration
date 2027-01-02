#include "MasterChain.h"

#ifdef MODULAR_INSTRUMENT

#include <cmath>
#include <cstdio>

namespace modular::master
{
namespace
{
struct Spec
{
    const char* name;
    int16_t min, max, def;
};
constexpr Spec kSpec[kCompressorParams] = {
    { "Threshold", 0, 36, 18 }, // stored as dB above -36 (default -18 dB)
    { "Ratio", 0, 3, 1 },       // 2:1, 4:1, 8:1, Limit
    { "Attack", 0, 5, 2 },
    { "Release", 0, 5, 2 },
    { "Gain", 0, 24, 0 },       // makeup, dB
    { "Mix", 0, 100, 0 },       // percent; 0 = off
};
constexpr float kRatios[4] = { 2.0f, 4.0f, 8.0f, 20.0f };
constexpr float kAttacks[6] = { 1.0f, 3.0f, 5.0f, 10.0f, 20.0f, 40.0f };
constexpr float kReleases[6] = { 40.0f, 80.0f, 160.0f, 320.0f, 640.0f, 1280.0f };
constexpr uint8_t kTimes[kScopeTimes] = { 1, 2, 4, 8, 16, 32, 64, 128, 255 }; // quarter samples per pixel (255 = 64)

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
} // namespace

const char* compressorName(uint8_t p) { return p < kCompressorParams ? kSpec[p].name : ""; }

uint8_t compressorValue(const uint8_t* store, uint8_t p)
{
    if (p >= kCompressorParams) return 0;
    const int v = kSpec[p].def + static_cast<int8_t>(store[p]);
    return static_cast<uint8_t>(clampi(v, kSpec[p].min, kSpec[p].max));
}

void compressorSetValue(uint8_t* store, uint8_t p, int value)
{
    if (p >= kCompressorParams) return;
    store[p] = static_cast<uint8_t>(static_cast<int8_t>(clampi(value, kSpec[p].min, kSpec[p].max) - kSpec[p].def));
}

void compressorChange(uint8_t* store, uint8_t p, int delta)
{
    if (p >= kCompressorParams || delta == 0) return;
    const bool discrete = p == kRatio || p == kAttack || p == kRelease;
    if (discrete) delta = delta > 0 ? 1 : -1;
    compressorSetValue(store, p, compressorValue(store, p) + delta);
}

void compressorDefault(uint8_t* store, uint8_t p)
{
    if (p < kCompressorParams) store[p] = 0;
}

void compressorText(const uint8_t* store, uint8_t p, char* out, size_t size)
{
    const int v = compressorValue(store, p);
    switch (p)
    {
        case kThreshold: std::snprintf(out, size, "%ddB", v - 36); break;
        case kRatio:
            if (v >= 3) std::snprintf(out, size, "Limit");
            else std::snprintf(out, size, "%d:1", static_cast<int>(kRatios[v]));
            break;
        case kAttack: std::snprintf(out, size, "%dms", static_cast<int>(kAttacks[v])); break;
        case kRelease: std::snprintf(out, size, "%dms", static_cast<int>(kReleases[v])); break;
        case kGain: std::snprintf(out, size, "+%ddB", v); break;
        case kMix: std::snprintf(out, size, "%d%%", v); break;
        default: if (size > 0) out[0] = 0; break;
    }
}

uint8_t compressorBar(const uint8_t* store, uint8_t p)
{
    if (p >= kCompressorParams) return 0;
    const int span = kSpec[p].max - kSpec[p].min;
    return static_cast<uint8_t>((compressorValue(store, p) - kSpec[p].min) * 100 / (span > 0 ? span : 1));
}

CompressorValues compressorValues(const uint8_t* store)
{
    CompressorValues c;
    c.thresholdDb = static_cast<float>(compressorValue(store, kThreshold)) - 36.0f;
    c.ratio = kRatios[compressorValue(store, kRatio)];
    c.attackMs = kAttacks[compressorValue(store, kAttack)];
    c.releaseMs = kReleases[compressorValue(store, kRelease)];
    c.makeup = std::pow(10.0f, static_cast<float>(compressorValue(store, kGain)) * 0.05f);
    c.mix = static_cast<float>(compressorValue(store, kMix)) * 0.01f;
    return c;
}

const char* scopeSourceName(uint8_t v)
{
    static const char* const n[kScopeSources] = { "Left", "Right", "L + R" };
    return n[v < kScopeSources ? v : 0];
}
const char* scopeTriggerName(uint8_t v)
{
    static const char* const n[kScopeTriggers] = { "Free", "Rising", "Falling" };
    return n[v < kScopeTriggers ? v : 0];
}
namespace
{
// samples per pixel in quarters
int quarters(uint8_t time)
{
    const uint8_t t = kTimes[time < kScopeTimes ? time : 0];
    return t == 255 ? 256 : t;
}
} // namespace
uint8_t scopeDecimation(uint8_t time)
{
    const int q = quarters(time);
    return static_cast<uint8_t>(q < 4 ? 1 : q / 4);
}
uint16_t scopePointCount(uint8_t time)
{
    const int q = quarters(time);
    return static_cast<uint16_t>(q >= 4 ? kScopePixels : kScopePixels * q / 4);
}
float scopeMsPerScreen(uint8_t time, uint16_t points, float sampleRate)
{
    return 1000.0f * 0.25f * static_cast<float>(quarters(time)) * static_cast<float>(points) / sampleRate;
}
uint8_t scopeGainFactor(uint8_t gain) { return static_cast<uint8_t>(1u << (gain < kScopeGains ? gain : 0)); }

uint16_t scopeExtract(const int8_t* ring, uint16_t ringSize, uint16_t writePos, uint16_t points, uint8_t trigger,
                      uint8_t gainFactor, int8_t* out)
{
    // The newest `points` + search window samples end at writePos. Look for a zero crossing in the older part, so the
    // picture always has `points` samples after the trigger.
    const uint16_t window = ringSize > points ? ringSize - points : 0;
    const uint16_t search = window > points ? points : window; // how far back the trigger may be
    uint16_t start = static_cast<uint16_t>((writePos + ringSize - points) % ringSize); // free-running: the newest samples
    if (trigger != 0 && search > 1)
    {
        for (uint16_t back = 0; back < search; ++back)
        {
            const uint16_t a = static_cast<uint16_t>((writePos + ringSize - points - back - 1) % ringSize);
            const uint16_t b = static_cast<uint16_t>((a + 1) % ringSize);
            const bool hit = trigger == 1 ? (ring[a] < 0 && ring[b] >= 0) : (ring[a] > 0 && ring[b] <= 0);
            if (hit)
            {
                start = b;
                break;
            }
        }
    }
    for (uint16_t i = 0; i < points; ++i)
    {
        const int v = ring[(start + i) % ringSize] * static_cast<int>(gainFactor);
        out[i] = static_cast<int8_t>(clampi(v, -127, 127));
    }
    return start;
}
} // namespace modular::master

#endif
