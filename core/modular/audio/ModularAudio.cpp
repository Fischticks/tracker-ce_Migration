#include "ModularAudio.h"

#ifdef MODULAR_INSTRUMENT

#include "PatchEngine.h"
#include <new>
#include "../seq/PatternHost.h"

#include "Audio.h"
#include "mtAudioEngine.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "../seq/TrackerPatternAdapter.h"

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
// Two copies: the editor's pattern is converted into the idle one and handed to the audio side (see updatePattern).
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternMem[2][sizeof(seq::PatternData)];
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternBankMem[2][sizeof(seq::Bank)];
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) uint8_t gPatternHostMem[sizeof(seq::PatternHost)];
static_assert(sizeof(Work) + sizeof(gDelayPool) + sizeof(gPatternMem) + sizeof(gPatternBankMem) + sizeof(gPatternHostMem) + 128 <=
                MODULAR_ENGINE_RESERVE,
              "engine working memory exceeds the reserved space");
seq::PatternData* gPatternData[2] = { nullptr, nullptr };
seq::Bank* gPatternBank[2] = { nullptr, nullptr };
uint8_t gPatternShown = 0; // the copy the audio side plays
uint32_t gPatternHash = 0;
uint8_t gPatternPoll = 0;

uint32_t hashPattern(const Sequencer::strPattern& p)
{
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&p);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof(p); ++i)
    {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}
seq::PatternHost* gPatternHost = nullptr;

// Pattern BPM of the pattern being played (0 = off) replaces the project tempo on the internal clock.
float patternTempo()
{
    const float project = sequencer.getCurrentTempo();
    if (gPatternHost == nullptr || !sequencer.isSetInternalClock())
    {
        return project;
    }
    const seq::PatternData* active = gPatternHost->activePattern();
    return (active != nullptr && active->bpm != 0) ? static_cast<float>(active->bpm) : project;
} // in external RAM (gPatternHostMem), keeps the tightly packed DTC free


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
        const uint16_t patternCount = (gPatternHost != nullptr ? gPatternHost->runBlock(patternTempo(), sequencer.isPlay(),
                                                            AUDIO_BLOCK_SAMPLES, AUDIO_SAMPLE_RATE_EXACT, patternEvents,
                                                            seq::kMaxBlockEvents) : uint16_t(0));
        gEngine.setPatternEvents(patternEvents, patternCount);
        if (gPatternHost != nullptr && gPatternHost->running())
        {
            // The pattern editor's playhead follows the modular sequencer.
            for (uint8_t t = 0; t < kAllTracks; ++t)
            {
                sequencer.modularSetPlayhead(t, gPatternHost->playheadRow(t), gPatternHost->playheadMicroStep(t));
            }
        }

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

// Song following (song mode): the next pattern of the song is converted into the idle buffer and queued in the
// host, which starts it at the master boundary; when the boundary has passed, the Tracker side catches up
// (Sequencer::modularSongBoundary). While a pattern is queued both buffers are in use, so edits wait.
uint32_t gBoundarySeen = 0;
bool gSongQueued = false;
uint32_t gQueuedHash = 0;

void updatePattern()
{
    if (gPatternHost == nullptr)
    {
        return;
    }
    const bool song = sequencer.modularSongPlaying();
    const uint32_t count = gPatternHost->boundaryCount();
    if (!song)
    {
        gBoundarySeen = count;
        gSongQueued = false;
    }
    else if (count != gBoundarySeen)
    {
        gBoundarySeen = count;
        if (gSongQueued)
        {
            gPatternShown ^= 1; // the queued buffer is the one playing now
            gPatternHash = gQueuedHash;
            gSongQueued = false;
        }
        sequencer.modularSongBoundary();
    }
    if (gPatternHost->requestPending())
    {
        return;
    }
    if (song && !gSongQueued)
    {
        uint8_t number = 0;
        const Sequencer::strPattern* next = sequencer.modularNextSongPattern(&number);
        if (next != nullptr)
        {
            const uint8_t idle = gPatternShown ^ 1;
            seq::convertTrackerPattern(*next, *gPatternData[idle], true);
            seq::buildBank(*gPatternData[idle], *gPatternBank[idle]);
            if (gPatternHost->request(gPatternData[idle], gPatternBank[idle], seq::PatternHost::Switch::kQueued))
            {
                gSongQueued = true;
                gQueuedHash = hashPattern(*next) ^ 0x9E3779B9u;
            }
            return;
        }
    }
    if (gSongQueued)
    {
        return;
    }
    if ((++gPatternPoll & 7) != 0) // the editor changes slowly; hashing the pattern every call is not needed
    {
        return;
    }
    const uint32_t h = hashPattern(*sequencer.getActualPattern()) ^ (song ? 0x9E3779B9u : 0u);
    if (h == gPatternHash)
    {
        return;
    }
    const uint8_t idle = gPatternShown ^ 1;
    seq::convertTrackerPattern(*sequencer.getActualPattern(), *gPatternData[idle], song);
    seq::buildBank(*gPatternData[idle], *gPatternBank[idle]);
    if (gPatternHost->request(gPatternData[idle], gPatternBank[idle], false))
    {
        gPatternShown = idle;
        gPatternHash = h;
    }
}

void begin()
{
    gEngine.begin(&gWork, AUDIO_SAMPLE_RATE_EXACT, gDelayPool);
    setSampleLookup(lookupPoolSample);
    for (int i = 0; i < 2; ++i)
    {
        gPatternData[i] = new (gPatternMem[i]) seq::PatternData();
        gPatternBank[i] = new (gPatternBankMem[i]) seq::Bank();
    }
    // The pattern is the one of the Tracker's pattern editor, converted by updatePattern(); start from its current state.
    seq::convertTrackerPattern(*sequencer.getActualPattern(), *gPatternData[0]);
    seq::buildBank(*gPatternData[0], *gPatternBank[0]);
    gPatternShown = 0;
    gPatternHash = hashPattern(*sequencer.getActualPattern());
    gPatternHost = new (gPatternHostMem) seq::PatternHost();
    gPatternHost->setPattern(gPatternData[0], gPatternBank[0]);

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
