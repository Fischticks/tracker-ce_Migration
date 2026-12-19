#include "kitData.h"

#ifdef MOD_INSTRUMENT_KITS

#include <string.h>

#ifndef KIT_DATA_HOST_TEST
#include <cr_section_macros.h>
// ~1.1 KB. External RAM (not DTC, which has < 1 KB free on Tracker+).
__NOINIT(EXTERNAL_RAM)
#endif
static kits::Kit store[kits::kKitCount];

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

bool isEmpty(const Kit& k)
{
    if (k.flags != 0 || k.type != kTypeSample || k.synthInstrument != 0)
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

bool anyData()
{
    for (uint8_t i = 0; i < kKitCount; i++)
    {
        if (!isEmpty(store[i]))
        {
            return true;
        }
    }
    return false;
}

ResolveResult resolve(uint8_t kitIndex, uint8_t member, Trigger& out)
{
    memset(&out, 0, sizeof(out));
    if (kitIndex >= kKitCount || member >= kMemberCount)
    {
        return kResolveEmpty;
    }
    const Kit& k = store[kitIndex];
    const Member& m = k.members[member];

    out.eventId = eventId(kitIndex, member);

    if (!(m.flags & kHasNote))
    {
        return kResolveEmpty;
    }

    if (k.type == kTypeSynth)
    {
        if (!(k.flags & kKitHasSynth))
        {
            return kResolveNoInstrument;
        }
        out.instrument = k.synthInstrument;
    }
    else
    {
        if (!(m.flags & kHasInstrument))
        {
            return kResolveNoInstrument;
        }
        out.instrument = m.instrument;
    }

    out.valid = true;
    out.note = m.note;
    out.hasVelocity = (m.flags & kHasVelocity) != 0;
    out.velocity = m.velocity;
    out.hasFx[0] = (m.flags & kHasFx1) != 0;
    out.hasFx[1] = (m.flags & kHasFx2) != 0;
    out.fxType[0] = m.fxType[0];
    out.fxType[1] = m.fxType[1];
    out.fxValue[0] = m.fxValue[0];
    out.fxValue[1] = m.fxValue[1];
    return kResolveOk;
}

bool selectKit(uint8_t kitIndex)
{
    Kit& k = kit(kitIndex);
    if (k.flags & kKitInitialized)
    {
        return false;
    }
    k.flags |= kKitInitialized; // type stays Sample, no members are created
    return true;
}

void sanitize(uint8_t instrumentLimit)
{
    for (uint8_t i = 0; i < kKitCount; i++)
    {
        Kit& k = store[i];
        if (k.type >= kTypeCount)
        {
            k.type = kTypeSample;
        }
        k.flags &= kKitFlagsMask;
        k.reserved = 0;
        if ((k.flags & kKitHasSynth) && k.synthInstrument >= instrumentLimit)
        {
            k.flags &= ~kKitHasSynth;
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
            if ((mem.flags & kHasVelocity) && mem.velocity > 127)
            {
                mem.flags &= ~kHasVelocity;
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
