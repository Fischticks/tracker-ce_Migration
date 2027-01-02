#include "ModularAudio.h"

#ifdef MODULAR_INSTRUMENT

#include "PatchEngine.h"
#include <new>
#include <cmath>
#include "../seq/PatternHost.h"
#include "../seq/PatternSelection.h"
#include "../master/MasterChain.h"
#include <type_traits>

#include "Audio.h"
#include "mtAudioEngine.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "ampLogarythmicValues.h"
#include "../seq/TrackerPatternAdapter.h"

namespace modular::audio
{

namespace
{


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
// Final mixer slots 2 and 3 are unused legacy slots (see AudioOutput::FinalMixInputs).
constexpr int kModularInstrumentMixerInput = 2;

// The oscilloscope picture of the Master page (the Tracker's waveform control reads it); filled only while shown.
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) master::ScopeImage gScopeSpectrum;
static_assert(std::is_trivially_default_constructible<master::ScopeImage>::value,
              "the scope picture sits in external RAM noinit and must not need a static constructor");
static_assert(sizeof(Work) + sizeof(gScopeSpectrum) + sizeof(gDelayPool) + sizeof(gPatternMem) + sizeof(gPatternBankMem) + sizeof(gPatternHostMem) + 128 <=
                MODULAR_ENGINE_RESERVE,
              "engine working memory exceeds the reserved space");
seq::PatternData* gPatternData[2] = { nullptr, nullptr };
seq::Bank* gPatternBank[2] = { nullptr, nullptr };
uint8_t gPatternShown = 0; // the copy the audio side plays
uint32_t gPatternHash = 0;
uint8_t gPatternPoll = 0;
constexpr uint8_t kSrcNone = 0, kSrcSequential = 1, kSrcSong = 2;
uint32_t gBoundarySeen = 0;
bool gSongQueued = false;
uint8_t gQueuedSrc = kSrcNone;
uint8_t gQueuedNumber = 0;
uint32_t gQueuedHash = 0;
uint32_t gSelectionHash = 0;
bool gSelectionLoaded = false;
int16_t gLastRow0 = -1;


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
        const uint16_t patternCount = (gPatternHost != nullptr ? gPatternHost->runBlock(patternTempo(), (sequencer.isPlay() && (sequencer.modularSelectionPlaying() ? gSelectionLoaded : !gSelectionLoaded)),
                                                            AUDIO_BLOCK_SAMPLES, AUDIO_SAMPLE_RATE_EXACT, patternEvents,
                                                            seq::kMaxBlockEvents) : uint16_t(0));
        gEngine.setPatternEvents(patternEvents, patternCount);
        if (gPatternHost != nullptr && gPatternHost->running())
        {
            // The pattern editor's playhead follows the modular sequencer.
            for (uint8_t t = 0; t < kAllTracks; ++t)
            {
                sequencer.modularSetPlayhead(t, static_cast<uint16_t>(gPatternHost->playheadRow(t) + (sequencer.modularSelectionPlaying() ? sequencer.modularSelection().firstStep : 0)), gPatternHost->playheadMicroStep(t));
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

// Following the Tracker's queued switches (song mode and the sequential switch of the Pattern page): the next
// pattern is converted into the idle buffer and queued in the host, which starts it at the master boundary; when the
// boundary has passed, the Tracker side catches up (Sequencer::modularSongBoundary / modularSequentialBoundary).
// While a pattern is queued both buffers are in use, so edits wait. Selection play (and loop) converts the selected
// rows into a short pattern of their own.
uint32_t selectionSignature()
{
    const Sequencer::strSelection& s = sequencer.modularSelection();
    return 0x51E1EC7u ^ (static_cast<uint32_t>(s.firstStep) << 24) ^ (static_cast<uint32_t>(s.lastStep) << 16) ^
           (static_cast<uint32_t>(s.firstTrack) << 8) ^ static_cast<uint32_t>(s.lastTrack) ^
           (sequencer.modularSelectionLooped() ? 0x80000000u : 0u);
}

void convertForHost(const Sequencer::strPattern& src, uint8_t buffer, bool master, bool selection)
{
    seq::convertTrackerPattern(src, *gPatternData[buffer], master);
    if (selection)
    {
        const Sequencer::strSelection& sel = sequencer.modularSelection();
        seq::applySelection(*gPatternData[buffer], sel.firstTrack, sel.lastTrack, sel.firstStep, sel.lastStep);
    }
    seq::buildBank(*gPatternData[buffer], *gPatternBank[buffer]);
}

float groupLevel(uint8_t group)
{
    return gEngine.groupLevel(group);
}

// The Master page's group volumes and mutes (stored in the project as the Tracker's track volumes and mutes).
void updateGroups()
{
    for (uint8_t g = 0; g < kGroups; ++g)
    {
        gEngine.setGroupGain(g, mtProject.values.trackMute[g] != 0 ? 0.0f : mixAmpLogValues[mtProject.values.trackVolume[g]]);
    }
    // the master compressor (stored in the project, see master/MasterChain.h)
    const master::CompressorValues c = master::compressorValues(mtProject.values.perfTracksState);
    gEngine.setMasterCompressor(c.thresholdDb, c.ratio, c.attackMs, c.releaseMs, c.makeup, c.mix);

    // saturation and limiter: the Master page's Saturation and Limiter screens (the project's values of the Tracker)
    static uint16_t sAttack = 0, sThreshold = 0xFFFF;
    static float sRelease = -1.0f, sCa = 0.0f, sCr = 0.0f, sThr = 1.0f;
    static uint8_t sMode = 0xFF;
    const uint16_t attack = mtProject.values.limiterAttack;
    const float release = mtProject.values.limiterRelease;
    const uint16_t threshold = mtProject.values.limiterThreshold;
    const uint8_t mode = mtProject.values.limiterMode;
    if (attack != sAttack || release != sRelease || threshold != sThreshold || mode != sMode)
    {
        sAttack = attack;
        sRelease = release;
        sThreshold = threshold;
        sMode = mode;
        const float a = attack < 1 ? 1.0f : static_cast<float>(attack);
        const float r = release < 1.0f ? 1.0f : release;
        if (mode == limiterModeHard)
        {
            sCa = a / 1000.0f; // as the Tracker's limiter: a fraction of the gap per sample
            sCr = r / 1000.0f;
        }
        else
        {
            sCa = 1.0f - std::exp(-2.2f * (1000.0f / (44100.0f * a)));
            sCr = 1.0f - std::exp(-2.2f * (1000.0f / (44100.0f * r)));
        }
        const uint32_t idx = threshold >= 32767 ? 100u : (static_cast<uint32_t>(threshold) * 100u) / 32767u;
        sThr = static_cast<float>(limiterThresholdValues[idx]) / 32767.0f;
    }
    gEngine.setMasterDynamics(mtProject.values.saturationType, sThr, sCa, sCr);
}

void scopeSet(bool on, uint8_t source, uint8_t decimate)
{
    gEngine.setScope(on, source, decimate);
}
const int8_t* scopeData()
{
    return gEngine.scopeData();
}
float limiterGain()
{
    return gEngine.limiterGain();
}
void* scopeSpectrum()
{
    return &gScopeSpectrum;
}
uint16_t scopeWritePos()
{
    return gEngine.scopeWritePos();
}

void updatePattern()
{
    updateGroups();
    if (gPatternHost == nullptr)
    {
        return;
    }
    const bool selection = sequencer.modularSelectionPlaying();
    const bool armed = sequencer.modularSequentialArmed();
    const bool song = sequencer.modularSongPlaying() && !selection;
    const uint8_t want = armed ? kSrcSequential : (song ? kSrcSong : kSrcNone);
    const uint32_t count = gPatternHost->boundaryCount();
    if (gPatternHost->running())
    {
        const int16_t row0 = static_cast<int16_t>(gPatternHost->playheadRow(0));
        if (row0 != gLastRow0)
        {
            gLastRow0 = row0;
            sequencer.modularGlobalStep(); // the Tracker's per-row callback (arms the sequential switch, ...)
        }
    }
    else
    {
        gLastRow0 = -1;
    }
    if (count != gBoundarySeen)
    {
        gBoundarySeen = count;
        if (selection)
        {
            sequencer.modularSelectionEnd(); // a selection played once has reached its end
        }
        else if (gSongQueued)
        {
            gPatternShown ^= 1; // the queued buffer is the one playing now
            gPatternHash = gQueuedHash;
            const uint8_t src = gQueuedSrc;
            gSongQueued = false;
            gQueuedSrc = kSrcNone;
            if (src == kSrcSequential) sequencer.modularSequentialBoundary();
            else sequencer.modularSongBoundary();
        }
        else if (song)
        {
            sequencer.modularSongBoundary(); // nothing was ready in time: stops like the Tracker
        }
    }
    if (!selection && gSelectionLoaded)
    {
        gSelectionLoaded = false; // the selection is over: the normal pattern is converted again below
        gSelectionHash = 0;
        gPatternHash = ~gPatternHash;
    }
    gPatternHost->setOneShot(selection && !sequencer.modularSelectionLooped());
    if (gPatternHost->requestPending())
    {
        return;
    }
    if (selection)
    {
        const uint32_t sig = selectionSignature() ^ hashPattern(*sequencer.getActualPattern());
        if (!gSelectionLoaded || sig != gSelectionHash)
        {
            const uint8_t idle = gPatternShown ^ 1;
            convertForHost(*sequencer.getActualPattern(), idle, false, true);
            if (gPatternHost->request(gPatternData[idle], gPatternBank[idle], false))
            {
                gPatternShown = idle;
                gSelectionHash = sig;
                gSelectionLoaded = true;
            }
        }
        return;
    }
    if (gSongQueued && gQueuedSrc != want)
    {
        // Loop pressed, the switch was cancelled or re-armed: drop what was queued (the Tracker's target changed).
        if (gPatternHost->request(nullptr, nullptr, seq::PatternHost::Switch::kCancelQueue))
        {
            gSongQueued = false;
            gQueuedSrc = kSrcNone;
        }
        return;
    }
    if (gSongQueued && gQueuedSrc == kSrcSequential && gQueuedNumber != sequencer.sequencialSwitch_GetNext())
    {
        if (gPatternHost->request(nullptr, nullptr, seq::PatternHost::Switch::kCancelQueue))
        {
            gSongQueued = false;
            gQueuedSrc = kSrcNone;
        }
        return;
    }
    if (want != kSrcNone && !gSongQueued)
    {
        uint8_t number = 0;
        const Sequencer::strPattern* next = want == kSrcSequential ? sequencer.modularNextSequentialPattern(&number)
                                                                   : sequencer.modularNextSongPattern(&number);
        if (next != nullptr)
        {
            const uint8_t idle = gPatternShown ^ 1;
            const bool master = want == kSrcSong; // after a sequential switch the Tracker leaves song mode
            convertForHost(*next, idle, master, false);
            if (gPatternHost->request(gPatternData[idle], gPatternBank[idle], seq::PatternHost::Switch::kQueued))
            {
                gSongQueued = true;
                gQueuedSrc = want;
                gQueuedNumber = number;
                gQueuedHash = hashPattern(*next) ^ (master ? 0x9E3779B9u : 0u);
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
    // The playing pattern needs a master boundary while a switch is pending; otherwise the tracks run free.
    const bool master = song || armed;
    const uint32_t h = hashPattern(*sequencer.getActualPattern()) ^ (master ? 0x9E3779B9u : 0u);
    if (h == gPatternHash)
    {
        return;
    }
    const uint8_t idle = gPatternShown ^ 1;
    convertForHost(*sequencer.getActualPattern(), idle, master, false);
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

    // BISECT CANDIDATE (Stage 34b): the stream goes back to the final mixer slot of Stage 32 while the boot hang is
    // being diagnosed; the Tracker master chain (limiter, EQ) is therefore bypassed for the moment.
    AudioOutput* output = engine.getAudioOutput();
    for (int channel = 0; channel < AudioOutput::OutputChannels::kChannelsCount; ++channel)
    {
        auto* mixer = output->getFinalMixer(static_cast<AudioOutput::OutputChannels>(channel));
        mixer->gain(kModularInstrumentMixerInput, 1.0f);
        gConnections[channel] = new AudioConnection(&gStream, channel, mixer, kModularInstrumentMixerInput);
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

bool loopInfo(model::ModuleId id, PatchEngine::LoopInfo* out) { return gEngine.loopInfo(id, out); }
bool loopRestoreBegin(model::ModuleId id) { return gEngine.loopRestoreBegin(id); }
void loopRestoreApply(model::ModuleId id, uint32_t filled) { gEngine.loopRestoreApply(id, filled); }

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
