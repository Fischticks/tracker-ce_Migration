#include "ModuleRegistry.h"
#include <cmath>

#ifdef MODULAR_INSTRUMENT

namespace modular::model
{

namespace
{

// TEST descriptors only. Keys are semantic and stable; they are not positions.
constexpr PortDescriptor kSourcePorts[] = { { 1, PortDirection::kOutput } };
constexpr ValueDescriptor kSourceValues[] = { { 1, ValueKind::kParameter, 1.0f } };

constexpr PortDescriptor kGainPorts[] = { { 1, PortDirection::kInput },
                                          { 2, PortDirection::kOutput } };
constexpr const char* kGainChoices[] = { "A", "B" };
constexpr ValueDescriptor kGainValues[] = {
    { 1, ValueKind::kParameter, 1.0f },
    { 2, ValueKind::kOption, 0.0f, 0.0f, 1.0f, 1.0f, kGainChoices, 2, "" } };

constexpr PortDescriptor kSinkPorts[] = { { 1, PortDirection::kInput } };

constexpr PortDescriptor kWidePorts[] = { { 1, PortDirection::kInput },
                                          { 2, PortDirection::kOutput },
                                          { 3, PortDirection::kInput },
                                          { 4, PortDirection::kOutput } };
constexpr BlockDescriptor kWideBlocks[] = { { "In 1", BlockRole::kInput, 1 },
                                            { "Out 1", BlockRole::kOutput, 2 },
                                            { "In 2", BlockRole::kInput, 3 },
                                            { "Out 2", BlockRole::kOutput, 4 } };

constexpr BlockDescriptor kSourceBlocks[] = { { "Out", BlockRole::kOutput, 1 } };
constexpr BlockDescriptor kGainBlocks[] = { { "In", BlockRole::kInput, 1 },
                                            { "Out", BlockRole::kOutput, 2 } };
constexpr BlockDescriptor kSinkBlocks[] = { { "In", BlockRole::kInput, 1 } };

// ---------------------------------------------------------------------------------------------
// Real catalog: ZOIA-style modules. Block order, block count, parameters and connection points
// follow the ZOIA module index (empresseffects.com/ZOIA-module-index); see the Stage 5 report for
// the module-by-module comparison, the chosen option configuration and the deviations. Options
// are not blocks (as on the ZOIA) and are edited in the parameter list. Parameter blocks accept
// connections through their cvPort. Keys are semantic and stable.
// Port keys: plain inputs 10.., outputs 20.., parameter CV ports 100 + value key.
// ---------------------------------------------------------------------------------------------
constexpr const char* kWaveChoices[] = { "Square", "Tri", "Saw", "Sine" };
constexpr const char* kLfoWaveChoices[] = { "Square", "Sine", "Tri", "Saw", "Ramp", "Random" };
constexpr const char* kRangeChoices[] = { "0 to 1", "-1 to 1" };

constexpr ValueLaw kLin = ValueLaw::kLinear;
constexpr ValueLaw kExp = ValueLaw::kExp;

// Audio Output: pedal output L, R, gain.
constexpr PortDescriptor kOutputPorts[] = { { 10, PortDirection::kInput },
                                            { 11, PortDirection::kInput },
                                            { 101, PortDirection::kInput } };
constexpr ValueDescriptor kOutputValues[] = {
    { 1, ValueKind::kParameter, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin } };
constexpr BlockDescriptor kOutputBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                              { "In R", BlockRole::kInput, 11 },
                                              { "Gain", BlockRole::kParameter, 1, 101 } };

// Oscillator: frequency, FM input, duty cycle, audio out. Option: waveform.
constexpr PortDescriptor kOscPorts[] = { { 101, PortDirection::kInput },
                                         { 10, PortDirection::kInput },
                                         { 102, PortDirection::kInput },
                                         { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kOscValues[] = {
    { 1, ValueKind::kParameter, 440.0f, 0.1f, 12000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 2, ValueKind::kParameter, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, ValueKind::kOption, 3.0f, 0.0f, 3.0f, 1.0f, kWaveChoices, 4, "", kLin, "Wave" },
};
constexpr BlockDescriptor kOscBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "FM In", BlockRole::kInput, 10 },
                                           { "Duty", BlockRole::kParameter, 2, 102 },
                                           { "Out", BlockRole::kOutput, 20 } };

// LFO: frequency, output. Options: waveform, output range.
constexpr PortDescriptor kLfoPorts[] = { { 101, PortDirection::kInput },
                                         { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kLfoValues[] = {
    { 1, ValueKind::kParameter, 1.0f, 0.01f, 100.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, ValueKind::kOption, 1.0f, 0.0f, 5.0f, 1.0f, kLfoWaveChoices, 6, "", kLin, "Wave" },
    { 3, ValueKind::kOption, 1.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
};
constexpr BlockDescriptor kLfoBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "Out", BlockRole::kOutput, 20 } };

// SV Filter: audio in, frequency, resonance, lowpass / highpass / bandpass out.
constexpr PortDescriptor kSvfPorts[] = { { 10, PortDirection::kInput },
                                         { 101, PortDirection::kInput },
                                         { 102, PortDirection::kInput },
                                         { 20, PortDirection::kOutput },
                                         { 21, PortDirection::kOutput },
                                         { 22, PortDirection::kOutput } };
constexpr ValueDescriptor kSvfValues[] = {
    { 1, ValueKind::kParameter, 2000.0f, 20.0f, 20000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 2, ValueKind::kParameter, 20.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
};
constexpr BlockDescriptor kSvfBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "Reso", BlockRole::kParameter, 2, 102 },
                                           { "LP", BlockRole::kOutput, 20 },
                                           { "HP", BlockRole::kOutput, 21 },
                                           { "BP", BlockRole::kOutput, 22 } };

// VCA: audio in, level control, audio out.
constexpr PortDescriptor kVcaPorts[] = { { 10, PortDirection::kInput },
                                         { 101, PortDirection::kInput },
                                         { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kVcaValues[] = {
    { 1, ValueKind::kParameter, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin } };
constexpr BlockDescriptor kVcaBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Level", BlockRole::kParameter, 1, 101 },
                                           { "Out", BlockRole::kOutput, 20 } };

// ADSR: CV input (gate), attack, decay, sustain, release, CV output.
constexpr PortDescriptor kAdsrPorts[] = { { 10, PortDirection::kInput },
                                          { 101, PortDirection::kInput },
                                          { 102, PortDirection::kInput },
                                          { 103, PortDirection::kInput },
                                          { 104, PortDirection::kInput },
                                          { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kAdsrValues[] = {
    { 1, ValueKind::kParameter, 10.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, ValueKind::kParameter, 200.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 3, ValueKind::kParameter, 70.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, ValueKind::kParameter, 300.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
};
constexpr BlockDescriptor kAdsrBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Attack", BlockRole::kParameter, 1, 101 },
                                            { "Decay", BlockRole::kParameter, 2, 102 },
                                            { "Sustain", BlockRole::kParameter, 3, 103 },
                                            { "Release", BlockRole::kParameter, 4, 104 },
                                            { "Out", BlockRole::kOutput, 20 } };

// Noise: audio out.
constexpr PortDescriptor kNoisePorts[] = { { 20, PortDirection::kOutput } };
constexpr BlockDescriptor kNoiseBlocks[] = { { "Out", BlockRole::kOutput, 20 } };

// Envelope Follower: audio in, rise time, fall time, CV output.
constexpr PortDescriptor kEnvPorts[] = { { 10, PortDirection::kInput },
                                         { 101, PortDirection::kInput },
                                         { 102, PortDirection::kInput },
                                         { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kEnvValues[] = {
    { 1, ValueKind::kParameter, 0.01f, 0.001f, 1.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, ValueKind::kParameter, 0.1f, 0.001f, 2.0f, 0.001f, nullptr, 0, "s", kExp },
};
constexpr BlockDescriptor kEnvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Rise", BlockRole::kParameter, 1, 101 },
                                           { "Fall", BlockRole::kParameter, 2, 102 },
                                           { "Out", BlockRole::kOutput, 20 } };

// Value: value (a CV input parameter), CV output. Option: output range.
constexpr PortDescriptor kValuePorts[] = { { 101, PortDirection::kInput },
                                           { 20, PortDirection::kOutput } };
constexpr ValueDescriptor kValueValues[] = {
    { 1, ValueKind::kParameter, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, ValueKind::kOption, 0.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
};
constexpr BlockDescriptor kValueBlocks[] = { { "Value", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// CV Invert: CV input, CV output.
constexpr PortDescriptor kInvPorts[] = { { 10, PortDirection::kInput },
                                         { 20, PortDirection::kOutput } };
constexpr BlockDescriptor kInvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Out", BlockRole::kOutput, 20 } };

constexpr uint16_t kTypeOutput = 0x10, kTypeOsc = 0x11, kTypeLfo = 0x12, kTypeSvf = 0x13,
                   kTypeVca = 0x14, kTypeAdsr = 0x15, kTypeNoise = 0x16, kTypeEnv = 0x17,
                   kTypeValue = 0x18, kTypeInvert = 0x19;

// Real types first, then the test descriptors. The UI catalog is the leading run of real types.
constexpr ModuleTypeDescriptor kTypes[] = {
    { kTypeOutput, 1, "Output", 3, 3, kOutputPorts, 1, kOutputValues, kOutputBlocks },
    { kTypeOsc, 1, "Osc", 4, 4, kOscPorts, 3, kOscValues, kOscBlocks },
    { kTypeLfo, 1, "LFO", 2, 2, kLfoPorts, 3, kLfoValues, kLfoBlocks },
    { kTypeSvf, 1, "SV Filter", 6, 6, kSvfPorts, 2, kSvfValues, kSvfBlocks },
    { kTypeVca, 1, "VCA", 3, 3, kVcaPorts, 1, kVcaValues, kVcaBlocks },
    { kTypeAdsr, 1, "ADSR", 6, 6, kAdsrPorts, 4, kAdsrValues, kAdsrBlocks },
    { kTypeNoise, 1, "Noise", 1, 1, kNoisePorts, 0, nullptr, kNoiseBlocks },
    { kTypeEnv, 1, "Env Fol", 4, 4, kEnvPorts, 2, kEnvValues, kEnvBlocks },
    { kTypeValue, 1, "Value", 2, 2, kValuePorts, 2, kValueValues, kValueBlocks },
    { kTypeInvert, 1, "CV Inv", 2, 2, kInvPorts, 0, nullptr, kInvBlocks },
    { kTestTypeSource, 1, "test.source", 1, 1, kSourcePorts, 1, kSourceValues, kSourceBlocks },
    { kTestTypeGain, 1, "test.gain", 2, 2, kGainPorts, 2, kGainValues, kGainBlocks },
    { kTestTypeSink, 1, "test.sink", 1, 1, kSinkPorts, 0, nullptr, kSinkBlocks },
    { kTestTypeWide, 1, "test.wide", 4, 4, kWidePorts, 0, nullptr, kWideBlocks },
};

} // namespace

uint8_t catalogCount()
{
    uint8_t n = 0;
    while (n < moduleTypeCount() && !isTestType(kTypes[n].typeId))
    {
        ++n;
    }
    return n;
}

const ModuleTypeDescriptor* catalogAt(uint8_t index)
{
    return (index < catalogCount()) ? &kTypes[index] : nullptr;
}

int findBlockForPort(const ModuleTypeDescriptor& type, PortKey port)
{
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (blockPort(type.blocks[i]) == port && port != 0)
        {
            return i;
        }
    }
    return -1;
}

int findBlockForValue(const ModuleTypeDescriptor& type, ValueKey value)
{
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (type.blocks[i].role == BlockRole::kParameter && type.blocks[i].key == value)
        {
            return i;
        }
    }
    return -1;
}

bool validateRegistry()
{
    for (const ModuleTypeDescriptor& t : kTypes)
    {
        if (t.blocks == nullptr || t.blockCount == 0)
        {
            return false;
        }
        for (uint8_t i = 0; i < t.blockCount; ++i)
        {
            const BlockDescriptor& b = t.blocks[i];
            if (b.label == nullptr)
            {
                return false;
            }
            if (b.role == BlockRole::kParameter)
            {
                const ValueDescriptor* v = findValue(t, b.key);
                if (v == nullptr || v->kind != ValueKind::kParameter ||
                    findBlockForValue(t, b.key) != i)
                {
                    return false;
                }
                if (b.cvPort != 0)
                {
                    const PortDescriptor* p = findPort(t, b.cvPort);
                    if (p == nullptr || p->direction != PortDirection::kInput ||
                        findBlockForPort(t, b.cvPort) != i)
                    {
                        return false;
                    }
                }
            }
            else
            {
                if (b.cvPort != 0)
                {
                    return false;
                }
                const PortDescriptor* p = findPort(t, b.key);
                PortDirection want =
                  (b.role == BlockRole::kInput) ? PortDirection::kInput : PortDirection::kOutput;
                if (p == nullptr || p->direction != want || findBlockForPort(t, b.key) != i)
                {
                    return false;
                }
            }
        }
        for (uint8_t i = 0; i < t.portCount; ++i)
        {
            if (findBlockForPort(t, t.ports[i].key) < 0)
            {
                return false;
            }
        }
        for (uint8_t i = 0; i < t.valueCount; ++i)
        {
            const ValueDescriptor& v = t.values[i];
            if (v.kind == ValueKind::kOption && (v.choices == nullptr || v.choiceCount == 0))
            {
                return false;
            }
            if (!(v.minValue <= v.defaultValue && v.defaultValue <= v.maxValue))
            {
                return false;
            }
            if (v.law == ValueLaw::kExp && !(v.minValue > 0.0f))
            {
                return false;
            }
            // Parameters are blocks; options are not.
            if (!isTestType(t.typeId) &&
                (findBlockForValue(t, v.key) >= 0) != (v.kind == ValueKind::kParameter))
            {
                return false;
            }
        }
    }
    return true;
}

uint8_t moduleTypeCount()
{
    return static_cast<uint8_t>(sizeof(kTypes) / sizeof(kTypes[0]));
}

const ModuleTypeDescriptor* moduleTypeAt(uint8_t index)
{
    return (index < moduleTypeCount()) ? &kTypes[index] : nullptr;
}

const ModuleTypeDescriptor* findModuleType(ModuleTypeRef ref)
{
    for (const ModuleTypeDescriptor& t : kTypes)
    {
        if (t.typeId == ref.typeId)
        {
            return (t.typeVersion == ref.typeVersion) ? &t : nullptr;
        }
    }
    return nullptr;
}

const PortDescriptor* findPort(const ModuleTypeDescriptor& type, PortKey key)
{
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (type.ports[i].key == key)
        {
            return &type.ports[i];
        }
    }
    return nullptr;
}

int portOrdinal(const ModuleTypeDescriptor& type, PortKey port)
{
    const PortDescriptor* p = findPort(type, port);
    if (p == nullptr)
    {
        return -1;
    }
    int n = 0;
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (type.ports[i].key == port)
        {
            return n;
        }
        if (type.ports[i].direction == p->direction)
        {
            ++n;
        }
    }
    return -1;
}

float valueToNorm(const ValueDescriptor& v, float value)
{
    const float span = v.maxValue - v.minValue;
    if (!(span > 0.0f))
    {
        return 0.0f;
    }
    float n;
    if (v.law == ValueLaw::kExp && value > 0.0f)
    {
        n = std::log(value / v.minValue) / std::log(v.maxValue / v.minValue);
    }
    else
    {
        n = (value - v.minValue) / span;
    }
    return n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n);
}

float normToValue(const ValueDescriptor& v, float norm)
{
    norm = norm < 0.0f ? 0.0f : (norm > 1.0f ? 1.0f : norm);
    if (v.law == ValueLaw::kExp)
    {
        return v.minValue * std::pow(v.maxValue / v.minValue, norm);
    }
    return v.minValue + norm * (v.maxValue - v.minValue);
}

const ValueDescriptor* findValue(const ModuleTypeDescriptor& type, ValueKey key)
{
    for (uint8_t i = 0; i < type.valueCount; ++i)
    {
        if (type.values[i].key == key)
        {
            return &type.values[i];
        }
    }
    return nullptr;
}

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
