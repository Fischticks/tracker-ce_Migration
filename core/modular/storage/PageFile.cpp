#include "PageFile.h"

#ifdef MODULAR_INSTRUMENT

#include <cstring>

namespace modular::storage
{
namespace
{
constexpr size_t kHeaderBytes = 16;
constexpr uint16_t kVersion = 1;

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
    size_t cap;
    size_t n = 0;
    bool ok = true;
    void put(const void* d, size_t len)
    {
        if (n + len > cap)
        {
            ok = false;
            return;
        }
        std::memcpy(p + n, d, len);
        n += len;
    }
    void u8(uint8_t v) { put(&v, 1); }
    void u16(uint16_t v) { const uint8_t b[2] = { static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8) }; put(b, 2); }
    void f32(float v) { uint32_t u; std::memcpy(&u, &v, 4); const uint8_t b[4] = { static_cast<uint8_t>(u), static_cast<uint8_t>(u >> 8), static_cast<uint8_t>(u >> 16), static_cast<uint8_t>(u >> 24) }; put(b, 4); }
};

struct Reader
{
    const uint8_t* p;
    size_t size;
    size_t n = 0;
    bool ok = true;
    bool take(void* d, size_t len)
    {
        if (n + len > size)
        {
            ok = false;
            return false;
        }
        std::memcpy(d, p + n, len);
        n += len;
        return true;
    }
    uint8_t u8() { uint8_t v = 0; take(&v, 1); return v; }
    uint16_t u16() { uint8_t b[2] = {}; take(b, 2); return static_cast<uint16_t>(b[0] | (b[1] << 8)); }
    float f32() { uint8_t b[4] = {}; take(b, 4); const uint32_t u = b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<uint32_t>(b[3]) << 24); float v; std::memcpy(&v, &u, 4); return v; }
};
} // namespace

size_t serializePage(const ui::PatcherClipboard& page, uint8_t* out, size_t capacity)
{
    if (page.kind != ui::PatcherClipboard::kPage || page.moduleCount == 0 || capacity < kHeaderBytes)
    {
        return 0;
    }
    Writer w{ out + kHeaderBytes, capacity - kHeaderBytes };
    char name[model::kPageNameCapacity] = {};
    std::memcpy(name, page.pageName, sizeof(name) - 1);
    w.put(name, sizeof(name));
    w.u8(page.moduleCount);
    w.u16(page.connectionCount);
    for (uint8_t i = 0; i < page.moduleCount; ++i)
    {
        const ui::PatcherClipboard::Mod& m = page.mods[i];
        w.u16(m.typeId); w.u16(m.typeVersion); w.u8(m.column); w.u8(m.row); w.u8(m.slotCount);
        for (uint8_t k = 0; k < m.slotCount; ++k)
        {
            w.u16(m.slots[k].key); w.u8(m.slots[k].kind); w.f32(m.slots[k].value);
        }
    }
    for (uint16_t i = 0; i < page.connectionCount; ++i)
    {
        const ui::PatcherClipboard::Con& c = page.cons[i];
        w.u8(c.src); w.u8(c.dst); w.u16(c.srcPort); w.u16(c.dstPort); w.f32(c.strength); w.u8(c.flags);
    }
    if (!w.ok)
    {
        return 0;
    }
    const uint32_t crc = crc32(out + kHeaderBytes, w.n);
    const uint32_t len = static_cast<uint32_t>(w.n);
    std::memcpy(out, "MPGE", 4);
    out[4] = kVersion & 0xFF; out[5] = kVersion >> 8; out[6] = 0; out[7] = 0;
    for (int i = 0; i < 4; ++i) { out[8 + i] = static_cast<uint8_t>(len >> (8 * i)); out[12 + i] = static_cast<uint8_t>(crc >> (8 * i)); }
    return kHeaderBytes + w.n;
}

PageFileResult deserializePage(const uint8_t* data, size_t size, ui::PatcherClipboard* page)
{
    if (size < kHeaderBytes)
    {
        return PageFileResult::kTooShort;
    }
    if (std::memcmp(data, "MPGE", 4) != 0)
    {
        return PageFileResult::kBadMagic;
    }
    if ((data[4] | (data[5] << 8)) != kVersion)
    {
        return PageFileResult::kBadVersion;
    }
    uint32_t len = 0, crc = 0;
    for (int i = 0; i < 4; ++i) { len |= static_cast<uint32_t>(data[8 + i]) << (8 * i); crc |= static_cast<uint32_t>(data[12 + i]) << (8 * i); }
    if (len != size - kHeaderBytes)
    {
        return PageFileResult::kTooShort;
    }
    if (crc32(data + kHeaderBytes, len) != crc)
    {
        return PageFileResult::kBadChecksum;
    }
    Reader r{ data + kHeaderBytes, len };
    ui::PatcherClipboard* c = page;
    // Parsed straight into the caller's buffer; `kind` is set only when everything checked out.
    c->kind = ui::PatcherClipboard::kEmpty;
    r.take(c->pageName, sizeof(c->pageName));
    c->pageName[sizeof(c->pageName) - 1] = '\0';
    c->moduleCount = r.u8();
    c->connectionCount = r.u16();
    bool good = r.ok && c->moduleCount >= 1 && c->moduleCount <= model::kMaxModules &&
                c->connectionCount <= model::kMaxConnections;
    for (uint8_t i = 0; good && i < c->moduleCount; ++i)
    {
        ui::PatcherClipboard::Mod& m = c->mods[i];
        m.typeId = r.u16(); m.typeVersion = r.u16(); m.column = r.u8(); m.row = r.u8(); m.slotCount = r.u8();
        good = r.ok && m.slotCount <= model::kMaxValueSlots && m.column < model::kGridColumns && m.row < model::kGridRows;
        for (uint8_t k = 0; good && k < m.slotCount; ++k)
        {
            m.slots[k].key = r.u16(); m.slots[k].kind = r.u8(); m.slots[k].value = r.f32();
            good = r.ok && m.slots[k].kind <= 1 && m.slots[k].value == m.slots[k].value; // not NaN
        }
    }
    for (uint16_t i = 0; good && i < c->connectionCount; ++i)
    {
        ui::PatcherClipboard::Con& k = c->cons[i];
        k.src = r.u8(); k.dst = r.u8(); k.srcPort = r.u16(); k.dstPort = r.u16(); k.strength = r.f32(); k.flags = r.u8();
        good = r.ok && k.src < c->moduleCount && k.dst < c->moduleCount && k.strength == k.strength;
    }
    if (!good || r.n != len)
    {
        return PageFileResult::kCorrupt; // kind stays kEmpty
    }
    c->kind = ui::PatcherClipboard::kPage;
    return PageFileResult::kOk;
}

} // namespace modular::storage

#endif // MODULAR_INSTRUMENT
