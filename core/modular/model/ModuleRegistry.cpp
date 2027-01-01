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
// Real catalog: ZOIA-style modules. Block order, parameters and connection points follow the ZOIA
// module index (empresseffects.com/ZOIA-module-index); see the Stage 5 and Stage 6 reports for the
// module-by-module comparison and the deviations. Options are not blocks (as on the ZOIA) and are
// edited in the parameter list; some options switch optional blocks on and off (optionKey /
// optionMask on a block), so a module's layout follows its options. Parameter blocks accept
// connections through their cvPort. Keys are semantic and stable.
// Port keys: plain inputs 10.., outputs 20.., parameter CV ports 100 + value key.
// ---------------------------------------------------------------------------------------------
constexpr const char* kWaveChoices[] = { "Square", "Tri", "Saw", "Sine" };
constexpr const char* kLfoWaveChoices[] = { "Square", "Sine", "Tri", "Saw", "Ramp", "Random" };
constexpr const char* kRangeChoices[] = { "0 to 1", "-1 to 1" };
constexpr const char* kOffOn[] = { "Off", "On" };
constexpr const char* kChannelsChoices[] = { "Both", "Left", "Right" };
constexpr const char* kVcaChannels[] = { "1", "2" };
constexpr const char* kClockInputChoices[] = { "Tempo", "Tap" };
constexpr const char* kStepCounts[] = { "1", "2", "3", "4", "5", "6", "7", "8" };

constexpr ValueLaw kLin = ValueLaw::kLinear;
constexpr ValueLaw kExp = ValueLaw::kExp;
constexpr ValueKind kPar = ValueKind::kParameter;
constexpr ValueKind kOpt = ValueKind::kOption;
constexpr PortDirection kIn = PortDirection::kInput;
constexpr PortDirection kOut = PortDirection::kOutput;

// Option-controlled presence: block exists when option `key` equals one of the masked values.
constexpr uint32_t kWhenOn = 0x2;   // option 1 (Off/On)
constexpr uint32_t kWhenOff = 0x1;  // option 0

// Audio Output: pedal output L, R, gain. Options: channels (both/left/right), gain control.
constexpr PortDescriptor kOutputPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn } };
constexpr ValueDescriptor kOutputValues[] = {
    { 1, kPar, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kChannelsChoices, 3, "", kLin, "Channels" },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Gain Ctl" },
};
constexpr BlockDescriptor kOutputBlocks[] = {
    { "In L", BlockRole::kInput, 10, 0, 2, 0x3 },   // channels: both or left
    { "In R", BlockRole::kInput, 11, 0, 2, 0x5 },   // channels: both or right
    { "Gain", BlockRole::kParameter, 1, 101, 3, kWhenOn } };

// Oscillator: frequency, FM input*, duty cycle*, audio out. Options: waveform, FM in, duty cycle.
constexpr PortDescriptor kOscPorts[] = { { 101, kIn }, { 10, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kOscValues[] = {
    { 1, kPar, 440.0f, 0.1f, 12000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kOpt, 3.0f, 0.0f, 3.0f, 1.0f, kWaveChoices, 4, "", kLin, "Wave" },
    { 4, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "FM In" },
    { 5, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Duty Ctl" },
};
constexpr BlockDescriptor kOscBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "FM In", BlockRole::kInput, 10, 0, 4, kWhenOn },
                                           { "Duty", BlockRole::kParameter, 2, 102, 5, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// LFO: frequency, phase input*, phase reset*, output. Options: waveform, output range, phase input,
// phase reset. (Swing and the tap/trigger frequency source are not implemented.)
constexpr PortDescriptor kLfoPorts[] = { { 101, kIn }, { 10, kIn }, { 11, kIn }, { 20, kOut } };
constexpr ValueDescriptor kLfoValues[] = {
    { 1, kPar, 1.0f, 0.01f, 100.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kOpt, 1.0f, 0.0f, 5.0f, 1.0f, kLfoWaveChoices, 6, "", kLin, "Wave" },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Phase In" },
    { 5, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Reset In" },
};
constexpr BlockDescriptor kLfoBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "Phase", BlockRole::kInput, 10, 0, 4, kWhenOn },
                                           { "Reset", BlockRole::kInput, 11, 0, 5, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// SV Filter: audio in, frequency, resonance, lowpass*, highpass*, bandpass*.
constexpr PortDescriptor kSvfPorts[] = { { 10, kIn },  { 101, kIn }, { 102, kIn },
                                         { 20, kOut }, { 21, kOut }, { 22, kOut } };
constexpr ValueDescriptor kSvfValues[] = {
    { 1, kPar, 2000.0f, 20.0f, 20000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 20.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "LP Out" },
    { 4, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "HP Out" },
    { 5, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "BP Out" },
};
constexpr BlockDescriptor kSvfBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "Reso", BlockRole::kParameter, 2, 102 },
                                           { "LP", BlockRole::kOutput, 20, 0, 3, kWhenOn },
                                           { "HP", BlockRole::kOutput, 21, 0, 4, kWhenOn },
                                           { "BP", BlockRole::kOutput, 22, 0, 5, kWhenOn } };

// VCA: audio in 1, audio in 2*, level control, audio out 1, audio out 2*. Option: channels.
constexpr PortDescriptor kVcaPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn },
                                         { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kVcaValues[] = {
    { 1, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kVcaChannels, 2, "", kLin, "Channels" },
};
constexpr BlockDescriptor kVcaBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "In 2", BlockRole::kInput, 11, 0, 2, kWhenOn },
                                           { "Level", BlockRole::kParameter, 1, 101 },
                                           { "Out", BlockRole::kOutput, 20 },
                                           { "Out 2", BlockRole::kOutput, 21, 0, 2, kWhenOn } };

// ADSR: cv input (gate), retrigger*, delay*, attack, decay, sustain, release, cv output.
// (The ZOIA's hold blocks and release-time options are not implemented.)
constexpr PortDescriptor kAdsrPorts[] = { { 10, kIn },  { 11, kIn },  { 105, kIn }, { 101, kIn },
                                          { 102, kIn }, { 103, kIn }, { 104, kIn }, { 20, kOut } };
constexpr ValueDescriptor kAdsrValues[] = {
    { 1, kPar, 10.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, kPar, 200.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 3, kPar, 70.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 300.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 5, kPar, 0.0f, 0.0f, 5000.0f, 1.0f, nullptr, 0, "ms", kLin },
    { 6, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Retrig In" },
    { 7, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Delay Ctl" },
};
constexpr BlockDescriptor kAdsrBlocks[] = {
    { "In", BlockRole::kInput, 10 },
    { "Retrig", BlockRole::kInput, 11, 0, 6, kWhenOn },
    { "Delay", BlockRole::kParameter, 5, 105, 7, kWhenOn },
    { "Attack", BlockRole::kParameter, 1, 101 },
    { "Decay", BlockRole::kParameter, 2, 102 },
    { "Sustain", BlockRole::kParameter, 3, 103 },
    { "Release", BlockRole::kParameter, 4, 104 },
    { "Out", BlockRole::kOutput, 20 } };

// Noise: audio out.
constexpr PortDescriptor kNoisePorts[] = { { 20, kOut } };
constexpr BlockDescriptor kNoiseBlocks[] = { { "Out", BlockRole::kOutput, 20 } };

// Envelope Follower: audio in, rise time*, fall time*, CV output. Option: rise/fall times.
constexpr PortDescriptor kEnvPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kEnvValues[] = {
    { 1, kPar, 0.01f, 0.001f, 1.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, kPar, 0.1f, 0.001f, 2.0f, 0.001f, nullptr, 0, "s", kExp },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Rise/Fall" },
};
constexpr BlockDescriptor kEnvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Rise", BlockRole::kParameter, 1, 101, 3, kWhenOn },
                                           { "Fall", BlockRole::kParameter, 2, 102, 3, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// Value: value (a CV input parameter), CV output. Option: output range.
constexpr PortDescriptor kValuePorts[] = { { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kValueValues[] = {
    { 1, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
};
constexpr BlockDescriptor kValueBlocks[] = { { "Value", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// CV Invert: CV input, CV output.
constexpr PortDescriptor kInvPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr BlockDescriptor kInvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Out", BlockRole::kOutput, 20 } };

// Clock Divider: input (tempo knob/CV, or tap), reset, dividend, divisor, CV output. The output is
// a 50 % duty clock at (input rate x dividend / divisor); the input rate is the tempo in beats per
// minute. Option: input = tempo or tap (the first block is the tempo parameter or the tap input).
constexpr PortDescriptor kClockPorts[] = { { 101, kIn }, { 10, kIn }, { 11, kIn }, { 20, kOut } };
constexpr ValueDescriptor kClockValues[] = {
    { 1, kPar, 120.0f, 20.0f, 300.0f, 1.0f, nullptr, 0, "BPM", kExp },
    { 2, kPar, 1.0f, 1.0f, 32.0f, 1.0f, nullptr, 0, "", kLin },
    { 3, kPar, 1.0f, 1.0f, 32.0f, 1.0f, nullptr, 0, "", kLin },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kClockInputChoices, 2, "", kLin, "Input" },
};
constexpr BlockDescriptor kClockBlocks[] = {
    { "Tempo", BlockRole::kParameter, 1, 101, 4, kWhenOff },
    { "Tap", BlockRole::kInput, 10, 0, 4, kWhenOn },
    { "Reset", BlockRole::kInput, 11 },
    { "Dvdend", BlockRole::kParameter, 2 },
    { "Divisor", BlockRole::kParameter, 3 },
    { "Out", BlockRole::kOutput, 20 } };

// Sequencer: step 1..8, gate in, restart*, CV out, gate out*. Options: steps, restart jack, gate
// out, output range. (One track; the ZOIA's multiple tracks, ratchet output and behaviour option
// are not implemented, and the step count is limited to 8 so the module fits one grid row.)
constexpr PortDescriptor kSeqPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kSeqValues[] = {
    { 1, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 5, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 6, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 7, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 8, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 20, kOpt, 3.0f, 0.0f, 7.0f, 1.0f, kStepCounts, 8, "", kLin, "Steps" },
    { 21, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Restart" },
    { 22, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Gate Out" },
    { 23, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
};
constexpr BlockDescriptor kSeqBlocks[] = {
    { "Step 1", BlockRole::kParameter, 1 },
    { "Step 2", BlockRole::kParameter, 2, 0, 20, 0xFE },
    { "Step 3", BlockRole::kParameter, 3, 0, 20, 0xFC },
    { "Step 4", BlockRole::kParameter, 4, 0, 20, 0xF8 },
    { "Step 5", BlockRole::kParameter, 5, 0, 20, 0xF0 },
    { "Step 6", BlockRole::kParameter, 6, 0, 20, 0xE0 },
    { "Step 7", BlockRole::kParameter, 7, 0, 20, 0xC0 },
    { "Step 8", BlockRole::kParameter, 8, 0, 20, 0x80 },
    { "Gate In", BlockRole::kInput, 10 },
    { "Restart", BlockRole::kInput, 11, 0, 21, kWhenOn },
    { "Out", BlockRole::kOutput, 20 },
    { "Gate", BlockRole::kOutput, 21, 0, 22, kWhenOn } };

// Trigger: CV input, CV output (a short pulse on each upward crossing).
constexpr PortDescriptor kTrigPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr BlockDescriptor kTrigBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Out", BlockRole::kOutput, 20 } };

// Sample and Hold: CV input, trigger, CV output.
constexpr PortDescriptor kShPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut } };
constexpr BlockDescriptor kShBlocks[] = { { "In", BlockRole::kInput, 10 },
                                          { "Trigger", BlockRole::kInput, 11 },
                                          { "Out", BlockRole::kOutput, 20 } };

// Random: trigger in*, CV output. Options: output range, new value on trigger.
constexpr PortDescriptor kRandPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr ValueDescriptor kRandValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
    { 2, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Trig In" },
};
constexpr BlockDescriptor kRandBlocks[] = { { "Trig", BlockRole::kInput, 10, 0, 2, kWhenOn },
                                            { "Out", BlockRole::kOutput, 20 } };

constexpr uint16_t kTypeOutput = 0x10, kTypeOsc = 0x11, kTypeLfo = 0x12, kTypeSvf = 0x13,
                   kTypeVca = 0x14, kTypeAdsr = 0x15, kTypeNoise = 0x16, kTypeEnv = 0x17,
                   kTypeValue = 0x18, kTypeInvert = 0x19, kTypeClock = 0x1A, kTypeSeq = 0x1B,
                   kTypeTrigger = 0x1C, kTypeSampleHold = 0x1D, kTypeRandom = 0x1E;

// Real types first, then the test descriptors. The UI catalog is the leading run of real types.
constexpr ModuleTypeDescriptor kTypes[] = {
    { kTypeOutput, 1, "Output", 3, 3, kOutputPorts, 3, kOutputValues, kOutputBlocks },
    { kTypeOsc, 1, "Osc", 4, 4, kOscPorts, 5, kOscValues, kOscBlocks },
    { kTypeLfo, 1, "LFO", 4, 4, kLfoPorts, 5, kLfoValues, kLfoBlocks },
    { kTypeSvf, 1, "SV Filter", 6, 6, kSvfPorts, 5, kSvfValues, kSvfBlocks },
    { kTypeVca, 1, "VCA", 5, 5, kVcaPorts, 2, kVcaValues, kVcaBlocks },
    { kTypeAdsr, 1, "ADSR", 8, 8, kAdsrPorts, 7, kAdsrValues, kAdsrBlocks },
    { kTypeNoise, 1, "Noise", 1, 1, kNoisePorts, 0, nullptr, kNoiseBlocks },
    { kTypeEnv, 1, "Env Fol", 4, 4, kEnvPorts, 3, kEnvValues, kEnvBlocks },
    { kTypeValue, 1, "Value", 2, 2, kValuePorts, 2, kValueValues, kValueBlocks },
    { kTypeInvert, 1, "CV Inv", 2, 2, kInvPorts, 0, nullptr, kInvBlocks },
    { kTypeClock, 1, "Clk Div", 6, 4, kClockPorts, 4, kClockValues, kClockBlocks },
    { kTypeSeq, 1, "Seq", 12, 4, kSeqPorts, 12, kSeqValues, kSeqBlocks },
    { kTypeTrigger, 1, "Trigger", 2, 2, kTrigPorts, 0, nullptr, kTrigBlocks },
    { kTypeSampleHold, 1, "S and H", 3, 3, kShPorts, 0, nullptr, kShBlocks },
    { kTypeRandom, 1, "Random", 2, 2, kRandPorts, 2, kRandValues, kRandBlocks },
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

float recordValue(const ModuleRecord* rec, const ModuleTypeDescriptor& type, ValueKey key)
{
    if (rec != nullptr)
    {
        for (uint8_t i = 0; i < rec->slotCount; ++i)
        {
            if (rec->slots[i].key == key)
            {
                return rec->slots[i].value;
            }
        }
    }
    const ValueDescriptor* v = findValue(type, key);
    return v != nullptr ? v->defaultValue : 0.0f;
}

bool blockPresent(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t block)
{
    if (block >= type.blockCount)
    {
        return false;
    }
    const BlockDescriptor& b = type.blocks[block];
    if (b.optionKey == 0)
    {
        return true;
    }
    const float f = recordValue(rec, type, b.optionKey);
    const int v = f < 0.0f ? 0 : (f > 31.0f ? 31 : static_cast<int>(f + 0.5f));
    return ((b.optionMask >> v) & 1u) != 0;
}

uint8_t presentBlockCount(const ModuleRecord* rec, const ModuleTypeDescriptor& type)
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        n += blockPresent(rec, type, i) ? 1 : 0;
    }
    return n;
}

int blockOrdinal(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t block)
{
    if (!blockPresent(rec, type, block))
    {
        return -1;
    }
    int n = 0;
    for (uint8_t i = 0; i < block; ++i)
    {
        n += blockPresent(rec, type, i) ? 1 : 0;
    }
    return n;
}

int blockAtOrdinal(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t ordinal)
{
    int n = 0;
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (blockPresent(rec, type, i))
        {
            if (n == ordinal)
            {
                return i;
            }
            ++n;
        }
    }
    return -1;
}

bool portPresent(const ModuleRecord* rec, const ModuleTypeDescriptor& type, PortKey port)
{
    const int b = findBlockForPort(type, port);
    return b >= 0 && blockPresent(rec, type, static_cast<uint8_t>(b));
}

bool optionAffectsLayout(const ModuleTypeDescriptor& type, ValueKey key)
{
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (type.blocks[i].optionKey == key && key != 0)
        {
            return true;
        }
    }
    return false;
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
            if (b.optionKey != 0)
            {
                // an option-controlled block must name an existing option, and the block must
                // exist for at least one of its values but not be pure noise (mask within range)
                const ValueDescriptor* o = findValue(t, b.optionKey);
                if (o == nullptr || o->kind != ValueKind::kOption || b.optionMask == 0)
                {
                    return false;
                }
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
