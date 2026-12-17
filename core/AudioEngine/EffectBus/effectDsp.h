#ifndef AUDIOENGINE_EFFECTBUS_EFFECTDSP_H_
#define AUDIOENGINE_EFFECTBUS_EFFECTDSP_H_

// Effect types, parameter tables and DSP for the Effect Bus. No firmware dependencies, so it is host tested
// by tests/host/test_effectDsp.cpp. Audio is float, full scale = 1.0.

#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "reverbDsp.h"
#include "shiftDsp.h"
#include "tapeDsp.h"

namespace fxbus
{

enum FxType : uint8_t
{
    kBypass = 0,
    kComp,
    kEq,
    kDirt,
    kReverb, // stock reverb, send slots only
    kDelay,  // stock delay, send slots only
    kMod,    // Chorus / Phaser / Flanger (stored values of the types above must not change)
    kPlate,  // send-only reverbs from here
    kSpring,
    kRoom,
    kHall,
    kGated,
    kFreqShift, // insert and send effects again
    kPitchShift,
    kRingMod,
    kGate,
    kTape, // send-only echo
    kFxTypeCount
};

inline const char* fxName(uint8_t type)
{
    static const char* const kNames[kFxTypeCount] = { "Bypass", "Comp",   "EQ",    "Dirt",
                                                      "Reverb", "Delay", "Mod FX", "Plate",
                                                      "Spring", "Room",  "Hall",   "Gated", "FreqShift",
                                                      "PitchShift", "Ring Mod", "Gate", "Tape Echo" };
    return type < kFxTypeCount ? kNames[type] : kNames[0];
}

// True for the effects that are processed by this module (and have their own edit screen).
inline bool isRevFx(uint8_t type)
{
    return type >= kPlate && type <= kGated;
}

// Effects that may only sit in a send slot (their input is the mono send mix).
inline bool isSendOnly(uint8_t type)
{
    return type == kReverb || type == kDelay || type == kTape || isRevFx(type);
}

inline bool isRackFx(uint8_t type)
{
    return type == kComp || type == kEq || type == kDirt || type == kMod || isRevFx(type) ||
           type == kFreqShift || type == kPitchShift || type == kRingMod || type == kGate || type == kTape;
}

// Effects that turn the mono send mix into a stereo result (the rack gives them both channels).
inline bool makesStereo(uint8_t type)
{
    return type == kMod || isRevFx(type) || type == kFreqShift || type == kRingMod || type == kTape;
}

static constexpr int kMaxParams = 6;   // parameters stored in the original per-slot block
static constexpr int kExtraParams = 2; // later parameters (index >= kMaxParams) live in an appended block
static constexpr int kAllParams = kMaxParams + kExtraParams;

struct ParamSpec
{
    const char* name;
    int16_t min;
    int16_t max;
    int16_t def;
};

enum CompParam { kCompThreshold, kCompRatio, kCompAttack, kCompRelease, kCompMakeup, kCompMix, kCompKnee, kCompParams };
// Three bands, crossovers at Low Freq (about 250 Hz by default) and High Freq (about 2.5 kHz).
enum EqParam { kEqLow, kEqMid, kEqHigh, kEqLowFreq, kEqHighFreq, kEqParams };
static constexpr int kEqKill = -40; // the bottom of an EQ gain is a full kill, shown as "Kill"
enum DirtParam { kDirtMode, kDirtDrive, kDirtTone, kDirtLevel, kDirtMix, kDirtParams };
enum ModParam { kModType, kModRate, kModDepth, kModFeedback, kModMix, kModWidth, kModParams };
enum ModType { kModChorus, kModPhaser, kModFlanger, kModTypes };
enum RevParam { kRevSize, kRevDecay, kRevDamp, kRevPreDelay, kRevWidth, kRevParams };
enum FsParam { kFsShift, kFsFeedback, kFsSpread, kFsMix, kFsParams };
enum PitchParam { kPitchSemis, kPitchFine, kPitchGrain, kPitchMix, kPitchParams };
enum RingParam { kRingFreq, kRingWaveform, kRingMix, kRingWidth, kRingParams };
enum GateParam { kGateThreshold, kGateAttack, kGateHold, kGateRelease, kGateRange, kGateParams };
enum TapeParam { kTapeTime, kTapeFeedback, kTapeTone, kTapeWow, kTapeWidth, kTapeDrive, kTapeParams };
enum DirtMode { kDirtSoft, kDirtHard, kDirtSaturate, kDirtAsym, kDirtFold, kDirtCrush, kDirtModes };

inline int paramCount(uint8_t type)
{
    switch (type)
    {
        case kComp: return kCompParams;
        case kEq: return kEqParams;
        case kDirt: return kDirtParams;
        case kMod: return kModParams;
        case kFreqShift: return kFsParams;
        case kPitchShift: return kPitchParams;
        case kRingMod: return kRingParams;
        case kGate: return kGateParams;
        case kTape: return kTapeParams;
        case kPlate:
        case kSpring:
        case kRoom:
        case kHall:
        case kGated: return kRevParams;
        default: return 0;
    }
}

inline ParamSpec paramSpec(uint8_t type, int index)
{
    static const ParamSpec kCompSpec[kCompParams] = {
        { "Thresh", -40, 0, -18 }, { "Ratio", 1, 20, 4 },    { "Attack", 0, 60, 40 },
        { "Release", 0, 40, 20 },  { "Makeup", 0, 24, 0 },   { "Mix", 0, 100, 100 },
        { "Knee", 0, 24, 6 },
    };
    static const ParamSpec kEqSpec[kEqParams] = {
        { "Low", kEqKill, 6, 0 },
        { "Mid", kEqKill, 6, 0 },
        { "High", kEqKill, 6, 0 },
        { "Low Freq", 0, 100, 50 },
        { "High Freq", 0, 100, 44 },
    };
    static const ParamSpec kDirtSpec[kDirtParams] = {
        { "Mode", 0, kDirtModes - 1, 0 }, { "Drive", 0, 100, 25 }, { "Tone", -50, 50, 0 },
        { "Level", -24, 12, 0 },          { "Mix", 0, 100, 100 },
    };
    static const ParamSpec kModSpec[kModParams] = {
        { "Type", 0, kModTypes - 1, 0 }, { "Rate", 0, 100, 40 },  { "Depth", 0, 100, 50 },
        { "Feedback", -100, 100, 0 },    { "Mix", 0, 100, 50 },   { "Width", 0, 100, 100 },
    };
    static const ParamSpec kRevSpec[kRevParams] = {
        { "Size", 0, 100, 50 }, { "Decay", 0, 100, 50 }, { "Damping", 0, 100, 40 },
        { "Pre-delay", 0, 100, 0 }, { "Width", 0, 100, 100 },
    };
    static const ParamSpec kSpringSpec[kRevParams] = {
        { "Length", 0, 100, 50 }, { "Decay", 0, 100, 50 }, { "Damping", 0, 100, 40 },
        { "Pre-delay", 0, 100, 0 }, { "Width", 0, 100, 100 },
    };
    static const ParamSpec kGatedSpec[kRevParams] = {
        { "Size", 0, 100, 50 }, { "Hold", 0, 100, 40 }, { "Damping", 0, 100, 40 },
        { "Pre-delay", 0, 100, 0 }, { "Width", 0, 100, 100 },
    };
    static const ParamSpec kFsSpec[kFsParams] = {
        { "Shift", -100, 100, 30 }, { "Feedback", 0, 90, 0 }, { "Spread", 0, 100, 0 }, { "Mix", 0, 100, 50 },
    };
    static const ParamSpec kPitchSpec[kPitchParams] = {
        { "Pitch", -24, 24, 12 }, { "Fine", -50, 50, 0 }, { "Grain", 0, 100, 50 }, { "Mix", 0, 100, 100 },
    };
    static const ParamSpec kRingSpec[kRingParams] = {
        { "Freq", 0, 100, 50 }, { "Wave", 0, kRingWaves - 1, 0 }, { "Mix", 0, 100, 100 }, { "Width", 0, 100, 0 },
    };
    static const ParamSpec kTapeSpec[kTapeParams] = {
        { "Time", 0, 100, 50 }, { "Feedback", 0, 100, 40 }, { "Tone", -50, 50, 0 },
        { "Wow", 0, 100, 20 },  { "Width", 0, 100, 60 },    { "Drive", 0, 100, 25 },
    };
    static const ParamSpec kGateSpec[kGateParams] = {
        { "Threshold", -60, 0, -40 }, { "Attack", 0, 100, 20 }, { "Hold", 0, 100, 40 },
        { "Release", 0, 100, 40 },    { "Range", 0, 80, 60 },
    };
    static const ParamSpec kNone = { "", 0, 0, 0 };
    if (index < 0 || index >= paramCount(type))
        return kNone;
    if (type == kComp)
        return kCompSpec[index];
    if (type == kEq)
        return kEqSpec[index];
    if (type == kMod)
        return kModSpec[index];
    if (type == kFreqShift)
        return kFsSpec[index];
    if (type == kPitchShift)
        return kPitchSpec[index];
    if (type == kRingMod)
        return kRingSpec[index];
    if (type == kGate)
        return kGateSpec[index];
    if (type == kTape)
        return kTapeSpec[index];
    if (type == kSpring)
        return kSpringSpec[index];
    if (type == kGated)
        return kGatedSpec[index];
    if (isRevFx(type))
        return kRevSpec[index];
    return kDirtSpec[index];
}

inline int clampParam(uint8_t type, int index, int value)
{
    const ParamSpec spec = paramSpec(type, index);
    return value < spec.min ? spec.min : (value > spec.max ? spec.max : value);
}

// Parameters that are a choice from a short list (shown as a list in the edit screen) rather than a bar.
inline int listParamCount(uint8_t type, int index)
{
    if (type == kDirt && index == kDirtMode)
        return kDirtModes;
    if (type == kMod && index == kModType)
        return kModTypes;
    if (type == kRingMod && index == kRingWaveform)
        return kRingWaves;
    return 0;
}

inline const char* listParamName(uint8_t type, int index, int value)
{
    static const char* const kDirtNames[kDirtModes] = { "Soft", "Hard", "Saturate", "Asym", "Fold", "Crush" };
    static const char* const kModNames[kModTypes] = { "Chorus", "Phaser", "Flanger" };
    if (value < 0 || value >= listParamCount(type, index))
        return "";
    static const char* const kRingNames[kRingWaves] = { "Sine", "Triangle", "Square" };
    if (type == kRingMod)
        return kRingNames[value];
    return type == kMod ? kModNames[value] : kDirtNames[value];
}

// 0.02 Hz .. 50 Hz, exponential: equal steps are equal ratios, so slow rates keep their resolution.
inline float modRateHz(int v) { return 0.02f * powf(2500.0f, v / 100.0f); }

// Frequency shifter: 0 = off, then 0.5 Hz .. 1 kHz exponential, signed.
inline float fsShiftHz(int v)
{
    if (v == 0)
        return 0.0f;
    const float hz = 0.5f * powf(2000.0f, (float)((v < 0 ? -v : v) - 1) / 99.0f);
    return v < 0 ? -hz : hz;
}
inline float pitchGrainMs(int v) { return 20.0f + 0.4f * v; } // 20..60 ms: the line also holds the alignment search
// Tape echo: 40 .. 400 ms, exponential
inline float tapeTimeMs(int v) { return 40.0f * powf(10.0f, v / 100.0f); }
inline float tapeToneHz(int v) { return 2500.0f * powf(4.0f, v / 50.0f); }
inline float ringFreqHz(int v) { return 5.0f * powf(1000.0f, v / 100.0f); }
inline float gateAttackMs(int v) { return 0.1f * powf(500.0f, v / 100.0f); }
inline float gateHoldMs(int v) { return 1.0f * powf(500.0f, v / 100.0f); }
inline float gateReleaseMs(int v) { return 5.0f * powf(400.0f, v / 100.0f); }

inline float revHoldMs(int v) { return 20.0f * powf(20.0f, v / 100.0f); }
inline float revRt60(uint8_t type, int v)
{
    switch (type)
    {
        case kRoom: return 0.2f * powf(20.0f, v / 100.0f);
        case kHall: return 0.6f * powf(20.0f, v / 100.0f);
        case kPlate: return 0.3f * powf(33.0f, v / 100.0f);
        case kSpring: return 0.4f * powf(15.0f, v / 100.0f);
        default: return 1.8f; // Gated: fixed long tail, the gate shapes it
    }
}

inline float compAttackMs(int v) { return 0.1f * powf(1000.0f, v / 60.0f); }
inline float compReleaseMs(int v) { return 10.0f * powf(100.0f, v / 40.0f); }
inline float eqLowHz(int v) { return 80.0f * powf(10.0f, v / 100.0f); }   //  80 .. 800 Hz, 50 = 253 Hz
inline float eqHighHz(int v) { return 1000.0f * powf(8.0f, v / 100.0f); } // 1 .. 8 kHz, 44 = 2.5 kHz

inline void formatParam(uint8_t type, int index, int value, char* out, int size)
{
    static const char* const kModes[kDirtModes] = { "Soft", "Hard",  "Saturate", "Asym",
                                                    "Fold", "Crush" };
    if (type == kComp)
    {
        switch (index)
        {
            case kCompThreshold: snprintf(out, size, "%d dB", value); return;
            case kCompRatio: snprintf(out, size, "%d:1", value); return;
            case kCompAttack: snprintf(out, size, "%.1f ms", compAttackMs(value)); return;
            case kCompRelease: snprintf(out, size, "%.0f ms", compReleaseMs(value)); return;
            case kCompMakeup: snprintf(out, size, "%d dB", value); return;
            case kCompKnee: snprintf(out, size, "%d dB", value); return;
            default: break;
        }
    }
    else if (type == kEq)
    {
        if (index == kEqLowFreq)
            snprintf(out, size, "%.0f Hz", eqLowHz(value));
        else if (index == kEqHighFreq)
            snprintf(out, size, "%.1f kHz", eqHighHz(value) / 1000.0f);
        else if (value <= kEqKill)
            snprintf(out, size, "Kill");
        else
            snprintf(out, size, "%+d dB", value);
        return;
    }
    else if (type == kFreqShift)
    {
        if (index == kFsShift)
            snprintf(out, size, "%+.1f Hz", fsShiftHz(value));
        else
            snprintf(out, size, "%d%%", value);
        return;
    }
    else if (type == kPitchShift)
    {
        switch (index)
        {
            case kPitchSemis: snprintf(out, size, "%+d st", value); return;
            case kPitchFine: snprintf(out, size, "%+d ct", value); return;
            case kPitchGrain: snprintf(out, size, "%.0f ms", pitchGrainMs(value)); return;
            default: snprintf(out, size, "%d%%", value); return;
        }
    }
    else if (type == kRingMod)
    {
        switch (index)
        {
            case kRingFreq: snprintf(out, size, "%.0f Hz", ringFreqHz(value)); return;
            case kRingWaveform: snprintf(out, size, "%s", listParamName(type, index, value)); return;
            default: snprintf(out, size, "%d%%", value); return;
        }
    }
    else if (type == kTape)
    {
        switch (index)
        {
            case kTapeTime: snprintf(out, size, "%.0f ms", tapeTimeMs(value)); return;
            case kTapeTone: snprintf(out, size, "%.1f kHz", tapeToneHz(value) / 1000.0f); return;
            default: snprintf(out, size, "%d%%", value); return;
        }
    }
    else if (type == kGate)
    {
        switch (index)
        {
            case kGateThreshold: snprintf(out, size, "%d dB", value); return;
            case kGateAttack: snprintf(out, size, "%.1f ms", gateAttackMs(value)); return;
            case kGateHold: snprintf(out, size, "%.0f ms", gateHoldMs(value)); return;
            case kGateRelease: snprintf(out, size, "%.0f ms", gateReleaseMs(value)); return;
            default: snprintf(out, size, "%d dB", value); return;
        }
    }
    else if (isRevFx(type))
    {
        if (index == kRevPreDelay)
            snprintf(out, size, "%d ms", value);
        else if (index == kRevDecay && type == kGated)
            snprintf(out, size, "%.0f ms", revHoldMs(value));
        else if (index == kRevDecay)
            snprintf(out, size, "%.1f s", revRt60(type, value));
        else
            snprintf(out, size, "%d%%", value);
        return;
    }
    else if (type == kMod)
    {
        switch (index)
        {
            case kModType: snprintf(out, size, "%s", listParamName(type, index, value)); return;
            case kModRate: snprintf(out, size, modRateHz(value) < 10.0f ? "%.2f Hz" : "%.1f Hz", modRateHz(value)); return;
            case kModFeedback: snprintf(out, size, "%+d%%", value); return;
            default: snprintf(out, size, "%d%%", value); return;
        }
    }
    else if (type == kDirt)
    {
        if (index == kDirtMode)
        {
            snprintf(out, size, "%s", kModes[clampParam(type, index, value)]);
            return;
        }
        if (index == kDirtLevel)
        {
            snprintf(out, size, "%d dB", value);
            return;
        }
        if (index == kDirtTone)
        {
            snprintf(out, size, "%+d", value);
            return;
        }
    }
    snprintf(out, size, "%d", value);
}

//==================================================================================================
// Coefficients are built outside the audio interrupt from the integer parameters.

struct Biquad
{
    float b0, b1, b2, a1, a2;
};

struct Coeffs
{
    uint8_t type;
    // compressor
    float thresholdDb, kneeStartLin, slope, attack, release, makeup, kneeHalf, knee2;
    // EQ: Linkwitz-Riley crossovers (lp is used twice, as the 4th order low-pass) and their all-pass sums
    Biquad eqLp1, eqAp1, eqLp2, eqAp2;
    float eqGain[3];
    // dirt
    uint8_t mode;
    float drive, bias, level, holdPeriod, quantSteps;
    float tone, toneA, toneK; // Tone -1..1, the pre-filter coefficient and gain of the mode
    RevCoeffs rev;
    FsCoeffs fs;
    PitchCoeffs pitch;
    RingCoeffs ring;
    GateCoeffs gate;
    TapeCoeffs tape;
    // modulation
    float modInc, modDepth, modFb, modMix, modWidth;
    // all
    float mix;
};


inline float dbToLin(float db) { return powf(10.0f, db / 20.0f); }

// RBJ 2nd order Butterworth (Q = 1/sqrt 2) low-pass and all-pass. Two cascaded low-passes make a Linkwitz-Riley
// 4th order low-pass, and that low-pass plus its high-pass is exactly this all-pass.
inline Biquad butterLowpass(float freq, float sampleRate)
{
    const float w = 2.0f * 3.14159265f * freq / sampleRate;
    const float cw = cosf(w);
    const float alpha = sinf(w) * 0.70710678f;
    const float a0 = 1.0f + alpha;
    Biquad q;
    q.b0 = 0.5f * (1.0f - cw) / a0;
    q.b1 = (1.0f - cw) / a0;
    q.b2 = q.b0;
    q.a1 = -2.0f * cw / a0;
    q.a2 = (1.0f - alpha) / a0;
    return q;
}

inline Biquad butterAllpass(float freq, float sampleRate)
{
    const float w = 2.0f * 3.14159265f * freq / sampleRate;
    const float cw = cosf(w);
    const float alpha = sinf(w) * 0.70710678f;
    const float a0 = 1.0f + alpha;
    Biquad q;
    q.b0 = (1.0f - alpha) / a0;
    q.b1 = -2.0f * cw / a0;
    q.b2 = 1.0f;
    q.a1 = q.b1;
    q.a2 = q.b0;
    return q;
}

inline float eqGainLin(int v) { return v <= kEqKill ? 0.0f : dbToLin((float)v); }

inline Coeffs makeCoeffs(uint8_t type, const int* params, float sampleRate)
{
    Coeffs c = {};
    c.type = type;
    c.mix = 1.0f;
    int p[kAllParams] = {};
    for (int i = 0; i < paramCount(type); i++)
        p[i] = clampParam(type, i, params[i]);

    if (type == kComp)
    {
        c.thresholdDb = (float)p[kCompThreshold];
        c.kneeHalf = p[kCompKnee] * 0.5f;
        c.knee2 = 2.0f * (float)p[kCompKnee];
        c.kneeStartLin = dbToLin(c.thresholdDb - c.kneeHalf);
        c.slope = 1.0f - 1.0f / (float)p[kCompRatio];
        c.attack = expf(-1.0f / (compAttackMs(p[kCompAttack]) * 0.001f * sampleRate));
        c.release = expf(-1.0f / (compReleaseMs(p[kCompRelease]) * 0.001f * sampleRate));
        c.makeup = dbToLin((float)p[kCompMakeup]);
        c.mix = p[kCompMix] / 100.0f;
    }
    else if (type == kEq)
    {
        c.eqLp1 = butterLowpass(eqLowHz(p[kEqLowFreq]), sampleRate);
        c.eqAp1 = butterAllpass(eqLowHz(p[kEqLowFreq]), sampleRate);
        c.eqLp2 = butterLowpass(eqHighHz(p[kEqHighFreq]), sampleRate);
        c.eqAp2 = butterAllpass(eqHighHz(p[kEqHighFreq]), sampleRate);
        c.eqGain[0] = eqGainLin(p[kEqLow]);
        c.eqGain[1] = eqGainLin(p[kEqMid]);
        c.eqGain[2] = eqGainLin(p[kEqHigh]);
    }
    else if (type == kDirt)
    {
        c.mode = (uint8_t)p[kDirtMode];
        c.drive = dbToLin(p[kDirtDrive] * 0.36f); // 0..36 dB
        // Tone gives each mode its own second voice (see processDirt)
        const float t = p[kDirtTone] / 50.0f;
        c.tone = t;
        c.bias = (c.mode == kDirtAsym || c.mode == kDirtFold) ? t * 0.8f : 0.0f;
        c.level = dbToLin((float)p[kDirtLevel]);
        c.holdPeriod = exp2f(5.0f * fxAbs(t));                            // Crush: 1..32 samples, either direction
        float pivotHz = 800.0f;
        c.toneK = 0.0f;
        if (c.mode == kDirtSoft)
            c.toneK = t > 0.0f ? 1.5f * t : 0.9f * t;                     // dark .. bright
        else if (c.mode == kDirtHard)
        {
            pivotHz = 300.0f;
            c.toneK = -t;                                                 // fat (bass added) .. tight (bass cut)
        }
        c.toneA = 1.0f - expf(-6.2831853f * pivotHz / sampleRate);
        c.quantSteps = powf(2.0f, 15.0f - p[kDirtDrive] * 0.13f);         // 16 bits .. 3 bits
        c.mix = p[kDirtMix] / 100.0f;
    }
    else if (isRevFx(type))
    {
        c.rev.algo = type == kPlate    ? kRevPlate
                     : type == kSpring ? kRevSpring
                     : type == kRoom   ? kRevRoom
                     : type == kHall   ? kRevHall
                                       : kRevGated;
        c.rev.size = p[kRevSize] / 100.0f;
        c.rev.rt60 = revRt60(type, p[kRevDecay]);
        c.rev.damp = p[kRevDamp] / 100.0f * 0.92f;
        c.rev.pre = p[kRevPreDelay] * 0.001f * sampleRate;
        c.rev.width = p[kRevWidth] / 100.0f;
        c.rev.hold = revHoldMs(p[kRevDecay]) * 0.001f * sampleRate;
    }
    else if (type == kFreqShift)
    {
        const float spread = p[kFsSpread] / 100.0f;
        c.fs.hz[0] = fsShiftHz(p[kFsShift]);
        c.fs.hz[1] = c.fs.hz[0] * (1.0f - 2.0f * spread); // 100 % spread: right shifts the other way
        c.fs.fb = p[kFsFeedback] / 100.0f;
        c.fs.mix = p[kFsMix] / 100.0f;
    }
    else if (type == kPitchShift)
    {
        c.pitch.ratio = powf(2.0f, (p[kPitchSemis] + p[kPitchFine] / 100.0f) / 12.0f);
        c.pitch.window = pitchGrainMs(p[kPitchGrain]) * 0.001f * sampleRate;
        c.pitch.mix = p[kPitchMix] / 100.0f;
    }
    else if (type == kRingMod)
    {
        c.ring.inc = ringFreqHz(p[kRingFreq]) / sampleRate;
        c.ring.wave = (uint8_t)p[kRingWaveform];
        c.ring.mix = p[kRingMix] / 100.0f;
        c.ring.width = p[kRingWidth] / 100.0f;
    }
    else if (type == kTape)
    {
        c.tape.time = tapeTimeMs(p[kTapeTime]) * 0.001f * sampleRate;
        if (c.tape.time > (float)kTapeMaxSamples)
            c.tape.time = (float)kTapeMaxSamples;
        c.tape.fb = p[kTapeFeedback] / 100.0f * 0.95f;
        c.tape.lpA = 1.0f - expf(-6.2831853f * tapeToneHz(p[kTapeTone]) / sampleRate);
        c.tape.satK = p[kTapeDrive] / 100.0f * 2.0f;
        c.tape.wowDepth = p[kTapeWow] / 100.0f * 0.003f * sampleRate;   // up to +-3 ms of wow
        c.tape.flutDepth = p[kTapeWow] / 100.0f * 0.0003f * sampleRate; // and +-0.3 ms of flutter
        c.tape.width = p[kTapeWidth] / 100.0f;
    }
    else if (type == kGate)
    {
        c.gate.threshold = dbToLin((float)p[kGateThreshold]);
        c.gate.attack = 1.0f - expf(-1.0f / (gateAttackMs(p[kGateAttack]) * 0.001f * sampleRate));
        c.gate.release = 1.0f - expf(-1.0f / (gateReleaseMs(p[kGateRelease]) * 0.001f * sampleRate));
        c.gate.hold = gateHoldMs(p[kGateHold]) * 0.001f * sampleRate;
        c.gate.floor = dbToLin(-(float)p[kGateRange]);
    }
    else if (type == kMod)
    {
        c.mode = (uint8_t)p[kModType];
        c.modInc = modRateHz(p[kModRate]) / sampleRate;
        c.modDepth = p[kModDepth] / 100.0f;
        c.modFb = p[kModFeedback] / 100.0f;
        c.modMix = p[kModMix] / 100.0f;
        c.modWidth = p[kModWidth] / 100.0f;
    }
    return c;
}

//==================================================================================================
// Processing state, one per slot.

static constexpr int kModLine = 2048; // 46 ms at 44.1 kHz, a power of two
static constexpr int kModMask = kModLine - 1;
static constexpr int kModMemFloats = 2 * kModLine;
static constexpr int kModStages = 6;

struct State
{
    float env;
    float z[2][7][2]; // [channel][filter][delay]
    float eqGain[3];  // gains the EQ is currently at (ramped to the new ones over a block)
    bool eqInit;
    float prevIn[2], prevF[2];
    float dcIn[2], dcOut[2];
    float held[2], phase[2];
    float toneLp[2], toneEnv[2]; // Dirt Tone: pre-filter state, and the Saturate sag follower
    // modulation: delay lines live in memory the rack hands out (2 x kModLine floats per slot)
    float* mem;
    int memFloats;
    RevState rv;
    FsState fs;
    PitchState pitch;
    RingState ring;
    GateState gate;
    TapeState tape;
    int writePos;
    float lfo;
    float apz[2][kModStages];
    float fbz[2];
    float smooth[3]; // depth, feedback, mix, slewed so edits do not click
    float phA0[2], phA1[2]; // phaser allpass coefficient: this control point and the next
    bool phInit;
    bool needClear;
};

// Like makesStereo(type), but a send only needs the second channel when the settings really give the two sides
// different results (Frequency Shifter Spread, Ring Mod Width); otherwise one channel is processed and used for both.
inline bool makesStereo(const Coeffs& c)
{
    if (c.type == kFreqShift)
        return c.fs.hz[0] != c.fs.hz[1];
    if (c.type == kRingMod)
        return c.ring.width != 0.0f;
    return makesStereo(c.type);
}

inline void resetState(State& s)
{
    float* const mem = s.mem;
    const int memFloats = s.memFloats;
    s = State {};
    s.mem = mem;
    s.memFloats = memFloats;
    s.needClear = true;
    s.phase[0] = s.phase[1] = 1.0e9f; // take the first sample immediately
}

inline float fastLog2(float x)
{
    union
    {
        float f;
        uint32_t i;
    } v = { x };
    const int e = (int)((v.i >> 23) & 255) - 127;
    v.i = (v.i & 0x007FFFFF) | 0x3F800000;
    const float m = v.f;
    return e + (-2.153620718f + (3.047884161f + (-1.051875031f + 0.1581370969f * m) * m) * m);
}

inline float fastPow2(float x)
{
    if (x < -126.0f)
        return 0.0f;
    int i = (int)x;
    if (x < 0.0f && (float)i != x)
        i -= 1;
    const float f = x - (float)i;
    union
    {
        uint32_t u;
        float f;
    } v = { (uint32_t)(i + 127) << 23 };
    return v.f * (1.0f + f * (0.6958f + f * (0.2251f + f * 0.0791f)));
}

static FXBUS_FAST void processComp(State& s, const Coeffs& c, float* l, float* r, int n)
{
    float env = s.env;
    const float dbPerLog2 = 6.0205999f;
    for (int i = 0; i < n; i++)
    {
        float peak = fxAbs(l[i]);
        if (r)
        {
            const float other = fxAbs(r[i]);
            if (other > peak)
                peak = other;
        }
        const float coef = peak > env ? c.attack : c.release;
        env = peak + coef * (env - peak);

        float gain = c.makeup;
        if (env > c.kneeStartLin)
        {
            const float over = fastLog2(env) * dbPerLog2 - c.thresholdDb;
            float reduction;
            if (over >= c.kneeHalf)
                reduction = c.slope * over;
            else
            {
                const float k = over + c.kneeHalf; // only reached with a knee wider than 0
                reduction = k > 0.0f ? c.slope * k * k / c.knee2 : 0.0f;
            }
            gain *= fastPow2(-reduction / dbPerLog2);
        }
        const float total = 1.0f + c.mix * (gain - 1.0f);
        l[i] *= total;
        if (r)
            r[i] *= total;
    }
    s.env = env < 1.0e-9f ? 0.0f : env;
}

// Transposed direct form II step.
inline float biquadStep(const Biquad& q, float* z, float in)
{
    const float out = q.b0 * in + z[0];
    z[0] = q.b1 * in - q.a1 * out + z[1];
    z[1] = q.b2 * in - q.a2 * out;
    return out;
}

// DJ style three band EQ. Low = LR4 low-pass at the first crossover; the rest (all-pass minus low) is split again
// at the second crossover into Mid (LR4 low-pass) and High (all-pass minus mid). The low band goes through the
// second all-pass so the three bands stay in phase. At unity gains the bands add up to a flat all-pass, and a
// band at "Kill" is removed at 24 dB per octave with no leakage from the other bands.
static FXBUS_FAST void processEq(State& s, const Coeffs& c, float* l, float* r, int n)
{
    float* const io[2] = { l, r };
    if (!s.eqInit)
    {
        for (int b = 0; b < 3; b++)
            s.eqGain[b] = c.eqGain[b];
        s.eqInit = true;
    }
    float step[3];
    for (int b = 0; b < 3; b++)
        step[b] = (c.eqGain[b] - s.eqGain[b]) / (float)n;
    for (int ch = 0; ch < 2; ch++)
    {
        float* const x = io[ch];
        if (!x)
            continue;
        float (*z)[2] = s.z[ch];
        float g0 = s.eqGain[0], g1 = s.eqGain[1], g2 = s.eqGain[2];
        for (int i = 0; i < n; i++)
        {
            const float in = x[i];
            const float low = biquadStep(c.eqLp1, z[1], biquadStep(c.eqLp1, z[0], in));
            const float rest = biquadStep(c.eqAp1, z[2], in) - low;
            const float mid = biquadStep(c.eqLp2, z[4], biquadStep(c.eqLp2, z[3], rest));
            const float high = biquadStep(c.eqAp2, z[5], rest) - mid;
            const float lowAligned = biquadStep(c.eqAp2, z[6], low);
            g0 += step[0];
            g1 += step[1];
            g2 += step[2];
            x[i] = g0 * lowAligned + g1 * mid + g2 * high;
        }
        for (int f = 0; f < 7; f++)
        {
            z[f][0] = fxAbs(z[f][0]) < 1.0e-12f ? 0.0f : z[f][0];
            z[f][1] = fxAbs(z[f][1]) < 1.0e-12f ? 0.0f : z[f][1];
        }
    }
    for (int b = 0; b < 3; b++)
        s.eqGain[b] = c.eqGain[b];
}

// Shapers and their antiderivatives, used for first order antiderivative anti-aliasing (ADAA).
inline float shape(uint8_t mode, float u)
{
    switch (mode)
    {
        case kDirtSoft: return u >= 1.0f ? 1.0f : (u <= -1.0f ? -1.0f : 1.5f * u - 0.5f * u * u * u);
        case kDirtHard: return u >= 1.0f ? 1.0f : (u <= -1.0f ? -1.0f : u);
        case kDirtFold:
        {
            float t = (u + 1.0f) * 0.25f;
            t -= floorf(t);
            return 1.0f - 4.0f * fxAbs(t - 0.5f);
        }
        default: return u / fxSqrt(1.0f + u * u); // Saturate and Asym
    }
}

inline float shapeIntegral(uint8_t mode, float u)
{
    const float a = fxAbs(u);
    switch (mode)
    {
        case kDirtSoft: return a >= 1.0f ? a - 0.375f : 0.75f * u * u - 0.125f * u * u * u * u;
        case kDirtHard: return a >= 1.0f ? a - 0.5f : 0.5f * u * u;
        default: return fxSqrt(1.0f + u * u);
    }
}

// Tone is a second, mode specific control, so each mode keeps its own voice:
//   Soft      tilt before the shaper: dark and round (-) to bright and edgy (+)
//   Hard      bass before the clipper: fat, loose lows (-) to tight, bass-cut clipping (+)
//   Saturate  (+) sag: loud input pulls the drive down like a tired valve stage; (-) starve: a dead zone around zero
//             that adds gritty crossover distortion to quiet signal
//   Asym      bias: the asymmetry (even harmonics), DC removed
//   Fold      symmetry: shifts the fold pattern, DC removed
//   Crush     sample rate reduction, the more of it the further Tone is from the centre in either direction
static FXBUS_FAST void processDirt(State& s, const Coeffs& c, int ch, float* x, int n)
{
    if (c.mode == kDirtCrush)
    {
        const float inv = 1.0f / c.quantSteps;
        float phase = s.phase[ch], held = s.held[ch];
        for (int i = 0; i < n; i++)
        {
            phase += 1.0f;
            if (phase >= c.holdPeriod)
            {
                phase = phase >= 2.0f * c.holdPeriod ? 0.0f : phase - c.holdPeriod;
                held = x[i];
            }
            const float y = floorf(held * c.quantSteps + 0.5f) * inv * c.level;
            x[i] += c.mix * (y - x[i]);
        }
        s.phase[ch] = phase;
        s.held[ch] = held;
        return;
    }

    const bool adaa = c.mode != kDirtFold;
    const bool dcBlock = c.mode == kDirtAsym || c.mode == kDirtFold;
    const float offset = dcBlock ? shape(c.mode, c.bias) : 0.0f;
    const bool tilt = (c.mode == kDirtSoft || c.mode == kDirtHard) && c.toneK != 0.0f;
    const float sag = c.mode == kDirtSaturate && c.tone > 0.0f ? 2.0f * c.tone : 0.0f;
    const float dead = c.mode == kDirtSaturate && c.tone < 0.0f ? -0.5f * c.tone : 0.0f;
    float lp = s.toneLp[ch], env = s.toneEnv[ch];
    float prevU = s.prevIn[ch];
    float prevF = adaa ? shapeIntegral(c.mode, prevU) : 0.0f;
    for (int i = 0; i < n; i++)
    {
        float in = x[i];
        if (tilt)
        {
            lp += c.toneA * (in - lp);
            in = c.mode == kDirtSoft ? in + c.toneK * (in - lp) : in + c.toneK * lp;
        }
        float u = in * c.drive + c.bias;
        if (sag > 0.0f)
        {
            env += 0.003f * (fxAbs(u) - env);
            u /= 1.0f + sag * env;
        }
        else if (dead > 0.0f)
        {
            const float a = fxAbs(u);
            u *= a / (a + dead);
        }
        float y;
        if (adaa)
        {
            const float f = shapeIntegral(c.mode, u);
            const float du = u - prevU;
            y = fxAbs(du) > 0.001f ? (f - prevF) / du : shape(c.mode, 0.5f * (u + prevU));
            prevF = f;
        }
        else
            y = shape(c.mode, u);
        prevU = u;
        if (dcBlock)
        {
            // remove the DC offset the bias creates
            const float raw = y - offset;
            y = raw - s.dcIn[ch] + 0.995f * s.dcOut[ch];
            s.dcIn[ch] = raw;
            s.dcOut[ch] = fxAbs(y) < 1.0e-9f ? 0.0f : y;
        }
        x[i] += c.mix * (y * c.level - x[i]);
    }
    s.prevIn[ch] = prevU;
    s.toneLp[ch] = fxAbs(lp) < 1.0e-12f ? 0.0f : lp;
    s.toneEnv[ch] = env < 1.0e-9f ? 0.0f : env;
}

static constexpr int kPhaserStep = 8; // control rate of the phaser allpass coefficient, in samples (power of two)

inline float phaserCoef(float m, float depth, float sampleRate)
{
    const float octaves = 0.5f + 2.5f * depth;
    const float k = tanf(3.14159265f * 400.0f * exp2f(m * octaves) / sampleRate);
    return (k - 1.0f) / (k + 1.0f);
}

static FXBUS_FAST void processMod(State& s, const Coeffs& c, float* l, float* r, int n, float sampleRate)
{
    if (s.mem == nullptr)
        return;
    if (s.needClear)
    {
        for (int i = 0; i < kModMemFloats; i++)
            s.mem[i] = 0.0f;
        s.needClear = false;
        s.smooth[0] = c.modDepth;
        s.smooth[1] = c.modFb;
        s.smooth[2] = c.modMix;
    }
    float* const line[2] = { s.mem, s.mem + kModLine };
    float* const io[2] = { l, r };
    const int channels = r ? 2 : 1;
    // Chorus feedback reaches 90% (it was 60%); its wet compensation and feedback limiter are chorus only
    const float fbScale = c.mode == kModFlanger ? 0.95f : 0.9f; // Phaser 0.9, Chorus 0.9
    const bool chorus = c.mode == kModChorus;
    int w = s.writePos;
    float lfo = s.lfo;

    // The depth/feedback/mix slew runs once per 8 samples (the same time constant as 0.002 per sample).
    float depth = s.smooth[0], fb = s.smooth[1] * fbScale, mix = s.smooth[2];
    float depthSamples = 0.0f, wetGain = 1.0f;
    for (int i = 0; i < n; i++)
    {
        if ((i & 7) == 0)
        {
            s.smooth[0] += (c.modDepth - s.smooth[0]) * 0.0159f;
            s.smooth[1] += (c.modFb - s.smooth[1]) * 0.0159f;
            s.smooth[2] += (c.modMix - s.smooth[2]) * 0.0159f;
            depth = s.smooth[0];
            fb = s.smooth[1] * fbScale;
            mix = s.smooth[2];
            depthSamples = depth * 0.007f * sampleRate;
            wetGain = 1.0f - (chorus ? 0.70f : 0.6f) * fxAbs(fb);
        }
        lfo += c.modInc;
        if (lfo >= 1.0f)
            lfo -= 1.0f;

        for (int ch = 0; ch < channels; ch++)
        {
            float phase = lfo + (ch ? 0.25f * c.modWidth : 0.0f);
            if (phase >= 1.0f)
                phase -= 1.0f;
            const float m = lfoSine(phase);
            const float in = io[ch][i];
            float wet;

            if (c.mode == kModPhaser)
            {
                // The allpass coefficient needs a tanf and an exp2f. It follows a slow LFO, so it is worked out for the
                // point kPhaserStep samples ahead once per kPhaserStep samples and ramped towards it.
                if ((i & (kPhaserStep - 1)) == 0)
                {
                    s.phA0[ch] = s.phInit ? s.phA1[ch] : phaserCoef(m, depth, sampleRate);
                    float ahead = phase + (float)kPhaserStep * c.modInc;
                    if (ahead >= 1.0f)
                        ahead -= 1.0f;
                    s.phA1[ch] = phaserCoef(lfoSine(ahead), depth, sampleRate);
                }
                const float a = s.phA0[ch] + (s.phA1[ch] - s.phA0[ch]) * (float)(i & (kPhaserStep - 1)) * (1.0f / kPhaserStep);
                float v = in + fb * s.fbz[ch];
                for (int st = 0; st < kModStages; st++)
                {
                    const float y = a * v + s.apz[ch][st];
                    s.apz[ch][st] = v - a * y;
                    v = y;
                }
                s.fbz[ch] = fxAbs(v) < 1.0e-15f ? 0.0f : v;
                wet = v;
            }
            else
            {
                float delay;
                if (c.mode == kModChorus)
                    delay = 0.012f * sampleRate + m * depthSamples;
                else
                    delay = 0.0008f * sampleRate + (0.5f + 0.5f * m) * depthSamples;
                const float pos = (float)(w + 2 * kModLine) - delay;
                const int ip = (int)pos;
                const float frac = pos - (float)ip;
                const float a = line[ch][ip & kModMask];
                const float b = line[ch][(ip + 1) & kModMask];
                const float tap = a + (b - a) * frac;
                float fbTerm = fb * tap;
                if (chorus) // saturating feedback: identical for small signals, keeps a loud resonance from running away
                    fbTerm /= 1.0f + 0.25f * fxAbs(fbTerm);
                float write = in + fbTerm;
                write = write > 4.0f ? 4.0f : (write < -4.0f ? -4.0f : write);
                line[ch][w] = fxAbs(write) < 1.0e-15f ? 0.0f : write;
                // a high feedback comb rings loudly: bring the wet level down with it
                wet = tap * wetGain;
            }
            io[ch][i] = in + mix * (wet - in);
        }
        if ((i & (kPhaserStep - 1)) == 0)
            s.phInit = true;
        w = (w + 1) & kModMask;
    }
    s.writePos = w;
    s.lfo = lfo;
}

// Processes l (and r when not null) in place.
static FXBUS_FAST void process(State& s, const Coeffs& c, float* l, float* r, int n)
{
    if (c.type == kComp)
        processComp(s, c, l, r, n);
    else if (c.type == kEq)
        processEq(s, c, l, r, n);
    else if (c.type == kMod)
        processMod(s, c, l, r, n, 44100.0f);
    else if (c.type == kFreqShift)
        fsProcess(s.fs, c.fs, l, r, n);
    else if (c.type == kPitchShift)
        pitchProcess(s.pitch, s.mem, s.memFloats, c.pitch, l, r, n);
    else if (c.type == kRingMod)
        ringProcess(s.ring, c.ring, l, r, n);
    else if (c.type == kGate)
        gateProcess(s.gate, c.gate, l, r, n);
    else if (c.type == kTape)
        tapeProcess(s.tape, s.mem, s.memFloats, c.tape, l, r, n);
    else if (isRevFx(c.type))
    {
        if (s.needClear)
            s.needClear = false; // the reverb lays out and clears its memory itself
        revProcess(s.rv, s.mem, s.memFloats, c.rev, l, r, n);
    }
    else if (c.type == kDirt)
    {
        processDirt(s, c, 0, l, n);
        if (r)
            processDirt(s, c, 1, r, n);
    }
}

} // namespace fxbus

#endif
