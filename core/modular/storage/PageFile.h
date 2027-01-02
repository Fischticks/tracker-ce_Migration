#ifndef MODULAR_STORAGE_PAGEFILE_H_
#define MODULAR_STORAGE_PAGEFILE_H_

// Exported Patcher pages (ModularSystem/Pages/<name>.mpg): one page's modules, where they sit, their values,
// the connections between them and the page name. Binary, little-endian, versioned, CRC-protected
//   "MPGE"  u16 version(1)  u16 reserved(0)  u32 payloadBytes  u32 crc32(payload)
//   payload: name[17]  u8 moduleCount  u16 connectionCount
//            per module:     u16 typeId  u16 typeVersion  u8 column  u8 row  u8 slotCount  slotCount * (u16 key  u8 kind  f32 value)
//            per connection: u8 src  u8 dst  u16 srcPort  u16 dstPort  f32 strength  u8 flags
// Whether the module types exist is checked when the page is built, not here.
#ifdef MODULAR_INSTRUMENT

#include "../ui/PatcherSession.h"

#include <cstddef>
#include <cstdint>

namespace modular::storage
{
inline constexpr const char* kSystemDir = "ModularSystem";
inline constexpr const char* kPagesDir = "ModularSystem/Pages";
inline constexpr const char* kPageExtension = ".mpg";
inline constexpr size_t kMaxPageFileBytes = 8 * 1024;

enum class PageFileResult : uint8_t { kOk, kTooShort, kBadMagic, kBadVersion, kBadChecksum, kCorrupt, kTooBig };

// Returns the byte count written, or 0 when `capacity` is too small or `page` is not a page.
size_t serializePage(const ui::PatcherClipboard& page, uint8_t* out, size_t capacity);
// On any failure `page->kind` is kEmpty (the rest of the buffer is scratch).
PageFileResult deserializePage(const uint8_t* data, size_t size, ui::PatcherClipboard* page);

} // namespace modular::storage

#endif
#endif
