#ifndef MODULAR_SEQ_PATTERNSETTINGS_H_
#define MODULAR_SEQ_PATTERNSETTINGS_H_

// Per-pattern settings of the modular pattern sequencer (Shift + Pattern screen): Pattern BPM, master length and
// scale, and scale + direction of the first 8 tracks. They are stored in the 12 header bytes that the Tracker CE
// pattern file leaves unused (strPattern::tempoRezerwa, swingRez, rezerwa1..4), so the pattern file format and size
// do not change. All-zero bytes mean "defaults", and the block carries a 4-bit marker so that stale bytes in older
// files are read as defaults.
//
// Layout (LSB first): marker 4 | bpm 9 | master length 11 | master scale 4 | 8 x (scale 4 | direction 2).
// Scales are stored relative to unity so that zero is the default.
#ifdef MODULAR_INSTRUMENT

#include <stdint.h>

#include "PatternTiming.h"

namespace modular::seq
{
constexpr uint8_t kSettingsBytes = 12;
constexpr uint8_t kSettingsTracks = 8; // tracks that have their own scale and direction

constexpr uint16_t kBpmMin = 10;
constexpr uint16_t kBpmMax = 400;

struct PatternSettings
{
    uint16_t bpm = 0;           // 0 = off (use the project tempo), else 10..400
    uint16_t masterLength = 0;  // master steps, 0 = infinite, else 1..1024
    uint8_t masterScale = kScaleUnity;
    uint8_t trackScale[kSettingsTracks] = { kScaleUnity, kScaleUnity, kScaleUnity, kScaleUnity,
                                            kScaleUnity, kScaleUnity, kScaleUnity, kScaleUnity };
    Direction trackDirection[kSettingsTracks] = {};
};

// bytes: the 12 header bytes, in file order (tempoRezerwa, swingRez, rezerwa1..4).
void unpackSettings(const uint8_t bytes[kSettingsBytes], PatternSettings& out);
void packSettings(const PatternSettings& in, uint8_t bytes[kSettingsBytes]);
// Clamp every field to its valid range.
void clampSettings(PatternSettings& s);
} // namespace modular::seq

#endif
#endif
