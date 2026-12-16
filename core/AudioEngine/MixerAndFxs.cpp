#include "MixerAndFxs.h"

template<int voicesCount>
MixerAndFxs<voicesCount>::MixerAndFxs()
{

#ifdef EFFECT_BUS
    // The rack sits between the send mixes and the stock effects, so that Reverb and Delay can be moved
    // between sends and the buses can feed them.
    connections.push_back(new AudioConnection(&send1Mixer, 0, &rack, AudioEffectRack::kInSend1));
    connections.push_back(
      new AudioConnection(&synthSend1Mixer, 0, &rack, AudioEffectRack::kInSynthSend1));
    connections.push_back(
      new AudioConnection(&preFxMixer[FxType::kReverb], 0, &rack, AudioEffectRack::kInSend2));
    connections.push_back(
      new AudioConnection(&preFxMixer[FxType::kDelay], 0, &rack, AudioEffectRack::kInSend3));
    for (int bus = 0; bus < fxbus::kBuses; bus++)
    {
        for (int channel = 0; channel < (int)MixerAndFxChannelType::kChannelCount; channel++)
        {
            connections.push_back(new AudioConnection(
              &busMixer[bus][channel], 0, &rack, AudioEffectRack::kInBus + 2 * bus + channel));
        }
    }
    // Stock send effects receive stereo from the rack. Their returns re-enter it for intermediate routing;
    // direct mixer connections below are enabled only when the selected destination is Master.
    connections.push_back(new AudioConnection(
      &rack, AudioEffectRack::kOutReverbLeft, &polyverb, (int)MixerAndFxChannelType::kLeft));
    connections.push_back(new AudioConnection(
      &rack, AudioEffectRack::kOutReverbRight, &polyverb, (int)MixerAndFxChannelType::kRight));
    connections.push_back(new AudioConnection(
      &polyverb, (int)MixerAndFxChannelType::kLeft, &rack, AudioEffectRack::kInReverbReturnLeft));
    connections.push_back(new AudioConnection(
      &polyverb, (int)MixerAndFxChannelType::kRight, &rack, AudioEffectRack::kInReverbReturnRight));

    // The stock delay publishes its right buffer on output 0 and left on output 1;
    // swap its inputs here so the rack receives the original stereo orientation.
    connections.push_back(new AudioConnection(
      &rack, AudioEffectRack::kOutDelayLeft, &shortDelay, 1));
    connections.push_back(new AudioConnection(
      &rack, AudioEffectRack::kOutDelayRight, &shortDelay, 0));
    // Keep the stock delay's established output channel order.
    connections.push_back(new AudioConnection(
      &shortDelay, 0, &rack, AudioEffectRack::kInDelayReturnLeft));
    connections.push_back(new AudioConnection(
      &shortDelay, 1, &rack, AudioEffectRack::kInDelayReturnRight));

    for (int channel = 0; channel < (int)MixerAndFxChannelType::kChannelCount; channel++)
    {
        connections.push_back(new AudioConnection(
          &rack, channel, &tracksAndSendsMixer[channel], TrackAndFxsChannels::kRackChannel));
        connections.push_back(
          new AudioConnection(&tracksAndSendsMixer[channel], 0, &masterFx, channel));
        connections.push_back(new AudioConnection(
          &masterFx, channel, &postMasterMixer[channel], 0));

        // Stock Send FX can return directly to either insertion point. The rack
        // controls these mixer gains so only the selected return path is audible.
        connections.push_back(new AudioConnection(
          &shortDelay, channel, &tracksAndSendsMixer[channel], TrackAndFxsChannels::kDelayChannel));
        connections.push_back(new AudioConnection(
          &polyverb, channel, &tracksAndSendsMixer[channel], TrackAndFxsChannels::kReverbChannel));

        connections.push_back(new AudioConnection(
          &rack, AudioEffectRack::kOutPostReturnLeft + channel, &postMasterMixer[channel], 1));
        connections.push_back(new AudioConnection(
          &shortDelay, channel, &postMasterMixer[channel], 2));
        connections.push_back(new AudioConnection(
          &polyverb, channel, &postMasterMixer[channel], 3));
    }
#else
    connections.push_back(new AudioConnection(
      &preFxMixer[FxType::kReverb], 0, &polyverb, (int)MixerAndFxChannelType::kLeft));
    connections.push_back(new AudioConnection(
      &preFxMixer[FxType::kReverb], 0, &polyverb, (int)MixerAndFxChannelType::kRight));

    connections.push_back(new AudioConnection(&preFxMixer[FxType::kDelay], &shortDelay));
#endif

    for (int channel = 0; channel < (int)MixerAndFxChannelType::kChannelCount; channel++)
    {
        connections.push_back(new AudioConnection(&tracksAndSynthMixer[channel],
                                                  0,
                                                  &tracksAndSendsMixer[channel],
                                                  TrackAndFxsChannels::kDryMixChannel));

        connections.push_back(new AudioConnection(
          &shortDelay, channel, &tracksAndSendsMixer[channel], TrackAndFxsChannels::kDelayChannel));
        connections.push_back(new AudioConnection(
          &polyverb, channel, &tracksAndSendsMixer[channel], TrackAndFxsChannels::kReverbChannel));
        connections.push_back(new AudioConnection(&polyverb, channel, &polyverbRMS[channel], 0));
        connections.push_back(new AudioConnection(&shortDelay, channel, &delayRMS[channel], 0));
        connections.push_back(
          new AudioConnection(&tracksAndSynthMixer[channel], 0, &dryMixRMS[channel], 0));
    }
}

template<int voicesCount>
AudioMixer<MixerAndFxs<voicesCount>::kSendsInputsCount>* MixerAndFxs<voicesCount>::getPreFxMixer(
  FxType type)
{
    return &preFxMixer[type];
}

template<int voicesCount>
AudioMixer<MixerAndFxs<voicesCount>::kTracksAndSynthVoices>*
MixerAndFxs<voicesCount>::getTracksMixer(MixerAndFxChannelType channel)
{
    return &tracksAndSynthMixer[(int)channel];
}

template<int voicesCount>
AudioMixer<MixerAndFxs<voicesCount>::kTrackAndSendsMixerInputs>*
MixerAndFxs<voicesCount>::getTracksAndSendsMixer(MixerAndFxChannelType channel)
{
    return &tracksAndSendsMixer[(int)channel];
}

template<int voicesCount>
AudioEffectShortDelay* MixerAndFxs<voicesCount>::getDelay()
{
    return &shortDelay;
}

template<int voicesCount>
AudioEffectPolyverb* MixerAndFxs<voicesCount>::getPolyverb()
{
    return &polyverb;
}

template<int voicesCount>
AudioAnalyzeRMS* MixerAndFxs<voicesCount>::getDelayRMS(MixerAndFxChannelType channel)
{
    return &delayRMS[(int)channel];
}

template<int voicesCount>
AudioAnalyzeRMS* MixerAndFxs<voicesCount>::getPolyverbRMS(MixerAndFxChannelType channel)
{
    return &polyverbRMS[(int)channel];
}

template<int voicesCount>
AudioAnalyzeRMS* MixerAndFxs<voicesCount>::getDryMixRMS(MixerAndFxChannelType channel)
{
    return &dryMixRMS[(int)channel];
}

#ifdef FEATURE_SYNTH
template<int voicesCount>
AudioAnalyzeRMS* MixerAndFxs<voicesCount>::getSynthRMS(int synthIdx, MixerAndFxChannelType channel)
{
    return &synthRMS[synthIdx][(int)channel];
}
#endif

template class MixerAndFxs<8>;
