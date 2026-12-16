#ifndef AUDIOENGINE_EFFECTBUS_LAYOUT_H_
#define AUDIOENGINE_EFFECTBUS_LAYOUT_H_

// Project storage for the Effect Bus, kept as a plain byte store so it can be host tested.
//
// Nothing in the project or instrument file formats moves. The bytes live in space those formats already
// reserve and that stock firmware writes as zero:
//   - project:    strMtValues::midiInstrument[16].reserved[7]  (112 bytes, 81 used here)
//   - instrument: strInstrument::sampleModReserved[0..1]        (Send 1 amount, Bus Select)
// Zero always means "default", so existing projects open with stock routing and sound.

#include "effectDsp.h"

namespace fxbus
{

enum Slot : uint8_t
{
    kSlotSend1 = 0,
    kSlotSend2,
    kSlotSend3,
    kSlotBus1,
    kSlotBus2,
    kSlotBus3,
    kSlotMaster,
    kSlotCount
};

static constexpr int kSends = 3;
static constexpr int kBuses = 3;
static constexpr int kSynthSlots = 3;
static constexpr int kInputSources = 3;
// Mixer fader step that is 0 dB (the same as the stock volume defaults).
static constexpr uint8_t kUnityVolume = 86;

enum Layout : int
{
    kOffType = 0,                                        // [slot]  0 = slot default, else type + 1
    kOffOwner = kOffType + kSlotCount,                   // [slot]  type the stored parameters belong to
    kOffParams = kOffOwner + kSlotCount,                 // [slot][kMaxParams]  0 = default, else value - min + 1
    kOffBusSend = kOffParams + kSlotCount * kMaxParams,  // [bus][send]  0..100
    kOffBusVolume = kOffBusSend + kBuses * kSends,       // [bus]  0 = unity, else volume + 1
    kOffBusMute = kOffBusVolume + kBuses,                // bit per bus
    kOffSend1Volume,                                     // 0 = unity, else volume + 1
    kOffSend1Mute,
    kOffInputDestination,                                // 0 = Master, 1..3 = Bus FX
    kOffLineSend1,                                       // 0..100
    kOffLineSend1Mute,
    kOffSynthSend1,                                      // [part] 0..100
    kOffSynthBus = kOffSynthSend1 + kSynthSlots,         // [part] 0 = Master, 1..3
    kOffInputSource = kOffSynthBus + kSynthSlots,        // 0 = Line In, 1 = Lowgain Mic, 2 = Highgain Mic
    kOffEnd
};

static constexpr int kProjectBytes = 112;
static_assert(kOffEnd <= kProjectBytes, "Effect Bus settings do not fit in the reserved project bytes");

inline uint8_t defaultType(int slot)
{
    if (slot == kSlotSend2)
        return kReverb;
    if (slot == kSlotSend3)
        return kDelay;
    return kBypass;
}

// Store must provide: uint8_t get(int offset) const; void set(int offset, uint8_t value).
template<class Store>
uint8_t slotType(const Store& store, int slot)
{
    const uint8_t raw = store.get(kOffType + slot);
    if (raw == 0 || raw > kFxTypeCount)
        return defaultType(slot);
    const uint8_t type = raw - 1;
    if (slot >= kSlotBus1 && isSendOnly(type))
        return kBypass;
    if (slot <= kSlotSend3 && (type == kEq || type == kDirt)) // inserts only: sends are mono, see docs
        return kBypass;
    return type;
}

// Stock Reverb and Delay are single instances: they go in send slots only, one slot each.
template<class Store>
bool typeAllowed(const Store& store, int slot, uint8_t type)
{
    if (type >= kFxTypeCount)
        return false;
    if (slot <= kSlotSend3 && (type == kEq || type == kDirt))
        return false;
    if (slot > kSlotSend3 && isSendOnly(type))
        return false;
    if (type != kReverb && type != kDelay)
        return true; // the new reverbs are send-only but may sit in several sends
    for (int other = kSlotSend1; other <= kSlotSend3; other++)
    {
        if (other != slot && slotType(store, other) == type)
            return false;
    }
    return true;
}

// Next selectable type in the given direction. Does not wrap, so a turn of the wheel has end stops.
template<class Store>
uint8_t stepType(const Store& store, int slot, int direction)
{
    const int current = slotType(store, slot);
    for (int type = current + direction; type >= 0 && type < kFxTypeCount; type += direction)
    {
        if (typeAllowed(store, slot, (uint8_t)type))
            return (uint8_t)type;
    }
    return (uint8_t)current;
}

// As stepType but wraps round, for a button press.
template<class Store>
uint8_t cycleType(const Store& store, int slot)
{
    const int current = slotType(store, slot);
    for (int i = 1; i <= kFxTypeCount; i++)
    {
        const uint8_t type = (uint8_t)((current + i) % kFxTypeCount);
        if (typeAllowed(store, slot, type))
            return type;
    }
    return (uint8_t)current;
}

template<class Store>
void setSlotType(Store& store, int slot, uint8_t type)
{
    if (!typeAllowed(store, slot, type))
        return;
    store.set(kOffType + slot, type == defaultType(slot) ? 0 : type + 1);
}

// Parameters are kept while the slot is switched to another type and back. The first edit made under a
// different effect replaces them.
template<class Store>
int getParam(const Store& store, int slot, int index)
{
    const uint8_t type = slotType(store, slot);
    const ParamSpec spec = paramSpec(type, index);
    if (index < 0 || index >= paramCount(type) || store.get(kOffOwner + slot) != type)
        return spec.def;
    const uint8_t raw = store.get(kOffParams + slot * kMaxParams + index);
    return raw == 0 ? spec.def : clampParam(type, index, spec.min + raw - 1);
}

template<class Store>
void setParam(Store& store, int slot, int index, int value)
{
    const uint8_t type = slotType(store, slot);
    if (index < 0 || index >= paramCount(type))
        return;
    if (store.get(kOffOwner + slot) != type)
    {
        for (int i = 0; i < kMaxParams; i++)
            store.set(kOffParams + slot * kMaxParams + i, 0);
        store.set(kOffOwner + slot, type);
    }
    const ParamSpec spec = paramSpec(type, index);
    value = clampParam(type, index, value);
    store.set(kOffParams + slot * kMaxParams + index, (uint8_t)(value - spec.min + 1));
}

// Fader positions, stored so that zero means unity.
inline uint8_t decodeVolume(uint8_t raw)
{
    return raw == 0 ? kUnityVolume : (raw > 101 ? 100 : raw - 1);
}

inline uint8_t encodeVolume(int volume)
{
    if (volume == kUnityVolume)
        return 0;
    return (uint8_t)((volume < 0 ? 0 : (volume > 100 ? 100 : volume)) + 1);
}

inline uint8_t percent(int value)
{
    return (uint8_t)(value < 0 ? 0 : (value > 100 ? 100 : value));
}

} // namespace fxbus

#endif
