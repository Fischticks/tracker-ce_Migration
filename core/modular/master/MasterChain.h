#ifndef MODULAR_MASTER_MASTERCHAIN_H_
#define MODULAR_MASTER_MASTERCHAIN_H_

// Settings of the Master page that belong to the modular instrument: the master compressor and the oscilloscope.
// Pure logic, host-tested (tools/modular_host_check).
//
// The compressor is stored in the project in the eight bytes of the Tracker's unused `perfTracksState` (the
// Performance page never used them; a new project has them zeroed). Each byte holds the value minus its default, so
// all zeros is the default state: compressor off (mix 0). No project-format change.
#ifdef MODULAR_INSTRUMENT

#include <cstddef>
#include <cstdint>

namespace modular::master
{
enum CompressorParam : uint8_t
{
    kThreshold = 0,
    kRatio,
    kAttack,
    kRelease,
    kGain,
    kMix,
    kCompressorParams
};

struct CompressorValues
{
    float thresholdDb = -18.0f;
    float ratio = 4.0f;
    float attackMs = 5.0f;
    float releaseMs = 160.0f;
    float makeup = 1.0f; // linear
    float mix = 0.0f;    // 0 = off
};

const char* compressorName(uint8_t param);
uint8_t compressorValue(const uint8_t* store, uint8_t param);        // the value in its own unit (see compressorText)
void compressorSetValue(uint8_t* store, uint8_t param, int value);   // clamped
void compressorChange(uint8_t* store, uint8_t param, int delta);     // discrete parameters move one step at a time
void compressorDefault(uint8_t* store, uint8_t param);
void compressorText(const uint8_t* store, uint8_t param, char* out, size_t size);
uint8_t compressorBar(const uint8_t* store, uint8_t param);          // 0..100
CompressorValues compressorValues(const uint8_t* store);

// Oscilloscope view settings (not stored in the project).
struct ScopeSettings
{
    uint8_t source = 2;   // 0 left, 1 right, 2 left + right
    uint8_t time = 5;     // index into the time bases (5 = 8 samples per pixel)
    uint8_t gain = 0;     // index into the gains (x1 .. x32)
    uint8_t trigger = 0;  // 0 free-running, 1 rising edge at zero, 2 falling edge at zero
    uint8_t hold = 0;     // 1 = the picture is frozen
};
constexpr uint8_t kScopeSources = 3, kScopeTimes = 9, kScopeGains = 6, kScopeTriggers = 3;
constexpr uint16_t kScopePixels = 600; // the width of the picture: one column of pixels per point
const char* scopeSourceName(uint8_t v);
const char* scopeTriggerName(uint8_t v);
// The time bases run from 1/4 sample per pixel (zoomed in, the points are joined by a smooth curve) to 64 samples per
// pixel (the capture then keeps the largest excursion of each group).
uint8_t scopeDecimation(uint8_t time);        // samples per point the audio side captures (1 when zoomed in)
uint16_t scopePointCount(uint8_t time);       // captured points shown across the picture (150, 300 or 600)
float scopeMsPerScreen(uint8_t time, uint16_t points, float sampleRate);
uint8_t scopeGainFactor(uint8_t gain);        // 1, 2, 4, 8, 16, 32
// Draws `points` samples of the capture ring into `out` (int8, -127..127, already multiplied by the gain), starting at
// the most recent trigger found in the part of the ring older than `points`. Returns the start index used.
uint16_t scopeExtract(const int8_t* ring, uint16_t ringSize, uint16_t writePos, uint16_t points, uint8_t trigger,
                      uint8_t gainFactor, int8_t* out);
// The picture the Master page draws (plain data: it lives in external RAM without a constructor).
struct ScopeImage
{
    int8_t samples[kScopePixels];
    uint16_t count; // points in use; they are spread over the whole width
};
} // namespace modular::master

#endif
#endif
