// Host tests for the Harmony file layer (harmonyStore) and the project lifecycle around it, using an in-memory file
// system with fault injection. The firmware adapter (core/FileManager/HarmonyStorage.cpp) only maps harmonyStore::Io
// onto the platform FileSystem; it is compiled by the firmware build, not here.
//
// Build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Wno-array-bounds -Wno-comment -DMOD_CHORD_PAD_HARMONY -Icore/interface \
//       -Icore/source/harmonyEngine tests/host/test_harmonyStore.cpp core/interface/harmony/harmonyStore.cpp \
//       core/interface/harmony/harmonyPersist.cpp core/interface/harmony/harmonyPadContext.cpp \
//       core/interface/harmony/harmonyConfigModel.cpp core/interface/harmony/harmonyModel.cpp \
//       core/source/harmonyEngine/*.cpp -o /tmp/test_harmonyStore
#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyModel.h"
#include "harmony/harmonyPersist.h"
#include "harmony/harmonyStore.h"
#include "harmonyEngine.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

namespace hm = harmonyModel;
namespace hc = harmonyConfig;
namespace hp = harmonyPersist;
namespace hs = harmonyStore;
namespace he = harmonyEngine;
using Bytes = std::vector<uint8_t>;

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 1) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    uint32_t below(uint32_t n) { return next() % n; }
};

static bool sameSettings(const hm::Settings& a, const hm::Settings& b) {
    return a.key == b.key && a.scale == b.scale && a.adventurousness == b.adventurousness && a.voiceLeadingFreedom == b.voiceLeadingFreedom &&
           a.low == b.low && a.high == b.high && a.length == b.length && a.source == b.source && a.fixedSeed == b.fixedSeed &&
           a.optimizeProgression == b.optimizeProgression && a.scoring == b.scoring && a.cadence == b.cadence &&
           memcmp(a.anchor, b.anchor, sizeof(a.anchor)) == 0;
}
static bool sameChord(const he::Chord& a, const he::Chord& b) {
    return a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.function == b.function && a.scaleDegree == b.scaleDegree &&
           a.relRoot == b.relRoot && a.bassPc == b.bassPc;
}
static bool sameState(const hm::PersistentState& a, const hm::PersistentState& b) {
    if (!sameSettings(a.current, b.current) || !sameSettings(a.generated, b.generated) || a.progState != b.progState || a.progLength != b.progLength ||
        a.hasResult != b.hasResult || a.nextSeed != b.nextSeed || a.usedSeed != b.usedSeed || a.voicingSeed != b.voicingSeed ||
        a.revoices != b.revoices || a.edits != b.edits)
        return false;
    if (a.hasResult) {
        if (a.progression.key.tonic != b.progression.key.tonic || a.progression.key.scale != b.progression.key.scale ||
            a.progression.length != b.progression.length || a.progression.usedMask != b.progression.usedMask)
            return false;
        for (uint8_t c = 0; c < he::kMaxPositions; ++c) {
            if (!((a.progression.usedMask >> c) & 1u)) continue;
            if (!sameChord(a.progression.chords[c], b.progression.chords[c]) || memcmp(a.notes[c], b.notes[c], 4) != 0) return false;
        }
    }
    for (uint8_t c = 0; c < he::kMaxPositions; ++c) {
        if (a.lockValid[c] != b.lockValid[c] || a.lockNotesValid[c] != b.lockNotesValid[c]) return false;
        if (a.lockValid[c] && !sameChord(a.lockChord[c], b.lockChord[c])) return false;
        if (a.lockNotesValid[c] && memcmp(a.lockNotes[c], b.lockNotes[c], 4) != 0) return false;
    }
    return true;
}

// Everything a user can see, as text. Transient messages are left out: the status text of a failed or never-generated
// attempt, and the seed text before a progression exists (a restore does not recreate failed attempts).
static std::string observe(bool withStatus = true) {
    std::string s;
    char b[96];
    const hm::Settings st = hm::getSettings();
    snprintf(b, sizeof b, "S%u %u %u %u %u %u %u %u %d %d %u %u|", st.key, st.scale, st.adventurousness, st.voiceLeadingFreedom, st.low, st.high, st.length, st.source, st.fixedSeed, st.optimizeProgression, st.scoring, st.cadence);
    s += b;
    for (uint8_t i = 0; i < 12; ++i) { snprintf(b, sizeof b, "%u,", st.anchor[i]); s += b; }
    snprintf(b, sizeof b, "|P%d L%u G%d R%u E%u ", static_cast<int>(hm::progressionState()), hm::progressionLength(), hm::hasGenerated(), static_cast<unsigned>(hm::revoiceCount()), static_cast<unsigned>(hm::editCount()));
    s += b;
    if (hm::hasGenerated()) {
        s += hm::seedLabel();
        s += '|';
        if (withStatus) s += hm::statusLabel();
    } else if (withStatus && !hm::hasAttempted()) {
        s += hm::statusLabel();
    }
    for (uint8_t c = 0; c < 12; ++c) {
        s += '[';
        s += hm::chordLabel(c); s += '/'; s += hm::qualityLabel(c); s += '/'; s += hm::functionLabel(c); s += '/'; s += hm::spanLabel(c); s += '/';
        s += hm::chordFieldLabel(c);
        for (uint8_t v = 0; v < 4; ++v) { snprintf(b, sizeof b, " %u:%s", hm::noteAt(c, v), hm::noteRoleLabel(c, v)); s += b; }
        s += ']';
    }
    return s;
}

static hm::Settings randomSettings(Rng& r, hm::Settings s) {
    static const uint8_t lows[] = {36, 43, 48, 52}, highs[] = {72, 79, 84};
    switch (r.below(10)) {
        case 0: s.key = static_cast<uint8_t>(r.below(12)); break;
        case 1: s.scale = static_cast<uint8_t>(r.below(static_cast<uint32_t>(he::Scale::kCount))); break;
        case 2: s.adventurousness = static_cast<uint8_t>(r.below(5)); break;
        case 3: s.voiceLeadingFreedom = static_cast<uint8_t>(r.below(5)); break;
        case 4: s.length = static_cast<uint8_t>(1 + r.below(12)); break;
        case 5: s.source = r.below(4) == 0 ? static_cast<uint8_t>(1 + r.below(he::presetCount())) : 0; if (s.source) s.length = he::preset(static_cast<uint8_t>(s.source - 1)).length; break;
        case 6: s.fixedSeed = r.below(2) != 0; s.optimizeProgression = r.below(4) != 0; s.scoring = static_cast<uint8_t>(r.below(2)); break;
        case 7: s.cadence = static_cast<uint8_t>(r.below(7)); break;
        case 8: s.low = lows[r.below(4)]; s.high = highs[r.below(3)]; break;
        default: break;
    }
    return s;
}
// One deterministic operation chosen by `seed`; identical state + identical seed => identical result.
static void applyOp(uint32_t seed) {
    Rng r(seed);
    hm::Settings s = hm::getSettings();
    switch (r.below(14)) {
        case 0: case 1: s = randomSettings(r, s); hm::setSettings(s); hm::generate(); break;
        case 2: hm::generate(); break;
        case 3: hm::revoice(); break;
        case 4: hm::regenerateChord(static_cast<uint8_t>(r.below(12))); break;
        case 5: hm::regenerateSection(static_cast<uint8_t>(r.below(12))); break;
        case 6: { const uint8_t c = static_cast<uint8_t>(r.below(12)); if (hm::lockColumn(c)) { s.anchor[c] = hc::kAnchorLock; hm::setSettings(s); } break; }
        case 7: { const uint8_t c = static_cast<uint8_t>(r.below(12)); if (hm::lockColumnVoicing(c)) { s.anchor[c] = hc::kAnchorLockVoicing; hm::setSettings(s); } break; }
        case 8: s.anchor[r.below(12)] = static_cast<uint8_t>(hc::kAnchorFirstDegree + r.below(hc::kAnchorOptions - hc::kAnchorFirstDegree)); hm::setSettings(s); break;
        case 9: s.anchor[r.below(12)] = hc::kAnchorAuto; hm::setSettings(s); break;
        case 10: s = randomSettings(r, s); hm::setSettings(s); break;                 // an edit that is not applied yet ("Needs Generate")
        case 11: if (r.below(4) == 0) { switch (r.below(3)) { case 0: hm::newProgression(); break; case 1: hm::clearProgression(); break; default: hm::initializeProgression(); } } else hm::generate(); break;
        default: hm::generate(); hm::revoice(); break;
    }
}

[[maybe_unused]] static Bytes encodeState(const hm::PersistentState& st) {
    Bytes b(hp::kMaxImageSize);
    const size_t n = hp::encode(st, b.data(), b.size());
    b.resize(n);
    return b;
}
struct Rec { uint16_t tag; uint8_t ver; uint8_t flags; Bytes payload; };
static std::vector<Rec> parse(const Bytes& img) {
    std::vector<Rec> out;
    size_t p = hp::kHeaderSize;
    while (p + 6 <= img.size()) {
        Rec r; r.tag = static_cast<uint16_t>(img[p] | (img[p + 1] << 8)); r.ver = img[p + 2]; r.flags = img[p + 3];
        const size_t len = img[p + 4] | (img[p + 5] << 8);
        r.payload.assign(img.begin() + p + 6, img.begin() + p + 6 + len);
        out.push_back(r);
        p += 6 + len;
    }
    return out;
}
static Bytes build(const std::vector<Rec>& recs, uint16_t containerVersion = 1, size_t headerSize = hp::kHeaderSize) {
    Bytes b(headerSize, 0);
    for (const Rec& r : recs) {
        b.push_back(static_cast<uint8_t>(r.tag)); b.push_back(static_cast<uint8_t>(r.tag >> 8)); b.push_back(r.ver); b.push_back(r.flags);
        b.push_back(static_cast<uint8_t>(r.payload.size())); b.push_back(static_cast<uint8_t>(r.payload.size() >> 8));
        b.insert(b.end(), r.payload.begin(), r.payload.end());
    }
    const uint32_t crc = hp::crc32(b.data() + headerSize, b.size() - headerSize);
    memcpy(b.data(), "HARM", 4);
    b[4] = static_cast<uint8_t>(containerVersion); b[5] = static_cast<uint8_t>(containerVersion >> 8);
    b[6] = static_cast<uint8_t>(headerSize); b[7] = 0;
    for (int i = 0; i < 4; ++i) { b[8 + i] = static_cast<uint8_t>(static_cast<uint32_t>(b.size()) >> (8 * i)); b[12 + i] = static_cast<uint8_t>(crc >> (8 * i)); }
    return b;
}
[[maybe_unused]] static hp::DecodeStatus decodeBytes(const Bytes& b, hm::PersistentState& out) { return hp::decode(b.data(), b.size(), out); }
static void resetModel(const char* name) { (void)name, hm::resetToDefaults(); }

// A state that uses every persisted feature: anchors, a slash bass, Lock, Lock + voicing, counters.
static hm::PersistentState richState() {
    resetModel("rich");
    hm::Settings s; s.length = 12; s.adventurousness = 4; s.key = 3; s.scale = 2;
    hm::setSettings(s);
    for (int k = 0; k < 60; ++k) {
        hm::generate();
        bool slash = false;
        for (uint8_t c = 0; c < 12; ++c) if (strchr(hm::chordLabel(c), '/')) slash = true;
        if (slash) break;
    }
    int slashCol = -1;
    for (uint8_t c = 0; c < 12 && slashCol < 0; ++c) if (strchr(hm::chordLabel(c), '/')) slashCol = c;
    s = hm::getSettings();
    hm::lockColumn(2); s.anchor[2] = hc::kAnchorLock;
    if (slashCol >= 0) { hm::lockColumnVoicing(static_cast<uint8_t>(slashCol)); s.anchor[slashCol] = hc::kAnchorLockVoicing; }
    s.anchor[7] = static_cast<uint8_t>(hc::kAnchorFirstDegree + 2 * 4 + 1);
    hm::setSettings(s);
    hm::generate(); hm::revoice(); hm::regenerateChord(10);
    hm::PersistentState st; hm::exportState(st);
    return st;
}


// In-memory file system. failWrites / failRenames / failRemoves count down: when they reach 0 the operation fails
// (and keeps failing while the counter is negative-armed via sticky flags).
struct MemIo : hs::Io {
    std::map<std::string, Bytes> files;
    int failWriteIn = -1, failRenameIn = -1, failRemoveIn = -1;      // -1 = never; n = fail the n-th next call (0 = next)
    bool stickyFail = false;
    bool trip(int& c) { if (c < 0) return false; if (c == 0) { if (!stickyFail) c = -1; return true; } --c; return false; }
    bool exists(const char* p) override { return files.count(p) != 0; }
    bool exists(const std::string& p) { return files.count(p) != 0; }
    int32_t fileSize(const char* p) override { auto it = files.find(p); return it == files.end() ? -1 : static_cast<int32_t>(it->second.size()); }
    bool read(const char* p, uint32_t off, uint8_t* buf, uint32_t n) override { auto it = files.find(p); if (it == files.end() || off + static_cast<size_t>(n) > it->second.size()) return false; memcpy(buf, it->second.data() + off, n); return true; }
    bool copy(const char* a, const char* b) override {
        auto it = files.find(a); if (it == files.end()) return false;
        const Bytes data = it->second;
        if (trip(failWriteIn)) { files[b] = Bytes(data.begin(), data.begin() + data.size() / 2); return false; }
        files[b] = data; return true; }
    bool write(const char* p, const uint8_t* d, uint32_t n) override {
        if (trip(failWriteIn)) { files[p] = Bytes(d, d + n / 2); return false; }          // a failed write may leave a partial file
        files[p] = Bytes(d, d + n); return true; }
    bool remove(const char* p) override { if (trip(failRemoveIn)) return false; return files.erase(p) != 0; }
    bool rename(const char* a, const char* b) override {
        if (trip(failRenameIn)) return false;
        auto it = files.find(a); if (it == files.end()) return false; files[b] = it->second; files.erase(a); return true; }
    void clearFaults() { failWriteIn = failRenameIn = failRemoveIn = -1; stickyFail = false; }
};
static const char* WS = "Workspace/patterns/harmonyData";
static const char* PA = "Projects/A/patterns/harmonyData";
static const char* PB = "Projects/B/patterns/harmonyData";

static hm::PersistentState snapshot() { hm::PersistentState s; hm::exportState(s); return s; }

int main() {
    hm::initialize();
    const std::string pristineView = (hm::resetToDefaults(), observe());

    // ---- 1. new project: nothing to store, no file ------------------------------------------------------------
    {
        MemIo io; hm::resetToDefaults();
        hs::resetForNewProject(io, WS);
        CHECK(hm::isPristine() && !hs::isDirty());
        CHECK(hs::writeWorkspace(io, WS) && io.files.empty());
        CHECK(hs::exportToProject(io, PA) && io.files.empty());                // a pristine project writes no file
        io.files[PA] = Bytes{1, 2, 3};                                         // a stale file from an earlier save is removed
        CHECK(hs::exportToProject(io, PA) && !io.exists(PA));
        CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Absent && observe() == pristineView);
    }

    // ---- 2. the requirements scenario through every lifecycle step, exact ---------------------------------------
    {
        MemIo io;
        const hm::PersistentState rich = richState();                          // anchors, slash bass, Lock, Lock + voicing
        const std::string view = observe();
        const uint32_t gen0 = hm::loadGeneration();
        CHECK(hs::isDirty());
        CHECK(hs::writeWorkspace(io, WS) && io.exists(WS) && !hs::isDirty());      // autosave
        CHECK(!io.exists(std::string(WS) + ".tmp"));
        CHECK(hs::exportToProject(io, PA) && io.exists(PA));                   // Project Save
        CHECK(io.files[PA] == io.files[WS]);
        CHECK(hm::loadGeneration() == gen0 && observe() == view);              // saving never touches the model
        CHECK(hs::exportToProject(io, PB));                                    // Save As: the progression is still there
        CHECK(observe() == view && io.files[PB] == io.files[PA]);

        hs::resetForNewProject(io, WS);                                        // a different project is created ...
        CHECK(observe() == pristineView && hm::loadGeneration() != gen0);
        io.files.erase(WS);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Loaded);    // ... and the saved one is opened again
        CHECK(observe() == view);
        const hm::PersistentState back = snapshot();
        CHECK(sameState(rich, back));
        for (uint8_t c = 0; c < 12; ++c) {
            CHECK(rich.lockValid[c] == back.lockValid[c] && rich.lockNotesValid[c] == back.lockNotesValid[c]);
            if (rich.lockNotesValid[c]) CHECK(memcmp(rich.lockNotes[c], back.lockNotes[c], 4) == 0);
            if ((rich.progression.usedMask >> c) & 1u) for (uint8_t v = 0; v < 4; ++v) CHECK(hm::noteAt(c, v) == rich.notes[c][v]);
        }
        CHECK(io.files[WS] == io.files[PA] && !hs::isDirty());                 // mirrored into the workspace, nothing pending

        hs::resetForNewProject(io, WS); io.files.erase(WS);
        CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Absent);            // workspace file gone: defaults
        io.files[WS] = io.files[PA];
        hm::resetToDefaults();
        CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Loaded && observe() == view);   // power cycle / workspace resume
    }

    // ---- 3. edits are detected by comparison, and a reverted edit is clean again ---------------------------------
    {
        MemIo io; richState(); hs::writeWorkspace(io, WS);
        CHECK(!hs::isDirty());
        hm::Settings s = hm::getSettings(); const hm::Settings orig = s;
        s.key = static_cast<uint8_t>((s.key + 1) % 12); hm::setSettings(s);
        CHECK(hs::isDirty());
        CHECK(hs::writeWorkspace(io, WS) && !hs::isDirty());
        hm::setSettings(orig);
        CHECK(hs::isDirty()); CHECK(hs::writeWorkspace(io, WS) && !hs::isDirty());
        hm::revoice(); CHECK(hs::isDirty());
        hm::resetToDefaults();                                                 // back to nothing: the file is removed
        CHECK(hs::isDirty() && hs::writeWorkspace(io, WS) && !io.exists(WS) && !hs::isDirty());
    }

    // ---- 4. damaged files: defaults, never garbage, never a crash ------------------------------------------------
    {
        MemIo io; richState(); hs::exportToProject(io, PA);
        const Bytes good = io.files[PA];
        int discarded = 0, other = 0;
        for (size_t i = 0; i < good.size(); ++i) {
            Bytes bad = good; bad[i] ^= 0x10; io.files[PA] = bad; io.files.erase(WS);
            const hs::LoadResult r = hs::importFromProject(io, PA, WS);
            // Everything the CRC covers (offset 16 on) is Discarded. The un-CRC'd header fields (version, header size,
            // total size) either fail the framing checks or make the file Unsupported, which is preserved untouched.
            if (r == hs::LoadResult::Discarded) { ++discarded; CHECK(observe() == pristineView); }
            else { CHECK(i < hp::kHeaderSize && r == hs::LoadResult::Preserved && observe() == pristineView); ++other; }
        }
        CHECK(discarded + other == static_cast<int>(good.size()) && discarded >= static_cast<int>(good.size() - hp::kHeaderSize));
        io.files[PA] = Bytes(good.begin(), good.begin() + 40);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Discarded && observe() == pristineView);
        io.files[PA] = Bytes(5000, 0x41);                                       // larger than anything kept
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Discarded && observe() == pristineView);
        io.files[PA] = Bytes();                                                 // empty file
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Discarded);
        CHECK(hm::isPristine() && !io.exists(WS));                               // nothing mirrored for a pristine state
    }

    // ---- 5. a file this firmware cannot interpret is carried through untouched, until the user replaces it --------
    {
        MemIo io; richState(); hs::exportToProject(io, PA);
        const Bytes canonical = io.files[PA];
        std::vector<Rec> recs = parse(canonical);
        // (a) newer container version
        Bytes future = build(recs, 2);
        // (b) unknown critical record
        std::vector<Rec> withCritical = recs; withCritical.push_back(Rec{0x8123, 1, 0, Bytes{9, 9, 9}});
        Bytes critical = build(withCritical);
        for (const Bytes& file : {future, critical}) {
            io.files[PA] = file; io.files.erase(WS);
            CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Preserved);
            CHECK(observe() == pristineView && !hs::isDirty());                  // not interpreted: defaults, nothing to save
            CHECK(io.files[WS] == file);                                         // mirrored byte for byte
            CHECK(hs::exportToProject(io, PB) && io.files[PB] == file);           // Save As writes it back unchanged
            CHECK(hs::writeWorkspace(io, WS) && io.files[WS] == file);           // autosave does not damage it
            hm::PersistentState sink; CHECK(hp::decode(file.data(), file.size(), sink) == hp::DecodeStatus::Unsupported);
            // the workspace copy survives a resume
            hm::resetToDefaults();
            CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Preserved && hs::exportToProject(io, PB) && io.files[PB] == file);
            // the user starts using Harmony: the preserved original is replaced by the new canonical file
            hm::Settings s; s.key = 5; hm::setSettings(s); hm::generate();
            CHECK(hs::isDirty());
            CHECK(hs::exportToProject(io, PB) && io.files[PB] != file);
            hm::PersistentState dec; CHECK(hp::decode(io.files[PB].data(), io.files[PB].size(), dec) == hp::DecodeStatus::Ok);
            CHECK(hs::writeWorkspace(io, WS) && io.files[WS] == io.files[PB] && !hs::isDirty());
        }
        // (c) unknown optional record: restored exactly, original bytes kept while unchanged
        std::vector<Rec> withOptional = recs; withOptional.push_back(Rec{0x0123, 1, 0, Bytes{1, 2, 3, 4}});
        const Bytes optional = build(withOptional);
        io.files[PA] = optional; io.files.erase(WS);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Preserved);
        const hm::PersistentState got = snapshot();
        hm::PersistentState want; CHECK(hp::decode(canonical.data(), canonical.size(), want) == hp::DecodeStatus::Ok);
        CHECK(sameState(got, want));
        CHECK(hs::exportToProject(io, PB) && io.files[PB] == optional);
        hm::revoice(); CHECK(hs::isDirty());
        CHECK(hs::exportToProject(io, PB) && io.files[PB] != optional);          // edited: canonical from now on
        // (d) a record version from the future for a known record
        std::vector<Rec> newerRec = recs; newerRec[1].ver = 2;
        io.files[PA] = build(newerRec); io.files.erase(WS);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Preserved && observe() == pristineView);
    }

    // ---- 6. failures: reported, never silent, last good file survives -----------------------------------------------
    {
        MemIo io; richState();
        io.failWriteIn = 0;                                                      // staging write fails
        CHECK(!hs::writeWorkspace(io, WS) && !io.exists(WS) && !io.exists(std::string(WS) + ".tmp"));
        CHECK(hs::isDirty());                                                    // still pending
        CHECK(hs::writeWorkspace(io, WS) && !hs::isDirty());                     // the retry works
        const Bytes first = io.files[WS];
        hm::revoice();
        io.failWriteIn = 0;
        CHECK(!hs::writeWorkspace(io, WS) && io.files[WS] == first);             // last good file untouched
        CHECK(hs::isDirty() && hs::writeWorkspace(io, WS) && io.files[WS] != first);
        // project save failure is reported to the caller
        io.failWriteIn = 0; CHECK(!hs::exportToProject(io, PA) && !io.exists(PA));
        io.failRemoveIn = 0; CHECK(hs::exportToProject(io, PA));                 // no old file to remove: unaffected
        hm::revoice(); io.failRemoveIn = 0; CHECK(!hs::writeWorkspace(io, WS));  // old file cannot be removed: reported, old kept
        CHECK(io.exists(WS) && !io.exists(std::string(WS) + ".tmp"));
        CHECK(hs::writeWorkspace(io, WS) && !hs::isDirty());
        // interrupted replace: old file gone, staging file complete
        { MemIo i2; richState(); hs::writeWorkspace(i2, WS); const Bytes good = i2.files[WS]; hm::revoice();
          i2.failRenameIn = 0; CHECK(!hs::writeWorkspace(i2, WS));
          CHECK(!i2.exists(WS) && i2.exists(std::string(WS) + ".tmp"));
          const std::string live = observe();
          hm::resetToDefaults();
          CHECK(hs::loadWorkspace(i2, WS) == hs::LoadResult::Loaded && observe() == live);   // recovered from the staging file
          (void)good; }
        // a leftover staging file never shadows a good main file
        { MemIo i2; richState(); hs::writeWorkspace(i2, WS); i2.files[std::string(WS) + ".tmp"] = Bytes{1, 2, 3};
          const std::string live = observe(); hm::resetToDefaults();
          CHECK(hs::loadWorkspace(i2, WS) == hs::LoadResult::Loaded && observe() == live);
          hm::revoice(); CHECK(hs::writeWorkspace(i2, WS) && !i2.exists(std::string(WS) + ".tmp")); }
    }

    // ---- 7. project open when the workspace mirror cannot be written ----------------------------------------------
    {
        MemIo io; richState(); hs::exportToProject(io, PA); const std::string view = observe();
        hs::resetForNewProject(io, WS); io.files.erase(WS);
        io.failWriteIn = 0; io.stickyFail = true;
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Loaded && observe() == view);
        CHECK(!io.exists(WS) && hs::isDirty());                                   // pending
        CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Loaded && observe() == view);   // the workspace load that follows an open keeps it
        io.clearFaults();
        CHECK(hs::isDirty() && hs::writeWorkspace(io, WS) && io.files[WS] == io.files[PA] && !hs::isDirty());
    }

    // ---- 8. lifecycle fuzz: any history, saved and reopened, is identical ------------------------------------------
    {
        long reopened = 0;
        for (uint32_t trial = 1; trial <= 60; ++trial) {
            MemIo io; Rng r(trial * 7919u); hm::resetToDefaults(); hs::resetForNewProject(io, WS);
            for (int step = 0; step < 18; ++step) {
                applyOp(r.next());
                switch (r.below(4)) {
                    case 0: if (hs::isDirty()) CHECK(hs::writeWorkspace(io, WS)); CHECK(!hs::isDirty()); break;
                    case 1: { CHECK(hs::exportToProject(io, PA)); const std::string view = observe();
                              hs::resetForNewProject(io, WS); io.files.erase(WS);
                              CHECK(hs::importFromProject(io, PA, WS) != hs::LoadResult::Discarded);
                              if (observe() != view) { printf("  trial %u step %d\n  was: %s\n  now: %s\n", trial, step, view.c_str(), observe().c_str()); return 1; }
                              ++reopened; break; }
                    case 2: { hs::writeWorkspace(io, WS); const std::string view = observe(); hm::resetToDefaults();
                              CHECK(hs::loadWorkspace(io, WS) != hs::LoadResult::Discarded); CHECK(observe() == view); ++reopened; break; }
                    default: break;
                }
            }
        }
        printf("lifecycle fuzz: %ld save/reopen cycles, all exact\n", reopened);
        CHECK(reopened > 500);
    }


    // ---- 9. preserved originals are never held in RAM: they are copied from a file ---------------------------------
    {
        MemIo io; richState(); hs::exportToProject(io, PA);
        std::vector<Rec> recs = parse(io.files[PA]);
        // a well-formed container larger than the scratch buffer (a future format): preserved, never interpreted
        std::vector<Rec> big = recs; big.push_back(Rec{0x8200, 1, 0, Bytes(3000, 0x5A)});
        Bytes bigFile = build(big);
        CHECK(bigFile.size() > hs::kScratchSize);
        io.files[PA] = bigFile; io.files.erase(WS);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Preserved && observe() == pristineView);
        CHECK(io.files[WS] == bigFile && hs::exportToProject(io, PB) && io.files[PB] == bigFile);
        // saving over the project file it was opened from changes nothing
        CHECK(hs::exportToProject(io, WS) && io.files[WS] == bigFile);
        // a large file that is not a consistent HARM container is discarded
        Bytes junk = bigFile; junk[8] ^= 1; io.files[PA] = junk; io.files.erase(WS);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Discarded && !io.exists(WS));
        io.files[PA] = Bytes(5000, 0x41);
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Discarded);
        // the workspace mirror of a preserved file fails: the original is still reachable at the project file,
        // Save and the retrying autosave both succeed, and nothing is lost
        io.files[PA] = bigFile; io.files.erase(WS);
        io.failWriteIn = 0; io.stickyFail = true;
        CHECK(hs::importFromProject(io, PA, WS) == hs::LoadResult::Preserved);
        CHECK(!io.exists(WS) && hs::isDirty());
        CHECK(hs::loadWorkspace(io, WS) == hs::LoadResult::Preserved);           // the load that follows project open keeps the state
        io.files.erase(PB);
        CHECK(!hs::exportToProject(io, PB) && !io.exists(PB));                   // copy fails while the SD card keeps failing: reported
        io.clearFaults();
        CHECK(hs::exportToProject(io, PB) && io.files[PB] == bigFile);           // and works as soon as it does not
        CHECK(hs::writeWorkspace(io, WS) && io.files[WS] == bigFile && !hs::isDirty());
        // the preserved original is replaced when the user starts using Harmony
        hm::Settings st; st.key = 7; hm::setSettings(st); hm::generate();
        CHECK(hs::writeWorkspace(io, WS) && io.files[WS] != bigFile);
        hm::PersistentState dec; CHECK(hp::decode(io.files[WS].data(), io.files[WS].size(), dec) == hp::DecodeStatus::Ok);
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
