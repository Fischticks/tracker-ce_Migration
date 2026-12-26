#ifndef INTERFACE_HARMONY_PERSIST_H_
#define INTERFACE_HARMONY_PERSIST_H_
// Harmony project state <-> bytes. Pure codec: no file system, no engine search, no allocation.
//
// File layout (little-endian, written and read field by field; never a memcpy of a C++ struct):
//   Header (16 bytes): "HARM" | containerVersion u16 | headerSize u16 | totalSize u32 | crc32 u32
//       crc32 (IEEE 802.3) covers every byte from headerSize to totalSize.
//   Records, repeated: tag u16 | recordVersion u8 | flags u8 (reserved, written 0) | length u16 | payload
//       tag bit 15 = CRITICAL: a reader that does not understand a critical record must not load the file.
//       An unknown optional record is skipped.
// Compatibility rules (see docs/migration/harmony-persistence.md):
//   * add a field        -> append to the record payload; readers accept length >= what they know and ignore the rest
//   * change a field     -> bump that record's version; an older reader then treats the record as unknown
//   * add a feature      -> add a record with a new tag
//   * containerVersion   -> only for a change to this framing
// Numbers stored in the file are persistent ids (see the tables in harmonyPersist.cpp), never raw enum values.
#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyModel.h"
#include <stddef.h>
#include <stdint.h>
namespace harmonyPersist {
constexpr uint16_t kContainerVersion = 1;
constexpr size_t kHeaderSize = 16;
constexpr size_t kMaxImageSize = 1024;     // bound for everything version 1 writes (about 470 bytes at most)
// Record tags. Bit 15 marks a record as critical. Never reuse a number.
enum Tag : uint16_t {
    kTagState = 0x8001,          // progression state, counters
    kTagSettings = 0x8002,       // current settings + constraints
    kTagGenerated = 0x8003,      // settings behind the progression on screen + constraints
    kTagProgression = 0x8004,    // key, chords
    kTagNotes = 0x8005,          // exact notes
    kTagLocks = 0x8006,          // locked chords and notes
    // Reserved for later workstreams (not written or understood yet): 0x0007 influence profile (F),
    // 0x0008 structural chords (E), 0x0009 extra generation settings (D/E/F).
};
enum class DecodeStatus : uint8_t {
    Ok = 0,
    Invalid,        // not a usable Harmony file: wrong magic, bad CRC, truncated, broken framing, missing or duplicate record
    Unsupported     // a well-formed file whose content this firmware cannot represent (newer container/record, unknown id)
};
// Encode. Returns the number of bytes written, or 0 if the state cannot be represented or `cap` is too small.
size_t encode(const harmonyModel::PersistentState& state, uint8_t* out, size_t cap);
// Decode. `out` is only meaningful when Ok is returned.
DecodeStatus decode(const uint8_t* data, size_t size, harmonyModel::PersistentState& out);
uint32_t crc32(const uint8_t* data, size_t size);
// Persistent-id helpers, exposed so the tests can freeze them. 0xFF = not representable.
uint8_t qualityId(harmonyEngine::Quality q);
uint8_t functionId(harmonyEngine::Function f);
uint8_t scaleId(uint8_t scale);
uint8_t presetId(uint8_t settingsSource);     // Settings::source (0 = generated, n = preset index + 1) -> id
}
#endif
#endif
