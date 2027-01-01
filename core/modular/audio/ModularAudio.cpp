#include "ModularAudio.h"

#ifdef MODULAR_INSTRUMENT

#include "PatchEngine.h"
#include <new>
#include "../seq/PatternHost.h"

#include "Audio.h"
#include "mtAudioEngine.h"
#include "mtSequencer.h"
#include "mtStructs.h"

namespace modular::audio
{

namespace
{

// Final mixer slots 2 and 3 are unused legacy slots (see AudioOutput::FinalMixInputs).
constexpr int kModularInstrumentMixerInput = 2;

// Working memory lives in external RAM (space reserved out of sample memory, see mtStructs.h).
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) Work gWork;
// Delay lines: 16-bit samples, a few fixed slots (see PatchEngine.h).
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) int16_t gDelayPool[kDelayPoolSamples];
// The pattern sequencer: the pattern being played and its timing tables (the pattern editor and storage come later).
// (raw storage, because the types have default member values and the noinit section cannot be initialised;
// they are constructed in begin()).
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternMem[sizeof(seq::PatternData)];
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternBankMem[sizeof(seq::Bank)];
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternHostMem[sizeof(seq::PatternHost)];
static_assert(sizeof(Work) + sizeof(gDelayPool) + sizeof(gPatternMem) + sizeof(gPatternBankMem) + sizeof(gPatternHostMem) + 128 <=
                MODULAR_ENGINE_RESERVE,
              "engine working memory exceeds the reserved space");
seq::PatternHost* gPatternHost = nullptr; // in external RAM (gPatternHostMem), keeps the tightly packed DTC free

// TEMPORARY TEST SCAFFOLDING until the Pattern screen exists: a built-in polymetric demo pattern on instrument
// slots 1-4, played when the Tracker transport plays. Add Pattern Notes modules for slots 1-4 to hear it.
void buildDemoPattern(seq::PatternData& p)
{
    using namespace seq;
    p = PatternData();
    p.cfg.tracks = 4;
    p.cfg.masterLength = 64; // 4 bars of 16th notes
    auto set = [&](uint8_t t, uint16_t row, uint8_t note, uint8_t slot, uint8_t gate = 0, uint8_t vel = kVelocityDefault) {
        Step& s = p.step[t][row];
        s.note = note;
        s.slot = slot;
        s.velocity = vel;
        if (gate != 0)
        {
            s.fx[0].type = static_cast<uint8_t>(FxType::kGate);
            s.fx[0].value = gate;
        }
    };
    // Track 1 (slot 1): a bass line over 16 rows.
    p.cfg.track[0].length = 16;
    const uint8_t bass[16] = { 36, 0, 0, 36, 0, 39, 0, 0, 41, 0, 0, 43, 0, 0, 39, 0 };
    for (uint16_t r = 0; r < 16; ++r)
        if (bass[r] != 0) set(0, r, bass[r], 0, 48, r % 4 == 0 ? 120 : 96);
    // Track 2 (slot 2): an arpeggio over 12 rows (against 16: the patterns realign every 48 rows).
    p.cfg.track[1].length = 12;
    const uint8_t arp[12] = { 60, 63, 67, 72, 67, 63, 60, 63, 67, 70, 67, 63 };
    for (uint16_t r = 0; r < 12; ++r) set(1, r, arp[r], 1, 32, 80);
    // Track 3 (slot 3): a held chime every 5 rows, at 3/4 scale.
    p.cfg.track[2].length = 5;
    p.cfg.track[2].scale = 4;
    set(2, 0, 79, 2, 0, 90);
    set(2, 3, 76, 2, 0, 70);
    // Track 4 (slot 4): a ping-pong melody with Chance.
    p.cfg.track[3].length = 8;
    p.cfg.track[3].direction = Direction::kPingPong;
    const uint8_t mel[8] = { 72, 0, 74, 0, 76, 79, 0, 76 };
    for (uint16_t r = 0; r < 8; ++r)
    {
        if (mel[r] == 0) continue;
        set(3, r, mel[r], 3, 40, 85);
        p.step[3][r].fx[1].type = static_cast<uint8_t>(FxType::kChance);
        p.step[3][r].fx[1].value = 75;
    }
}

PatchEngine gEngine;

// The Sampler module reads the sample pool: slot n is mtProject.instrument[n] / sampleMemory[n] (the
// Tracker CE slot structure, holding plain samples). Streamed samples are not available to the module.
bool lookupPoolSample(uint8_t slot, SampleRef* out)
{
    if (slot >= kSampleInstrumentsCount)
    {
        return false;
    }
    const auto& instrument = mtProject.instrument[slot];
    const auto& memory = mtProject.sampleMemory[slot];
    if (!instrument.isActive || memory.isStreamed)
    {
        return false;
    }
    const int16_t* left = memory.address[strSampleMemory::kLeft] != nullptr ? memory.address[strSampleMemory::kLeft]
                                                                           : instrument.sample.address;
    uint32_t frames = instrument.sample.length;
    if (memory.ramFrames != 0 && memory.ramFrames < frames)
    {
        frames = memory.ramFrames;
    }
    if (left == nullptr || frames == 0)
    {
        return false;
    }
    out->left = left;
    out->right = memory.isStereo ? memory.address[strSampleMemory::kRight] : nullptr;
    out->frames = frames;
    return true;
}

class ModularAudioStream : public AudioStream
{
  public:
    ModularAudioStream()
      : AudioStream(2, inputQueue)
    {
    }

    void start() { active = true; }

  private:
    audio_block_t* inputQueue[2] = {};

  public:

    void update() override
    {
        // Line input for the Audio Input module, and the Tracker's tempo and transport for the
        // Tracker Clock module.
        audio_block_t* inL = receiveReadOnly(0);
        audio_block_t* inR = receiveReadOnly(1);
        float* fin[2] = { gEngine.audioInput(0), gEngine.audioInput(1) };
        audio_block_t* blocks[2] = { inL, inR };
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < AUDIO_BLOCK_SAMPLES; ++i)
            {
                fin[ch][i] = blocks[ch] != nullptr ? blocks[ch]->data[i] * (1.0f / 32768.0f) : 0.0f;
            }
            if (blocks[ch] != nullptr)
            {
                release(blocks[ch]);
            }
        }
        gEngine.setTransport(sequencer.getCurrentTempo(), sequencer.isPlay(), sequencer.modularMidiPulses,
                             sequencer.modularMidiStartSerial);
        // The pattern sequencer follows the Tracker transport and tempo; its notes reach the Pattern Notes modules.
        seq::PatternEvent patternEvents[seq::kMaxBlockEvents];
        const uint16_t patternCount = (gPatternHost != nullptr ? gPatternHost->runBlock(sequencer.getCurrentTempo(), sequencer.isPlay(),
                                                            AUDIO_BLOCK_SAMPLES, AUDIO_SAMPLE_RATE_EXACT, patternEvents,
                                                            seq::kMaxBlockEvents) : uint16_t(0));
        gEngine.setPatternEvents(patternEvents, patternCount);

        audio_block_t* left = allocate();
        audio_block_t* right = allocate();
        if (left == nullptr || right == nullptr)
        {
            if (left) release(left);
            if (right) release(right);
            return;
        }
        float fl[kBlockSamples];
        float fr[kBlockSamples];
        gEngine.render(fl, fr, AUDIO_BLOCK_SAMPLES);
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; ++i)
        {
            left->data[i] = static_cast<int16_t>(fl[i] * 32767.0f);
            right->data[i] = static_cast<int16_t>(fr[i] * 32767.0f);
        }
        transmit(left, 0);
        transmit(right, 1);
        release(left);
        release(right);
    }
};

ModularAudioStream gStream;
AudioConnection* gConnections[2];
AudioConnection* gInputConnections[2];

} // namespace

void begin()
{
    gEngine.begin(&gWork, AUDIO_SAMPLE_RATE_EXACT, gDelayPool);
    setSampleLookup(lookupPoolSample);
    seq::PatternData* pattern = new (gPatternMem) seq::PatternData();
    seq::Bank* bank = new (gPatternBankMem) seq::Bank();
    buildDemoPattern(*pattern);
    seq::buildBank(*pattern, *bank);
    gPatternHost = new (gPatternHostMem) seq::PatternHost();
    gPatternHost->setPattern(pattern, bank);

    gStream.start();

    // Line input: the Tracker's I2S input stream (left, right) feeds the Audio Input module.
    AudioInputStream* line = engine.getAudioInput()->getI2sStream();
    gInputConnections[0] = new AudioConnection(line, 0, &gStream, 0);
    gInputConnections[1] = new AudioConnection(line, 1, &gStream, 1);

    AudioOutput* output = engine.getAudioOutput();
    for (int channel = 0; channel < AudioOutput::OutputChannels::kChannelsCount; ++channel)
    {
        auto* mixer = output->getFinalMixer(static_cast<AudioOutput::OutputChannels>(channel));
        mixer->gain(kModularInstrumentMixerInput, 1.0f);
        gConnections[channel] =
          new AudioConnection(&gStream, channel, mixer, kModularInstrumentMixerInput);
    }
}

void onMidiNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on)
{
    gEngine.midiNote(channel, note, velocity, on);
}

void onMidiCc(uint8_t channel, uint8_t controller, uint8_t value)
{
    gEngine.midiCc(channel, controller, value);
}

void onMidiPitchBend(uint8_t channel, uint16_t value)
{
    gEngine.midiPitchBend(channel, value);
}

void onMidiPressure(uint8_t channel, uint8_t value)
{
    gEngine.midiPressure(channel, value);
}

bool popMidiOut(MidiOut* out)
{
    return gEngine.popMidiOut(out);
}

void uiButton(model::ModuleId id, bool down)
{
    gEngine.uiButton(id, down);
}

void sync(const model::PatchModel& patch)
{
    gEngine.sync(patch);
}

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
