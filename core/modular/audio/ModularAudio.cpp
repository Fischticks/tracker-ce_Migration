#include "ModularAudio.h"

#ifdef MODULAR_INSTRUMENT

#include "PatchEngine.h"

#include "Audio.h"
#include "mtAudioEngine.h"

namespace modular::audio
{

namespace
{

// Final mixer slots 2 and 3 are unused legacy slots (see AudioOutput::FinalMixInputs).
constexpr int kModularInstrumentMixerInput = 2;

// Working memory lives in external RAM (space reserved out of sample memory, see mtStructs.h).
__attribute__((section(".noinit.$EXTERNAL_RAM"), aligned(32), used)) Work gWork;
static_assert(sizeof(Work) <= 128 * 1024, "engine working memory exceeds the reserved space");

PatchEngine gEngine;

class ModularAudioStream : public AudioStream
{
  public:
    ModularAudioStream()
      : AudioStream(0, nullptr)
    {
    }

    void start() { active = true; }

    void update() override
    {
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

} // namespace

void begin()
{
    gEngine.begin(&gWork, AUDIO_SAMPLE_RATE_EXACT);

    gStream.start();

    AudioOutput* output = engine.getAudioOutput();
    for (int channel = 0; channel < AudioOutput::OutputChannels::kChannelsCount; ++channel)
    {
        auto* mixer = output->getFinalMixer(static_cast<AudioOutput::OutputChannels>(channel));
        mixer->gain(kModularInstrumentMixerInput, 1.0f);
        gConnections[channel] =
          new AudioConnection(&gStream, channel, mixer, kModularInstrumentMixerInput);
    }
}

void sync(const model::PatchModel& patch)
{
    gEngine.sync(patch);
}

} // namespace modular::audio

#endif // MODULAR_INSTRUMENT
