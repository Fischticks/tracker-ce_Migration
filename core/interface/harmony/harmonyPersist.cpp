#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyPersist.h"
#include <string.h>
namespace harmonyPersist {
namespace {
using harmonyEngine::Chord;
using harmonyEngine::Function;
using harmonyEngine::Quality;
using harmonyEngine::Scale;
using harmonyModel::PersistentState;
using harmonyModel::Settings;

// ---------------------------------------------------------------------------------------------------------------
// Persistent ids. The id of a value is its INDEX in the table below. Append only; never reorder, delete or reuse an
// entry: files written by earlier firmware are read through these tables. The static_asserts fail the build when the
// engine gains a value that is not listed here yet (add it at the END). tests/host/test_harmonyPersist.cpp freezes the
// current contents.
constexpr Quality kQualityById[] = { Quality::Major, Quality::Minor, Quality::Diminished, Quality::Augmented, Quality::Sus4,
                                     Quality::Maj7, Quality::Dom7, Quality::Min7, Quality::HalfDim7, Quality::Dim7,
                                     Quality::MinMaj7, Quality::Maj7Sharp5,
                                     Quality::Sus2, Quality::Dom7Sus4, Quality::Quartal3, Quality::Quartal4 };
static_assert(sizeof(kQualityById) / sizeof(kQualityById[0]) == static_cast<size_t>(Quality::kCount), "list new Quality values in kQualityById");
constexpr Function kFunctionById[] = { Function::Tonic, Function::Predominant, Function::Dominant, Function::SecondaryDominant,
                                       Function::SecondaryPredominant, Function::Borrowed, Function::TritoneSub, Function::Passing,
                                       Function::Approach, Function::Prolongation, Function::Sustain, Function::Planing };
static_assert(sizeof(kFunctionById) / sizeof(kFunctionById[0]) == static_cast<size_t>(Function::kCount), "list new Function values in kFunctionById");
constexpr Scale kScaleById[] = { Scale::Major, Scale::NaturalMinor, Scale::Dorian, Scale::Mixolydian, Scale::Lydian,
                                 Scale::Phrygian, Scale::HarmonicMinor, Scale::MelodicMinor };
static_assert(sizeof(kScaleById) / sizeof(kScaleById[0]) == static_cast<size_t>(Scale::kCount), "list new Scale values in kScaleById");
// Presets: id n (1-based) = engine preset index kPresetIndexById[n - 1]. Id 0 = the Generated source.
constexpr uint8_t kPresetIndexById[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33 };
// Cadence ids are Settings::cadence itself (0 Auto, 1.. = harmonyEngine::Ending + 1); scoring ids 0 Musical, 1 Classic.
static_assert(harmonyEngine::kEndingCount == 9, "new Ending values need a persistence review (Task 17 added ids 7..9)");
static_assert(static_cast<uint8_t>(harmonyEngine::ScoreProfile::Musical) == 0 && static_cast<uint8_t>(harmonyEngine::ScoreProfile::Classic) == 1, "scoring ids");
// Constraint kinds (the file never stores Config option numbers).
enum ConstraintKind : uint8_t { kKindAuto = 0, kKindLockChord = 1, kKindLockVoicing = 2, kKindDegree = 3, kKindStructural = 4 };

template <typename T, size_t N>
uint8_t indexOf(const T (&table)[N], T value) {
    for (size_t i = 0; i < N; ++i)
        if (table[i] == value) return static_cast<uint8_t>(i);
    return 0xFF;
}

// ---------------------------------------------------------------------------------------------------------------
struct Writer {
    uint8_t* b; size_t cap; size_t n = 0; bool ok = true;
    void u8(uint8_t v) { if (n < cap) b[n] = v; else ok = false; ++n; }
    void u16(uint16_t v) { u8(static_cast<uint8_t>(v)); u8(static_cast<uint8_t>(v >> 8)); }
    void u32(uint32_t v) { u16(static_cast<uint16_t>(v)); u16(static_cast<uint16_t>(v >> 16)); }
};
struct Reader {
    const uint8_t* p; size_t n; size_t pos = 0; bool ok = true;
    uint8_t u8() { if (pos < n) return p[pos++]; ok = false; return 0; }
    uint16_t u16() { const uint16_t lo = u8(); const uint16_t hi = u8(); return static_cast<uint16_t>(lo | (hi << 8)); }
    uint32_t u32() { const uint32_t lo = u16(); const uint32_t hi = u16(); return lo | (hi << 16); }
    size_t left() const { return n - pos; }
};
inline uint8_t popcount16(uint16_t v) { uint8_t c = 0; while (v) { c = static_cast<uint8_t>(c + (v & 1u)); v = static_cast<uint16_t>(v >> 1); } return c; }

// Chord: root, quality id, extensions, function id, scale degree, relative root, bass (0xFF none), interval mask (u16).
// The interval mask (semitones above the root that are chord tones, bit 0 = root) is stored for vocabulary-independent
// recovery; version 1 readers do not use it.
constexpr size_t kChordBytes = 9;
bool putChord(Writer& w, const Chord& c) {
    const uint8_t q = indexOf(kQualityById, c.quality);
    const uint8_t f = indexOf(kFunctionById, c.function);
    if (q == 0xFF || f == 0xFF) return false;
    const uint16_t abs = harmonyEngine::chordToneMask(c);
    const uint8_t r = c.rootPc % 12;
    const uint16_t rel = static_cast<uint16_t>(((abs >> r) | (abs << (12 - r))) & 0xFFF);
    w.u8(c.rootPc); w.u8(q); w.u8(c.ext); w.u8(f); w.u8(c.scaleDegree); w.u8(c.relRoot); w.u8(c.bassPc); w.u16(rel);
    return true;
}
// 0 ok, 1 structurally unusable, 2 well formed but not representable by this reader
int getChord(Reader& r, Chord& c) {
    c.rootPc = r.u8(); const uint8_t q = r.u8(); c.ext = r.u8(); const uint8_t f = r.u8();
    c.scaleDegree = r.u8(); c.relRoot = r.u8(); c.bassPc = r.u8(); (void)r.u16();
    if (!r.ok) return 1;
    if (q >= sizeof(kQualityById) / sizeof(kQualityById[0]) || f >= sizeof(kFunctionById) / sizeof(kFunctionById[0])) return 2;
    c.quality = kQualityById[q];
    c.function = kFunctionById[f];
    if (c.rootPc >= 12 || (c.ext & ~harmonyEngine::kExtAll) != 0 || (c.scaleDegree != harmonyEngine::kNoDegree && c.scaleDegree >= 7) ||
        c.relRoot >= 12 || (c.bassPc != harmonyEngine::kNoBass && c.bassPc >= 12))
        return 2;
    return 0;
}

// Constraint list: 12 x {kind, arg}. Degree anchors: arg = degree | (seventh << 3).
bool putConstraints(Writer& w, const Settings& s) {
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i) {
        const uint8_t opt = s.anchor[i];
        uint8_t kind = kKindAuto, arg = 0;
        if (opt == harmonyConfig::kAnchorAuto) { kind = kKindAuto; }
        else if (opt == harmonyConfig::kAnchorLock) { kind = kKindLockChord; }
        else if (opt == harmonyConfig::kAnchorLockVoicing) { kind = kKindLockVoicing; }
        else if (opt == harmonyConfig::kAnchorStructural) { kind = kKindStructural; }
        else if (harmonyConfig::isStructuralOption(opt)) {                 // structural degree anchor: arg = 1 + (degree * 2 + seventh)
            uint8_t degree, flags;
            if (!harmonyConfig::anchorStep(opt, degree, flags)) return false;
            kind = kKindStructural;
            arg = static_cast<uint8_t>(1 + degree * 2 + ((flags & harmonyEngine::kStepSeventh) ? 1 : 0));
        }
        else {
            uint8_t degree, flags;
            if (!harmonyConfig::anchorStep(opt, degree, flags)) return false;
            kind = kKindDegree;
            arg = static_cast<uint8_t>(degree | ((flags & harmonyEngine::kStepSeventh) ? 0x08 : 0));
        }
        w.u8(kind); w.u8(arg);
    }
    return true;
}
bool getConstraints(Reader& r, Settings& s) {      // false: not representable
    for (uint8_t i = 0; i < harmonyEngine::kMaxPositions; ++i) {
        const uint8_t kind = r.u8(), arg = r.u8();
        if (!r.ok) return false;
        switch (kind) {
            case kKindAuto: if (arg) return false; s.anchor[i] = harmonyConfig::kAnchorAuto; break;
            case kKindLockChord: if (arg) return false; s.anchor[i] = harmonyConfig::kAnchorLock; break;
            case kKindLockVoicing: if (arg) return false; s.anchor[i] = harmonyConfig::kAnchorLockVoicing; break;
            case kKindStructural:
                if (arg > 14) return false;
                s.anchor[i] = arg ? static_cast<uint8_t>(harmonyConfig::kAnchorStructDegree + arg - 1) : harmonyConfig::kAnchorStructural;
                break;
            case kKindDegree: {
                const uint8_t degree = arg & 7, seventh = (arg >> 3) & 1;
                if ((arg & ~0x0F) != 0 || degree > 6) return false;
                s.anchor[i] = static_cast<uint8_t>(harmonyConfig::kAnchorFirstDegree + degree * 2 + seventh);
                break;
            }
            default: return false;
        }
    }
    return true;
}

constexpr size_t kSettingsBytes = 11 + 2 * harmonyEngine::kMaxPositions;
bool putSettings(Writer& w, const Settings& s) {
    const uint8_t sc = scaleId(s.scale), src = presetId(s.source);
    if (sc == 0xFF || src == 0xFF) return false;
    w.u8(s.key); w.u8(sc); w.u8(s.adventurousness); w.u8(s.voiceLeadingFreedom); w.u8(s.low); w.u8(s.high);
    w.u8(s.length); w.u8(src); w.u8(static_cast<uint8_t>((s.fixedSeed ? 1 : 0) | (s.optimizeProgression ? 2 : 0)));
    w.u8(s.scoring); w.u8(s.cadence);
    if (!putConstraints(w, s)) return false;
    w.u8(s.vocabulary);                                   // appended after the constraints (record stays version 1; 35 -> 36 bytes)
    w.u8(s.influence);                                    // appended after the vocabulary byte (36 -> 37 bytes)
    return true;
}
// 0 ok, 1 unusable structure, 2 not representable
int getSettings(Reader& r, Settings& s) {
    s.key = r.u8(); const uint8_t sc = r.u8(); s.adventurousness = r.u8(); s.voiceLeadingFreedom = r.u8(); s.low = r.u8();
    s.high = r.u8(); s.length = r.u8(); const uint8_t src = r.u8(); const uint8_t fl = r.u8(); s.scoring = r.u8(); s.cadence = r.u8();
    if (!r.ok) return 1;
    if (sc >= sizeof(kScaleById) / sizeof(kScaleById[0]) || src > sizeof(kPresetIndexById) / sizeof(kPresetIndexById[0]) || (fl & ~3u) != 0) return 2;
    s.scale = static_cast<uint8_t>(kScaleById[sc]);
    s.source = src == 0 ? 0 : static_cast<uint8_t>(kPresetIndexById[src - 1] + 1);
    s.fixedSeed = (fl & 1) != 0;
    s.optimizeProgression = (fl & 2) != 0;
    if (!getConstraints(r, s)) return 2;
    // Appended field: records written before the vocabulary setting end after the constraints (= Diatonic).
    s.vocabulary = 0;
    if (r.left() > 0) {
        const uint8_t v = r.u8();
        if (v >= harmonyEngine::kVocabCount) return 2;
        s.vocabulary = v;
    }
    s.influence = 0;
    if (r.left() > 0) {
        const uint8_t v = r.u8();
        if (v >= harmonyEngine::kInfluenceCount) return 2;
        s.influence = v;
    }
    return 0;
}

void beginRecord(Writer& w, uint16_t tag, size_t& lenPos) {
    w.u16(tag); w.u8(1); w.u8(0);
    lenPos = w.n; w.u16(0);
}
void endRecord(Writer& w, size_t lenPos) {
    const size_t len = w.n - lenPos - 2;
    if (!w.ok || len > 0xFFFF) { w.ok = false; return; }
    w.b[lenPos] = static_cast<uint8_t>(len);
    w.b[lenPos + 1] = static_cast<uint8_t>(len >> 8);
}
}   // namespace

uint32_t crc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
uint8_t qualityId(Quality q) { return indexOf(kQualityById, q); }
uint8_t functionId(Function f) { return indexOf(kFunctionById, f); }
uint8_t scaleId(uint8_t scale) { return scale < static_cast<uint8_t>(Scale::kCount) ? indexOf(kScaleById, static_cast<Scale>(scale)) : 0xFF; }
uint8_t presetId(uint8_t source) {
    if (source == 0) return 0;
    for (size_t i = 0; i < sizeof(kPresetIndexById) / sizeof(kPresetIndexById[0]); ++i)
        if (kPresetIndexById[i] == source - 1) return static_cast<uint8_t>(i + 1);
    return 0xFF;
}

size_t encode(const PersistentState& st, uint8_t* out, size_t cap) {
    if (!out || cap < kHeaderSize) return 0;
    Writer w{out, cap};
    for (size_t i = 0; i < kHeaderSize; ++i) w.u8(0);
    size_t lp;
    // State
    beginRecord(w, kTagState, lp);
    w.u8(static_cast<uint8_t>(st.progState)); w.u8(st.progLength); w.u8(st.hasResult ? 1 : 0);
    w.u32(st.nextSeed); w.u32(st.usedSeed); w.u32(st.voicingSeed); w.u32(st.revoices); w.u32(st.edits);
    endRecord(w, lp);
    // Settings
    beginRecord(w, kTagSettings, lp);
    if (!putSettings(w, st.current)) return 0;
    endRecord(w, lp);
    beginRecord(w, kTagGenerated, lp);
    if (!putSettings(w, st.generated)) return 0;
    endRecord(w, lp);
    if (st.hasResult) {
        const harmonyEngine::Progression& p = st.progression;
        beginRecord(w, kTagProgression, lp);
        const uint8_t ksc = scaleId(static_cast<uint8_t>(p.key.scale));
        if (ksc == 0xFF) return 0;
        w.u8(p.key.tonic); w.u8(ksc); w.u8(p.length); w.u16(p.usedMask);
        for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c)
            if ((p.usedMask >> c) & 1u) if (!putChord(w, p.chords[c])) return 0;
        endRecord(w, lp);
        beginRecord(w, kTagNotes, lp);
        for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c)
            if ((p.usedMask >> c) & 1u) for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) w.u8(st.notes[c][v]);
        endRecord(w, lp);
    }
    // Locks
    beginRecord(w, kTagLocks, lp);
    uint16_t validMask = 0, notesMask = 0;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
        if (st.lockValid[c]) validMask = static_cast<uint16_t>(validMask | (1u << c));
        if (st.lockValid[c] && st.lockNotesValid[c]) notesMask = static_cast<uint16_t>(notesMask | (1u << c));
    }
    w.u16(validMask); w.u16(notesMask);
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c)
        if ((validMask >> c) & 1u) if (!putChord(w, st.lockChord[c])) return 0;
    for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c)
        if ((notesMask >> c) & 1u) for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) w.u8(st.lockNotes[c][v]);
    endRecord(w, lp);
    if (!w.ok || w.n > cap || w.n > kMaxImageSize) return 0;
    // Header
    const uint32_t crc = crc32(out + kHeaderSize, w.n - kHeaderSize);
    out[0] = 'H'; out[1] = 'A'; out[2] = 'R'; out[3] = 'M';
    out[4] = static_cast<uint8_t>(kContainerVersion); out[5] = static_cast<uint8_t>(kContainerVersion >> 8);
    out[6] = static_cast<uint8_t>(kHeaderSize); out[7] = 0;
    for (int i = 0; i < 4; ++i) out[8 + i] = static_cast<uint8_t>(static_cast<uint32_t>(w.n) >> (8 * i));
    for (int i = 0; i < 4; ++i) out[12 + i] = static_cast<uint8_t>(crc >> (8 * i));
    return w.n;
}

DecodeStatus decode(const uint8_t* data, size_t size, PersistentState& out) {
    if (!data || size < kHeaderSize || memcmp(data, "HARM", 4) != 0) return DecodeStatus::Invalid;
    Reader h{data + 4, kHeaderSize - 4};
    const uint16_t containerVersion = h.u16();
    const uint16_t headerSize = h.u16();
    const uint32_t totalSize = h.u32();
    const uint32_t crc = h.u32();
    if (headerSize < kHeaderSize || headerSize > totalSize || totalSize != size) return DecodeStatus::Invalid;
    if (crc32(data + headerSize, size - headerSize) != crc) return DecodeStatus::Invalid;
    if (containerVersion == 0) return DecodeStatus::Invalid;
    if (containerVersion > kContainerVersion) return DecodeStatus::Unsupported;

    PersistentState st;
    bool haveState = false, haveSettings = false, haveGenerated = false, haveProg = false, haveNotes = false, haveLocks = false;
    bool unsupported = false;
    const uint8_t* notesPayload = nullptr;
    size_t notesLen = 0;
    Reader body{data + headerSize, size - headerSize};
    // Every record is framed and checked; content this reader cannot represent only sets `unsupported`, so a damaged
    // file (Invalid) is always told apart from a newer one (Unsupported).
    while (body.left() > 0) {
        const uint16_t tag = body.u16();
        const uint8_t ver = body.u8();
        (void)body.u8();                                  // flags: reserved
        const uint16_t len = body.u16();
        if (!body.ok || len > body.left() || ver == 0) return DecodeStatus::Invalid;
        const uint8_t* payload = body.p + body.pos;
        body.pos += len;
        Reader r{payload, len};
        int rc = 0;
        switch (tag) {
            case kTagState: {
                if (haveState) return DecodeStatus::Invalid;
                haveState = true;
                if (ver > 1) { unsupported = true; break; }
                const uint8_t ps = r.u8();
                st.progLength = r.u8();
                const uint8_t fl = r.u8();
                st.nextSeed = r.u32(); st.usedSeed = r.u32(); st.voicingSeed = r.u32(); st.revoices = r.u32(); st.edits = r.u32();
                if (!r.ok) return DecodeStatus::Invalid;
                if (ps > 2 || (fl & ~1u) != 0) { unsupported = true; break; }
                st.progState = static_cast<harmonyModel::ProgressionState>(ps);
                st.hasResult = (fl & 1u) != 0;
                break;
            }
            case kTagSettings:
            case kTagGenerated: {
                bool& have = tag == kTagSettings ? haveSettings : haveGenerated;
                if (have) return DecodeStatus::Invalid;
                have = true;
                if (ver > 1) { unsupported = true; break; }
                rc = getSettings(r, tag == kTagSettings ? st.current : st.generated);
                if (rc == 1) return DecodeStatus::Invalid;
                if (rc == 2) unsupported = true;
                break;
            }
            case kTagProgression: {
                if (haveProg) return DecodeStatus::Invalid;
                haveProg = true;
                if (ver > 1) { unsupported = true; break; }
                const uint8_t tonic = r.u8(), sc = r.u8();
                st.progression.length = r.u8();
                st.progression.usedMask = r.u16();
                if (!r.ok) return DecodeStatus::Invalid;
                if (tonic >= 12 || sc >= sizeof(kScaleById) / sizeof(kScaleById[0]) ||
                    st.progression.length > harmonyEngine::kMaxPositions ||
                    (st.progression.usedMask >> harmonyEngine::kMaxPositions) != 0 ||
                    popcount16(st.progression.usedMask) != st.progression.length) {
                    unsupported = true;
                    break;
                }
                st.progression.key.tonic = tonic;
                st.progression.key.scale = kScaleById[sc];
                for (uint8_t c = 0; c < harmonyEngine::kMaxPositions && !unsupported; ++c) {
                    if (!((st.progression.usedMask >> c) & 1u)) continue;
                    rc = getChord(r, st.progression.chords[c]);
                    if (rc == 1) return DecodeStatus::Invalid;
                    if (rc == 2) unsupported = true;
                }
                break;
            }
            case kTagNotes: {
                if (haveNotes) return DecodeStatus::Invalid;
                haveNotes = true;
                if (ver > 1) { unsupported = true; break; }
                notesPayload = payload;                   // needs the progression's used mask: parsed below
                notesLen = len;
                break;
            }
            case kTagLocks: {
                if (haveLocks) return DecodeStatus::Invalid;
                haveLocks = true;
                if (ver > 1) { unsupported = true; break; }
                const uint16_t vm = r.u16(), nm = r.u16();
                if (!r.ok) return DecodeStatus::Invalid;
                if ((vm >> harmonyEngine::kMaxPositions) != 0 || (nm & ~vm) != 0) { unsupported = true; break; }
                for (uint8_t c = 0; c < harmonyEngine::kMaxPositions && !unsupported; ++c) {
                    if (!((vm >> c) & 1u)) continue;
                    st.lockValid[c] = true;
                    rc = getChord(r, st.lockChord[c]);
                    if (rc == 1) return DecodeStatus::Invalid;
                    if (rc == 2) unsupported = true;
                }
                for (uint8_t c = 0; c < harmonyEngine::kMaxPositions && !unsupported; ++c) {
                    if (!((nm >> c) & 1u)) continue;
                    st.lockNotesValid[c] = true;
                    for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) st.lockNotes[c][v] = r.u8();
                    if (!r.ok) return DecodeStatus::Invalid;
                }
                break;
            }
            default:
                if (tag & 0x8000u) unsupported = true;    // an unknown CRITICAL record: do not pretend to understand the file
                break;                                    // an unknown optional record is skipped
        }
    }
    if (!haveState || !haveSettings || !haveGenerated || !haveLocks) return DecodeStatus::Invalid;
    if (unsupported) return DecodeStatus::Unsupported;
    if (st.hasResult != haveProg || st.hasResult != haveNotes) return DecodeStatus::Invalid;
    if (st.hasResult) {
        Reader r{notesPayload, notesLen};
        for (uint8_t c = 0; c < harmonyEngine::kMaxPositions; ++c) {
            if (!((st.progression.usedMask >> c) & 1u)) continue;
            for (uint8_t v = 0; v < harmonyEngine::kVoices; ++v) st.notes[c][v] = r.u8();
        }
        if (!r.ok) return DecodeStatus::Invalid;
    }
    out = st;
    return DecodeStatus::Ok;
}
}
#endif
