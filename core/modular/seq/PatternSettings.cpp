#include "PatternSettings.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::seq
{
namespace
{
constexpr uint8_t kMarker = 0xB;

struct BitWriter
{
    uint8_t* b;
    uint8_t pos = 0;
    void put(uint32_t v, uint8_t n)
    {
        for (uint8_t i = 0; i < n; ++i, ++pos)
        {
            if ((v >> i) & 1u) b[pos >> 3] |= static_cast<uint8_t>(1u << (pos & 7));
        }
    }
};
struct BitReader
{
    const uint8_t* b;
    uint8_t pos = 0;
    uint32_t get(uint8_t n)
    {
        uint32_t v = 0;
        for (uint8_t i = 0; i < n; ++i, ++pos)
        {
            v |= static_cast<uint32_t>((b[pos >> 3] >> (pos & 7)) & 1u) << i;
        }
        return v;
    }
};
uint8_t toRel(uint8_t scale) { return static_cast<uint8_t>((scale + kScaleCount - kScaleUnity) % kScaleCount); }
uint8_t fromRel(uint8_t rel) { return static_cast<uint8_t>((rel + kScaleUnity) % kScaleCount); }
} // namespace

void clampSettings(PatternSettings& s)
{
    if (s.bpm != 0) s.bpm = s.bpm < kBpmMin ? kBpmMin : (s.bpm > kBpmMax ? kBpmMax : s.bpm);
    if (s.masterLength > kMaxMasterLength) s.masterLength = kMaxMasterLength;
    if (s.masterScale >= kScaleCount) s.masterScale = kScaleUnity;
    for (uint8_t t = 0; t < kSettingsTracks; ++t)
    {
        if (s.trackScale[t] >= kScaleCount) s.trackScale[t] = kScaleUnity;
        if (static_cast<uint8_t>(s.trackDirection[t]) > static_cast<uint8_t>(Direction::kPingPong))
            s.trackDirection[t] = Direction::kForward;
    }
}

void packSettings(const PatternSettings& in, uint8_t bytes[kSettingsBytes])
{
    PatternSettings s = in;
    clampSettings(s);
    for (uint8_t i = 0; i < kSettingsBytes; ++i) bytes[i] = 0;
    BitWriter w{ bytes };
    w.put(kMarker, 4);
    w.put(s.bpm == 0 ? 0u : static_cast<uint32_t>(s.bpm - (kBpmMin - 1)), 9); // 1..391
    w.put(s.masterLength, 11);
    w.put(toRel(s.masterScale), 4);
    for (uint8_t t = 0; t < kSettingsTracks; ++t)
    {
        w.put(toRel(s.trackScale[t]), 4);
        w.put(static_cast<uint32_t>(s.trackDirection[t]), 2);
    }
}

void unpackSettings(const uint8_t bytes[kSettingsBytes], PatternSettings& out)
{
    out = PatternSettings();
    BitReader r{ bytes };
    if (r.get(4) != kMarker)
    {
        return; // not written by this firmware: defaults
    }
    const uint32_t bpm = r.get(9);
    out.bpm = bpm == 0 ? 0 : static_cast<uint16_t>(bpm + (kBpmMin - 1));
    out.masterLength = static_cast<uint16_t>(r.get(11));
    out.masterScale = fromRel(static_cast<uint8_t>(r.get(4) % kScaleCount));
    for (uint8_t t = 0; t < kSettingsTracks; ++t)
    {
        out.trackScale[t] = fromRel(static_cast<uint8_t>(r.get(4) % kScaleCount));
        const uint8_t d = static_cast<uint8_t>(r.get(2));
        out.trackDirection[t] = d <= 2 ? static_cast<Direction>(d) : Direction::kForward;
    }
    clampSettings(out);
}
} // namespace modular::seq

#endif
