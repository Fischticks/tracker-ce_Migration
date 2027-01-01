// Patch file: serialization of the authored patch (PatchModel).
//
// Layout (little-endian):
//   "MODP"  u16 version(1)  u16 reserved(0)  u32 payloadBytes  u32 crc32(payload)
//   payload:
//     u16 idCounter   u16 moduleCount   u16 connectionCount
//     kMaxPages x { char name[kPageNameCapacity]  u32 displayColorRgb }
//     moduleCount x { u16 id  u16 typeId  u16 typeVersion  u8 page  u8 column  u8 row  u8 slotCount
//                     slotCount x { u16 key  u8 kind  f32 value } }
//     connectionCount x { u16 srcModule  u16 srcPort  u16 dstModule  u16 dstPort  f32 strength  u8 flags }
// A module is stored by type id, so the file survives registry reordering; an unknown type rejects
// the whole file (nothing is half-loaded). Derived data (block layout, ports) is never stored.
#include "PatchModel.h"

#ifdef MODULAR_INSTRUMENT

#include "ModuleRegistry.h"

#include <cmath>
#include <cstring>
#include <new>

namespace modular::model
{
namespace
{
constexpr uint8_t kMagic[4] = { 'M', 'O', 'D', 'P' };
constexpr uint16_t kVersion = 1;
constexpr size_t kHeaderBytes = 16;

uint32_t crc32(const uint8_t* d, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i)
    {
        c ^= d[i];
        for (int k = 0; k < 8; ++k)
        {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

struct Writer
{
    uint8_t* p;
    size_t cap, n = 0;
    bool ok = true;
    void u8(uint8_t v) { if (n < cap) p[n++] = v; else ok = false; }
    void u16(uint16_t v) { u8(v & 0xFF); u8(v >> 8); }
    void u32(uint32_t v) { u16(v & 0xFFFF); u16(v >> 16); }
    void f32(float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); }
    void raw(const void* d, size_t len) { for (size_t i = 0; i < len; ++i) u8(static_cast<const uint8_t*>(d)[i]); }
};

struct Reader
{
    const uint8_t* p;
    size_t size, n = 0;
    bool ok = true;
    uint8_t u8() { if (n < size) return p[n++]; ok = false; return 0; }
    uint16_t u16() { const uint16_t a = u8(); return static_cast<uint16_t>(a | (u8() << 8)); }
    uint32_t u32() { const uint32_t a = u16(); return a | (static_cast<uint32_t>(u16()) << 16); }
    float f32() { const uint32_t v = u32(); float f; std::memcpy(&f, &v, 4); return f; }
    void raw(void* d, size_t len) { for (size_t i = 0; i < len; ++i) static_cast<uint8_t*>(d)[i] = u8(); }
};
} // namespace

void PatchModel::clear()
{
    const uint32_t rev = revision_ + 1;
    *this = PatchModel();
    revision_ = rev;
}

size_t PatchModel::serialize(uint8_t* out, size_t capacity) const
{
    if (capacity < kHeaderBytes)
    {
        return 0;
    }
    Writer w{ out + kHeaderBytes, capacity - kHeaderBytes };
    w.u16(idCounter_);
    w.u16(moduleCount_);
    w.u16(connectionCount_);
    for (int i = 0; i < kMaxPages; ++i)
    {
        w.raw(pages_[i].name, kPageNameCapacity);
        w.u32(pages_[i].displayColorRgb);
    }
    for (int i = 0; i < kMaxModules; ++i)
    {
        const ModuleRecord& m = modules_[i];
        if (m.id == kInvalidModuleId)
        {
            continue;
        }
        LayoutEntry le;
        getLayout(m.id, &le);
        w.u16(m.id); w.u16(m.type.typeId); w.u16(m.type.typeVersion);
        w.u8(le.page); w.u8(le.column); w.u8(le.row); w.u8(m.slotCount);
        for (int s = 0; s < m.slotCount; ++s)
        {
            w.u16(m.slots[s].key); w.u8(static_cast<uint8_t>(m.slots[s].kind)); w.f32(m.slots[s].value);
        }
    }
    for (uint16_t i = 0; i < connectionCount_; ++i)
    {
        const ConnectionRecord& c = connections_[i];
        w.u16(c.srcModule); w.u16(c.srcPort); w.u16(c.dstModule); w.u16(c.dstPort); w.f32(c.strength); w.u8(c.flags);
    }
    if (!w.ok)
    {
        return 0;
    }
    std::memcpy(out, kMagic, 4);
    Writer h{ out + 4, 12 };
    h.u16(kVersion); h.u16(0); h.u32(static_cast<uint32_t>(w.n)); h.u32(crc32(out + kHeaderBytes, w.n));
    return kHeaderBytes + w.n;
}

PatchModel::LoadResult PatchModel::deserialize(const uint8_t* data, size_t size)
{
    if (size < kHeaderBytes)
    {
        return LoadResult::kTooShort;
    }
    if (std::memcmp(data, kMagic, 4) != 0)
    {
        return LoadResult::kBadMagic;
    }
    Reader h{ data + 4, 12 };
    const uint16_t version = h.u16();
    h.u16();
    const uint32_t payload = h.u32(), crc = h.u32();
    if (version != kVersion)
    {
        return LoadResult::kBadVersion;
    }
    if (payload > size - kHeaderBytes)
    {
        return LoadResult::kTooShort;
    }
    if (crc32(data + kHeaderBytes, payload) != crc)
    {
        return LoadResult::kBadChecksum;
    }

    PatchModel* t = new (std::nothrow) PatchModel();
    if (t == nullptr)
    {
        return LoadResult::kNoMemory;
    }
    Reader r{ data + kHeaderBytes, payload };
    LoadResult result = LoadResult::kCorrupt;
    do
    {
        t->idCounter_ = r.u16();
        const unsigned mods = r.u16(), conns = r.u16();
        if (mods > kMaxModules || conns > kMaxConnections)
        {
            break;
        }
        for (int i = 0; i < kMaxPages; ++i)
        {
            r.raw(t->pages_[i].name, kPageNameCapacity);
            t->pages_[i].name[kPageNameCapacity - 1] = '\0';
            t->pages_[i].displayColorRgb = r.u32();
        }
        bool bad = false;
        for (unsigned i = 0; i < mods && r.ok && !bad; ++i)
        {
            ModuleRecord& m = t->modules_[i];
            m.id = r.u16();
            m.type.typeId = r.u16();
            m.type.typeVersion = r.u16();
            LayoutEntry& le = t->layout_[i];
            le.id = m.id; le.page = r.u8(); le.column = r.u8(); le.row = r.u8();
            m.slotCount = r.u8();
            const ModuleTypeDescriptor* td = findModuleType(m.type);
            if (td == nullptr)
            {
                result = LoadResult::kUnknownType;
                bad = true;
                break;
            }
            if (m.slotCount > kMaxValueSlots || m.id == kInvalidModuleId || m.id > t->idCounter_)
            {
                bad = true;
                break;
            }
            // Rebuild the slots in descriptor order: values the file has are kept (clamped to the
            // descriptor range), values it lacks (a newer registry) take their defaults.
            ValueSlot stored[kMaxValueSlots];
            for (int s = 0; s < m.slotCount; ++s)
            {
                stored[s].key = r.u16();
                const uint8_t kind = r.u8();
                stored[s].value = r.f32();
                const ValueDescriptor* vd = findValue(*td, stored[s].key);
                if (vd == nullptr || kind > 1 || static_cast<uint8_t>(vd->kind) != kind ||
                    !std::isfinite(stored[s].value))
                {
                    bad = true;
                    break;
                }
                stored[s].kind = static_cast<ValueKind>(kind);
            }
            if (bad)
            {
                break;
            }
            if (td->valueCount > kMaxValueSlots)
            {
                bad = true;
                break;
            }
            const int storedCount = m.slotCount;
            m.slotCount = td->valueCount;
            for (int v = 0; v < td->valueCount; ++v)
            {
                const ValueDescriptor& vd = td->values[v];
                ValueSlot& sl = m.slots[v];
                sl.key = vd.key;
                sl.kind = vd.kind;
                sl.value = vd.defaultValue;
                for (int s = 0; s < storedCount; ++s)
                {
                    if (stored[s].key == vd.key)
                    {
                        sl.value = stored[s].value;
                        if (vd.minValue < vd.maxValue)
                        {
                            sl.value = sl.value < vd.minValue ? vd.minValue : (sl.value > vd.maxValue ? vd.maxValue : sl.value);
                        }
                    }
                }
            }
        }
        if (bad)
        {
            if (result != LoadResult::kUnknownType)
            {
                result = LoadResult::kCorrupt;
            }
            break;
        }
        t->moduleCount_ = static_cast<uint8_t>(mods);
        for (unsigned i = 0; i < conns && r.ok; ++i)
        {
            ConnectionRecord& c = t->connections_[i];
            c.srcModule = r.u16(); c.srcPort = r.u16(); c.dstModule = r.u16(); c.dstPort = r.u16();
            c.strength = r.f32(); c.flags = r.u8();
            if (!std::isfinite(c.strength))
            {
                r.ok = false;
            }
        }
        t->connectionCount_ = static_cast<uint16_t>(conns);
        if (!r.ok || r.n != payload || !t->checkInvariants())
        {
            break;
        }
        result = LoadResult::kOk;
    } while (false);
    if (result == LoadResult::kOk)
    {
        const uint32_t rev = revision_ + 1;
        *this = *t;
        revision_ = rev;
    }
    delete t;
    return result;
}

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
