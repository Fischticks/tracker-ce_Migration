#ifndef AUDIOENGINE_EFFECTBUS_EFFECTRACK_H_
#define AUDIOENGINE_EFFECTBUS_EFFECTRACK_H_

#include "effectBusConfig.h"

#ifdef EFFECT_BUS

#include "AudioStream.h"
#include "effectBusLayout.h"

// One effect slot. The control side writes a complete set of coefficients into the spare buffer and then
// publishes it; the audio interrupt only ever reads the published one.
struct FxSlot
{
    fxbus::Coeffs coeffs[2];
    volatile uint8_t published;
    uint8_t runningType;
    bool quiet; // nothing left ringing, silent input needs no processing
    fxbus::State state;

    void publish(const fxbus::Coeffs& c);
    const fxbus::Coeffs& current() const { return coeffs[published]; }
    // Resets the state when the effect type changed. Returns the coefficients to use for this block.
    const fxbus::Coeffs& prepare();
};

struct FxMeter
{
    float sum;
    uint32_t blocks;

    void add(const float* l, const float* r, int n);
    float read(); // RMS since the last read, -1 when no audio block has passed
};

// Buses and sends.
//   inputs:  0-5 bus 1-3 L/R mixes, 6 Send 1 mix (tracks and line in), 7 synth Send 1 mix,
//            8 Send 2 mix, 9 Send 3 mix
//   outputs: 0/1 stereo return to the master mixer, 2 stock delay input, 3 stock reverb input
class AudioEffectRack : public AudioStream
{
  public:
    enum
    {
        kInBus = 0,
        kInSend1 = 6,
        kInSynthSend1 = 7,
        kInSend2 = 8,
        kInSend3 = 9,
        kInputs = 10
    };
    enum
    {
        kOutReturnLeft,
        kOutReturnRight,
        kOutDelay,
        kOutReverb
    };

    AudioEffectRack();
    void begin(); // initialises the slots; call once external RAM is usable
    void update() override;

    // Slot data lives in external RAM: DTC has little headroom.
    FxSlot (&bus)[fxbus::kBuses];
    FxSlot (&send)[fxbus::kSends];
    float busGain[fxbus::kBuses] = {};                  // bus return level
    float busSendGain[fxbus::kBuses][fxbus::kSends] = {}; // post-effect bus signal into each send

    FxMeter busMeter[fxbus::kBuses] = {};
    FxMeter sendMeter[fxbus::kSends] = {};

  private:
    volatile bool ready = false;
    audio_block_t* inputQueueArray[kInputs];
    float appliedBusGain[fxbus::kBuses] = {};
    float appliedBusSendGain[fxbus::kBuses][fxbus::kSends] = {};
};

// Stereo insert on the master mix, ahead of the limiter.
class AudioEffectMasterSlot : public AudioStream
{
  public:
    AudioEffectMasterSlot();
    void begin();
    void update() override;

    FxSlot& slot;

  private:
    volatile bool ready = false;
    audio_block_t* inputQueueArray[2];
};

#endif
#endif
