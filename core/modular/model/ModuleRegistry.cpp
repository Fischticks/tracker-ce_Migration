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
// Output module target: the master bus, or one of the eight groups of the Master page.
constexpr const char* kGroupChoices[] = { "Master", "Group 1", "Group 2", "Group 3", "Group 4",
                                          "Group 5", "Group 6", "Group 7", "Group 8" };
constexpr const char* kChannelsChoices[] = { "Both", "Left", "Right" };
constexpr const char* kVcaChannels[] = { "1", "2" };
constexpr const char* kClockInputChoices[] = { "Tempo", "Tap" };
constexpr const char* kChannelsChoices2[] = { "Left", "Right", "Both" };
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
    { 4, kOpt, 0.0f, 0.0f, 8.0f, 1.0f, kGroupChoices, 9, "", kLin, "Group" },
};
constexpr BlockDescriptor kOutputBlocks[] = {
    { "In L", BlockRole::kInput, 10, 0, 2, 0x3 },   // channels: both or left
    { "In R", BlockRole::kInput, 11, 0, 2, 0x5 },   // channels: both or right
    { "Gain", BlockRole::kParameter, 1, 101, 3, kWhenOn } };

// Oscillator: frequency, FM input*, duty cycle*, audio out. Options: waveform, FM in, duty cycle.
constexpr PortDescriptor kOscPorts[] = { { 101, kIn }, { 10, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kOscValues[] = {
    { 1, kPar, 440.0f, 27.5f, 23999.0f, 0.1f, nullptr, 0, "Hz", kLin }, // encoder: see PatcherSession::encoder (0.1 / 1 / 100 Hz)
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kOpt, 3.0f, 0.0f, 3.0f, 1.0f, kWaveChoices, 4, "", kLin, "Wave" },
    { 4, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "FM In" },
    { 5, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Duty Ctl" },
};
constexpr BlockDescriptor kOscBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101 },
                                           { "FM In", BlockRole::kInput, 10, 0, 4, kWhenOn },
                                           { "Duty", BlockRole::kParameter, 2, 102, 5, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// LFO: frequency or tap input, phase*, swing*, phase input*, phase reset*, output. Options: waveform, output
// range, phase input, phase reset, source (Freq: the Freq parameter; Tap: the rate follows the time between
// rising edges on the Tap input, and each tap restarts the cycle), phase control (a Phase offset parameter, in
// percent of a cycle) and swing control (Swing 0-100 %: the first half of the cycle lasts 50-90 % of the
// period and the second half the rest, so the waveform is stretched and squeezed; 0 % is no swing).
constexpr const char* kLfoSources[] = { "Freq", "Tap" };
constexpr PortDescriptor kLfoPorts[] = { { 101, kIn }, { 10, kIn }, { 11, kIn }, { 20, kOut },
                                         { 12, kIn },  { 102, kIn }, { 103, kIn } };
constexpr ValueDescriptor kLfoValues[] = {
    { 1, kPar, 1.0f, 0.01f, 100.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 6, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 8, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 1.0f, 0.0f, 5.0f, 1.0f, kLfoWaveChoices, 6, "", kLin, "Wave" },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kRangeChoices, 2, "", kLin, "Range" },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Phase In" },
    { 5, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Reset In" },
    { 9, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLfoSources, 2, "", kLin, "Source" },
    { 7, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Phase Ctl" },
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Swing Ctl" },
};
constexpr BlockDescriptor kLfoBlocks[] = { { "Freq", BlockRole::kParameter, 1, 101, 9, kWhenOff },
                                           { "Tap", BlockRole::kInput, 12, 0, 9, kWhenOn },
                                           { "Phase", BlockRole::kParameter, 6, 102, 7, kWhenOn },
                                           { "Swing", BlockRole::kParameter, 8, 103, 10, kWhenOn },
                                           { "Phs In", BlockRole::kInput, 10, 0, 4, kWhenOn },
                                           { "Reset", BlockRole::kInput, 11, 0, 5, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// SV Filter: audio in, frequency, resonance, lowpass*, highpass*, bandpass*.
constexpr PortDescriptor kSvfPorts[] = { { 10, kIn },  { 101, kIn }, { 102, kIn },
                                         { 20, kOut }, { 21, kOut }, { 22, kOut } };
constexpr ValueDescriptor kSvfValues[] = {
    { 1, kPar, 2000.0f, 20.0f, 20000.0f, 1.0f, nullptr, 0, "Hz", kExp, nullptr, 1.0f },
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

// ADSR: cv input (gate), retrigger*, delay*, attack, hold*, decay, sustain, release, cv output.
// Options: retrigger input, delay, hold (time the peak is held between attack and decay), sustain on/off
// (off: the envelope goes straight into its release once the decay ends, whether or not the gate is still
// high), and a time scale (x1, x10, x0.1) applied to every time. The peak is 1.0.
constexpr PortDescriptor kAdsrPorts[] = { { 10, kIn },  { 11, kIn },  { 105, kIn }, { 101, kIn },
                                          { 102, kIn }, { 103, kIn }, { 104, kIn }, { 20, kOut }, { 106, kIn } };
constexpr const char* kAdsrTimeScales[] = { "x1", "x10", "x0.1" };
constexpr ValueDescriptor kAdsrValues[] = {
    { 1, kPar, 10.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, kPar, 200.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 3, kPar, 70.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 300.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 5, kPar, 0.0f, 0.0f, 5000.0f, 1.0f, nullptr, 0, "ms", kLin },
    { 6, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Retrig In" },
    { 7, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Delay Ctl" },
    { 8, kPar, 0.0f, 0.0f, 5000.0f, 1.0f, nullptr, 0, "ms", kLin },
    { 9, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Hold" },
    { 10, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Sustain" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kAdsrTimeScales, 3, "", kLin, "Time" },
};
constexpr BlockDescriptor kAdsrBlocks[] = {
    { "In", BlockRole::kInput, 10 },
    { "Retrig", BlockRole::kInput, 11, 0, 6, kWhenOn },
    { "Delay", BlockRole::kParameter, 5, 105, 7, kWhenOn },
    { "Attack", BlockRole::kParameter, 1, 101 },
    { "Hold", BlockRole::kParameter, 8, 106, 9, kWhenOn },
    { "Decay", BlockRole::kParameter, 2, 102 },
    { "Sustain", BlockRole::kParameter, 3, 103 },
    { "Release", BlockRole::kParameter, 4, 104 },
    { "Out", BlockRole::kOutput, 20 } };

// Noise: audio out.
constexpr PortDescriptor kNoisePorts[] = { { 20, kOut } };
constexpr BlockDescriptor kNoiseBlocks[] = { { "Out", BlockRole::kOutput, 20 } };

// Envelope Follower: audio in, rise time*, fall time*, CV output. Option: rise/fall times.
constexpr const char* kLinLog[] = { "Linear", "Log" };
constexpr PortDescriptor kEnvPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kEnvValues[] = {
    { 1, kPar, 0.01f, 0.001f, 1.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, kPar, 0.1f, 0.001f, 2.0f, 0.001f, nullptr, 0, "s", kExp },
    { 3, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Rise/Fall" },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLinLog, 2, "", kLin, "Scale" },
};
constexpr BlockDescriptor kEnvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Rise", BlockRole::kParameter, 1, 101, 3, kWhenOn },
                                           { "Fall", BlockRole::kParameter, 2, 102, 3, kWhenOn },
                                           { "Out", BlockRole::kOutput, 20 } };

// Value: value (a CV input parameter), CV output. Option: output range.
constexpr PortDescriptor kValuePorts[] = { { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kValueValues[] = {
    { 1, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
};
constexpr BlockDescriptor kValueBlocks[] = { { "Value", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// CV Invert: CV input, CV output.
constexpr PortDescriptor kInvPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr BlockDescriptor kInvBlocks[] = { { "In", BlockRole::kInput, 10 },
                                           { "Out", BlockRole::kOutput, 20 } };

// Inverter (CV) and Rectify: a bias in volts. Inverter: out = bias - in. Rectify: out = |in - bias|.
// The legacy Aud Inv type keeps the bias-less layout above.
constexpr PortDescriptor kInvBiasPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kBiasValues[] = { { 1, kPar, 0.0f, -1.0f, 1.0f, 0.01f, nullptr, 0, "", kLin } };
constexpr BlockDescriptor kInvBiasBlocks[] = { { "In", BlockRole::kInput, 10 },
                                               { "Bias", BlockRole::kParameter, 1, 101 },
                                               { "Out", BlockRole::kOutput, 20 } };

// Clock Divider: input (tempo knob/CV, or tap), reset, dividend, divisor, duty, CV output. The
// output is a 0/1 clock at (input rate x dividend / divisor); the input rate is the tempo in beats
// per minute. Dividend, divisor and duty are CV targets. Option: input = tempo or tap (the first
// block is the tempo parameter or the tap input).
constexpr PortDescriptor kClockPorts[] = { { 101, kIn }, { 10, kIn },  { 11, kIn }, { 102, kIn },
                                           { 103, kIn }, { 105, kIn }, { 20, kOut } };
constexpr ValueDescriptor kClockValues[] = {
    { 1, kPar, 120.0f, 20.0f, 300.0f, 1.0f, nullptr, 0, "BPM", kExp },
    { 2, kPar, 1.0f, 1.0f, 32.0f, 1.0f, nullptr, 0, "", kLin },
    { 3, kPar, 1.0f, 1.0f, 32.0f, 1.0f, nullptr, 0, "", kLin },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kClockInputChoices, 2, "", kLin, "Input" },
    { 5, kPar, 50.0f, 1.0f, 99.0f, 1.0f, nullptr, 0, "%", kLin },
};
constexpr BlockDescriptor kClockBlocks[] = {
    { "Tempo", BlockRole::kParameter, 1, 101, 4, kWhenOff },
    { "Tap", BlockRole::kInput, 10, 0, 4, kWhenOn },
    { "Reset", BlockRole::kInput, 11 },
    { "Dvdend", BlockRole::kParameter, 2, 102 },
    { "Divisor", BlockRole::kParameter, 3, 103 },
    { "Duty", BlockRole::kParameter, 5, 105 },
    { "Out", BlockRole::kOutput, 20 } };

// Sequencer: up to eight steps whose values are plain numbers in the Value module's range (-10..10).
// Mode Gate: each rising edge on Gate In advances one step (restart* rewinds). Mode Index: the Index input
// (0..1 covers all steps) selects the step, either stepped or interpolated (Output option); Wrap decides
// what happens outside 0..1 (clamp, or wrap around with negative values running backwards). Gate out*
// is high while the step value is above 0 (in Gate mode also only while the clock is high). Trig out*
// gives a short pulse whenever the step changes. Options: steps, restart, gate out, mode, output, wrap, trig out.
constexpr const char* kSeqModes[] = { "Gate", "Index" };
constexpr const char* kSeqOutputs[] = { "Stepped", "Interp" };
constexpr PortDescriptor kSeqPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut }, { 21, kOut },
                                         { 12, kIn }, { 22, kOut } };
constexpr ValueDescriptor kSeqValues[] = {
    { 1, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 2, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 3, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 4, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 5, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 6, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 7, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 8, kPar, 0.0f, -10.0f, 10.0f, 0.01f, nullptr, 0, "", kLin },
    { 20, kOpt, 3.0f, 0.0f, 7.0f, 1.0f, kStepCounts, 8, "", kLin, "Steps" },
    { 21, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Restart" },
    { 22, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Gate Out" },
    { 24, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kSeqModes, 2, "", kLin, "Mode" },
    { 25, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kSeqOutputs, 2, "", kLin, "Output" },
    { 26, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Wrap" },
    { 27, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Trig Out" },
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
    { "Gate In", BlockRole::kInput, 10, 0, 24, kWhenOff },
    { "Index", BlockRole::kInput, 12, 0, 24, kWhenOn },
    { "Restart", BlockRole::kInput, 11, 0, 21, kWhenOn, 24, kWhenOff },
    { "Out", BlockRole::kOutput, 20 },
    { "Gate", BlockRole::kOutput, 21, 0, 22, kWhenOn },
    { "Trig", BlockRole::kOutput, 22, 0, 27, kWhenOn } };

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


// ---- Interface / clock: Tracker Clock (the ZOIA's MIDI Clock In layout, driven by the Tracker's
// tempo: its BPM, or the tempo it measures from incoming MIDI clock)
constexpr const char* kBeatChoices[] = { "1", "2", "3", "4", "6", "12", "1/2", "1/3", "1/4", "1/6", "1/12" };
constexpr PortDescriptor kTrkPorts[] = { { 20, kOut }, { 21, kOut }, { 22, kOut }, { 23, kOut } };
constexpr ValueDescriptor kTrkValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Clock Out" },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Reset Out" },
    { 3, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Run Out" },
    { 4, kOpt, 0.0f, 0.0f, 10.0f, 1.0f, kBeatChoices, 11, "", kLin, "Beat Mod" },
};
constexpr BlockDescriptor kTrkBlocks[] = { { "Quarter", BlockRole::kOutput, 20 },
                                           { "Clock", BlockRole::kOutput, 21, 0, 1, kWhenOn },
                                           { "Reset", BlockRole::kOutput, 22, 0, 2, kWhenOn },
                                           { "Run", BlockRole::kOutput, 23, 0, 3, kWhenOn } };

// Audio Input: pedal input L, R. Option: channels (left / right / both).
constexpr PortDescriptor kAinPorts[] = { { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kAinValues[] = {
    { 1, kOpt, 2.0f, 0.0f, 2.0f, 1.0f, kChannelsChoices2, 3, "", kLin, "Channels" } };
constexpr BlockDescriptor kAinBlocks[] = { { "In L", BlockRole::kOutput, 20, 0, 1, 0x5 },
                                           { "In R", BlockRole::kOutput, 21, 0, 1, 0x6 } };

// Delay Line: audio in, delay time (ms) | modulation in + tap tempo in, audio out. Options: max
// time, tap tempo in, interpolation. (The ZOIA's linear CV option is not implemented.)
constexpr const char* kMaxTimeChoices[] = { "100 ms", "250 ms", "500 ms", "1 s", "2 s", "4 s", "8 s", "11.8 s" };
constexpr const char* kTimePitch[] = { "Time", "Pitch" };
constexpr PortDescriptor kDelayPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 11, kIn }, { 12, kIn }, { 20, kOut } };
constexpr ValueDescriptor kDelayValues[] = {
    { 1, kPar, 250.0f, 1.0f, 10000.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, kOpt, 3.0f, 0.0f, 7.0f, 1.0f, kMaxTimeChoices, 8, "", kLin, "Max Time" },
    { 3, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Tap Tempo" },
    { 4, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Interp" },
    // Pitch mode: the delay is 1 / frequency, and its CV is 1.0 per octave above the Pitch knob, so the
    // delay tracks a pitch CV (comb and Karplus-Strong tuning, pitch sweeps).
    { 5, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kTimePitch, 2, "", kLin, "Time Mode" },
    { 6, kPar, 261.63f, 16.35f, 8372.0f, 0.01f, nullptr, 0, "Hz", kExp },
};
constexpr BlockDescriptor kDelayBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Time", BlockRole::kParameter, 1, 101, 3, kWhenOff, 5, kWhenOff },
                                             { "Pitch", BlockRole::kParameter, 6, 102, 3, kWhenOff, 5, kWhenOn },
                                             { "Mod", BlockRole::kInput, 11, 0, 3, kWhenOn },
                                             { "Tap", BlockRole::kInput, 12, 0, 3, kWhenOn },
                                             { "Out", BlockRole::kOutput, 20 } };

// Audio Mixer: in L1, in R1*, in L2, in R2*, (in L3*, in R3*, in L4*, in R4*), gains, pans*, out L,
// out R*. Options: channels (2-4; the ZOIA goes to 8, which needs modules wider than one row),
// stereo, panning. Changing an option is refused when the module would no longer fit its row.
constexpr const char* kMonoStereo[] = { "Mono", "Stereo" };
constexpr const char* kMixChannels[] = { "2", "3", "4" };
constexpr PortDescriptor kMixPorts[] = {
    { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 14, kIn }, { 15, kIn }, { 16, kIn }, { 17, kIn },
    { 101, kIn }, { 102, kIn }, { 103, kIn }, { 104, kIn }, { 105, kIn }, { 106, kIn }, { 107, kIn },
    { 108, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kMixValues[] = {
    { 1, kPar, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 3, kPar, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 4, kPar, 0.0f, -100.0f, 20.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 5, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 6, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 7, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 8, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kMixChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kMonoStereo, 2, "", kLin, "Stereo" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Panning" },
};
constexpr BlockDescriptor kMixBlocks[] = {
    { "In L1", BlockRole::kInput, 10 },
    { "In R1", BlockRole::kInput, 11, 0, 11, 0x2 },
    { "In L2", BlockRole::kInput, 12 },
    { "In R2", BlockRole::kInput, 13, 0, 11, 0x2 },
    { "In L3", BlockRole::kInput, 14, 0, 10, 0x6 },
    { "In R3", BlockRole::kInput, 15, 0, 10, 0x6, 11, 0x2 },
    { "In L4", BlockRole::kInput, 16, 0, 10, 0x4 },
    { "In R4", BlockRole::kInput, 17, 0, 10, 0x4, 11, 0x2 },
    { "Gain 1", BlockRole::kParameter, 1, 101 },
    { "Gain 2", BlockRole::kParameter, 2, 102 },
    { "Gain 3", BlockRole::kParameter, 3, 103, 10, 0x6 },
    { "Gain 4", BlockRole::kParameter, 4, 104, 10, 0x4 },
    { "Pan 1", BlockRole::kParameter, 5, 105, 12, 0x2 },
    { "Pan 2", BlockRole::kParameter, 6, 106, 12, 0x2 },
    { "Pan 3", BlockRole::kParameter, 7, 107, 12, 0x2, 10, 0x6 },
    { "Pan 4", BlockRole::kParameter, 8, 108, 12, 0x2, 10, 0x4 },
    { "Out L", BlockRole::kOutput, 20 },
    { "Out R", BlockRole::kOutput, 21, 0, 11, 0x2 } };

// Audio Panner: audio in 1, audio in 2*, pan, audio out 1, audio out 2. Options: channels, pan type.
constexpr const char* kPanChannels[] = { "1", "2" };
constexpr const char* kPanTypes[] = { "Equal Pwr", "Linear", "-4.5 dB" };
constexpr PortDescriptor kPanPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kPanValues[] = {
    { 1, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kPanChannels, 2, "", kLin, "Channels" },
    { 3, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kPanTypes, 3, "", kLin, "Pan Type" },
};
constexpr BlockDescriptor kPanBlocks[] = { { "In 1", BlockRole::kInput, 10 },
                                           { "In 2", BlockRole::kInput, 11, 0, 2, kWhenOn },
                                           { "Pan", BlockRole::kParameter, 1, 101 },
                                           { "Out 1", BlockRole::kOutput, 20 },
                                           { "Out 2", BlockRole::kOutput, 21 } };

// Slew Limiter: CV in, slew rate | rising, falling lag, CV out. Option: control (linked/separate).
// Times are the seconds a full 1.0 swing takes (linear slew).
constexpr const char* kLinkedSeparate[] = { "Linked", "Separate" };
constexpr const char* kSlewModes[] = { "Slew", "Filter" }; // linear rate limit, or log one-pole (ZOIA CV Filter)
constexpr PortDescriptor kSlewPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 20, kOut } };
constexpr ValueDescriptor kSlewValues[] = {
    { 1, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 3, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLinkedSeparate, 2, "", kLin, "Control" },
    { 5, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kSlewModes, 2, "", kLin, "Mode" },
};
constexpr BlockDescriptor kSlewBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Time", BlockRole::kParameter, 1, 101, 4, kWhenOff },
                                            { "Rising", BlockRole::kParameter, 2, 102, 4, kWhenOn },
                                            { "Falling", BlockRole::kParameter, 3, 103, 4, kWhenOn },
                                            { "Out", BlockRole::kOutput, 20 } };


// Quantizer: snaps a pitch CV (1.0 per octave, so a semitone is 1/12) to
// the nearest note of a key and scale. Key (A..G#) and Scale can both be set or driven by CV.
// The ZOIA's "key/scale jacks" option is not needed here: every parameter block already takes CV.
constexpr const char* kKeyChoices[] = { "A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#" };
constexpr const char* kScaleChoices[] = { "Chromatic", "Major", "Minor", "Harm Minor", "Mel Minor" };
constexpr PortDescriptor kQuantPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kQuantValues[] = {
    { 1, kPar, 3.0f, 0.0f, 11.0f, 1.0f, kKeyChoices, 12, "", kLin },
    { 2, kPar, 1.0f, 0.0f, 4.0f, 1.0f, kScaleChoices, 5, "", kLin },
};
constexpr BlockDescriptor kQuantBlocks[] = { { "CV In", BlockRole::kInput, 10 },
                                             { "Key", BlockRole::kParameter, 1, 101 },
                                             { "Scale", BlockRole::kParameter, 2, 102 },
                                             { "Out", BlockRole::kOutput, 20 } };

// Comparator: output is high while In + is above In -. An unconnected input reads 0, so one input
// alone is a zero-crossing detector; a Value module on the other sets a threshold.
constexpr const char* kCmpRange[] = { "0 to 1", "-1 to 1" };
constexpr PortDescriptor kCmpPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut } };
constexpr ValueDescriptor kCmpValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kCmpRange, 2, "", kLin, "Output" } };
constexpr BlockDescriptor kCmpBlocks[] = { { "In +", BlockRole::kInput, 10 },
                                           { "In -", BlockRole::kInput, 11 },
                                           { "Out", BlockRole::kOutput, 20 } };

// CV Flip Flop: toggles between 0 and 1 on every rising edge (above 0.5).
constexpr PortDescriptor kFlipPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr BlockDescriptor kFlipBlocks[] = { { "In", BlockRole::kInput, 10 }, { "Out", BlockRole::kOutput, 20 } };

// CV Rectify: the absolute value (negative values flip positive). The ZOIA's bias input is omitted.
constexpr BlockDescriptor kRectBlocks[] = { { "In", BlockRole::kInput, 10 }, { "Out", BlockRole::kOutput, 20 } };

// CV Filter: a one-pole low-pass on a control signal, time constant in seconds; linked or separate
// rise and fall constants.
constexpr PortDescriptor kCvFiltPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 20, kOut } };
constexpr ValueDescriptor kCvFiltValues[] = {
    { 1, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 3, kPar, 0.1f, 0.001f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLinkedSeparate, 2, "", kLin, "Control" },
};
constexpr BlockDescriptor kCvFiltBlocks[] = { { "In", BlockRole::kInput, 10 },
                                              { "Time", BlockRole::kParameter, 1, 101, 4, kWhenOff },
                                              { "Rising", BlockRole::kParameter, 2, 102, 4, kWhenOn },
                                              { "Falling", BlockRole::kParameter, 3, 103, 4, kWhenOn },
                                              { "Out", BlockRole::kOutput, 20 } };

// MIDI Notes In: the notes arriving on the Tracker's MIDI input (jack and/or USB as set in the MIDI
// config), each as a note CV and a gate. Note CV = (MIDI note - 69) / 12, so A4 = 0 and it is 1.0 per
// octave (the same convention as the pitch CV inputs); an oscillator at 440 Hz plays concert pitch. Options: channel (Omni or 1-16), number of voices (1-8), priority
// for when more notes are held than there are voices, velocity and trigger outputs, and the note range.
// Greedy (option): when fewer notes are held than there are voices, the idle voices double up the held
// notes (cycling through them, oldest first) and open their gates, so every output plays.
constexpr const char* kMidiChannels[] = { "Omni", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16" };
constexpr const char* kMidiVoices[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
constexpr const char* kMidiPriority[] = { "Newest", "Oldest", "Highest", "Lowest", "Round Rbn" };
constexpr PortDescriptor kMidiNotePorts[] = { { 20, kOut }, { 21, kOut }, { 22, kOut }, { 23, kOut }, { 24, kOut }, { 25, kOut }, { 26, kOut }, { 27, kOut }, { 28, kOut }, { 29, kOut }, { 30, kOut }, { 31, kOut }, { 32, kOut }, { 33, kOut }, { 34, kOut }, { 35, kOut }, { 36, kOut }, { 37, kOut } };
constexpr ValueDescriptor kMidiNoteValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 16.0f, 1.0f, kMidiChannels, 17, "", kLin, "Channel" },
    { 2, kOpt, 0.0f, 0.0f, 7.0f, 1.0f, kMidiVoices, 8, "", kLin, "Voices" },
    { 3, kOpt, 0.0f, 0.0f, 4.0f, 1.0f, kMidiPriority, 5, "", kLin, "Priority" },
    { 4, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Velocity Out" },
    { 5, kOpt, 0.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin, "Low Note", 0.0f, true },
    { 6, kOpt, 127.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin, "High Note", 0.0f, true },
    { 7, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Trigger Out" },
    { 8, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Greedy" },
};
// Voice k exists while Voices >= k (option 2 value >= k - 1).
constexpr BlockDescriptor kMidiNoteBlocks[] = {
    { "Note 1", BlockRole::kOutput, 20 },
    { "Gate 1", BlockRole::kOutput, 21 },
    { "Note 2", BlockRole::kOutput, 22, 0, 2, 0xFE },
    { "Gate 2", BlockRole::kOutput, 23, 0, 2, 0xFE },
    { "Note 3", BlockRole::kOutput, 24, 0, 2, 0xFC },
    { "Gate 3", BlockRole::kOutput, 25, 0, 2, 0xFC },
    { "Note 4", BlockRole::kOutput, 26, 0, 2, 0xF8 },
    { "Gate 4", BlockRole::kOutput, 27, 0, 2, 0xF8 },
    { "Note 5", BlockRole::kOutput, 28, 0, 2, 0xF0 },
    { "Gate 5", BlockRole::kOutput, 29, 0, 2, 0xF0 },
    { "Note 6", BlockRole::kOutput, 30, 0, 2, 0xE0 },
    { "Gate 6", BlockRole::kOutput, 31, 0, 2, 0xE0 },
    { "Note 7", BlockRole::kOutput, 32, 0, 2, 0xC0 },
    { "Gate 7", BlockRole::kOutput, 33, 0, 2, 0xC0 },
    { "Note 8", BlockRole::kOutput, 34, 0, 2, 0x80 },
    { "Gate 8", BlockRole::kOutput, 35, 0, 2, 0x80 },
    { "Vel", BlockRole::kOutput, 36, 0, 4, kWhenOn },
    { "Trig", BlockRole::kOutput, 37, 0, 7, kWhenOn },
};

// ---- Round 2 stage 10 modules ---------------------------------------------------------------

// Steps: quantises a signal into 2..63 evenly spaced levels (a staircase). The ZOIA's version has no
// range option (it treats its input as one wave cycle); here the input range is chosen: 0 to 1 or -1 to 1.
constexpr const char* kRange01[] = { "0 to 1", "-1 to 1" };
constexpr PortDescriptor kStepsPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kStepsValues[] = {
    { 1, kPar, 8.0f, 2.0f, 63.0f, 1.0f, nullptr, 0, "", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRange01, 2, "", kLin, "Range" },
};
constexpr BlockDescriptor kStepsBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Steps", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// CV Mixer: 1-5 control inputs, each with an attenuator (-100..+100 %, CV-controllable), summed or
// averaged. (The ZOIA goes to 8 channels, which does not fit a 12-block row.)
constexpr const char* kCvMixChannels[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
constexpr const char* kSumAvg[] = { "Sum", "Average" };
constexpr PortDescriptor kCvMixPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 14, kIn }, { 15, kIn }, { 16, kIn }, { 17, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 104, kIn }, { 105, kIn }, { 106, kIn }, { 107, kIn }, { 108, kIn }, { 20, kOut } };
constexpr ValueDescriptor kCvMixValues[] = {
    { 1, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 5, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 6, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 7, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 8, kPar, 100.0f, -100.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 1.0f, 0.0f, 7.0f, 1.0f, kCvMixChannels, 8, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kSumAvg, 2, "", kLin, "Mode" },
};
constexpr BlockDescriptor kCvMixBlocks[] = {
    { "In 1", BlockRole::kInput, 10 },
    { "In 2", BlockRole::kInput, 11, 0, 10, 0xFE },
    { "In 3", BlockRole::kInput, 12, 0, 10, 0xFC },
    { "In 4", BlockRole::kInput, 13, 0, 10, 0xF8 },
    { "In 5", BlockRole::kInput, 14, 0, 10, 0xF0 },
    { "In 6", BlockRole::kInput, 15, 0, 10, 0xE0 },
    { "In 7", BlockRole::kInput, 16, 0, 10, 0xC0 },
    { "In 8", BlockRole::kInput, 17, 0, 10, 0x80 },
    { "Att 1", BlockRole::kParameter, 1, 101 },
    { "Att 2", BlockRole::kParameter, 2, 102, 10, 0xFE },
    { "Att 3", BlockRole::kParameter, 3, 103, 10, 0xFC },
    { "Att 4", BlockRole::kParameter, 4, 104, 10, 0xF8 },
    { "Att 5", BlockRole::kParameter, 5, 105, 10, 0xF0 },
    { "Att 6", BlockRole::kParameter, 6, 106, 10, 0xE0 },
    { "Att 7", BlockRole::kParameter, 7, 107, 10, 0xC0 },
    { "Att 8", BlockRole::kParameter, 8, 108, 10, 0x80 },
    { "Out", BlockRole::kOutput, 20 } };

// Tap to CV: the time between two taps becomes a CV between 0 and 1 across a min..max time range
// (linear or exponential scale). With Range Control off the range is fixed at 0.05 s .. 2 s.
constexpr const char* kLinExp[] = { "Linear", "Exp" };
constexpr PortDescriptor kTapCvPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kTapCvValues[] = {
    { 1, kPar, 0.05f, 0.01f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 2, kPar, 2.0f, 0.01f, 10.0f, 0.001f, nullptr, 0, "s", kExp },
    { 3, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Range Ctl" },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLinExp, 2, "", kLin, "Scale" },
};
constexpr BlockDescriptor kTapCvBlocks[] = { { "Tap", BlockRole::kInput, 10 },
                                             { "Min", BlockRole::kParameter, 1, 101, 3, kWhenOn },
                                             { "Max", BlockRole::kParameter, 2, 102, 3, kWhenOn },
                                             { "Out", BlockRole::kOutput, 20 } };

// Bit Crusher: reduces the resolution to 0..31 bits. Fractions lets CV give a non-whole bit count.
constexpr PortDescriptor kCrushPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kCrushValues[] = {
    { 1, kPar, 8.0f, 0.0f, 31.0f, 1.0f, nullptr, 0, "bit", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Fractions" },
};
constexpr BlockDescriptor kCrushBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Bits", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// Audio Balance: a crossfade between two sources (mono or stereo), Mix 0..100 % with CV.
constexpr const char* kMonoStereo2[] = { "Mono", "Stereo" };
constexpr PortDescriptor kBalPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 101, kIn },
                                         { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kBalValues[] = {
    { 1, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kMonoStereo2, 2, "", kLin, "Channels" },
};
constexpr BlockDescriptor kBalBlocks[] = {
    { "In 1", BlockRole::kInput, 10 },
    { "In 1 R", BlockRole::kInput, 11, 0, 2, kWhenOn },
    { "In 2", BlockRole::kInput, 12 },
    { "In 2 R", BlockRole::kInput, 13, 0, 2, kWhenOn },
    { "Mix", BlockRole::kParameter, 1, 101 },
    { "Out", BlockRole::kOutput, 20 },
    { "Out R", BlockRole::kOutput, 21, 0, 2, kWhenOn } };

// In Switch / Out Switch (CV and audio versions): 2-8 inputs (outputs), Select 0..100 % split evenly
// among them, CV-controllable. The audio versions cross-fade over 32 samples when the selection
// changes. (The ZOIA goes to 16; 8 fit the row.)
constexpr const char* kSwitchCount[] = { "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16" };
constexpr PortDescriptor kInSwPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 14, kIn }, { 15, kIn }, { 16, kIn }, { 17, kIn }, { 18, kIn }, { 19, kIn }, { 30, kIn }, { 31, kIn }, { 32, kIn }, { 33, kIn }, { 34, kIn }, { 35, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kSwValues[] = {
    { 1, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kOpt, 0.0f, 0.0f, 14.0f, 1.0f, kSwitchCount, 15, "", kLin, "Count" },
};
constexpr BlockDescriptor kInSwBlocks[] = {
    { "In 1", BlockRole::kInput, 10 },
    { "In 2", BlockRole::kInput, 11 },
    { "In 3", BlockRole::kInput, 12, 0, 2, 0x7FFE },
    { "In 4", BlockRole::kInput, 13, 0, 2, 0x7FFC },
    { "In 5", BlockRole::kInput, 14, 0, 2, 0x7FF8 },
    { "In 6", BlockRole::kInput, 15, 0, 2, 0x7FF0 },
    { "In 7", BlockRole::kInput, 16, 0, 2, 0x7FE0 },
    { "In 8", BlockRole::kInput, 17, 0, 2, 0x7FC0 },
    { "In 9", BlockRole::kInput, 18, 0, 2, 0x7F80 },
    { "In 10", BlockRole::kInput, 19, 0, 2, 0x7F00 },
    { "In 11", BlockRole::kInput, 30, 0, 2, 0x7E00 },
    { "In 12", BlockRole::kInput, 31, 0, 2, 0x7C00 },
    { "In 13", BlockRole::kInput, 32, 0, 2, 0x7800 },
    { "In 14", BlockRole::kInput, 33, 0, 2, 0x7000 },
    { "In 15", BlockRole::kInput, 34, 0, 2, 0x6000 },
    { "In 16", BlockRole::kInput, 35, 0, 2, 0x4000 },
    { "Select", BlockRole::kParameter, 1, 101 },
    { "Out", BlockRole::kOutput, 20 } };
constexpr PortDescriptor kOutSwPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut }, { 21, kOut }, { 22, kOut }, { 23, kOut }, { 24, kOut }, { 25, kOut }, { 26, kOut }, { 27, kOut }, { 28, kOut }, { 29, kOut }, { 30, kOut }, { 31, kOut }, { 32, kOut }, { 33, kOut }, { 34, kOut }, { 35, kOut } };
constexpr BlockDescriptor kOutSwBlocks[] = {
    { "In", BlockRole::kInput, 10 },
    { "Select", BlockRole::kParameter, 1, 101 },
    { "Out 1", BlockRole::kOutput, 20 },
    { "Out 2", BlockRole::kOutput, 21 },
    { "Out 3", BlockRole::kOutput, 22, 0, 2, 0x7FFE },
    { "Out 4", BlockRole::kOutput, 23, 0, 2, 0x7FFC },
    { "Out 5", BlockRole::kOutput, 24, 0, 2, 0x7FF8 },
    { "Out 6", BlockRole::kOutput, 25, 0, 2, 0x7FF0 },
    { "Out 7", BlockRole::kOutput, 26, 0, 2, 0x7FE0 },
    { "Out 8", BlockRole::kOutput, 27, 0, 2, 0x7FC0 },
    { "Out 9", BlockRole::kOutput, 28, 0, 2, 0x7F80 },
    { "Out 10", BlockRole::kOutput, 29, 0, 2, 0x7F00 },
    { "Out 11", BlockRole::kOutput, 30, 0, 2, 0x7E00 },
    { "Out 12", BlockRole::kOutput, 31, 0, 2, 0x7C00 },
    { "Out 13", BlockRole::kOutput, 32, 0, 2, 0x7800 },
    { "Out 14", BlockRole::kOutput, 33, 0, 2, 0x7000 },
    { "Out 15", BlockRole::kOutput, 34, 0, 2, 0x6000 },
    { "Out 16", BlockRole::kOutput, 35, 0, 2, 0x4000 } };

// MIDI CC In: a controller's value as a CV (0..1 or -1..1), on the Tracker's MIDI input. Jack and USB
// follow the Tracker's own CC-in mode setting; the channel and controller are chosen here.
// (Pitch bend needs a platform-layer hook that does not exist yet.)
constexpr PortDescriptor kMidiCcPorts[] = { { 20, kOut } };
constexpr ValueDescriptor kMidiCcValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 16.0f, 1.0f, kMidiChannels, 17, "", kLin, "Channel" },
    { 2, kOpt, 1.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin, "Controller", 0.0f, false, true },
    { 3, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRange01, 2, "", kLin, "Output" },
};
constexpr BlockDescriptor kMidiCcBlocks[] = { { "CC", BlockRole::kOutput, 20 } };

// Multiplier: CV inputs 1..8, CV out. Option: number of inputs (2-8).
constexpr const char* kMultInputs[] = { "2", "3", "4", "5", "6", "7", "8" };
constexpr PortDescriptor kMultPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn },
                                          { 14, kIn }, { 15, kIn }, { 16, kIn }, { 17, kIn }, { 20, kOut } };
constexpr ValueDescriptor kMultValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 6.0f, 1.0f, kMultInputs, 7, "", kLin, "Inputs" } };
constexpr BlockDescriptor kMultBlocks[] = {
    { "In 1", BlockRole::kInput, 10 },
    { "In 2", BlockRole::kInput, 11 },
    { "In 3", BlockRole::kInput, 12, 0, 1, 0x7E },
    { "In 4", BlockRole::kInput, 13, 0, 1, 0x7C },
    { "In 5", BlockRole::kInput, 14, 0, 1, 0x78 },
    { "In 6", BlockRole::kInput, 15, 0, 1, 0x70 },
    { "In 7", BlockRole::kInput, 16, 0, 1, 0x60 },
    { "In 8", BlockRole::kInput, 17, 0, 1, 0x40 },
    { "Out", BlockRole::kOutput, 20 } };

// Compressor: audio in, audio in R*, threshold, attack*, release*, ratio*, sidechain in*, audio
// out, audio out R*. Options: attack / release / ratio control (off = fixed 5 ms / 1.05 s / 10.5:1),
// channels, sidechain.
constexpr const char* kOneTwo[] = { "1", "2" };
constexpr PortDescriptor kCompPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn },
                                          { 103, kIn }, { 104, kIn }, { 12, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kCompValues[] = {
    { 1, kPar, -20.0f, -60.0f, 0.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, 5.0f, 0.1f, 100.0f, 0.1f, nullptr, 0, "ms", kExp },
    { 3, kPar, 1.05f, 0.01f, 4.0f, 0.01f, nullptr, 0, "s", kExp },
    { 4, kPar, 10.5f, 1.0f, 20.0f, 0.1f, nullptr, 0, ":1", kExp },
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Attack Ctl" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Rel Ctl" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Ratio Ctl" },
    { 13, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOneTwo, 2, "", kLin, "Channels" },
    { 14, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Sidechain" },
};
constexpr BlockDescriptor kCompBlocks[] = {
    { "In", BlockRole::kInput, 10 },
    { "In R", BlockRole::kInput, 11, 0, 13, 0x2 },
    { "Thresh", BlockRole::kParameter, 1, 101 },
    { "Attack", BlockRole::kParameter, 2, 102, 10, 0x2 },
    { "Release", BlockRole::kParameter, 3, 103, 11, 0x2 },
    { "Ratio", BlockRole::kParameter, 4, 104, 12, 0x2 },
    { "SChain", BlockRole::kInput, 12, 0, 14, 0x2 },
    { "Out", BlockRole::kOutput, 20 },
    { "Out R", BlockRole::kOutput, 21, 0, 13, 0x2 } };


// ---------------------------------------------------------------------------------------------
// Effects (ZOIA module index: Ring Modulator, Tremolo, Phaser, Chorus, Flanger, Plate/Hall/Room
// Reverb). Modulation effects: control option = rate / tap tempo / CV direct; channels option =
// mono, mono to stereo, stereo (which shows In R and Out R).
// ---------------------------------------------------------------------------------------------
constexpr const char* kWave4[] = { "Sine", "Square", "Tri", "Saw" };
constexpr const char* kFxChannels[] = { "Mono", "Mono>St", "Stereo" };
constexpr const char* kFxControl[] = { "Rate", "Tap", "CV" };
constexpr const char* kTremWave[] = { "Fender", "Vox", "Tri", "Sine", "Square" };
constexpr const char* kStageChoices[] = { "2", "4", "6", "8", "10", "12" };
constexpr const char* kChorusTypes[] = { "Single", "Dual" };
constexpr const char* kFlangerTypes[] = { "1960s", "1970s", "Thru-0" };
constexpr const char* kReverbTypes[] = { "Room", "Hall", "Plate" };
constexpr uint32_t kRateMode = 0x1;    // control option 0: rate parameter
constexpr uint32_t kCtlMode = 0x6;     // control option 1 or 2: control input
constexpr uint32_t kStereoIn = 0x4;    // channels option 2
constexpr uint32_t kTwoOut = 0x6;      // channels option 1 or 2

// Ring Modulator: audio in, frequency | ext in, duty cycle*, mix, audio out.
constexpr PortDescriptor kRingPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 20, kOut } };
constexpr ValueDescriptor kRingValues[] = {
    { 1, kPar, 440.0f, 0.1f, 10000.0f, 0.01f, nullptr, 0, "Hz", kExp, nullptr, 1.0f },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 100.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kWave4, 4, "", kLin, "Waveform" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Duty Ctl" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Ext In" },
};
constexpr BlockDescriptor kRingBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Freq", BlockRole::kParameter, 1, 101, 12, kWhenOff },
                                            { "Ext", BlockRole::kInput, 11, 0, 12, kWhenOn },
                                            { "Duty", BlockRole::kParameter, 2, 102, 11, kWhenOn },
                                            { "Mix", BlockRole::kParameter, 3, 103 },
                                            { "Out", BlockRole::kOutput, 20 } };

// Tremolo: audio in L, in R*, control in | rate, depth, audio out L, out R*.
constexpr PortDescriptor kTremPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kTremValues[] = {
    { 1, kPar, 4.0f, 0.05f, 20.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxControl, 3, "", kLin, "Control" },
    { 12, kOpt, 3.0f, 0.0f, 4.0f, 1.0f, kTremWave, 5, "", kLin, "Waveform" },
};
constexpr BlockDescriptor kTremBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                            { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                            { "Rate", BlockRole::kParameter, 1, 101, 11, kRateMode },
                                            { "Ctl", BlockRole::kInput, 12, 0, 11, kCtlMode },
                                            { "Depth", BlockRole::kParameter, 2, 102 },
                                            { "Out L", BlockRole::kOutput, 20 },
                                            { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Phaser: in L, in R*, control in | rate, resonance, width, mix, out L, out R*. Option: stages.
constexpr PortDescriptor kPhasePorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn },
                                           { 103, kIn }, { 104, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kPhaseValues[] = {
    { 1, kPar, 0.5f, 0.05f, 10.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 30.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 60.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxControl, 3, "", kLin, "Control" },
    { 12, kOpt, 1.0f, 0.0f, 5.0f, 1.0f, kStageChoices, 6, "", kLin, "Stages" },
};
constexpr BlockDescriptor kPhaseBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                             { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                             { "Rate", BlockRole::kParameter, 1, 101, 11, kRateMode },
                                             { "Ctl", BlockRole::kInput, 12, 0, 11, kCtlMode },
                                             { "Reson", BlockRole::kParameter, 2, 102 },
                                             { "Width", BlockRole::kParameter, 3, 103 },
                                             { "Mix", BlockRole::kParameter, 4, 104 },
                                             { "Out L", BlockRole::kOutput, 20 },
                                             { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Chorus: in L, in R*, control in | rate, width, tone tilt (dB: negative adds warmth, positive adds highs), mix,
// out L, out R*. Option: type.
constexpr PortDescriptor kChorusPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn },
                                            { 103, kIn }, { 104, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kChorusValues[] = {
    { 1, kPar, 0.8f, 0.05f, 10.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 0.0f, -12.0f, 12.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 4, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxControl, 3, "", kLin, "Control" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kChorusTypes, 2, "", kLin, "Type" },
};
constexpr BlockDescriptor kChorusBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                              { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                              { "Rate", BlockRole::kParameter, 1, 101, 11, kRateMode },
                                              { "Ctl", BlockRole::kInput, 12, 0, 11, kCtlMode },
                                              { "Width", BlockRole::kParameter, 2, 102 },
                                              { "Tone", BlockRole::kParameter, 3, 103 },
                                              { "Mix", BlockRole::kParameter, 4, 104 },
                                              { "Out L", BlockRole::kOutput, 20 },
                                              { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Flanger: in L, in R*, control in | rate, regeneration, width, tone tilt, mix, out L, out R*.
constexpr PortDescriptor kFlangerPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn },
                                             { 103, kIn }, { 104, kIn }, { 105, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kFlangerValues[] = {
    { 1, kPar, 0.3f, 0.05f, 10.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 40.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 60.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 4, kPar, 0.0f, -12.0f, 12.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 5, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxControl, 3, "", kLin, "Control" },
    { 12, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFlangerTypes, 3, "", kLin, "Type" },
};
constexpr BlockDescriptor kFlangerBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                               { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                               { "Rate", BlockRole::kParameter, 1, 101, 11, kRateMode },
                                               { "Ctl", BlockRole::kInput, 12, 0, 11, kCtlMode },
                                               { "Regen", BlockRole::kParameter, 2, 102 },
                                               { "Width", BlockRole::kParameter, 3, 103 },
                                               { "Tone", BlockRole::kParameter, 4, 104 },
                                               { "Mix", BlockRole::kParameter, 5, 105 },
                                               { "Out L", BlockRole::kOutput, 20 },
                                               { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Reverb (ZOIA Plate / Hall / Room with one type option): in L, in R*, decay time, low eq (dB shelf), high eq,
// mix, out L, out R*. High eq is a low-pass cutoff in Hz for Room and Hall and a high shelf in dB for Plate, as on
// the ZOIA (the block shown follows the type).
constexpr PortDescriptor kReverbPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                            { 104, kIn }, { 20, kOut }, { 21, kOut }, { 105, kIn } };
constexpr ValueDescriptor kReverbValues[] = {
    { 1, kPar, 2.5f, 0.1f, 30.0f, 0.01f, nullptr, 0, "s", kExp },
    { 2, kPar, 0.0f, -12.0f, 12.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 3, kPar, 6000.0f, 500.0f, 16000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 5, kPar, 0.0f, -12.0f, 12.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 4, kPar, 30.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 1.0f, 0.0f, 2.0f, 1.0f, kReverbTypes, 3, "", kLin, "Type" },
};
constexpr BlockDescriptor kReverbBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                              { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                              { "Decay", BlockRole::kParameter, 1, 101 },
                                              { "Low EQ", BlockRole::kParameter, 2, 102 },
                                              { "High EQ", BlockRole::kParameter, 3, 103, 11, 0x3 },
                                              { "High EQ", BlockRole::kParameter, 5, 105, 11, 0x4 },
                                              { "Mix", BlockRole::kParameter, 4, 104 },
                                              { "Out L", BlockRole::kOutput, 20 },
                                              { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };


// ---------------------------------------------------------------------------------------------
// Effects, second batch: Vibrato, Gate, Env Filter, Fuzz, OD & Distortion, Cabinet Sim and Mod Delay
// (the ZOIA's Delay w/Mod and Ping Pong Delay in one module).
// ---------------------------------------------------------------------------------------------
constexpr const char* kVibWave[] = { "Sine", "Tri", "Swg Sin", "Swg Tri" };
constexpr const char* kEnvFiltType[] = { "High", "Low", "Band" };
constexpr const char* kUpDown[] = { "Up", "Down" };
constexpr const char* kOdModels[] = { "Plexi", "Germ", "Classic", "Pushed" };
constexpr const char* kFuzzModels[] = { "Efuzzy", "Burly", "Scoopy", "Ugly" };
constexpr const char* kCabTypes[] = { "4x12 Full", "2x12 Dark", "2x12 Mod", "1x12", "1x8 Lofi", "1x12 Vint", "4x12 HiFi" };
constexpr const char* kDelayTypes[] = { "Clean", "Tape", "Old Tape", "BBD" };
constexpr const char* kNormalPing[] = { "Normal", "PingPong" };
constexpr const char* kTimeTap[] = { "Time", "Tap" };
constexpr const char* kTapRatioChoices[] = { "1:1", "2:3", "1:2", "1:3", "3:8", "1:4", "3:16", "1:8", "1:16", "1:32" };

// Vibrato: in L, in R*, control in | rate, width, out L, out R*.
constexpr PortDescriptor kVibPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kVibValues[] = {
    { 1, kPar, 5.0f, 0.05f, 15.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 2, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxControl, 3, "", kLin, "Control" },
    { 12, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kVibWave, 4, "", kLin, "Waveform" },
};
constexpr BlockDescriptor kVibBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                           { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                           { "Rate", BlockRole::kParameter, 1, 101, 11, kRateMode },
                                           { "Ctl", BlockRole::kInput, 12, 0, 11, kCtlMode },
                                           { "Width", BlockRole::kParameter, 2, 102 },
                                           { "Out L", BlockRole::kOutput, 20 },
                                           { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Gate: in L, in R*, threshold, attack*, release*, sidechain in*, out L, out R*.
constexpr PortDescriptor kGatePorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                          { 12, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kGateValues[] = {
    { 1, kPar, -40.0f, -80.0f, 0.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, 50.5f, 0.1f, 500.0f, 0.1f, nullptr, 0, "ms", kExp },
    { 3, kPar, 1.03f, 0.01f, 4.0f, 0.01f, nullptr, 0, "s", kExp },
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Attack Ctl" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Rel Ctl" },
    { 12, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 13, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Sidechain" },
};
constexpr BlockDescriptor kGateBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                            { "In R", BlockRole::kInput, 11, 0, 12, kStereoIn },
                                            { "Thresh", BlockRole::kParameter, 1, 101 },
                                            { "Attack", BlockRole::kParameter, 2, 102, 10, 0x2 },
                                            { "Release", BlockRole::kParameter, 3, 103, 11, 0x2 },
                                            { "SChain", BlockRole::kInput, 12, 0, 13, 0x2 },
                                            { "Out L", BlockRole::kOutput, 20 },
                                            { "Out R", BlockRole::kOutput, 21, 0, 12, kTwoOut } };

// Env Filter: in L, in R*, sensitivity, min freq, max freq, filter Q, out L, out R*.
constexpr PortDescriptor kEnvFiltPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                             { 104, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kEnvFiltValues[] = {
    { 1, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 2, kPar, 100.0f, 20.0f, 2000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 3, kPar, 2000.0f, 200.0f, 8000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 4, kPar, 3.0f, 0.5f, 20.0f, 0.1f, nullptr, 0, "", kExp },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 1.0f, 0.0f, 2.0f, 1.0f, kEnvFiltType, 3, "", kLin, "Type" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kUpDown, 2, "", kLin, "Direction" },
};
constexpr BlockDescriptor kEnvFiltBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                               { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                               { "Sens", BlockRole::kParameter, 1, 101 },
                                               { "Min", BlockRole::kParameter, 2, 102 },
                                               { "Max", BlockRole::kParameter, 3, 103 },
                                               { "Q", BlockRole::kParameter, 4, 104 },
                                               { "Out L", BlockRole::kOutput, 20 },
                                               { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// OD & Distortion and Fuzz: audio in, input gain, output gain, audio out. Option: model.
constexpr PortDescriptor kDistPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kOdValues[] = {
    { 1, kPar, 10.0f, -20.0f, 50.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, -12.0f, -40.0f, 12.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 10, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kOdModels, 4, "", kLin, "Model" },
};
constexpr ValueDescriptor kFuzzValues[] = {
    { 1, kPar, 20.0f, -20.0f, 50.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, -12.0f, -40.0f, 12.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 10, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kFuzzModels, 4, "", kLin, "Model" },
};
constexpr BlockDescriptor kDistBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "In Gn", BlockRole::kParameter, 1, 101 },
                                            { "Out Gn", BlockRole::kParameter, 2, 102 },
                                            { "Out", BlockRole::kOutput, 20 } };

// Cabinet Sim: in 1, in 2*, out 1, out 2*. Options: channels, type.
constexpr PortDescriptor kCabPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kCabValues[] = {
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 6.0f, 1.0f, kCabTypes, 7, "", kLin, "Type" },
};
constexpr BlockDescriptor kCabBlocks[] = { { "In 1", BlockRole::kInput, 10 },
                                           { "In 2", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                           { "Out 1", BlockRole::kOutput, 20 },
                                           { "Out 2", BlockRole::kOutput, 21, 0, 10, kTwoOut } };

// Mod Delay: in L, in R*, time | tap in, feedback, mod rate, mod depth, mix, out L, out R*.
constexpr PortDescriptor kModDelPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 101, kIn }, { 102, kIn },
                                            { 103, kIn }, { 104, kIn }, { 105, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kModDelValues[] = {
    { 1, kPar, 300.0f, 10.0f, 1400.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, kPar, 40.0f, 0.0f, 95.0f, 1.0f, nullptr, 0, "%", kLin },
    { 3, kPar, 0.5f, 0.05f, 10.0f, 0.01f, nullptr, 0, "Hz", kExp },
    { 4, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 5, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 1.0f, 0.0f, 2.0f, 1.0f, kFxChannels, 3, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kNormalPing, 2, "", kLin, "Mode" },
    { 12, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kDelayTypes, 4, "", kLin, "Type" },
    { 13, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kTimeTap, 2, "", kLin, "Control" },
    { 14, kOpt, 0.0f, 0.0f, 9.0f, 1.0f, kTapRatioChoices, 10, "", kLin, "Ratio" },
};
constexpr BlockDescriptor kModDelBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                              { "In R", BlockRole::kInput, 11, 0, 10, kStereoIn },
                                              { "Time", BlockRole::kParameter, 1, 101, 13, kWhenOff },
                                              { "Tap", BlockRole::kInput, 12, 0, 13, kWhenOn },
                                              { "Fdbk", BlockRole::kParameter, 2, 102 },
                                              { "Mod Rt", BlockRole::kParameter, 3, 103 },
                                              { "Mod Dp", BlockRole::kParameter, 4, 104 },
                                              { "Mix", BlockRole::kParameter, 5, 105 },
                                              { "Out L", BlockRole::kOutput, 20 },
                                              { "Out R", BlockRole::kOutput, 21, 0, 10, kTwoOut } };


// ---------------------------------------------------------------------------------------------
// Filters, dynamics, time and analysis modules (Multi-Filter, Tone Control, All Pass, Stereo Spread, Bit
// Modulator, Diffuser, Pitch Shifter, Onset / Pitch Detector, CV Delay, Looper, CV Loop, Rhythm, Granular).
// ---------------------------------------------------------------------------------------------
constexpr const char* kFilterShapes[] = { "High Pass", "Low Pass", "Band Pass", "Bell", "Hi Shelf", "Lo Shelf" };
constexpr const char* kSpreadMethods[] = { "Haas", "Mid-Side" };
constexpr const char* kBitOps[] = { "AND", "OR", "XOR" };
constexpr const char* kLooperLengths[] = { "1.5 s", "3 s", "6 s", "12 s", "24 s*", "32 s*" }; // * stored at a reduced sample rate
constexpr const char* kCvLoopLengths[] = { "6 s", "12 s", "24 s" };

// Multi-Filter: audio in, gain*, frequency, Q, audio out. Option: shape (gain for bell and shelves).
constexpr PortDescriptor kMFiltPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 20, kOut } };
constexpr ValueDescriptor kMFiltValues[] = {
    { 1, kPar, 0.0f, -24.0f, 24.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 2, kPar, 1000.0f, 20.0f, 20000.0f, 1.0f, nullptr, 0, "Hz", kExp, nullptr, 1.0f },
    { 3, kPar, 1.0f, 0.1f, 100.0f, 0.01f, nullptr, 0, "", kExp },
    { 10, kOpt, 1.0f, 0.0f, 5.0f, 1.0f, kFilterShapes, 6, "", kLin, "Shape" },
};
constexpr BlockDescriptor kMFiltBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Gain", BlockRole::kParameter, 1, 101, 10, 0x38 },
                                             { "Freq", BlockRole::kParameter, 2, 102 },
                                             { "Q", BlockRole::kParameter, 3, 103 },
                                             { "Out", BlockRole::kOutput, 20 } };

// Tone Control: in L, in R*, low shelf, mid gain 1, mid freq 1, mid gain 2*, mid freq 2*, high shelf, out L, out R*.
constexpr PortDescriptor kToneCtlPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                             { 104, kIn }, { 105, kIn }, { 106, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kToneCtlValues[] = {
    { 1, kPar, 0.0f, -15.0f, 15.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 2, kPar, 0.0f, -15.0f, 15.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 3, kPar, 500.0f, 100.0f, 5000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 4, kPar, 0.0f, -15.0f, 15.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 5, kPar, 2000.0f, 500.0f, 8000.0f, 1.0f, nullptr, 0, "Hz", kExp },
    { 6, kPar, 0.0f, -15.0f, 15.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOneTwo, 2, "", kLin, "Channels" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOneTwo, 2, "", kLin, "Mid Bands" },
};
constexpr BlockDescriptor kToneCtlBlocks[] = { { "In L", BlockRole::kInput, 10 },
                                               { "In R", BlockRole::kInput, 11, 0, 10, 0x2 },
                                               { "Low", BlockRole::kParameter, 1, 101 },
                                               { "Mid G1", BlockRole::kParameter, 2, 102 },
                                               { "Mid F1", BlockRole::kParameter, 3, 103 },
                                               { "Mid G2", BlockRole::kParameter, 4, 104, 11, 0x2 },
                                               { "Mid F2", BlockRole::kParameter, 5, 105, 11, 0x2 },
                                               { "High", BlockRole::kParameter, 6, 106 },
                                               { "Out L", BlockRole::kOutput, 20 },
                                               { "Out R", BlockRole::kOutput, 21, 0, 10, 0x2 } };

// All Pass Filter: audio in, frequency, gain, audio out. Option: poles. Gain (dB, 0 = full effect) sets how much
// of the phase-shifted signal replaces the dry one, so -40 dB is nearly the unchanged input.
constexpr PortDescriptor kAllPassPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut }, { 102, kIn } };
constexpr ValueDescriptor kAllPassValues[] = {
    { 1, kPar, 1000.0f, 20.0f, 10000.0f, 1.0f, nullptr, 0, "Hz", kExp, nullptr, 1.0f },
    { 2, kPar, 0.0f, -40.0f, 0.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 10, kOpt, 1.0f, 0.0f, 7.0f, 1.0f, kStepCounts, 8, "", kLin, "Poles" },
};
constexpr BlockDescriptor kAllPassBlocks[] = { { "In", BlockRole::kInput, 10 },
                                               { "Freq", BlockRole::kParameter, 1, 101 },
                                               { "Gain", BlockRole::kParameter, 2, 102 },
                                               { "Out", BlockRole::kOutput, 20 } };

// Stereo Spread. Method Haas: mono in, Out 1 is the clean signal and Out 2 a copy delayed by Delay (ms).
// Method Mid-Side: In 1 and In 2 (left and right) are encoded, Out 1 is the mid signal (L+R)/2 and Out 2 the
// side signal (L-R)/2 scaled by Side (dB, -40 and below = silent).
constexpr PortDescriptor kSpreadPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 20, kOut }, { 21, kOut }, { 102, kIn } };
constexpr ValueDescriptor kSpreadValues[] = {
    { 1, kPar, 10.0f, 0.0f, 40.0f, 0.1f, nullptr, 0, "ms", kLin },
    { 2, kPar, 0.0f, -40.0f, 12.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kSpreadMethods, 2, "", kLin, "Method" },
};
constexpr BlockDescriptor kSpreadBlocks[] = { { "In 1", BlockRole::kInput, 10 },
                                              { "In 2", BlockRole::kInput, 11, 0, 10, kWhenOn },
                                              { "Delay", BlockRole::kParameter, 1, 101, 10, kWhenOff },
                                              { "Side", BlockRole::kParameter, 2, 102, 10, kWhenOn },
                                              { "Out 1", BlockRole::kOutput, 20 },
                                              { "Out 2", BlockRole::kOutput, 21 } };

// Bit Modulator: audio in 1, audio in 2, audio out. Option: type.
constexpr PortDescriptor kBitModPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut } };
constexpr ValueDescriptor kBitModValues[] = { { 10, kOpt, 2.0f, 0.0f, 2.0f, 1.0f, kBitOps, 3, "", kLin, "Type" } };
constexpr BlockDescriptor kBitModBlocks[] = { { "In 1", BlockRole::kInput, 10 },
                                              { "In 2", BlockRole::kInput, 11 },
                                              { "Out", BlockRole::kOutput, 20 } };

// Diffuser: audio in, size (the delay gap, in samples), gain (dB, the level of the delayed audio fed back to the
// input), mod width (samples), mod rate (the modulation period in seconds; 0 = no modulation), mix, audio out.
constexpr PortDescriptor kDiffPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn }, { 104, kIn }, { 20, kOut },
                                          { 105, kIn } };
constexpr ValueDescriptor kDiffValues[] = {
    { 1, kPar, 1000.0f, 80.0f, 4999.0f, 1.0f, nullptr, 0, "smp", kExp },
    { 2, kPar, -8.0f, -60.0f, 0.0f, 0.1f, nullptr, 0, "dB", kLin },
    { 3, kPar, 20.0f, 3.0f, 499.0f, 1.0f, nullptr, 0, "smp", kExp },
    { 4, kPar, 2.5f, 0.0f, 5.9f, 0.01f, nullptr, 0, "s", kLin },
    { 5, kPar, 50.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
};
constexpr BlockDescriptor kDiffBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Size", BlockRole::kParameter, 1, 101 },
                                            { "Gain", BlockRole::kParameter, 2, 102 },
                                            { "Width", BlockRole::kParameter, 3, 103 },
                                            { "Rate", BlockRole::kParameter, 4, 104 },
                                            { "Mix", BlockRole::kParameter, 5, 105 },
                                            { "Out", BlockRole::kOutput, 20 } };

// Pitch Shifter: audio in, shift (semitones), audio out.
constexpr PortDescriptor kShiftPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kShiftValues[] = { { 1, kPar, 0.0f, -24.0f, 24.0f, 0.01f, nullptr, 0, "st", kLin } };
constexpr BlockDescriptor kShiftBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Shift", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// Onset Detector: audio in, threshold, hold, trigger out.
constexpr PortDescriptor kOnsetPorts[] = { { 10, kIn }, { 101, kIn }, { 102, kIn }, { 20, kOut } };
constexpr ValueDescriptor kOnsetValues[] = {
    { 1, kPar, -30.0f, -60.0f, 0.0f, 1.0f, nullptr, 0, "dB", kLin },
    { 2, kPar, 60.0f, 10.0f, 1000.0f, 1.0f, nullptr, 0, "ms", kExp },
};
constexpr BlockDescriptor kOnsetBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Thresh", BlockRole::kParameter, 1, 101 },
                                             { "Hold", BlockRole::kParameter, 2, 102 },
                                             { "Trig", BlockRole::kOutput, 20 } };

// Pitch Detector: audio in, threshold, pitch CV out, gate out.
constexpr PortDescriptor kPitchDetPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kPitchDetValues[] = { { 1, kPar, -40.0f, -70.0f, -10.0f, 1.0f, nullptr, 0, "dB", kLin } };
constexpr BlockDescriptor kPitchDetBlocks[] = { { "In", BlockRole::kInput, 10 },
                                                { "Thresh", BlockRole::kParameter, 1, 101 },
                                                { "Pitch", BlockRole::kOutput, 20 },
                                                { "Gate", BlockRole::kOutput, 21 } };

// CV Delay: CV in, time, CV out.
constexpr PortDescriptor kCvDelPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kCvDelValues[] = { { 1, kPar, 100.0f, 1.0f, 1500.0f, 1.0f, nullptr, 0, "ms", kExp } };
constexpr BlockDescriptor kCvDelBlocks[] = { { "In", BlockRole::kInput, 10 },
                                             { "Time", BlockRole::kParameter, 1, 101 },
                                             { "Out", BlockRole::kOutput, 20 } };

// Looper and CV Loop: in, rec gate, play gate* (or stop/play trigger), reverse gate, clear trigger, restart*,
// speed / pitch* (one of three blocks), start*, length*, out. Options: length (max record time; the longest
// looper times are stored at a reduced sample rate), playback (Loop / Once), hear while rec, overdub, speed
// (Off, or the control as a speed in %, a pitch in semitones or a pitch in cents; all change speed and pitch
// together), length edit (Start and Length in seconds; Length 0 = to the end of the recording), restart input,
// stop/play trigger, loop length (Pre-speed: the loop always plays through its whole content; Fixed: the loop
// restarts after its original duration whatever the speed, which leaves a gap when played faster and cuts the
// loop off when played slower).
constexpr const char* kLoopPlayback[] = { "Loop", "Once" };
constexpr const char* kLoopSpeedUnits[] = { "Off", "%", "Semitone", "Cents" };
constexpr const char* kLoopLengthModes[] = { "Pre-speed", "Fixed" };
constexpr PortDescriptor kLoopPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 14, kIn }, { 20, kOut },
                                          { 15, kIn }, { 16, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                          { 104, kIn }, { 105, kIn } };
#define MODULAR_LOOP_VALUES                                                                                          \
    { 11, kPar, 100.0f, 10.0f, 400.0f, 1.0f, nullptr, 0, "%", kExp, nullptr, 1.0f },                                 \
    { 21, kPar, 0.0f, -24.0f, 24.0f, 0.01f, nullptr, 0, "st", kLin },                                               \
    { 22, kPar, 0.0f, -2400.0f, 2400.0f, 1.0f, nullptr, 0, "ct", kLin },                                            \
    { 12, kPar, 0.0f, 0.0f, 16.0f, 0.01f, nullptr, 0, "s", kLin },                                                  \
    { 13, kPar, 0.0f, 0.0f, 16.0f, 0.01f, nullptr, 0, "s", kLin },                                                  \
    { 14, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLoopPlayback, 2, "", kLin, "Playback" },                                   \
    { 15, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Hear Rec" },                                          \
    { 16, kOpt, 1.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Overdub" },                                           \
    { 17, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kLoopSpeedUnits, 4, "", kLin, "Speed" },                                    \
    { 18, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Len Edit" },                                          \
    { 19, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Restart" },                                           \
    { 20, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Stop/Play" },                                         \
    { 23, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kLoopLengthModes, 2, "", kLin, "Loop Len" }
constexpr ValueDescriptor kLooperValues[] = { { 10, kOpt, 1.0f, 0.0f, 5.0f, 1.0f, kLooperLengths, 6, "", kLin, "Length" },
                                              MODULAR_LOOP_VALUES };
constexpr ValueDescriptor kCvLoopValues[] = { { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kCvLoopLengths, 3, "", kLin, "Length" },
                                              MODULAR_LOOP_VALUES };
#undef MODULAR_LOOP_VALUES
constexpr BlockDescriptor kLoopBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "Rec", BlockRole::kInput, 11 },
                                            { "Play", BlockRole::kInput, 12, 0, 20, kWhenOff },
                                            { "Stp/Pl", BlockRole::kInput, 16, 0, 20, kWhenOn },
                                            { "Rev", BlockRole::kInput, 13 },
                                            { "Clear", BlockRole::kInput, 14 },
                                            { "Restrt", BlockRole::kInput, 15, 0, 19, kWhenOn },
                                            { "Speed", BlockRole::kParameter, 11, 101, 17, 0x2 },
                                            { "Pitch", BlockRole::kParameter, 21, 104, 17, 0x4 },
                                            { "Cents", BlockRole::kParameter, 22, 105, 17, 0x8 },
                                            { "Start", BlockRole::kParameter, 12, 102, 18, kWhenOn },
                                            { "Length", BlockRole::kParameter, 13, 103, 18, kWhenOn },
                                            { "Out", BlockRole::kOutput, 20 } };

// Rhythm: trigger in, rec, play*, trigger out, done*. Options: play in (plays the recording once per trigger
// instead of looping it), done out (high from the end of a played pass until the next play), rec mode (Gate:
// record while rec is high; Toggle: each rising edge starts or stops recording).
constexpr const char* kRecModes[] = { "Gate", "Toggle" };
constexpr PortDescriptor kRhythmPorts[] = { { 10, kIn }, { 11, kIn }, { 20, kOut }, { 12, kIn }, { 21, kOut } };
constexpr ValueDescriptor kRhythmValues[] = {
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Play In" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Done Out" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kRecModes, 2, "", kLin, "Rec Mode" },
};
constexpr BlockDescriptor kRhythmBlocks[] = { { "Trig", BlockRole::kInput, 10 },
                                              { "Rec", BlockRole::kInput, 11 },
                                              { "Play", BlockRole::kInput, 12, 0, 10, kWhenOn },
                                              { "Out", BlockRole::kOutput, 20 },
                                              { "Done", BlockRole::kOutput, 21, 0, 11, kWhenOn } };

// Granular: audio in (+ in R in stereo), freeze gate, grain size, position, density, texture, pitch, spread,
// mix, audio out (+ out R in stereo). Position is how far back in the recording grains start (ms; 0 = as
// recent as possible); Spread randomises the start point further back from there. Texture shapes the grain
// window: 0 % a smooth sine-squared bell, 100 % mostly flat with short fades. Options: number of grains
// (1-8 playing at once) and channels (stereo grains read the same positions from both channels).
// Pos Ctl / Size Ctl (options): Param, or Tap: the Position (Size) block becomes a trigger input and the time
// between its last two rising edges sets the position (size) in ms.
constexpr const char* kGrainCounts[] = { "1", "2", "3", "4", "5", "6", "7", "8" };
constexpr const char* kGrainTapModes[] = { "Param", "Tap" };
constexpr PortDescriptor kGranPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn }, { 13, kIn }, { 14, kIn }, { 101, kIn }, { 102, kIn },
                                          { 103, kIn }, { 104, kIn }, { 105, kIn }, { 106, kIn }, { 107, kIn },
                                          { 20, kOut }, { 21, kOut } };
constexpr ValueDescriptor kGranValues[] = {
    { 1, kPar, 80.0f, 10.0f, 500.0f, 1.0f, nullptr, 0, "ms", kExp },
    { 2, kPar, 20.0f, 1.0f, 100.0f, 0.1f, nullptr, 0, "/s", kExp },
    { 3, kPar, 0.0f, -24.0f, 24.0f, 0.01f, nullptr, 0, "st", kLin },
    { 4, kPar, 30.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 5, kPar, 70.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 6, kPar, 0.0f, 0.0f, 1500.0f, 1.0f, nullptr, 0, "ms", kLin },
    { 7, kPar, 0.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%", kLin },
    { 10, kOpt, 7.0f, 0.0f, 7.0f, 1.0f, kGrainCounts, 8, "", kLin, "Grains" },
    { 11, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kMonoStereo, 2, "", kLin, "Channels" },
    { 12, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kGrainTapModes, 2, "", kLin, "Pos Ctl" },
    { 13, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kGrainTapModes, 2, "", kLin, "Size Ctl" },
};
constexpr BlockDescriptor kGranBlocks[] = { { "In", BlockRole::kInput, 10 },
                                            { "In R", BlockRole::kInput, 12, 0, 11, kWhenOn },
                                            { "Freeze", BlockRole::kInput, 11 },
                                            { "Size", BlockRole::kParameter, 1, 101, 13, kWhenOff },
                                            { "Sz Tap", BlockRole::kInput, 14, 0, 13, kWhenOn },
                                            { "Pos", BlockRole::kParameter, 6, 106, 12, kWhenOff },
                                            { "Pos Tap", BlockRole::kInput, 13, 0, 12, kWhenOn },
                                            { "Dens", BlockRole::kParameter, 2, 102 },
                                            { "Textur", BlockRole::kParameter, 7, 107 },
                                            { "Pitch", BlockRole::kParameter, 3, 103 },
                                            { "Spread", BlockRole::kParameter, 4, 104 },
                                            { "Mix", BlockRole::kParameter, 5, 105 },
                                            { "Out", BlockRole::kOutput, 20 },
                                            { "Out R", BlockRole::kOutput, 21, 0, 11, kWhenOn } };

// MIDI Pitch Bend In and Pressure In: the bend (-1..1) or channel pressure (0..1) as a CV. Option: channel.
constexpr PortDescriptor kMidiBendPorts[] = { { 20, kOut } };
constexpr ValueDescriptor kMidiBendValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 16.0f, 1.0f, kMidiChannels, 17, "", kLin, "Channel" },
};
constexpr BlockDescriptor kMidiBendBlocks[] = { { "Bend", BlockRole::kOutput, 20 } };
constexpr BlockDescriptor kMidiPressBlocks[] = { { "Press", BlockRole::kOutput, 20 } };

// MIDI output modules. Channels are 1..16 (no omni on output).
constexpr const char* kMidiOutChannels[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16" };
// CC Out: the value parameter (0..127, CV driven) is sent as a controller change when it changes.
constexpr PortDescriptor kMidiCcOutPorts[] = { { 101, kIn } };
constexpr ValueDescriptor kMidiCcOutValues[] = {
    { 1, kPar, 0.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin },
    { 2, kOpt, 0.0f, 0.0f, 15.0f, 1.0f, kMidiOutChannels, 16, "", kLin, "Channel" },
    { 3, kOpt, 1.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin, "Controller", 0.0f, false, true },
};
constexpr BlockDescriptor kMidiCcOutBlocks[] = { { "Value", BlockRole::kParameter, 1, 101 } };
// PC Out: the program parameter is sent on each rising edge of the trigger input.
constexpr PortDescriptor kMidiPcOutPorts[] = { { 101, kIn }, { 10, kIn } };
constexpr ValueDescriptor kMidiPcOutValues[] = {
    { 1, kPar, 0.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin },
    { 2, kOpt, 0.0f, 0.0f, 15.0f, 1.0f, kMidiOutChannels, 16, "", kLin, "Channel" },
};
constexpr BlockDescriptor kMidiPcOutBlocks[] = { { "Program", BlockRole::kParameter, 1, 101 },
                                                 { "Trig", BlockRole::kInput, 10 } };
// Note Out: note CV, gate, optional velocity.
constexpr PortDescriptor kMidiNoteOutPorts[] = { { 10, kIn }, { 11, kIn }, { 12, kIn } };
constexpr ValueDescriptor kMidiNoteOutValues[] = {
    { 1, kOpt, 0.0f, 0.0f, 15.0f, 1.0f, kMidiOutChannels, 16, "", kLin, "Channel" },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Velocity In" },
};
constexpr BlockDescriptor kMidiNoteOutBlocks[] = { { "Note", BlockRole::kInput, 10 },
                                                   { "Gate", BlockRole::kInput, 11 },
                                                   { "Vel", BlockRole::kInput, 12, 0, 2, kWhenOn } };
// Clock Out: 24 ppqn at the tempo parameter or a tapped tempo, with optional run and reset inputs.
constexpr const char* kBpmTap[] = { "BPM", "Tap" };
constexpr PortDescriptor kMidiClockOutPorts[] = { { 101, kIn }, { 10, kIn }, { 11, kIn }, { 12, kIn } };
constexpr ValueDescriptor kMidiClockOutValues[] = {
    { 1, kPar, 120.0f, 20.0f, 300.0f, 0.1f, nullptr, 0, "BPM", kLin },
    { 2, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kBpmTap, 2, "", kLin, "Input" },
    { 3, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Run In" },
    { 4, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "Reset In" },
};
constexpr BlockDescriptor kMidiClockOutBlocks[] = { { "Tempo", BlockRole::kParameter, 1, 101, 2, kWhenOff },
                                                    { "Tap", BlockRole::kInput, 10, 0, 2, kWhenOn },
                                                    { "Run", BlockRole::kInput, 11, 0, 3, kWhenOn },
                                                    { "Reset", BlockRole::kInput, 12, 0, 4, kWhenOn } };

// UI Button: the output is 1 while the block is held on the grid. The input is reserved for the
// colour and brightness the ZOIA shows; it is not displayed yet.
constexpr PortDescriptor kUiButtonPorts[] = { { 10, kIn }, { 20, kOut } };
constexpr const char* kUiButtonModes[] = { "Momentary", "Latched" };
constexpr ValueDescriptor kUiButtonValues[] = {
    { 10, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kUiButtonModes, 2, "", kLin, "Press" },
};
constexpr BlockDescriptor kUiButtonBlocks[] = { { "In", BlockRole::kInput, 10 }, { "Out", BlockRole::kOutput, 20 } };

// Sampler: plays a sample of the sample pool (the slot is chosen with the Slot option; an empty slot plays
// nothing). Inputs: play, reverse*, and CV jacks for the speed / pitch / cents / start / length blocks.
// Outputs: out L, out R, position* and loop end* (CV Outs option).
//  Play (option): Trigger plays start to end once; Gate plays while the play input is high; Loop repeats
//  while it is high. A rising edge always restarts from the start (the end when playing in reverse).
//  Direction (option): Forward, Reverse, or CV (the Dir input: above 0.5 plays in reverse).
//  Speed (option): the speed is set in % (10..3200), semitones or cents, like the ZOIA; the CV jack adds
//  octaves (1.0 per octave) relative to the Root note, so a MIDI Notes CV plays the sample chromatically
//  with the Root note at its original pitch (Root 69 = A4: CV 0 is the original speed).
//  Start and Length are percentages of the sample: the region played is from Start for Length, cut at the
//  end of the sample. Their CV is sampled once per block.
constexpr const char* kSamplerPlay[] = { "Trigger", "Gate", "Loop" };
constexpr const char* kSamplerDir[] = { "Forward", "Reverse", "CV" };
constexpr const char* kSamplerSpeedUnits[] = { "%", "Semitone", "Cents" };
constexpr const char* kSamplerSlots[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16",
                                          "17", "18", "19", "20", "21", "22", "23", "24", "25", "26", "27", "28", "29", "30",
                                          "31", "32", "33", "34", "35", "36", "37", "38", "39", "40", "41", "42", "43", "44",
                                          "45", "46", "47", "48" };
constexpr PortDescriptor kSamplerPorts[] = { { 10, kIn }, { 11, kIn }, { 101, kIn }, { 102, kIn }, { 103, kIn },
                                             { 104, kIn }, { 105, kIn },
                                             { 20, kOut }, { 21, kOut }, { 22, kOut }, { 23, kOut } };
constexpr ValueDescriptor kSamplerValues[] = {
    { 1, kPar, 100.0f, 3.1f, 3200.0f, 1.0f, nullptr, 0, "%", kExp },
    { 2, kPar, 0.0f, -60.0f, 60.0f, 0.01f, nullptr, 0, "st", kLin },
    { 3, kPar, 0.0f, -6000.0f, 6000.0f, 1.0f, nullptr, 0, "ct", kLin },
    { 4, kPar, 0.0f, 0.0f, 100.0f, 0.1f, nullptr, 0, "%", kLin },
    { 5, kPar, 100.0f, 0.0f, 100.0f, 0.1f, nullptr, 0, "%", kLin },
    { 10, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kSamplerPlay, 3, "", kLin, "Play" },
    { 11, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kSamplerDir, 3, "", kLin, "Direction" },
    { 12, kOpt, 0.0f, 0.0f, 2.0f, 1.0f, kSamplerSpeedUnits, 3, "", kLin, "Speed" },
    { 13, kOpt, 0.0f, 0.0f, 1.0f, 1.0f, kOffOn, 2, "", kLin, "CV Outs" },
    { 14, kOpt, 0.0f, 0.0f, 47.0f, 1.0f, kSamplerSlots, 48, "", kLin, "Slot" },
    { 15, kOpt, 69.0f, 0.0f, 127.0f, 1.0f, nullptr, 0, "", kLin, "Root", 0.0f, true },
};
constexpr BlockDescriptor kSamplerBlocks[] = { { "Play", BlockRole::kInput, 10 },
                                               { "Speed", BlockRole::kParameter, 1, 101, 12, 0x1 },
                                               { "Pitch", BlockRole::kParameter, 2, 102, 12, 0x2 },
                                               { "Cents", BlockRole::kParameter, 3, 103, 12, 0x4 },
                                               { "Dir", BlockRole::kInput, 11, 0, 11, 0x4 },
                                               { "Start", BlockRole::kParameter, 4, 104 },
                                               { "Length", BlockRole::kParameter, 5, 105 },
                                               { "Out L", BlockRole::kOutput, 20 },
                                               { "Out R", BlockRole::kOutput, 21 },
                                               { "Pos", BlockRole::kOutput, 22, 0, 13, kWhenOn },
                                               { "End", BlockRole::kOutput, 23, 0, 13, kWhenOn } };

// Pattern Notes: the notes the pattern sequencer sends to one instrument slot. Per voice (1-4): pitch CV
// (0 = A4, (note - 69) / 12), gate, velocity (0..1). A new note takes the first free voice, else the oldest.
constexpr const char* kPatternVoices[] = { "1", "2", "3", "4" };
constexpr PortDescriptor kPatternNotesPorts[] = { { 20, kOut }, { 21, kOut }, { 22, kOut }, { 23, kOut }, { 24, kOut }, { 25, kOut },
                                                 { 26, kOut }, { 27, kOut }, { 28, kOut }, { 29, kOut }, { 30, kOut }, { 31, kOut } };
constexpr ValueDescriptor kPatternNotesValues[] = {
    { 10, kOpt, 0.0f, 0.0f, 47.0f, 1.0f, kSamplerSlots, 48, "", kLin, "Slot" },
    { 11, kOpt, 0.0f, 0.0f, 3.0f, 1.0f, kPatternVoices, 4, "", kLin, "Voices" },
};
constexpr BlockDescriptor kPatternNotesBlocks[] = {
    { "Pitch 1", BlockRole::kOutput, 20 }, { "Gate 1", BlockRole::kOutput, 21 }, { "Vel 1", BlockRole::kOutput, 22 },
    { "Pitch 2", BlockRole::kOutput, 23, 0, 11, 0xE }, { "Gate 2", BlockRole::kOutput, 24, 0, 11, 0xE }, { "Vel 2", BlockRole::kOutput, 25, 0, 11, 0xE },
    { "Pitch 3", BlockRole::kOutput, 26, 0, 11, 0xC }, { "Gate 3", BlockRole::kOutput, 27, 0, 11, 0xC }, { "Vel 3", BlockRole::kOutput, 28, 0, 11, 0xC },
    { "Pitch 4", BlockRole::kOutput, 29, 0, 11, 0x8 }, { "Gate 4", BlockRole::kOutput, 30, 0, 11, 0x8 }, { "Vel 4", BlockRole::kOutput, 31, 0, 11, 0x8 } };

// Aliaser (an interpretation, see the engine): audio in, alias amount in samples, audio out.
constexpr PortDescriptor kAliaserPorts[] = { { 10, kIn }, { 101, kIn }, { 20, kOut } };
constexpr ValueDescriptor kAliaserValues[] = { { 1, kPar, 8.0f, 1.0f, 512.0f, 1.0f, nullptr, 0, "smp", kExp } };
constexpr BlockDescriptor kAliaserBlocks[] = { { "In", BlockRole::kInput, 10 },
                                               { "Amount", BlockRole::kParameter, 1, 101 },
                                               { "Out", BlockRole::kOutput, 20 } };

constexpr uint16_t kTypeQuant = 0x27, kTypeCmp = 0x28, kTypeFlip = 0x29, kTypeRect = 0x2A, kTypeCvFilt = 0x2B, kTypeMidiNote = 0x2C,
                   kTypeSteps = 0x2D, kTypeCvMix = 0x2E, kTypeTapCv = 0x2F, kTypeCrush = 0x30, kTypeAudInv = 0x31,
                   kTypeBalance = 0x32, kTypeInSw = 0x33, kTypeOutSw = 0x34, kTypeAudInSw = 0x35,
                   kTypeAudOutSw = 0x36, kTypeMidiCc = 0x37, kTypeRingMod = 0x38, kTypeTremolo = 0x39,
                   kTypePhaser = 0x3A, kTypeChorus = 0x3B, kTypeFlanger = 0x3C, kTypeReverb = 0x3D,
                   kTypeVibrato = 0x3E, kTypeGate = 0x3F, kTypeEnvFilter = 0x40, kTypeFuzz = 0x41, kTypeOverdrive = 0x42,
                   kTypeCabinet = 0x43, kTypeModDelay = 0x44,
                   kTypeMultiFilter = 0x45, kTypeToneControl = 0x46, kTypeAllPass = 0x47, kTypeStereoSpread = 0x48,
                   kTypeBitMod = 0x49, kTypeDiffuser = 0x4A, kTypePitchShift = 0x4B, kTypeOnset = 0x4C,
                   kTypePitchDet = 0x4D, kTypeCvDelay = 0x4E, kTypeLooper = 0x4F, kTypeCvLoop = 0x50,
                   kTypeRhythm = 0x51, kTypeGranular = 0x52,
                   kTypeMidiBend = 0x53, kTypeMidiPress = 0x54, kTypeMidiCcOut = 0x55, kTypeMidiPcOut = 0x56,
                   kTypeMidiNoteOut = 0x57, kTypeMidiClockOut = 0x58, kTypeUiButton = 0x59, kTypeAliaser = 0x5A, kTypeSampler = 0x5B, kTypePatternNotes = 0x5C;
constexpr uint16_t kTypeTrkClk = 0x1F, kTypeAudioIn = 0x20, kTypeDelay = 0x21, kTypeMixer = 0x22,
                   kTypePanner = 0x23, kTypeSlew = 0x24, kTypeMult = 0x25, kTypeComp = 0x26;
constexpr uint16_t kTypeOutput = 0x10, kTypeOsc = 0x11, kTypeLfo = 0x12, kTypeSvf = 0x13,
                   kTypeVca = 0x14, kTypeAdsr = 0x15, kTypeNoise = 0x16, kTypeEnv = 0x17,
                   kTypeValue = 0x18, kTypeInvert = 0x19, kTypeClock = 0x1A, kTypeSeq = 0x1B,
                   kTypeTrigger = 0x1C, kTypeSampleHold = 0x1D, kTypeRandom = 0x1E;

// Real types first, then the test descriptors. The UI catalog is the leading run of real types.
constexpr ModuleTypeDescriptor kTypes[] = {
    { kTypeOutput, 1, "Output", 3, 3, kOutputPorts, 4, kOutputValues, kOutputBlocks },
    { kTypeOsc, 1, "Osc", 4, 4, kOscPorts, 5, kOscValues, kOscBlocks },
    { kTypeLfo, 1, "LFO", 7, 7, kLfoPorts, 10, kLfoValues, kLfoBlocks },
    { kTypeSvf, 1, "SV Filter", 6, 6, kSvfPorts, 5, kSvfValues, kSvfBlocks },
    { kTypeVca, 1, "VCA", 5, 5, kVcaPorts, 2, kVcaValues, kVcaBlocks },
    { kTypeAdsr, 1, "ADSR", 9, 9, kAdsrPorts, 11, kAdsrValues, kAdsrBlocks },
    { kTypeNoise, 1, "Noise", 1, 1, kNoisePorts, 0, nullptr, kNoiseBlocks },
    { kTypeEnv, 1, "Env Fol", 4, 4, kEnvPorts, 4, kEnvValues, kEnvBlocks },
    { kTypeValue, 1, "Value", 2, 2, kValuePorts, 1, kValueValues, kValueBlocks },
    { kTypeInvert, 1, "Inverter", 3, 3, kInvBiasPorts, 1, kBiasValues, kInvBiasBlocks },
    { kTypeClock, 1, "Clk Div", 7, 7, kClockPorts, 5, kClockValues, kClockBlocks },
    { kTypeSeq, 1, "Seq", 14, 6, kSeqPorts, 15, kSeqValues, kSeqBlocks },
    { kTypeTrigger, 1, "Trigger", 2, 2, kTrigPorts, 0, nullptr, kTrigBlocks },
    { kTypeSampleHold, 1, "S and H", 3, 3, kShPorts, 0, nullptr, kShBlocks },
    { kTypeRandom, 1, "Random", 2, 2, kRandPorts, 2, kRandValues, kRandBlocks },
    { kTypeTrkClk, 1, "Trk Clk", 4, 4, kTrkPorts, 4, kTrkValues, kTrkBlocks },
    { kTypeAudioIn, 1, "Audio In", 2, 2, kAinPorts, 1, kAinValues, kAinBlocks },
    { kTypeDelay, 1, "Delay", 6, 6, kDelayPorts, 6, kDelayValues, kDelayBlocks },
    { kTypeMixer, 1, "Mixer", 18, 18, kMixPorts, 11, kMixValues, kMixBlocks },
    { kTypePanner, 1, "Panner", 5, 5, kPanPorts, 3, kPanValues, kPanBlocks },
    { kTypeSlew, 1, "Slew", 5, 5, kSlewPorts, 5, kSlewValues, kSlewBlocks },
    { kTypeMult, 1, "Multiply", 9, 9, kMultPorts, 1, kMultValues, kMultBlocks },
    { kTypeComp, 1, "Compress", 9, 9, kCompPorts, 9, kCompValues, kCompBlocks },
    { kTypeQuant, 1, "Quantize", 4, 4, kQuantPorts, 2, kQuantValues, kQuantBlocks },
    { kTypeCmp, 1, "Compare", 3, 3, kCmpPorts, 1, kCmpValues, kCmpBlocks },
    { kTypeFlip, 1, "Flip Flop", 2, 2, kFlipPorts, 0, nullptr, kFlipBlocks },
    { kTypeRect, 1, "Rectify", 3, 3, kInvBiasPorts, 1, kBiasValues, kInvBiasBlocks },
    { kTypeMidiNote, 1, "Midi Note", 18, 18, kMidiNotePorts, 8, kMidiNoteValues, kMidiNoteBlocks },
    { kTypeSteps, 1, "Steps", 3, 3, kStepsPorts, 2, kStepsValues, kStepsBlocks },
    { kTypeCvMix, 1, "CV Mixer", 17, 17, kCvMixPorts, 10, kCvMixValues, kCvMixBlocks },
    { kTypeTapCv, 1, "Tap CV", 4, 4, kTapCvPorts, 4, kTapCvValues, kTapCvBlocks },
    { kTypeCrush, 1, "Bit Crush", 3, 3, kCrushPorts, 2, kCrushValues, kCrushBlocks },
    { kTypeBalance, 1, "Balance", 7, 7, kBalPorts, 2, kBalValues, kBalBlocks },
    { kTypeInSw, 1, "In Sw", 18, 18, kInSwPorts, 2, kSwValues, kInSwBlocks },
    { kTypeOutSw, 1, "Out Sw", 18, 18, kOutSwPorts, 2, kSwValues, kOutSwBlocks },
    { kTypeMidiCc, 1, "Midi CC", 1, 1, kMidiCcPorts, 3, kMidiCcValues, kMidiCcBlocks },
    { kTypeRingMod, 1, "Ring Mod", 6, 6, kRingPorts, 6, kRingValues, kRingBlocks },
    { kTypeTremolo, 1, "Tremolo", 7, 7, kTremPorts, 5, kTremValues, kTremBlocks },
    { kTypePhaser, 1, "Phaser", 9, 9, kPhasePorts, 7, kPhaseValues, kPhaseBlocks },
    { kTypeChorus, 1, "Chorus", 9, 9, kChorusPorts, 7, kChorusValues, kChorusBlocks },
    { kTypeFlanger, 1, "Flanger", 10, 10, kFlangerPorts, 8, kFlangerValues, kFlangerBlocks },
    { kTypeReverb, 1, "Reverb", 9, 9, kReverbPorts, 7, kReverbValues, kReverbBlocks },
    { kTypeVibrato, 1, "Vibrato", 7, 7, kVibPorts, 5, kVibValues, kVibBlocks },
    { kTypeGate, 1, "Gate", 8, 8, kGatePorts, 7, kGateValues, kGateBlocks },
    { kTypeEnvFilter, 1, "Env Filt", 8, 8, kEnvFiltPorts, 7, kEnvFiltValues, kEnvFiltBlocks },
    { kTypeFuzz, 1, "Fuzz", 4, 4, kDistPorts, 3, kFuzzValues, kDistBlocks },
    { kTypeOverdrive, 1, "OD Dist", 4, 4, kDistPorts, 3, kOdValues, kDistBlocks },
    { kTypeCabinet, 1, "Cabinet", 4, 4, kCabPorts, 2, kCabValues, kCabBlocks },
    { kTypeModDelay, 1, "Mod Delay", 10, 10, kModDelPorts, 10, kModDelValues, kModDelBlocks },
    { kTypeMultiFilter, 1, "Multi Flt", 5, 5, kMFiltPorts, 4, kMFiltValues, kMFiltBlocks },
    { kTypeToneControl, 1, "Tone Ctl", 10, 10, kToneCtlPorts, 8, kToneCtlValues, kToneCtlBlocks },
    { kTypeAllPass, 1, "All Pass", 4, 4, kAllPassPorts, 3, kAllPassValues, kAllPassBlocks },
    { kTypeStereoSpread, 1, "St Spread", 6, 6, kSpreadPorts, 3, kSpreadValues, kSpreadBlocks },
    { kTypeBitMod, 1, "Bit Mod", 3, 3, kBitModPorts, 1, kBitModValues, kBitModBlocks },
    { kTypeDiffuser, 1, "Diffuser", 7, 7, kDiffPorts, 5, kDiffValues, kDiffBlocks },
    { kTypePitchShift, 1, "Pitch Shf", 3, 3, kShiftPorts, 1, kShiftValues, kShiftBlocks },
    { kTypeOnset, 1, "Onset", 4, 4, kOnsetPorts, 2, kOnsetValues, kOnsetBlocks },
    { kTypePitchDet, 1, "Pitch Det", 4, 4, kPitchDetPorts, 1, kPitchDetValues, kPitchDetBlocks },
    { kTypeCvDelay, 1, "CV Delay", 3, 3, kCvDelPorts, 1, kCvDelValues, kCvDelBlocks },
    { kTypeLooper, 1, "Looper", 13, 13, kLoopPorts, 14, kLooperValues, kLoopBlocks },
    { kTypeCvLoop, 1, "CV Loop", 13, 13, kLoopPorts, 14, kCvLoopValues, kLoopBlocks },
    { kTypeRhythm, 1, "Rhythm", 5, 5, kRhythmPorts, 3, kRhythmValues, kRhythmBlocks },
    { kTypeGranular, 1, "Granular", 14, 14, kGranPorts, 11, kGranValues, kGranBlocks },
    { kTypeMidiBend, 1, "Midi Bend", 1, 1, kMidiBendPorts, 1, kMidiBendValues, kMidiBendBlocks },
    { kTypeMidiPress, 1, "Midi Press", 1, 1, kMidiBendPorts, 1, kMidiBendValues, kMidiPressBlocks },
    { kTypeMidiCcOut, 1, "CC Out", 1, 1, kMidiCcOutPorts, 3, kMidiCcOutValues, kMidiCcOutBlocks },
    { kTypeMidiPcOut, 1, "PC Out", 2, 2, kMidiPcOutPorts, 2, kMidiPcOutValues, kMidiPcOutBlocks },
    { kTypeMidiNoteOut, 1, "Note Out", 3, 3, kMidiNoteOutPorts, 2, kMidiNoteOutValues, kMidiNoteOutBlocks },
    { kTypeMidiClockOut, 1, "Clk Out", 4, 4, kMidiClockOutPorts, 4, kMidiClockOutValues, kMidiClockOutBlocks },
    { kTypeUiButton, 1, "UI Button", 2, 2, kUiButtonPorts, 1, kUiButtonValues, kUiButtonBlocks },
    { kTypeAliaser, 1, "Aliaser", 3, 3, kAliaserPorts, 1, kAliaserValues, kAliaserBlocks },
    { kTypeSampler, 1, "Sampler", 11, 11, kSamplerPorts, 11, kSamplerValues, kSamplerBlocks },
    { kTypePatternNotes, 1, "Pat Notes", 12, 12, kPatternNotesPorts, 2, kPatternNotesValues, kPatternNotesBlocks },
    { kTestTypeSource, 1, "test.source", 1, 1, kSourcePorts, 1, kSourceValues, kSourceBlocks },
    { kTestTypeGain, 1, "test.gain", 2, 2, kGainPorts, 2, kGainValues, kGainBlocks },
    { kTestTypeSink, 1, "test.sink", 1, 1, kSinkPorts, 0, nullptr, kSinkBlocks },
    { kTestTypeWide, 1, "test.wide", 4, 4, kWidePorts, 0, nullptr, kWideBlocks },
    // Legacy types: kept so that saved patches still load and play, but outside the catalog (after the
    // test types) so the chooser no longer offers them. CV Filter is now Slew with Mode = Filter;
    // Aud Inv, Aud InSw and Aud OutSw are the same as Inverter, In Sw and Out Sw.
    { kTypeCvFilt, 1, "CV Filter", 5, 5, kCvFiltPorts, 4, kCvFiltValues, kCvFiltBlocks },
    { kTypeAudInv, 1, "Aud Inv", 2, 2, kInvPorts, 0, nullptr, kInvBlocks },
    { kTypeAudInSw, 1, "Aud InSw", 18, 18, kInSwPorts, 2, kSwValues, kInSwBlocks },
    { kTypeAudOutSw, 1, "Aud OutSw", 18, 18, kOutSwPorts, 2, kSwValues, kOutSwBlocks },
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

// ------------------------------------------------------------------------------------------ categories
const char* categoryName(ModuleCategory category)
{
    static const char* const names[static_cast<int>(ModuleCategory::kCount)] = { "Interface", "Analysis", "Audio", "CV",
                                                                                  "Effects" };
    const int i = static_cast<int>(category);
    return (i >= 0 && i < static_cast<int>(ModuleCategory::kCount)) ? names[i] : "";
}

ModuleCategory categoryOf(uint16_t typeId)
{
    switch (typeId)
    {
        case kTypeOutput: case kTypeAudioIn: case kTypeMidiNote: case kTypeMidiCc: case kTypeMidiBend:
        case kTypeMidiPress: case kTypeMidiCcOut: case kTypeMidiPcOut: case kTypeMidiNoteOut:
        case kTypeMidiClockOut: case kTypeUiButton: case kTypePatternNotes: case kTypeTrkClk:
            return ModuleCategory::kInterface;
        case kTypeEnv: case kTypeOnset: case kTypePitchDet:
            return ModuleCategory::kAnalysis;
        case kTypeLfo: case kTypeAdsr: case kTypeValue: case kTypeClock: case kTypeSeq: case kTypeTrigger:
        case kTypeSampleHold: case kTypeRandom: case kTypeSlew: case kTypeMult: case kTypeQuant: case kTypeCmp:
        case kTypeFlip: case kTypeRect: case kTypeSteps: case kTypeCvMix: case kTypeTapCv: case kTypeCvDelay:
        case kTypeCvLoop: case kTypeRhythm: case kTypeCvFilt:
            return ModuleCategory::kCv;
        case kTypeComp: case kTypeRingMod: case kTypeTremolo: case kTypePhaser: case kTypeChorus:
        case kTypeFlanger: case kTypeReverb: case kTypeVibrato: case kTypeGate: case kTypeEnvFilter:
        case kTypeFuzz: case kTypeOverdrive: case kTypeCabinet: case kTypeModDelay: case kTypeToneControl:
            return ModuleCategory::kEffects;
        default:
            return ModuleCategory::kAudio;
    }
}

namespace
{
// Display order of the catalog: category, then name (no case). Built on first use.
constexpr uint8_t kMaxCatalog = 96;
uint8_t gDisplayOrder[kMaxCatalog];
uint8_t gDisplayPosition[kMaxCatalog];
uint8_t gCategoryFirst[static_cast<int>(ModuleCategory::kCount)];
bool gDisplayBuilt = false;

int lowerCompare(const char* a, const char* b)
{
    while (*a != '\0' && *b != '\0')
    {
        int ca = *a, cb = *b;
        ca = (ca >= 'A' && ca <= 'Z') ? ca + 32 : ca;
        cb = (cb >= 'A' && cb <= 'Z') ? cb + 32 : cb;
        if (ca != cb)
        {
            return ca - cb;
        }
        ++a;
        ++b;
    }
    return static_cast<int>(static_cast<unsigned char>(*a)) - static_cast<int>(static_cast<unsigned char>(*b));
}

bool listedBefore(uint8_t a, uint8_t b)
{
    const int ca = static_cast<int>(categoryOf(kTypes[a].typeId)), cb = static_cast<int>(categoryOf(kTypes[b].typeId));
    if (ca != cb)
    {
        return ca < cb;
    }
    return lowerCompare(kTypes[a].name, kTypes[b].name) < 0;
}

void buildDisplayOrder()
{
    if (gDisplayBuilt)
    {
        return;
    }
    const uint8_t n = catalogCount() < kMaxCatalog ? catalogCount() : kMaxCatalog;
    for (uint8_t i = 0; i < n; ++i)
    {
        gDisplayOrder[i] = i;
    }
    for (uint8_t i = 1; i < n; ++i) // insertion sort: the catalog is small and this runs once
    {
        const uint8_t v = gDisplayOrder[i];
        int j = i - 1;
        while (j >= 0 && listedBefore(v, gDisplayOrder[j]))
        {
            gDisplayOrder[j + 1] = gDisplayOrder[j];
            --j;
        }
        gDisplayOrder[j + 1] = v;
    }
    for (uint8_t c = 0; c < static_cast<uint8_t>(ModuleCategory::kCount); ++c)
    {
        gCategoryFirst[c] = 0;
    }
    int last = -1;
    for (uint8_t p = 0; p < n; ++p)
    {
        gDisplayPosition[gDisplayOrder[p]] = p;
        const int c = static_cast<int>(categoryOf(kTypes[gDisplayOrder[p]].typeId));
        if (c != last)
        {
            gCategoryFirst[c] = p;
            last = c;
        }
    }
    gDisplayBuilt = true;
}
} // namespace

const ModuleTypeDescriptor* catalogDisplayAt(uint8_t position)
{
    buildDisplayOrder();
    return position < catalogCount() && position < kMaxCatalog ? &kTypes[gDisplayOrder[position]] : nullptr;
}

uint8_t catalogDisplayPosition(uint8_t registryIndex)
{
    buildDisplayOrder();
    return registryIndex < catalogCount() && registryIndex < kMaxCatalog ? gDisplayPosition[registryIndex] : 0;
}

ModuleCategory catalogDisplayCategory(uint8_t position)
{
    const ModuleTypeDescriptor* t = catalogDisplayAt(position);
    return t != nullptr ? categoryOf(t->typeId) : ModuleCategory::kAudio;
}

uint8_t categoryFirstPosition(ModuleCategory category)
{
    buildDisplayOrder();
    const int c = static_cast<int>(category);
    return c >= 0 && c < static_cast<int>(ModuleCategory::kCount) ? gCategoryFirst[c] : 0;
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

static bool optionMatches(const ModuleRecord* rec, const ModuleTypeDescriptor& type, ValueKey key,
                          uint32_t mask)
{
    if (key == 0)
    {
        return true;
    }
    const float f = recordValue(rec, type, key);
    const int v = f < 0.0f ? 0 : (f > 31.0f ? 31 : static_cast<int>(f + 0.5f));
    return ((mask >> v) & 1u) != 0;
}

bool blockPresent(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t block)
{
    if (block >= type.blockCount)
    {
        return false;
    }
    const BlockDescriptor& b = type.blocks[block];
    return optionMatches(rec, type, b.optionKey, b.optionMask) &&
           optionMatches(rec, type, b.optionKey2, b.optionMask2);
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
        if (key != 0 && (type.blocks[i].optionKey == key || type.blocks[i].optionKey2 == key))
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
            if (b.optionKey2 != 0)
            {
                const ValueDescriptor* o2 = findValue(t, b.optionKey2);
                if (o2 == nullptr || o2->kind != ValueKind::kOption || b.optionMask2 == 0)
                {
                    return false;
                }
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
            if (v.kind == ValueKind::kOption && !v.noteName && !v.numeric && (v.choices == nullptr || v.choiceCount == 0))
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
