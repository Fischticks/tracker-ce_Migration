#ifndef AUDIOENGINE_AUDIOINPUT_H_
#define AUDIOENGINE_AUDIOINPUT_H_

#include "Audio.h"
#include "EffectBus/effectBusConfig.h" // defines EFFECT_BUS

class AudioInput
{
  public:
    enum InputChannels
    {
        kLeft,
        kRight,
        kChannelsCount
    };

    AudioInput();
    AudioEffectDynamics* getGate(InputChannels channel);
    AudioStereoToMono* getStereoToMono();
    // The live input as every monitoring and live-processing destination should read it: after Input Gain with the
    // Effect Bus, otherwise straight from the stereo/mono selector. Recording keeps reading getStereoToMono().
    AudioStream* getLiveSource(InputChannels channel);
    unsigned char getLiveSourceOutput(InputChannels channel);
    AudioRecordQueue* getRecordingQueueI2s(int channel);
    AudioAnalyzeRMS* getRecordingRmsI2s(int channel);
    AudioRecordQueue* getRecordingQueueUsb(int channel);
    AudioAnalyzeRMS* getRecordingRmsUsb(int channel);
    AudioInputStream* getI2sStream();
    AudioInputStream* getUsbStream();
    AudioAnalyzeRMS* getStreamRmsI2s(InputChannels channel);
    AudioAmplifier* getUsbRecordingAmplifier(InputChannels channel);
#ifdef EFFECT_BUS
    AudioAmplifier* getStreamAmplifier(InputChannels channel); // Input Gain of the Effect Bus, before the gate
#endif

  private:
    AudioInputStream i2sStream;
    AudioInputStream usbStream{ true };
    AudioAmplifier usbRecordingAmplifier[InputChannels::kChannelsCount];
    AudioRecordQueue recordingQueueI2s[InputChannels::kChannelsCount];
    AudioAnalyzeRMS recordingRmsI2s[InputChannels::kChannelsCount];
    AudioRecordQueue recordingQueueUsb[InputChannels::kChannelsCount];
    AudioAnalyzeRMS recordingRmsUsb[InputChannels::kChannelsCount];

    // live stream has the setting to pick one of the stereo channels, so it's better to use
    // AudioStereoToMono instead of mixer
    AudioStereoToMono stereoToMono;
#ifdef EFFECT_BUS
    AudioAmplifier streamAmplifier[InputChannels::kChannelsCount];
#endif
    AudioEffectDynamics gate[InputChannels::kChannelsCount];
    AudioAnalyzeRMS streamRms[InputChannels::kChannelsCount];

    std::vector<AudioConnection*> connections;
};

#endif /* AUDIOENGINE_AUDIOINPUT_H_ */
