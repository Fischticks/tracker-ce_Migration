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
__NOINIT(EXTERNAL_RAM) float returnBuffer[2][kFrames];
__NOINIT(EXTERNAL_RAM) float sendBuffer[fxbus::kSends][kFrames];
__NOINIT(EXTERNAL_RAM) float masterBuffer[2][kFrames];

__NOINIT(EXTERNAL_RAM) FxSlot busSlots[fxbus::kBuses];
__NOINIT(EXTERNAL_RAM) FxSlot sendSlots[fxbus::kSends];
__NOINIT(EXTERNAL_RAM) FxSlot masterSlot;
__NOINIT(EXTERNAL_RAM) float sendRight[kFrames];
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
    float total = 0.0f;
    for (int i = 0; i < n; i++)
        total += r ? 0.5f * (l[i] * l[i] + r[i] * r[i]) : l[i] * l[i];
    sum += total / n;
    blocks++;
}

float FxMeter::read()
{
    if (blocks == 0)
        return -1.0f;
    const float rms = fxbus::fxSqrt(sum / blocks);
    sum = 0.0f;
    blocks = 0;
    return rms;
}

AudioEffectRack::AudioEffectRack()
  : AudioStream(kInputs, inputQueueArray)
  , bus(busSlots)
  , send(sendSlots)
{
}

void AudioEffectRack::begin()
{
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

    bool sendUsed[fxbus::kSends] = {};
    bool returnUsed = false;

    auto addToSend = [&](int s, const audio_block_t* block)
    {
        if (block == nullptr)
            return;
        if (!sendUsed[s])
        {
            load(sendBuffer[s], block);
            sendUsed[s] = true;
        }
        else
            accumulate(sendBuffer[s], block);
    };
    auto clearReturn = [&]()
    {
        if (returnUsed)
            return;
        memset(returnBuffer, 0, sizeof(returnBuffer));
        returnUsed = true;
    };

    // Buses: insert effect, level, then post-effect taps into the sends.
    for (int b = 0; b < fxbus::kBuses; b++)
    {
        const fxbus::Coeffs& c = bus[b].prepare();
        audio_block_t* inL = in[kInBus + 2 * b];
        audio_block_t* inR = in[kInBus + 2 * b + 1];
        const float from = appliedBusGain[b];
        const float to = busGain[b];
        appliedBusGain[b] = to;

        const bool hasInput = inL || inR;
        const bool process = hasInput || (fxbus::isRackFx(c.type) && !bus[b].quiet);
        if (process)
        {
            load(busBuffer[0], inL);
            load(busBuffer[1], inR);
            if (fxbus::isRackFx(c.type))
            {
                fxbus::process(bus[b].state, c, busBuffer[0], busBuffer[1], kFrames);
                bus[b].quiet = !hasInput && settled(bus[b].state, c, busBuffer[0], busBuffer[1]);
            }
            clearReturn();
            addRamped(returnBuffer[0], busBuffer[0], from, to);
            addRamped(returnBuffer[1], busBuffer[1], from, to);
            busMeter[b].add(busBuffer[0], busBuffer[1], kFrames);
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
                memset(sendBuffer[s], 0, sizeof(sendBuffer[s]));
                sendUsed[s] = true;
            }
            addRamped(sendBuffer[s], busBuffer[0], 0.5f * sendFrom, 0.5f * sendTo);
            addRamped(sendBuffer[s], busBuffer[1], 0.5f * sendFrom, 0.5f * sendTo);
        }
    }

    // Sends
    for (int s = 0; s < fxbus::kSends; s++)
    {
        const fxbus::Coeffs& c = send[s].prepare();
        audio_block_t* direct = s == 0 ? in[kInSend1] : (s == 1 ? in[kInSend2] : in[kInSend3]);
        audio_block_t* extra = s == 0 ? in[kInSynthSend1] : nullptr;

        if (c.type == fxbus::kDelay || c.type == fxbus::kReverb)
        {
            const int out = c.type == fxbus::kDelay ? kOutDelay : kOutReverb;
            if (!sendUsed[s] && extra == nullptr)
            {
                if (direct)
                    transmit(direct, out); // the stock path: hand the mix block straight on
                continue;
            }
            addToSend(s, direct);
            addToSend(s, extra);
            audio_block_t* block = allocate();
            if (block)
            {
                store(block, sendBuffer[s]);
                transmit(block, out);
                release(block);
            }
            continue;
        }

        if (!fxbus::isRackFx(c.type))
            continue;

        addToSend(s, direct);
        addToSend(s, extra);
        const bool hasInput = sendUsed[s];
        if (!hasInput && send[s].quiet)
            continue;
        if (!hasInput)
            memset(sendBuffer[s], 0, sizeof(sendBuffer[s]));
        // The send input is mono. Effects that make a stereo image (Mod FX, the reverbs) get the mono signal on both
        // channels and return left and right separately; the others return the mono result to both sides.
        const bool stereoOut = fxbus::makesStereo(c);
        if (stereoOut)
            memcpy(sendRight, sendBuffer[s], sizeof(sendRight));
        fxbus::process(send[s].state, c, sendBuffer[s], stereoOut ? sendRight : nullptr, kFrames);
        send[s].quiet = !hasInput && settled(send[s].state, c, sendBuffer[s], stereoOut ? sendRight : nullptr);
        clearReturn();
        addRamped(returnBuffer[0], sendBuffer[s], 1.0f, 1.0f);
        addRamped(returnBuffer[1], stereoOut ? sendRight : sendBuffer[s], 1.0f, 1.0f);
        sendMeter[s].add(sendBuffer[s], nullptr, kFrames);
    }

    for (int i = 0; i < kInputs; i++)
    {
        if (in[i])
            release(in[i]);
    }

    if (returnUsed)
    {
        for (int ch = 0; ch < 2; ch++)
        {
            audio_block_t* block = allocate();
            if (block)
            {
                store(block, returnBuffer[ch]);
                transmit(block, ch);
                release(block);
            }
        }
    }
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
