#ifndef AUDIOENGINE_EFFECTBUS_LAYOUT_H_
#define AUDIOENGINE_EFFECTBUS_LAYOUT_H_

// Project storage for the Effect Bus, kept as a plain byte store so it can be host tested.
//
// Nothing in the project or instrument file formats moves. The bytes live in space those formats already
// reserve and that stock firmware writes as zero:
//   - project:    strMtValues::midiInstrument[16].reserved[7]  (112 bytes, 85 used here)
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

enum SendRouting : uint8_t
{
    kSendAllToMaster = 0,
    kSend1To2To3,
    kSend1To3,
    kSend2To3,
    kSend1And2To3,
    kSend1To2,
    kSendRoutingCount
};

enum SendReturns : uint8_t
{
    kSendReturnsPreMaster = 0,
    kSendReturnsPostMaster,
    kSendReturnsCount
};

enum BusRouting : uint8_t
{
    kBusAllToMaster = 0,
    kBus1To2To3,
    kBus1To3,
    kBus2To3,
    kBus1And2To3,
    kBus1To2,
    kBusRoutingCount
};

enum SendDestination : uint8_t
{
    kSendDestination1 = 0,
    kSendDestination2,
    kSendDestination3,
    kSendDestinationMaster
};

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
    kOffLineSend1Mute,                                // legacy per-input mute; read only during migration
    kOffSynthSend1,                                      // [part] 0..100
    kOffSynthBus = kOffSynthSend1 + kSynthSlots,         // [part] 0 = Master, 1..3
    kOffInputSource = kOffSynthBus + kSynthSlots,        // 0 = Line In, 1 = Lowgain Mic, 2 = Highgain Mic
    kOffSendRouting,                                     // 0 = All > Mstr; 1..5 = routing topologies
    kOffSendReturns,                                     // 0 = Pre-Master, 1 = Post-Master
    kOffBusRouting,                                      // 0..5 = Bus FX routing topology
    kOffLineSend1MuteInitialized,                        // legacy Send 1 migration marker; retained for layout stability
    kOffExtraParams,                                     // [slot][kExtraParams]  parameters from index kMaxParams up, same encoding
    kOffExtraEnd = kOffExtraParams + kSlotCount * kExtraParams - 1,
    kOffInputGain,                                       // 0 = 0 dB, else dB + kInputGainMax + 1
    kOffLineSend2,                                        // generic Input Send 2 amount, 0..100
    kOffLineSend3,                                        // generic Input Send 3 amount, 0..100
    kOffLineSendMigration,                                // one-time migration from legacy amounts and mute flags
    kOffEnd
};

// Input gain: digital gain on the live input stream, in dB
static constexpr int kInputGainMin = -24;
static constexpr int kInputGainMax = 24;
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
    if (slot <= kSlotSend3 && (type == kEq || type == kDirt)) // keep the existing send-only type list; routed inputs may be stereo
        return kBypass;
    return type;
}

// Stock Reverb and Delay are single instances: they go in send slots only, one slot each.
template<class Store>
bool typeAllowed(const Store& store, int slot, uint8_t type)
{
    if (type >= kFxTypeCount)
        return false;
    if (slot <= kSlotSend3 && (type == kEq || type == kDirt || type == kComp))
        return false; // not offered in sends; a Compressor already stored in a send still loads and runs (slotType)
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

// The order effects are listed and stepped through, grouped by purpose. It is a display order only: the stored
// type values (the FxType enum) are unchanged.
//   Dynamics: Comp, Gate | Tone: EQ, Dirt | Modulation: Mod FX, Ring Mod | Pitch: FreqShift, PitchShift |
//   Delay, Tape Echo | Reverb
static constexpr uint8_t kDisplayOrder[] = { kBypass, kComp, kGate, kEq, kDirt, kMod, kRingMod, kFreqShift,
                                             kPitchShift, kDelay, kTape, kReverb, kPlate, kSpring, kRoom, kHall, kGated };
static constexpr int kDisplayCount = (int)(sizeof(kDisplayOrder) / sizeof(kDisplayOrder[0]));
static_assert(kDisplayCount == kFxTypeCount, "every effect type must appear once in kDisplayOrder");

inline int displayIndex(uint8_t type)
{
    for (int i = 0; i < kDisplayCount; i++)
        if (kDisplayOrder[i] == type)
            return i;
    return 0;
}

// Next selectable type in the given direction. Does not wrap, so a turn of the wheel has end stops.
template<class Store>
uint8_t stepType(const Store& store, int slot, int direction)
{
    const int current = slotType(store, slot);
    for (int i = displayIndex((uint8_t)current) + direction; i >= 0 && i < kDisplayCount; i += direction)
    {
        if (typeAllowed(store, slot, kDisplayOrder[i]))
            return kDisplayOrder[i];
    }
    return (uint8_t)current;
}

// As stepType but wraps round, for a button press.
template<class Store>
uint8_t cycleType(const Store& store, int slot)
{
    const int current = slotType(store, slot);
    const int start = displayIndex((uint8_t)current);
    for (int i = 1; i <= kDisplayCount; i++)
    {
        const uint8_t type = kDisplayOrder[(start + i) % kDisplayCount];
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
// Where a parameter is stored: the first kMaxParams in the original block, later ones in the appended block.
inline int paramOffset(int slot, int index)
{
    return index < kMaxParams ? kOffParams + slot * kMaxParams + index
                              : kOffExtraParams + slot * kExtraParams + (index - kMaxParams);
}

// The owner byte records which effect, and which parameter layout of it, the stored values belong to. The three band
// EQ and the Tone based Dirt replaced differently laid out ones, so their tags differ and old settings read as defaults.
inline uint8_t ownerTag(uint8_t type) { return type == kEq || type == kDirt ? (uint8_t)(type | 0x40) : type; }

template<class Store>
int getParam(const Store& store, int slot, int index)
{
    const uint8_t type = slotType(store, slot);
    const ParamSpec spec = paramSpec(type, index);
    if (index < 0 || index >= paramCount(type) || store.get(kOffOwner + slot) != ownerTag(type))
        return spec.def;
    const uint8_t raw = store.get(paramOffset(slot, index));
    return raw == 0 ? spec.def : clampParam(type, index, spec.min + raw - 1);
}

template<class Store>
void setParam(Store& store, int slot, int index, int value)
{
    const uint8_t type = slotType(store, slot);
    if (index < 0 || index >= paramCount(type))
        return;
    if (store.get(kOffOwner + slot) != ownerTag(type))
    {
        for (int i = 0; i < kAllParams; i++)
            store.set(paramOffset(slot, i), 0);
        store.set(kOffOwner + slot, ownerTag(type));
    }
    const ParamSpec spec = paramSpec(type, index);
    value = clampParam(type, index, value);
    store.set(paramOffset(slot, index), (uint8_t)(value - spec.min + 1));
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

template<class Store>
inline uint8_t sendRouting(const Store& store)
{
    const uint8_t value = store.get(kOffSendRouting);
    return value < kSendRoutingCount ? value : kSendAllToMaster;
}

template<class Store>
inline uint8_t sendReturns(const Store& store)
{
    const uint8_t value = store.get(kOffSendReturns);
    return value < kSendReturnsCount ? value : kSendReturnsPreMaster;
}

template<class Store>
inline void setSendRouting(Store& store, int value)
{
    if (value >= 0 && value < kSendRoutingCount)
        store.set(kOffSendRouting, (uint8_t)value);
}

template<class Store>
inline void setSendReturns(Store& store, int value)
{
    if (value >= 0 && value < kSendReturnsCount)
        store.set(kOffSendReturns, (uint8_t)value);
}

inline uint8_t sendDestination(int routing, int send)
{
    if (send < 0 || send >= kSends)
        return kSendDestinationMaster;
    switch (routing)
    {
        case kSend1To2To3:
            return send == 0 ? kSendDestination2
                             : (send == 1 ? kSendDestination3 : kSendDestinationMaster);
        case kSend1To3:
            return send == 0 ? kSendDestination3 : kSendDestinationMaster;
        case kSend2To3:
            return send == 1 ? kSendDestination3 : kSendDestinationMaster;
        case kSend1And2To3:
            return send < 2 ? kSendDestination3 : kSendDestinationMaster;
        case kSend1To2:
            return send == 0 ? kSendDestination2 : kSendDestinationMaster;
        case kSendAllToMaster:
        default:
            return kSendDestinationMaster;
    }
}

inline const char* sendRoutingName(int routing)
{
    static const char* const names[kSendRoutingCount] = {
        "All > Mstr", "1 > 2 > 3", "1 > 3", "2 > 3", "1+2 > 3", "1 > 2"
    };
    return names[routing >= 0 && routing < kSendRoutingCount ? routing : kSendAllToMaster];
}

inline const char* sendReturnsName(int returns)
{
    return returns == kSendReturnsPostMaster ? "PostMaster" : "Pre-Master";
}

template<class Store>
inline uint8_t busRouting(const Store& store)
{
    const uint8_t value = store.get(kOffBusRouting);
    return value < kBusRoutingCount ? value : kBusAllToMaster;
}

template<class Store>
inline void setBusRouting(Store& store, int value)
{
    if (value >= 0 && value < kBusRoutingCount)
        store.set(kOffBusRouting, (uint8_t)value);
}

inline uint8_t busDestination(int routing, int bus)
{
    if (bus < 0 || bus >= kBuses)
        return kSendDestinationMaster;
    switch (routing)
    {
        case kBus1To2To3:
            return bus == 0 ? kSendDestination2
                            : (bus == 1 ? kSendDestination3 : kSendDestinationMaster);
        case kBus1To3:
            return bus == 0 ? kSendDestination3 : kSendDestinationMaster;
        case kBus2To3:
            return bus == 1 ? kSendDestination3 : kSendDestinationMaster;
        case kBus1And2To3:
            return bus < 2 ? kSendDestination3 : kSendDestinationMaster;
        case kBus1To2:
            return bus == 0 ? kSendDestination2 : kSendDestinationMaster;
        case kBusAllToMaster:
        default:
            return kSendDestinationMaster;
    }
}

inline const char* busRoutingName(int routing)
{
    static const char* const names[kBusRoutingCount] = {
        "All > Mstr", "1 > 2 > 3", "1 > 3", "2 > 3", "1+2 > 3", "1 > 2"
    };
    return names[routing >= 0 && routing < kBusRoutingCount ? routing : kBusAllToMaster];
}

inline uint8_t percent(int value)
{
    return (uint8_t)(value < 0 ? 0 : (value > 100 ? 100 : value));
}

} // namespace fxbus

#endif
