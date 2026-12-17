#define FXBUS_DSP_TU
#include "EffectRack.h"

#ifdef EFFECT_BUS

#include "config.h"
#include "mtStructs.h"
#include "cr_section_macros.h"
#include <math.h>
#include <string.h>

namespace
{
constexpr int kFrames = AUDIO_BLOCK_SAMPLES;
constexpr float kToFloat = 1.0f / 32768.0f;
constexpr float kSilent = 0.5f / 32768.0f; // below half an int16 step

// Work buffers, only touched by the audio interrupt. Every use writes them before reading.
__NOINIT(EXTERNAL_RAM) float busBuffer[2][kFrames];
__NOINIT(EXTERNAL_RAM) float busUpstreamBuffer[fxbus::kBuses][2][kFrames];
__NOINIT(EXTERNAL_RAM) float preReturnBuffer[2][kFrames];
__NOINIT(EXTERNAL_RAM) float postReturnBuffer[2][kFrames];
__NOINIT(EXTERNAL_RAM) float sendBuffer[fxbus::kSends][2][kFrames];
__NOINIT(EXTERNAL_RAM) float masterBuffer[2][kFrames];

__NOINIT(EXTERNAL_RAM) FxSlot busSlots[fxbus::kBuses];
__NOINIT(EXTERNAL_RAM) FxSlot sendSlots[fxbus::kSends];
__NOINIT(EXTERNAL_RAM) FxSlot masterSlot;
// Effect memory (delay lines), a fixed share per slot, carved out of the sample pool (EFFECT_BUS_POOL_SIZE in
// mtStructs.h). Send slots can hold a reverb and get fxbus::kRevMemFloats; buses and master only need Mod FX.
__NOINIT(EXTERNAL_RAM) float sendPool[fxbus::kSends][fxbus::kRevMemFloats];
__NOINIT(EXTERNAL_RAM) float insertPool[fxbus::kBuses + 1][fxbus::kPitchMemFloats];
static_assert(sizeof(sendPool) + sizeof(insertPool) <= EFFECT_BUS_POOL_SIZE, "raise EFFECT_BUS_POOL_SIZE");

void initSlot(FxSlot& s, int index)
{
    if (index <= fxbus::kSlotSend3)
    {
        s.state.mem = sendPool[index];
        s.state.memFloats = fxbus::kRevMemFloats;
    }
    else
    {
        s.state.mem = insertPool[index - fxbus::kSlotBus1];
        s.state.memFloats = fxbus::kPitchMemFloats;
    }
    s.published = 0;
    s.coeffs[0] = s.coeffs[1] = fxbus::Coeffs {};
    s.runningType = fxbus::kBypass;
    s.quiet = true;
    fxbus::resetState(s.state);
}

inline void load(float* out, const audio_block_t* block)
{
    if (block == nullptr)
    {
        memset(out, 0, kFrames * sizeof(float));
        return;
    }
    for (int i = 0; i < kFrames; i++)
        out[i] = block->data[i] * kToFloat;
}

inline void accumulate(float* out, const audio_block_t* block)
{
    if (block == nullptr)
        return;
    for (int i = 0; i < kFrames; i++)
        out[i] += block->data[i] * kToFloat;
}

inline void store(audio_block_t* block, const float* in)
{
    for (int i = 0; i < kFrames; i++)
    {
        float v = in[i] * 32768.0f;
        v = v > 32767.0f ? 32767.0f : (v < -32768.0f ? -32768.0f : v);
        block->data[i] = (int16_t)v;
    }
}

inline bool isSilent(const float* x)
{
    for (int i = 0; i < kFrames; i++)
    {
        if (fxbus::fxAbs(x[i]) >= kSilent)
            return false;
    }
    return true;
}

// A slot can sleep once nothing comes in, nothing rings and the compressor has released.
inline bool settled(const fxbus::State& state, const fxbus::Coeffs& c, const float* l, const float* r)
{
    if (c.type == fxbus::kComp && state.env > c.kneeStartLin)
        return false;
    return isSilent(l) && (r == nullptr || isSilent(r));
}

// Adds src to dst while ramping the gain from 'from' to 'to' over the block.
inline void addRamped(float* dst, const float* src, float from, float to)
{
    if (from == to)
    {
        // constant gain (the usual case): no per sample ramp
        for (int i = 0; i < kFrames; i++)
            dst[i] += src[i] * to;
        return;
    }
    const float step = (to - from) / kFrames;
    float g = from;
    for (int i = 0; i < kFrames; i++)
    {
        g += step;
        dst[i] += src[i] * g;
    }
}

// dst += (a + b) * gain, with the gain ramped from 'from' to 'to' over the block.
inline void addRampedSum(float* dst, const float* a, const float* b, float from, float to)
{
    if (from == to)
    {
        for (int i = 0; i < kFrames; i++)
            dst[i] += (a[i] + b[i]) * to;
        return;
    }
    const float step = (to - from) / kFrames;
    float g = from;
    for (int i = 0; i < kFrames; i++)
    {
        g += step;
        dst[i] += (a[i] + b[i]) * g;
    }
}
} // namespace

void FxSlot::publish(const fxbus::Coeffs& c)
{
    const uint8_t spare = published ^ 1;
    coeffs[spare] = c;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    published = spare;
}

AUDIO_CORE_RAM const fxbus::Coeffs& FxSlot::prepare()
{
    const fxbus::Coeffs& c = current();
    if (c.type != runningType)
    {
        fxbus::resetState(state);
        runningType = c.type;
        quiet = true;
    }
    return c;
}

AUDIO_CORE_RAM void FxMeter::add(const float* l, const float* r, int n)
{
    float left = 0.0f;
    float right = 0.0f;
    for (int i = 0; i < n; i++)
    {
        left += l[i] * l[i];
        const float rv = r ? r[i] : l[i];
        right += rv * rv;
    }
    sum[0] += left / n;
    sum[1] += right / n;
    blocks++;
}

float FxMeter::read()
{
    if (blocks == 0)
        return -1.0f;
    const float rms = fxbus::fxSqrt((sum[0] + sum[1]) / (2.0f * blocks));
    sum[0] = sum[1] = 0.0f;
    blocks = 0;
    return rms;
}

void FxMeter::read(float& left, float& right)
{
    if (blocks == 0)
    {
        left = right = -1.0f;
        return;
    }
    left = fxbus::fxSqrt(sum[0] / blocks);
    right = fxbus::fxSqrt(sum[1] / blocks);
    sum[0] = sum[1] = 0.0f;
    blocks = 0;
}

AudioEffectRack::AudioEffectRack()
  : AudioStream(kInputs, inputQueueArray)
  , bus(busSlots)
  , send(sendSlots)
{
}

void AudioEffectRack::begin()
{
    memset(sendStereoActive, 0, sizeof(sendStereoActive));
    for (int i = 0; i < fxbus::kBuses; i++)
        initSlot(bus[i], fxbus::kSlotBus1 + i);
    for (int i = 0; i < fxbus::kSends; i++)
        initSlot(send[i], fxbus::kSlotSend1 + i);
    ready = true;
}

AUDIO_CORE_RAM void AudioEffectRack::update()
{
    audio_block_t* in[kInputs];
    for (int i = 0; i < kInputs; i++)
        in[i] = receiveReadOnly(i);

    if (!ready)
    {
        for (int i = 0; i < kInputs; i++)
        {
            if (in[i])
                release(in[i]);
        }
        return;
    }

    const uint8_t routing = sendRouting < fxbus::kSendRoutingCount
                              ? sendRouting
                              : fxbus::kSendAllToMaster;
    const uint8_t busRoute = busRouting < fxbus::kBusRoutingCount
                               ? busRouting
                               : fxbus::kBusAllToMaster;
    const uint8_t returns = sendReturns == fxbus::kSendReturnsPostMaster
                              ? fxbus::kSendReturnsPostMaster
                              : fxbus::kSendReturnsPreMaster;

    bool busUpstreamUsed[fxbus::kBuses] = {};
    bool sendUsed[fxbus::kSends] = {};
    bool sendUpstreamUsed[fxbus::kSends] = {};
    bool sendStereo[fxbus::kSends] = {};
    for (int s = 0; s < fxbus::kSends; s++)
        sendStereo[s] = sendStereoActive[s];
    bool preReturnUsed = false;
    bool postReturnUsed = false;

    auto addStereoToBus = [&](int b, const float* left, const float* right, float from, float to)
    {
        if (!busUpstreamUsed[b])
        {
            memset(busUpstreamBuffer[b], 0, sizeof(busUpstreamBuffer[b]));
            busUpstreamUsed[b] = true;
        }
        addRamped(busUpstreamBuffer[b][0], left, from, to);
        addRamped(busUpstreamBuffer[b][1], right, from, to);
    };
    // A send holds a mono signal until something stereo arrives: sendBuffer[s][1] is only valid while sendHasRight[s]
    // is set, otherwise the right channel is the left one. Most sends never need the second buffer.
    bool sendHasRight[fxbus::kSends] = {};
    auto addMonoToSend = [&](int s, const audio_block_t* block)
    {
        if (block == nullptr)
            return;
        if (!sendUsed[s])
        {
            load(sendBuffer[s][0], block);
            sendUsed[s] = true;
            sendHasRight[s] = false;
        }
        else
        {
            accumulate(sendBuffer[s][0], block);
            if (sendHasRight[s])
                accumulate(sendBuffer[s][1], block);
        }
    };
    // A routed signal from an earlier Send. 'right' may be the same buffer as 'left' (a mono signal), in which case the
    // later Send stays mono as well.
    auto addToSend = [&](int s, const float* left, const float* right)
    {
        sendUpstreamUsed[s] = true; // this Send is a downstream stage of a series route
        const bool stereoSource = right != left;
        if (!sendUsed[s])
        {
            memcpy(sendBuffer[s][0], left, sizeof(sendBuffer[s][0]));
            sendUsed[s] = true;
            sendHasRight[s] = false;
            if (stereoSource)
            {
                memcpy(sendBuffer[s][1], right, sizeof(sendBuffer[s][1]));
                sendHasRight[s] = true;
            }
        }
        else
        {
            if (stereoSource && !sendHasRight[s])
            {
                // the content so far was mono: both sides start from it
                memcpy(sendBuffer[s][1], sendBuffer[s][0], sizeof(sendBuffer[s][1]));
                sendHasRight[s] = true;
            }
            for (int i = 0; i < kFrames; i++)
                sendBuffer[s][0][i] += left[i];
            if (sendHasRight[s])
            {
                for (int i = 0; i < kFrames; i++)
                    sendBuffer[s][1][i] += right[i];
            }
        }
        if (sendHasRight[s])
        {
            sendStereo[s] = true;
            sendStereoActive[s] = true;
        }
    };
    auto clearPreReturn = [&]()
    {
        if (!preReturnUsed)
        {
            memset(preReturnBuffer, 0, sizeof(preReturnBuffer));
            preReturnUsed = true;
        }
    };
    auto clearPostReturn = [&]()
    {
        if (!postReturnUsed)
        {
            memset(postReturnBuffer, 0, sizeof(postReturnBuffer));
            postReturnUsed = true;
        }
    };
    auto addMasterReturn = [&](const float* left, const float* right)
    {
        if (returns == fxbus::kSendReturnsPostMaster)
        {
            clearPostReturn();
            for (int i = 0; i < kFrames; i++)
            {
                postReturnBuffer[0][i] += left[i];
                postReturnBuffer[1][i] += right[i];
            }
        }
        else
        {
            clearPreReturn();
            for (int i = 0; i < kFrames; i++)
            {
                preReturnBuffer[0][i] += left[i];
                preReturnBuffer[1][i] += right[i];
            }
        }
    };
    auto routeSendOutput = [&](int s, const float* left, const float* right)
    {
        const uint8_t destination = fxbus::sendDestination(routing, s);
        if (destination == fxbus::kSendDestinationMaster)
            addMasterReturn(left, right);
        else
            addToSend(destination, left, right);
    };
    auto transmitStereo = [&](const float* left, const float* right, int outLeft, int outRight)
    {
        if (left == right)
        {
            // mono: one block feeds both outputs
            audio_block_t* block = allocate();
            if (block)
            {
                store(block, left);
                transmit(block, outLeft);
                transmit(block, outRight);
                release(block);
            }
            return;
        }
        audio_block_t* blockLeft = allocate();
        audio_block_t* blockRight = allocate();
        if (blockLeft && blockRight)
        {
            store(blockLeft, left);
            store(blockRight, right);
            transmit(blockLeft, outLeft);
            transmit(blockRight, outRight);
        }
        if (blockLeft)
            release(blockLeft);
        if (blockRight)
            release(blockRight);
    };

    // Bus inserts and their post-effect taps remain stereo. Their returns always enter before Master FX.
    for (int b = 0; b < fxbus::kBuses; b++)
    {
        const fxbus::Coeffs& c = bus[b].prepare();
        audio_block_t* inL = in[kInBus + 2 * b];
        audio_block_t* inR = in[kInBus + 2 * b + 1];
        const float from = appliedBusGain[b];
        const float to = busGain[b];
        appliedBusGain[b] = to;

        const bool hasLocalInput = inL || inR;
        const bool hasInput = hasLocalInput || busUpstreamUsed[b];
        const bool process = hasInput || (fxbus::isRackFx(c.type) && !bus[b].quiet);
        if (process)
        {
            load(busBuffer[0], inL);
            load(busBuffer[1], inR);
            if (busUpstreamUsed[b])
            {
                for (int i = 0; i < kFrames; i++)
                {
                    busBuffer[0][i] += busUpstreamBuffer[b][0][i];
                    busBuffer[1][i] += busUpstreamBuffer[b][1][i];
                }
            }
            if (fxbus::isRackFx(c.type))
            {
                fxbus::process(bus[b].state, c, busBuffer[0], busBuffer[1], kFrames);
                bus[b].quiet = !hasInput && settled(bus[b].state, c, busBuffer[0], busBuffer[1]);
            }
            busMeter[b].add(busBuffer[0], busBuffer[1], kFrames);

            // Apply this bus's return level before its sole destination, whether Master or a later Bus FX stage.
            const uint8_t destination = fxbus::busDestination(busRoute, b);
            if (destination == fxbus::kSendDestinationMaster)
            {
                clearPreReturn();
                addRamped(preReturnBuffer[0], busBuffer[0], from, to);
                addRamped(preReturnBuffer[1], busBuffer[1], from, to);
            }
            else
            {
                addStereoToBus(destination, busBuffer[0], busBuffer[1], from, to);
            }
        }

        for (int s = 0; s < fxbus::kSends; s++)
        {
            const float sendFrom = appliedBusSendGain[b][s];
            const float sendTo = busSendGain[b][s];
            appliedBusSendGain[b][s] = sendTo;
            if (!process || (sendFrom == 0.0f && sendTo == 0.0f))
                continue;
            if (!sendUsed[s])
            {
                memset(sendBuffer[s][0], 0, sizeof(sendBuffer[s][0]));
                sendUsed[s] = true;
                sendHasRight[s] = false;
            }
            // Bus-to-send taps are mono sums (half of left plus half of right), added once; buses are processed before
            // any send, so the send is still mono here.
            addRampedSum(sendBuffer[s][0], busBuffer[0], busBuffer[1], 0.5f * sendFrom, 0.5f * sendTo);
        }
    }

    // Sends are deliberately processed in ascending order. A processed output can therefore be accumulated into a
    // later send's input before that send is processed in this same block.
    for (int s = 0; s < fxbus::kSends; s++)
    {
        const fxbus::Coeffs& c = send[s].prepare();
        audio_block_t* direct = s == 0 ? in[kInSend1] : (s == 1 ? in[kInSend2] : in[kInSend3]);
        audio_block_t* extra = s == 0 ? in[kInSynthSend1] : nullptr;
        const bool stockFx = c.type == fxbus::kDelay || c.type == fxbus::kReverb;

        if (stockFx && !sendUsed[s] && extra == nullptr)
        {
            // Plain track sends into the stock Delay/Reverb (the common case): hand the mix block straight to both
            // inputs, with no conversion to float and back and no allocation.
            if (direct)
            {
                transmit(direct, c.type == fxbus::kDelay ? kOutDelayLeft : kOutReverbLeft);
                transmit(direct, c.type == fxbus::kDelay ? kOutDelayRight : kOutReverbRight);
            }
        }
        else
        {
            addMonoToSend(s, direct);
            addMonoToSend(s, extra);
            if (stockFx && sendUsed[s])
            {
                // The stock Delay and Reverb remain their existing DSP nodes. Their stereo output returns
                // to this rack on the following audio block for intermediate routing. Terminal Master
                // returns use the dedicated direct mixer connections selected by effectBus::applyLevels().
                const float* right = sendHasRight[s] ? sendBuffer[s][1] : sendBuffer[s][0];
                if (c.type == fxbus::kDelay)
                    transmitStereo(sendBuffer[s][0], right, kOutDelayLeft, kOutDelayRight);
                else
                    transmitStereo(sendBuffer[s][0], right, kOutReverbLeft, kOutReverbRight);
            }
        }

        if (stockFx)
        {
            audio_block_t* returnL = c.type == fxbus::kDelay ? in[kInDelayReturnLeft]
                                                              : in[kInReverbReturnLeft];
            audio_block_t* returnR = c.type == fxbus::kDelay ? in[kInDelayReturnRight]
                                                              : in[kInReverbReturnRight];
            sendStereoActive[s] = false;

            // Final stock Delay/Reverb returns are connected directly to the appropriate
            // Pre-Master or Post-Master mixer input. Only intermediate routes re-enter
            // this rack, where the stereo return is accumulated into the later Send.
            const uint8_t destination = fxbus::sendDestination(routing, s);
            if ((returnL || returnR) && destination != fxbus::kSendDestinationMaster)
            {
                // sendBuffer[s] is free to use as scratch here: the input was already transmitted above
                load(sendBuffer[s][0], returnL);
                load(sendBuffer[s][1], returnR);
                addToSend(destination, sendBuffer[s][0], sendBuffer[s][1]);
                sendMeter[s].add(sendBuffer[s][0], sendBuffer[s][1], kFrames);
            }
            continue;
        }

        if (!fxbus::isRackFx(c.type))
        {
            // A bypassed Send is transparent when it belongs to a series route:
            // either it feeds a later Send, or it receives a signal from an earlier Send.
            // A Send outside a series route remains silent when bypassed.
            sendStereoActive[s] = false;
            const bool inSeries = fxbus::sendDestination(routing, s) != fxbus::kSendDestinationMaster ||
                                  sendUpstreamUsed[s];
            if (c.type == fxbus::kBypass && inSeries && sendUsed[s])
            {
                const float* right = sendHasRight[s] ? sendBuffer[s][1] : sendBuffer[s][0];
                routeSendOutput(s, sendBuffer[s][0], right);
                sendMeter[s].add(sendBuffer[s][0], sendHasRight[s] ? right : nullptr, kFrames);
            }
            continue;
        }

        const bool hasInput = sendUsed[s];
        if (!hasInput && send[s].quiet)
        {
            sendStereoActive[s] = false;
            continue;
        }
        if (!hasInput)
        {
            memset(sendBuffer[s][0], 0, sizeof(sendBuffer[s][0]));
            sendHasRight[s] = false;
        }

        if (sendStereo[s] || sendHasRight[s])
        {
            // A previous send has already created a stereo image (or this send is still ringing in stereo).
            // Do not collapse it to mono.
            if (!sendHasRight[s])
            {
                memcpy(sendBuffer[s][1], sendBuffer[s][0], sizeof(sendBuffer[s][1]));
                sendHasRight[s] = true;
            }
            fxbus::process(send[s].state, c, sendBuffer[s][0], sendBuffer[s][1], kFrames);
        }
        else
        {
            // Preserve the low-cost mono path for ordinary track taps; a mono result stays in one buffer.
            const bool stereoOut = fxbus::makesStereo(c);
            if (stereoOut)
            {
                memcpy(sendBuffer[s][1], sendBuffer[s][0], sizeof(sendBuffer[s][1]));
                sendHasRight[s] = true;
                sendStereo[s] = true;
            }
            fxbus::process(send[s].state, c, sendBuffer[s][0],
                           stereoOut ? sendBuffer[s][1] : nullptr, kFrames);
        }

        const float* right = sendHasRight[s] ? sendBuffer[s][1] : sendBuffer[s][0];
        send[s].quiet = !hasInput &&
                        settled(send[s].state, c, sendBuffer[s][0], sendHasRight[s] ? right : nullptr);
        sendStereoActive[s] = sendStereo[s] && !send[s].quiet;
        routeSendOutput(s, sendBuffer[s][0], right);
        sendMeter[s].add(sendBuffer[s][0], sendHasRight[s] ? right : nullptr, kFrames);
    }

    for (int i = 0; i < kInputs; i++)
    {
        if (in[i])
            release(in[i]);
    }

    if (preReturnUsed)
        transmitStereo(preReturnBuffer[0], preReturnBuffer[1], kOutReturnLeft, kOutReturnRight);
    if (postReturnUsed)
        transmitStereo(postReturnBuffer[0], postReturnBuffer[1],
                       kOutPostReturnLeft, kOutPostReturnRight);
}

AudioEffectMasterSlot::AudioEffectMasterSlot()
  : AudioStream(2, inputQueueArray)
  , slot(masterSlot)
{
}

void AudioEffectMasterSlot::begin()
{
    initSlot(slot, fxbus::kSlotMaster);
    ready = true;
}

AUDIO_CORE_RAM void AudioEffectMasterSlot::update()
{
    audio_block_t* inL = receiveReadOnly(0);
    audio_block_t* inR = receiveReadOnly(1);
    const fxbus::Coeffs* active = ready ? &slot.prepare() : nullptr;

    if (active == nullptr || !fxbus::isRackFx(active->type))
    {
        // Bypass: the blocks go through untouched.
        if (inL)
        {
            transmit(inL, 0);
            release(inL);
        }
        if (inR)
        {
            transmit(inR, 1);
            release(inR);
        }
        return;
    }

    const fxbus::Coeffs& c = *active;
    const bool hasInput = inL || inR;
    if (!hasInput && slot.quiet)
        return;
    load(masterBuffer[0], inL);
    load(masterBuffer[1], inR);
    if (inL)
        release(inL);
    if (inR)
        release(inR);
    fxbus::process(slot.state, c, masterBuffer[0], masterBuffer[1], kFrames);
    slot.quiet = !hasInput && settled(slot.state, c, masterBuffer[0], masterBuffer[1]);

    for (int ch = 0; ch < 2; ch++)
    {
        audio_block_t* block = allocate();
        if (block)
        {
            store(block, masterBuffer[ch]);
            transmit(block, ch);
            release(block);
        }
    }
}

#endif
