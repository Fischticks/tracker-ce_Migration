#include "kitData.h"

#ifdef MOD_INSTRUMENT_KITS

#include <string.h>

#ifndef KIT_DATA_HOST_TEST
#include <cr_section_macros.h>
// ~1.1 KB. External RAM (not DTC, which has < 1 KB free on Tracker+).
__NOINIT(EXTERNAL_RAM)
#endif
static kits::Kit store[kits::kKitCount];

// Copy of the store as last written to (or read from) storage, for change detection.
#ifndef KIT_DATA_HOST_TEST
__NOINIT(EXTERNAL_RAM)
#endif
static kits::Kit persisted[kits::kKitCount];
#ifndef KIT_DATA_HOST_TEST
__NOINIT(EXTERNAL_RAM)
#endif
static uint8_t persistedKnown; // 1 = known; anything else = unknown

namespace kits
{
void reset()
{
    memset(store, 0, sizeof(store));
}

Kit& kit(uint8_t index)
{
    return store[index < kKitCount ? index : kKitCount - 1];
}

const Kit& kitConst(uint8_t index)
{
    return store[index < kKitCount ? index : kKitCount - 1];
}

bool isUnused(const Kit& k)
{
    if (k.type != kTypeNone || k.flags != 0 || k.synthInstrument != 0)
    {
        return false;
    }
    for (uint8_t m = 0; m < kMemberCount; m++)
    {
        if (k.members[m].flags != 0)
        {
            return false;
        }
    }
    return true;
}

void markPersisted()
{
    memcpy(persisted, store, sizeof(store));
    persistedKnown = 1;
}

void markPersistenceUnknown()
{
    persistedKnown = 0;
}

bool hasUnpersistedChanges()
{
    return persistedKnown != 1 || memcmp(persisted, store, sizeof(store)) != 0;
}

bool anyData()
{
    for (uint8_t i = 0; i < kKitCount; i++)
    {
        if (!isUnused(store[i]))
        {
            return true;
        }
    }
    return false;
}

void resetKit(uint8_t index)
{
    if (index < kKitCount)
    {
        memset(&store[index], 0, sizeof(Kit));
    }
}

void clearMember(uint8_t kitIndex, uint8_t member)
{
    if (kitIndex < kKitCount && member < kMemberCount)
    {
        memset(&store[kitIndex].members[member], 0, sizeof(Member));
    }
}

MemberState memberState(uint8_t kitIndex, uint8_t member)
{
    if (kitIndex >= kKitCount || member >= kMemberCount)
    {
        return kMemberEmpty;
    }
    const Member& m = store[kitIndex].members[member];
    if (m.flags & kHasNote)
    {
        return kMemberNote;
    }
    if (m.flags & (kHasFx1 | kHasFx2))
    {
        return kMemberFxOnly;
    }
    return kMemberEmpty;
}

MutationResult setNote(uint8_t kitIndex, uint8_t member, uint8_t note)
{
    if (kitIndex >= kKitCount || member >= kMemberCount || note > 127)
    {
        return kMutationBadArgument;
    }
    Member& m = store[kitIndex].members[member];
    m.note = note;
    m.flags |= kHasNote;
    return kMutationOk;
}

MutationResult clearNote(uint8_t kitIndex, uint8_t member)
{
    if (kitIndex >= kKitCount || member >= kMemberCount)
    {
        return kMutationBadArgument;
    }
    Member& m = store[kitIndex].members[member];
    m.flags &= ~(kHasNote | kHasVelocity);
    m.note = 0;
    m.velocity = 0;
    return kMutationOk;
}

MutationResult setVelocity(uint8_t kitIndex, uint8_t member, uint8_t velocity)
{
    if (kitIndex >= kKitCount || member >= kMemberCount || velocity > 127)
    {
        return kMutationBadArgument;
    }
    // Kit Editor follows Pattern volume/velocity's 0-100 range, even though the
    // underlying note event can represent higher MIDI velocities.
    if (velocity > 100) velocity = 100;
    Member& m = store[kitIndex].members[member];
    if (!(m.flags & kHasNote))
    {
        return kMutationNoNote;
    }
    m.velocity = velocity;
    m.flags |= kHasVelocity;
    return kMutationOk;
}

MutationResult clearVelocity(uint8_t kitIndex, uint8_t member)
{
    if (kitIndex >= kKitCount || member >= kMemberCount)
    {
        return kMutationBadArgument;
    }
    Member& m = store[kitIndex].members[member];
    m.flags &= ~kHasVelocity;
    m.velocity = 0;
    return kMutationOk;
}

MutationResult setFx(uint8_t kitIndex, uint8_t member, uint8_t displayedSlot, uint8_t fxType, uint8_t fxValue)
{
    if (kitIndex >= kKitCount || member >= kMemberCount || displayedSlot >= 2 || fxType == 0)
    {
        return kMutationBadArgument;
    }
    Member& m = store[kitIndex].members[member];
    const uint8_t flag = displayedSlot == 0 ? kHasFx1 : kHasFx2;
    m.fxType[displayedSlot] = fxType;
    m.fxValue[displayedSlot] = fxValue;
    m.flags |= flag;
    return kMutationOk;
}

MutationResult clearFx(uint8_t kitIndex, uint8_t member, uint8_t displayedSlot)
{
    if (kitIndex >= kKitCount || member >= kMemberCount || displayedSlot >= 2)
    {
        return kMutationBadArgument;
    }
    Member& m = store[kitIndex].members[member];
    const uint8_t flag = displayedSlot == 0 ? kHasFx1 : kHasFx2;
    m.flags &= ~flag;
    m.fxType[displayedSlot] = 0;
    m.fxValue[displayedSlot] = 0;
    return kMutationOk;
}

AssignResult assignInstrument(uint8_t kitIndex,
                              uint8_t member,
                              uint8_t instrument,
                              KitType instrumentType,
                              uint8_t defaultNote,
                              uint8_t instrumentLimit)
{
    if (kitIndex >= kKitCount || member >= kMemberCount || instrument >= instrumentLimit ||
        instrumentType == kTypeNone || instrumentType >= kTypeCount)
    {
        return kAssignBadArgument;
    }
    Kit& k = store[kitIndex];
    if (k.type != kTypeNone && k.type != instrumentType)
    {
        return kAssignTypeMismatch;
    }
    k.type = instrumentType; // first assignment establishes the type

    Member& m = k.members[member];
    switch (instrumentType)
    {
        case kTypeSample:
            m.flags |= kHasInstrument;
            m.instrument = instrument;
            if (!(m.flags & kHasNote))
            {
                m.flags |= kHasNote;
                m.note = defaultNote > 127 ? 127 : defaultNote;
            }
            break;
        case kTypeMidi:
            m.flags |= kHasInstrument; // no Note is created
            m.instrument = instrument;
            break;
        default: // Synth: shared at kit level, no Note is created
            k.flags |= kKitHasSynth;
            k.synthInstrument = instrument;
            break;
    }
    return kAssignOk;
}

ResolveResult resolve(uint8_t kitIndex, uint8_t member, uint8_t currentTrackerInstrument, Trigger& out)
{
    memset(&out, 0, sizeof(out));
    out.kit = kitIndex;
    out.member = member;
    if (kitIndex >= kKitCount || member >= kMemberCount)
    {
        return kResolveEmptyMember;
    }
    const Kit& k = store[kitIndex];
    const Member& m = k.members[member];

    out.eventId = eventId(kitIndex, member);
    out.hasAnyData = m.flags != 0;

    out.hasVelocity = (m.flags & kHasVelocity) != 0;
    out.velocity = m.velocity;
    out.hasFx[0] = (m.flags & kHasFx1) != 0;
    out.hasFx[1] = (m.flags & kHasFx2) != 0;
    out.fxType[0] = m.fxType[0];
    out.fxType[1] = m.fxType[1];
    out.fxValue[0] = m.fxValue[0];
    out.fxValue[1] = m.fxValue[1];

    if (!(m.flags & kHasNote))
    {
        return out.hasAnyData ? kResolveNoNote : kResolveEmptyMember;
    }
    out.hasNote = true;
    out.note = m.note;

    if (k.type == kTypeSynth)
    {
        if (!(k.flags & kKitHasSynth))
        {
            return kResolveSynthUnassigned; // instrumentResolved stays false: no instrument is invented
        }
        out.instrumentResolved = true;
        out.instrument = k.synthInstrument;
        return kResolveOk;
    }

    out.instrumentResolved = true;
    if (m.flags & kHasInstrument)
    {
        out.instrument = m.instrument;
    }
    else
    {
        out.instrument = currentTrackerInstrument; // IK-D31
        out.instrumentFromTracker = true;
    }
    return kResolveOk;
}

StepEvent toStepEvent(const Trigger& t)
{
    StepEvent e;
    memset(&e, 0, sizeof(e));
    e.note = t.note;
    e.instrument = t.instrument;
    e.hasVelocity = t.hasVelocity;
    e.velocity = t.velocity;
    for (uint8_t f = 0; f < 2; f++)
    {
        if (t.hasFx[f])
        {
            const uint8_t slot = f == 0 ? 1 : 0; // displayed FX1 -> step->fx[1], FX2 -> step->fx[0]
            e.fxSet[slot] = true;
            e.fxType[slot] = t.fxType[f];
            e.fxValue[slot] = t.fxValue[f];
        }
    }
    return e;
}

bool HeldTable::press(uint8_t button, const Trigger& t)
{
    if (button >= kBankSize)
    {
        return false;
    }
    active[button] = true;
    trigger[button] = t;
    return true;
}

bool HeldTable::release(uint8_t button, Trigger& out)
{
    if (button >= kBankSize || !active[button])
    {
        return false;
    }
    out = trigger[button];
    active[button] = false;
    return true;
}

uint8_t HeldTable::cutOffAll(Trigger* out)
{
    uint8_t n = 0;
    for (uint8_t b = 0; b < kBankSize; b++)
    {
        if (active[b])
        {
            out[n++] = trigger[b];
            active[b] = false;
        }
    }
    return n;
}

ResolveResult trigger(uint8_t kitIndex,
                      uint8_t member,
                      uint8_t currentTrackerInstrument,
                      Mode mode,
                      ModeSink& sink,
                      Trigger* resolved)
{
    Trigger t;
    const ResolveResult result = resolve(kitIndex, member, currentTrackerInstrument, t);
    if (resolved != nullptr)
    {
        *resolved = t;
    }
    if (result != kResolveOk)
    {
        return result;
    }
    switch (mode)
    {
        case kModeAudition: sink.audition(t); break;
        case kModeStepRecording: sink.stepRecord(t); break;
        default: sink.realtimeRecord(t); break;
    }
    return result;
}

void sanitize(uint8_t instrumentLimit)
{
    for (uint8_t i = 0; i < kKitCount; i++)
    {
        Kit& k = store[i];
        if (k.type >= kTypeCount)
        {
            k.type = kTypeNone;
        }
        k.flags &= kKitFlagsMask;
        k.reserved = 0;
        if ((k.flags & kKitHasSynth) && (k.synthInstrument >= instrumentLimit || k.type != kTypeSynth))
        {
            k.flags &= ~kKitHasSynth;
            k.synthInstrument = 0;
        }
        if (!(k.flags & kKitHasSynth))
        {
            k.synthInstrument = 0;
        }
        for (uint8_t m = 0; m < kMemberCount; m++)
        {
            Member& mem = k.members[m];
            mem.flags &= kMemberFlagsMask;
            if ((mem.flags & kHasNote) && mem.note > 127)
            {
                mem.flags &= ~kHasNote;
            }
            if ((mem.flags & kHasInstrument) && mem.instrument >= instrumentLimit)
            {
                mem.flags &= ~kHasInstrument;
            }
            if ((mem.flags & kHasVelocity) && mem.velocity > 100)
            {
                mem.velocity = 100;
            }
            for (uint8_t f = 0; f < 2; f++)
            {
                const uint8_t flag = f == 0 ? kHasFx1 : kHasFx2;
                if ((mem.flags & flag) && mem.fxType[f] == 0)
                {
                    mem.flags &= ~flag;
                }
            }
        }
    }
}

static uint32_t checksumOf(const Kit* data)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>(data);
    uint32_t sum = 0x4B495453u;
    for (size_t i = 0; i < sizeof(Kit) * kKitCount; i++)
    {
        sum = (sum << 1 | sum >> 31) ^ p[i];
    }
    return sum;
}

void buildImage(FileImage& image)
{
    memset(&image, 0, sizeof(image));
    memcpy(image.id, kFileId, 4);
    image.version = kFileVersion;
    image.kitCount = kKitCount;
    image.dataSize = sizeof(FileImage);
    memcpy(image.kit, store, sizeof(store));
    image.checksum = checksumOf(image.kit);
}

bool loadImage(const FileImage& image, uint8_t instrumentLimit)
{
    if (memcmp(image.id, kFileId, 4) != 0 || image.version != kFileVersion ||
        image.kitCount != kKitCount || image.dataSize != sizeof(FileImage) ||
        image.checksum != checksumOf(image.kit))
    {
        return false;
    }
    memcpy(store, image.kit, sizeof(store));
    sanitize(instrumentLimit);
    return true;
}
} // namespace kits

#endif // MOD_INSTRUMENT_KITS
