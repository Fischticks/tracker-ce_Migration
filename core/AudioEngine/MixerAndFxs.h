#ifndef AUDIOENGINE_MIXERANDFXS_H_
#define AUDIOENGINE_MIXERANDFXS_H_
#include "Audio.h"
#include "EffectBus/effectBusConfig.h"
#ifdef EFFECT_BUS
#include "EffectBus/EffectRack.h"
#endif

enum struct MixerAndFxChannelType
{
    kLeft,
    kRight,
    kChannelCount
};

template<int voicesCount>
class MixerAndFxs
{
  public:
    enum FxType
    {
        kDelay,
        kReverb,
        kFxCount
    };

    enum TrackAndFxsChannels
    {
        kDryMixChannel,
        kDelayChannel,
        kReverbChannel,
        kInputChannel,
#ifdef EFFECT_BUS
        kRackChannel
#endif
    };

    static constexpr int kExternalInputsCount = 1;
    static constexpr int kFirstSynthSendInput = 2 * kExternalInputsCount + 2 * voicesCount;
    static constexpr int kSendsInputsCount = kFirstSynthSendInput + kSynthParts;
    static constexpr int kTrackMixerOutputsCount = 1;
#ifdef EFFECT_BUS
    static constexpr int kTrackAndSendsMixerInputs = 7;
    // Bus mixers take the tracks and synth parts at the same indexes as the tracks mixer, then line in.
    static constexpr int kBusInputs = 18;
    static constexpr int kBusLineInput = voicesCount + kSynthParts;
    static constexpr int kSynthSend1Inputs = 8;
#else
    static constexpr int kTrackAndSendsMixerInputs =
      kTrackMixerOutputsCount + kExternalInputsCount + FxType::kFxCount;
#endif
    static constexpr int kTracksAndSynthVoices = voicesCount + kSynthParts;

    MixerAndFxs();
    AudioMixer<kSendsInputsCount>* getPreFxMixer(FxType type);
    AudioMixer<kTracksAndSynthVoices>* getTracksMixer(MixerAndFxChannelType channel);
    AudioMixer<kTrackAndSendsMixerInputs>* getTracksAndSendsMixer(MixerAndFxChannelType channel);
    AudioEffectShortDelay* getDelay();
    AudioEffectPolyverb* getPolyverb();
    AudioAnalyzeRMS* getDelayRMS(MixerAndFxChannelType channel);
    AudioAnalyzeRMS* getPolyverbRMS(MixerAndFxChannelType channel);
    AudioAnalyzeRMS* getDryMixRMS(MixerAndFxChannelType channel);
#ifdef FEATURE_SYNTH
    AudioAnalyzeRMS* getSynthRMS(int synthIdx, MixerAndFxChannelType channel);
#endif
#ifdef EFFECT_BUS
    AudioMixer<kSendsInputsCount>* getSend1Mixer() { return &send1Mixer; }
    AudioMixer<kSynthSend1Inputs>* getSynthSend1Mixer() { return &synthSend1Mixer; }
    AudioMixer<kBusInputs>* getBusMixer(int bus, MixerAndFxChannelType channel)
    {
        return &busMixer[bus][(int)channel];
    }
    AudioEffectRack* getRack() { return &rack; }
    AudioEffectMasterSlot* getMasterFx() { return &masterFx; }
    AudioMixer<4>* getPostMasterMixer(MixerAndFxChannelType channel)
    {
        return &postMasterMixer[(int)channel];
    }
#endif

  private:
    AudioMixer<kSendsInputsCount> preFxMixer[FxType::kFxCount];
#ifdef EFFECT_BUS
    // Declaration order is audio update order: source mixers, rack, downstream master chain, then stock send effects. Their returns re-enter the rack next block for intermediate routing.
    AudioMixer<kSendsInputsCount> send1Mixer;
    AudioMixer<kSynthSend1Inputs> synthSend1Mixer;
    AudioMixer<kBusInputs> busMixer[fxbus::kBuses][(int)MixerAndFxChannelType::kChannelCount];
    AudioEffectRack rack;
#endif
    AudioMixer<kTracksAndSynthVoices>
      tracksAndSynthMixer[(int)MixerAndFxChannelType::kChannelCount];
    AudioMixer<kTrackAndSendsMixerInputs>
      tracksAndSendsMixer[(int)MixerAndFxChannelType::kChannelCount];
#ifdef EFFECT_BUS
    AudioEffectMasterSlot masterFx;
    AudioMixer<4> postMasterMixer[(int)MixerAndFxChannelType::kChannelCount];
#endif

    AudioAnalyzeRMS delayRMS[(int)MixerAndFxChannelType::kChannelCount];
    AudioAnalyzeRMS polyverbRMS[(int)MixerAndFxChannelType::kChannelCount];
    AudioAnalyzeRMS dryMixRMS[(int)MixerAndFxChannelType::kChannelCount];
#ifdef FEATURE_SYNTH
    AudioAnalyzeRMS synthRMS[kSynthParts][(int)MixerAndFxChannelType::kChannelCount];
#endif

    AudioEffectShortDelay shortDelay;
    AudioEffectPolyverb polyverb;

    std::vector<AudioConnection*> connections;
};

#endif /* AUDIOENGINE_MIXERANDFXS_H_ */
