// Host tests for Harmony project persistence: the pure codec (harmonyPersist), the model's export/import and
// configFromSettings. No file system is involved.
//
// Build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Wno-array-bounds -Wno-comment -DMOD_CHORD_PAD_HARMONY -Icore/interface \
//       -Icore/source/harmonyEngine tests/host/test_harmonyPersist.cpp core/interface/harmony/harmonyPersist.cpp \
//       core/interface/harmony/harmonyPadContext.cpp core/interface/harmony/harmonyConfigModel.cpp \
//       core/interface/harmony/harmonyModel.cpp core/source/harmonyEngine/*.cpp -o /tmp/test_harmonyPersist
#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyModel.h"
#include "harmony/harmonyPersist.h"
#include "harmonyEngine.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

namespace hm = harmonyModel;
namespace hc = harmonyConfig;
namespace hp = harmonyPersist;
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
           a.optimizeProgression == b.optimizeProgression && a.scoring == b.scoring && a.cadence == b.cadence && a.vocabulary == b.vocabulary && a.influence == b.influence &&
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
        case 7: s.cadence = static_cast<uint8_t>(r.below(10)); s.vocabulary = static_cast<uint8_t>(r.below(4)); s.influence = static_cast<uint8_t>(r.below(3)); break;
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

static Bytes encodeState(const hm::PersistentState& st) {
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
static hp::DecodeStatus decodeBytes(const Bytes& b, hm::PersistentState& out) { return hp::decode(b.data(), b.size(), out); }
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

int main() {
    hm::initialize();

    // ---- 1. frozen persistent ids ------------------------------------------------------------------------------
    {
        const uint8_t frozenQuality[12][5] = {   // id -> interval list (0 terminated by 0xFF)
            {0, 4, 7, 0xFF, 0}, {0, 3, 7, 0xFF, 0}, {0, 3, 6, 0xFF, 0}, {0, 4, 8, 0xFF, 0}, {0, 5, 7, 0xFF, 0}, {0, 4, 7, 11, 0},
            {0, 4, 7, 10, 0}, {0, 3, 7, 10, 0}, {0, 3, 6, 10, 0}, {0, 3, 6, 9, 0}, {0, 3, 7, 11, 0}, {0, 4, 8, 11, 0}};
        for (int q = 0; q < static_cast<int>(he::Quality::kCount); ++q) {
            he::Chord c; c.rootPc = 0; c.quality = static_cast<he::Quality>(q);
            const uint8_t id = hp::qualityId(c.quality);
            CHECK(id == q && id < 16);
            if (id >= 12) continue;
            uint16_t want = 0;
            for (int i = 0; i < 4 && frozenQuality[id][i] != 0xFF; ++i) want = static_cast<uint16_t>(want | (1u << frozenQuality[id][i]));
            CHECK(he::chordToneMask(c) == want);
        }
        const char* fnames[] = {"T", "PD", "D", "SecD", "SecPD", "Bor", "TTsub", "Pass"};
        for (int f = 0; f < 8; ++f) { CHECK(hp::functionId(static_cast<he::Function>(f)) == f); CHECK(strcmp(he::functionName(static_cast<he::Function>(f)), fnames[f]) == 0); }
        const uint8_t scales[8][7] = {{0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,3,5,7,9,10},{0,2,4,5,7,9,10},{0,2,4,6,7,9,11},{0,1,3,5,7,8,10},{0,2,3,5,7,8,11},{0,2,3,5,7,9,11}};
        for (int sc = 0; sc < 8; ++sc) { CHECK(hp::scaleId(static_cast<uint8_t>(sc)) == sc); for (int d = 0; d < 7; ++d) CHECK(he::scaleInterval(static_cast<he::Scale>(sc), static_cast<uint8_t>(d)) == scales[sc][d]); }
        CHECK(hp::scaleId(8) == 0xFF && hp::scaleId(200) == 0xFF);
        const char* presets[] = {"I-V-vi-IV", "vi-IV-I-V", "I-vi-IV-V", "I-IV-V", "ii-V-I", "I-IV-vi-V", "12-bar blues",
                                "ii-V-I-vi", "Turnaround", "Mixolydian", "Aeolian", "Debussy Maj7", "Quartal 4ths", "Sus Drift", "Octatonic m3",
                                "Rhythm A", "Minor blues", "Fifths cycle", "Coltrane", "Dorian vamp", "Lydian", "Phrygian", "Quartal Vamp", "Sus Lift",
                                "Whole-tone", "Planing m7", "Lydian II7", "Bartok Axis", "Tritone Poles", "Andalusian", "Backdoor", "Soul Climb", "Minor Loop", "Dominant Funk"};
        CHECK(he::presetCount() == 34);          // a new preset must be added to kPresetIndexById and to this list
        CHECK(hp::presetId(0) == 0);
        for (int p = 0; p < 34; ++p) { CHECK(hp::presetId(static_cast<uint8_t>(p + 1)) == p + 1); CHECK(strcmp(he::preset(static_cast<uint8_t>(p)).name, presets[p]) == 0); }
        CHECK(he::kEndingCount == 9 && he::kVocabCount == 4);
        CHECK(he::Ending::EndingAuthentic == 0 && he::Ending::EndingPlagal == 1 && he::Ending::EndingModal == 2 && he::Ending::EndingHalf == 3 && he::Ending::EndingDeceptive == 4 && he::Ending::EndingSoft == 5);
        // constraint kinds in the file, independent of Config option numbers
        { resetModel("kinds"); hm::PersistentState st; hm::exportState(st);
          for (uint8_t opt = 0; opt < hc::kAnchorOptions; ++opt) {
              for (uint8_t i = 0; i < 12; ++i) st.current.anchor[i] = opt;
              const Bytes img = encodeState(st); CHECK(!img.empty());
              const std::vector<Rec> recs = parse(img);
              const Rec* sc = nullptr; for (const Rec& r : recs) if (r.tag == hp::kTagSettings) sc = &r;
              CHECK(sc && sc->payload.size() == 11 + 24 + 2);   // + appended vocabulary and influence bytes;
              if (!sc) continue;
              uint8_t kind, arg;
              if (opt == 0) { kind = 0; arg = 0; } else if (opt == 1) { kind = 1; arg = 0; } else if (opt == 2) { kind = 2; arg = 0; }
              else if (opt == hc::kAnchorStructural) { kind = 4; arg = 0; }      // Structural: its own kind, not a Lock
              else if (opt >= hc::kAnchorStructDegree) { kind = 4; arg = static_cast<uint8_t>(1 + (opt - hc::kAnchorStructDegree)); }   // structural degree
              else { kind = 3; arg = static_cast<uint8_t>(((opt - 3) / 2) | (((opt - 3) & 1) ? 8 : 0)); }
              CHECK(sc->payload[11] == kind && sc->payload[12] == arg);
              hm::PersistentState back; CHECK(decodeBytes(img, back) == hp::DecodeStatus::Ok && back.current.anchor[0] == opt && back.current.anchor[11] == opt);
          } }
        CHECK(hp::crc32(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0xCBF43926u);      // standard CRC-32 check value
    }

    // ---- 2. configFromSettings is the inverse of settingsFromConfig -----------------------------------------------
    {
        Rng r(77);
        for (int i = 0; i < 4000; ++i) {
            hm::Settings s;
            for (int k = 0; k < 6; ++k) s = randomSettings(r, s);
            if (s.source) s.length = he::preset(static_cast<uint8_t>(s.source - 1)).length;     // a preset fixes the length
            hc::State cfg; cfg.focus = static_cast<uint8_t>(r.below(24)); cfg.column = static_cast<uint8_t>(r.below(12));
            const uint8_t f = cfg.focus, col = cfg.column;
            for (uint8_t a = 0; a < 12; ++a) s.anchor[a] = static_cast<uint8_t>(r.below(hc::kAnchorOptions));
            hm::configFromSettings(s, cfg);
            CHECK(cfg.focus == f && cfg.column == col);
            CHECK(sameSettings(hm::settingsFromConfig(cfg), s));
        }
        hm::Settings odd; odd.low = 40; odd.high = 90;                  // values Config has no choice for map to the nearest
        hc::State cfg; hm::configFromSettings(odd, cfg);
        CHECK(hc::lowPitchValue(cfg.value[hc::kLow]) == 43 && hc::highPitchValue(cfg.value[hc::kHigh]) == 84);
    }

    // ---- 3. round trip and continuation equivalence over random operation sequences ------------------------------
    {
        long steps = 0, withResult = 0, withLocks = 0, withSlash = 0, maxSize = 0;
        for (uint32_t trial = 1; trial <= 90; ++trial) {
            char name[24]; snprintf(name, sizeof name, "trial%u", trial);
            resetModel(name);
            Rng r(trial * 7919u);
            for (int step = 0; step < 24; ++step) {
                applyOp(r.next());
                hm::PersistentState a; hm::exportState(a);
                const Bytes img = encodeState(a);
                CHECK(!img.empty());
                if (img.empty()) continue;
                if (static_cast<long>(img.size()) > maxSize) maxSize = static_cast<long>(img.size());
                hm::PersistentState b;
                CHECK(decodeBytes(img, b) == hp::DecodeStatus::Ok);
                CHECK(sameState(a, b));
                CHECK(encodeState(b) == img);                                    // canonical: re-encoding gives the same bytes
                ++steps;
                if (a.hasResult) ++withResult;
                for (uint8_t c = 0; c < 12; ++c) { if (a.lockValid[c]) { ++withLocks; break; } }
                if (a.hasResult) for (uint8_t c = 0; c < 12; ++c) if (((a.progression.usedMask >> c) & 1u) && a.progression.chords[c].bassPc != he::kNoBass) { ++withSlash; break; }
                // continuation equivalence: same next operation from the live state and from the restored state
                const bool okBefore = hm::lastStatus() == he::Status::Ok;   // a failed Generate leaves a transient label
                const std::string before = observe(okBefore);
                const uint32_t opSeed = r.next();
                applyOp(opSeed);
                const bool okAfter = hm::lastStatus() == he::Status::Ok;
                const std::string liveAfter = observe(okAfter);
                hm::PersistentState afterLive; hm::exportState(afterLive);
                resetModel("restored");
                CHECK(hm::importState(b));
                const std::string restored = observe(okBefore);
                CHECK(restored == before);
                applyOp(opSeed);
                const std::string restoredAfter = observe(okAfter);
                CHECK(restoredAfter == liveAfter);
                hm::PersistentState afterRestored; hm::exportState(afterRestored);
                CHECK(sameState(afterLive, afterRestored));
                if (restored != before || restoredAfter != liveAfter) { printf("  trial %u step %d\n  before: %s\n  restor: %s\n", trial, step, before.c_str(), restored.c_str()); return 1; }
            }
        }
        printf("round trip: %ld states (%ld with a progression, %ld with locks, %ld with a slash bass); largest image %ld bytes\n", steps, withResult, withLocks, withSlash, maxSize);
        CHECK(withResult > steps / 2 && withLocks > 50 && withSlash > 20 && maxSize <= static_cast<long>(hp::kMaxImageSize));
    }

    // ---- 4. the scenario from the requirements -------------------------------------------------------------------
    {
        const hm::PersistentState a = richState();
        int slash = 0, lockV = 0, lockC = 0, degree = 0;
        for (uint8_t c = 0; c < 12; ++c) {
            if (a.hasResult && ((a.progression.usedMask >> c) & 1u) && a.progression.chords[c].bassPc != he::kNoBass) ++slash;
            if (a.current.anchor[c] == hc::kAnchorLockVoicing) ++lockV;
            if (a.current.anchor[c] == hc::kAnchorLock) ++lockC;
            if (a.current.anchor[c] >= hc::kAnchorFirstDegree) ++degree;
        }
        CHECK(slash >= 1 && lockV >= 1 && lockC >= 1 && degree >= 1);
        const Bytes img = encodeState(a);
        hm::PersistentState b; CHECK(decodeBytes(img, b) == hp::DecodeStatus::Ok);
        resetModel("elsewhere"); CHECK(hm::importState(b));
        hm::PersistentState c2; hm::exportState(c2);
        CHECK(sameState(a, c2));
        for (uint8_t c = 0; c < 12; ++c) {
            if (a.lockNotesValid[c]) for (uint8_t v = 0; v < 4; ++v) CHECK(a.lockNotes[c][v] == c2.lockNotes[c][v]);
            if ((a.progression.usedMask >> c) & 1u) for (uint8_t v = 0; v < 4; ++v) CHECK(hm::noteAt(c, v) == a.notes[c][v]);
        }
        printf("scenario: %d slash bass, %d Lock + voicing, %d Lock, %d degree anchor, image %zu bytes\n", slash, lockV, lockC, degree, img.size());
    }

    // ---- 5. restore does not depend on the generator: nothing is regenerated or reinterpreted ----------------------
    {
        hm::PersistentState a = richState();
        a.nextSeed = 0xDEADBEEF; a.usedSeed = 12345; a.voicingSeed = 999;          // seeds that would give different music
        resetModel("noGen"); CHECK(hm::importState(a));
        for (uint8_t c = 0; c < 12; ++c) if ((a.progression.usedMask >> c) & 1u) for (uint8_t v = 0; v < 4; ++v) CHECK(hm::noteAt(c, v) == a.notes[c][v]);
        CHECK(hm::lastSeed() == 12345 && hm::revoiceCount() == a.revoices);
        // a state in which the notes are not what the optimizer would produce is restored exactly as given
        a.notes[0][3] = static_cast<uint8_t>(a.notes[0][3] + 12 <= 127 ? a.notes[0][3] + 12 : a.notes[0][3]);
        resetModel("odd"); CHECK(hm::importState(a)); CHECK(hm::noteAt(0, 3) == a.notes[0][3]);
    }

    // ---- 6b. Task 08: Expanded vocabulary round trip, Lock on sus/quartal chords, records without the vocabulary byte
    {
        resetModel("expanded");
        hm::Settings s; s.length = 12; s.adventurousness = 3; s.vocabulary = 1; hm::setSettings(s);
        int usedNew = 0;
        hm::PersistentState a;
        for (int k = 0; k < 200 && !usedNew; ++k) {
            CHECK(hm::generate() == he::Status::Ok);
            hm::exportState(a);
            for (uint8_t c = 0; c < a.progression.length; ++c) if (static_cast<uint8_t>(a.progression.chords[c].quality) >= 12 || a.progression.chords[c].quality == he::Quality::Sus4) ++usedNew;
        }
        CHECK(usedNew > 0);
        for (uint8_t c = 0; c < a.progression.length; ++c)
            if (static_cast<uint8_t>(a.progression.chords[c].function) >= 8) { hm::lockColumn(c); break; }
        hm::exportState(a);
        const Bytes img = encodeState(a);
        hm::PersistentState out;
        CHECK(decodeBytes(img, out) == hp::DecodeStatus::Ok && sameState(a, out) && out.current.vocabulary == 1);
        resetModel("expanded2"); CHECK(hm::importState(out)); CHECK(hm::getSettings().vocabulary == 1);
        hm::PersistentState again; hm::exportState(again); CHECK(sameState(a, again) && encodeState(again) == img);
        // frozen ids of the Task 08 additions
        CHECK(hp::qualityId(he::Quality::Sus2) == 12 && hp::qualityId(he::Quality::Dom7Sus4) == 13 &&
              hp::qualityId(he::Quality::Quartal3) == 14 && hp::qualityId(he::Quality::Quartal4) == 15 &&
              hp::functionId(he::Function::Approach) == 8 && hp::functionId(he::Function::Sustain) == 10 && hp::functionId(he::Function::Planing) == 11);
        // an older record (35 bytes, no vocabulary byte) loads as Diatonic
        std::vector<Rec> recs = parse(img);
        for (Rec& r : recs) if (r.tag == hp::kTagSettings || r.tag == hp::kTagGenerated) { r.payload.pop_back(); r.payload.pop_back(); }
        CHECK(decodeBytes(build(recs), out) == hp::DecodeStatus::Ok && out.current.vocabulary == 0 && out.generated.vocabulary == 0 &&
              out.current.influence == 0 && out.generated.influence == 0);
        // an unknown vocabulary id is not representable: the file is Unsupported, never misread
        recs = parse(img);
        for (Rec& r : recs) if (r.tag == hp::kTagSettings) r.payload[r.payload.size() - 2] = 9;
        CHECK(decodeBytes(build(recs), out) == hp::DecodeStatus::Unsupported);
        // an unknown influence id likewise; a record with vocabulary but no influence byte (Task 08 firmware) reads influence None
        recs = parse(img);
        for (Rec& r : recs) if (r.tag == hp::kTagSettings) r.payload.back() = 9;
        CHECK(decodeBytes(build(recs), out) == hp::DecodeStatus::Unsupported);
        recs = parse(img);
        for (Rec& r : recs) if (r.tag == hp::kTagSettings || r.tag == hp::kTagGenerated) r.payload.pop_back();
        CHECK(decodeBytes(build(recs), out) == hp::DecodeStatus::Ok && out.current.vocabulary == 1 && out.current.influence == 0);
    }

    // ---- 6. damage: nothing damaged is ever accepted --------------------------------------------------------------
    {
        const hm::PersistentState a = richState();
        const Bytes img = encodeState(a);
        hm::PersistentState sink;
        CHECK(img.size() > 100 && img.size() <= hp::kMaxImageSize);
        CHECK(hp::decode(nullptr, 0, sink) == hp::DecodeStatus::Invalid);
        for (size_t n = 0; n < img.size(); ++n) CHECK(hp::decode(img.data(), n, sink) != hp::DecodeStatus::Ok);           // every truncation
        { Bytes longer = img; longer.push_back(0); CHECK(decodeBytes(longer, sink) == hp::DecodeStatus::Invalid); }      // trailing byte
        long flips = 0, accepted = 0;
        for (size_t i = 0; i < img.size(); ++i)
            for (int bit = 0; bit < 8; ++bit) {
                Bytes m = img; m[i] = static_cast<uint8_t>(m[i] ^ (1u << bit));
                ++flips;
                if (decodeBytes(m, sink) == hp::DecodeStatus::Ok) ++accepted;
            }
        CHECK(accepted == 0);
        printf("damage: %zu truncations and %ld single-bit flips, %ld accepted\n", img.size(), flips, accepted);
        // random multi-byte corruption never crashes and is never accepted unless it leaves the file unchanged
        Rng r(5);
        for (int k = 0; k < 20000; ++k) {
            Bytes m = img; const int n = 1 + static_cast<int>(r.below(4));
            for (int j = 0; j < n; ++j) m[r.below(static_cast<uint32_t>(m.size()))] = static_cast<uint8_t>(r.next());
            const hp::DecodeStatus ds = decodeBytes(m, sink);
            if (ds == hp::DecodeStatus::Ok) CHECK(m == img);
        }
    }

    // ---- 7. forward and backward compatibility rules ------------------------------------------------------------
    {
        const hm::PersistentState a = richState();
        const Bytes img = encodeState(a);
        const std::vector<Rec> recs = parse(img);
        CHECK(recs.size() == 6);
        hm::PersistentState out;
        CHECK(decodeBytes(build(recs), out) == hp::DecodeStatus::Ok && sameState(a, out));             // my re-framing equals the writer
        CHECK(build(recs) == img);
        { auto r2 = recs; r2.push_back({0x0042, 1, 0, Bytes{1, 2, 3}}); CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok && sameState(a, out)); }          // unknown optional: skipped
        { auto r2 = recs; r2.insert(r2.begin(), Rec{0x0042, 9, 0, Bytes{}}); CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok && sameState(a, out)); }
        { auto r2 = recs; r2.push_back({0x8042, 1, 0, Bytes{1}}); CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported); }                          // unknown critical
        for (size_t i = 0; i < recs.size(); ++i) {
            auto r2 = recs; r2[i].payload.push_back(0xAA); r2[i].payload.push_back(0xBB);
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok && sameState(a, out));            // appended fields are ignored
            r2 = recs; r2[i].ver = 2;
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);                         // newer record version
            r2 = recs; r2[i].ver = 0;
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Invalid);
            r2 = recs; r2.push_back(recs[i]);
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Invalid);                             // duplicate record
            r2 = recs; r2.erase(r2.begin() + static_cast<long>(i));
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Invalid);                             // missing record
            r2 = recs; r2[i].flags = 0x5A;
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok && sameState(a, out));            // reserved flags are ignored
            const bool settingsRec = recs[i].tag == hp::kTagSettings || recs[i].tag == hp::kTagGenerated;
            if (!recs[i].payload.empty()) {
                r2 = recs; r2[i].payload.pop_back();
                if (settingsRec) CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok);        // record written before the influence byte existed
                else CHECK(decodeBytes(build(r2), out) != hp::DecodeStatus::Ok);                      // short record
            }
            if (settingsRec) {
                r2 = recs; r2[i].payload.pop_back(); r2[i].payload.pop_back(); CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok);   // before the vocabulary byte
                r2[i].payload.pop_back(); CHECK(decodeBytes(build(r2), out) != hp::DecodeStatus::Ok);                                          // truncated constraint
            }
        }
        CHECK(decodeBytes(build(recs, 2), out) == hp::DecodeStatus::Unsupported);                       // newer container
        CHECK(decodeBytes(build(recs, 0), out) == hp::DecodeStatus::Invalid);
        { // a longer header (room for growth) is skipped
          Bytes b = build(recs, 1, 24); CHECK(decodeBytes(b, out) == hp::DecodeStatus::Ok && sameState(a, out)); }
        { auto r2 = recs; std::swap(r2[0], r2[5]); CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Ok && sameState(a, out)); }       // record order does not matter
        // content this reader cannot represent: Unsupported, never a guess
        for (size_t i = 0; i < recs.size(); ++i) if (recs[i].tag == hp::kTagProgression) {
            auto r2 = recs; r2[i].payload[5 + 1] = 200;                                   // first chord: quality id
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
            r2 = recs; r2[i].payload[5 + 3] = 77;                                         // function id
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
            r2 = recs; r2[i].payload[0] = 12;                                             // key tonic
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
            r2 = recs; r2[i].payload[1] = 99;                                             // scale id
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
        }
        for (size_t i = 0; i < recs.size(); ++i) if (recs[i].tag == hp::kTagSettings) {
            auto r2 = recs; r2[i].payload[1] = 40;                                        // scale id
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
            r2 = recs; r2[i].payload[11] = 9;                                             // constraint kind
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
            r2 = recs; r2[i].payload[7] = 99;                                             // preset id
            CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Unsupported);
        }
        // a progression record with no notes (and the reverse) is a defect
        { auto r2 = recs; for (size_t i = 0; i < r2.size(); ++i) if (r2[i].tag == hp::kTagNotes) { r2.erase(r2.begin() + static_cast<long>(i)); break; } CHECK(decodeBytes(build(r2), out) == hp::DecodeStatus::Invalid); }
    }

    // ---- 8. the model refuses states it could not have produced, and stays untouched -----------------------------
    {
        const hm::PersistentState good = richState();
        resetModel("guard"); CHECK(hm::importState(good));
        const std::string snapshot = observe();
        auto reject = [&](hm::PersistentState bad) { CHECK(!hm::importState(bad)); CHECK(observe() == snapshot); };
        { hm::PersistentState b = good; b.progression.chords[0].rootPc = 12; reject(b); }
        { hm::PersistentState b = good; b.notes[1][2] = b.notes[1][1]; reject(b); }
        { hm::PersistentState b = good; b.notes[1][3] = 200; reject(b); }
        { hm::PersistentState b = good; b.progression.usedMask = 0x3; reject(b); }
        { hm::PersistentState b = good; b.progLength = 5; reject(b); }
        { hm::PersistentState b = good; b.hasResult = false; reject(b); }
        { hm::PersistentState b = good; b.current.key = 12; reject(b); }
        { hm::PersistentState b = good; b.generated.low = 90; reject(b); }
        { hm::PersistentState b = good; b.current.anchor[3] = 99; reject(b); }
        { hm::PersistentState b = good; b.lockNotesValid[0] = true; b.lockValid[0] = false; reject(b); }
        { hm::PersistentState b = good; b.progState = hm::ProgressionState::Empty; reject(b); }
        { hm::PersistentState b = good; b.lockValid[4] = true; b.lockChord[4].rootPc = 40; reject(b); }
        // an Empty or Initialized state restores with no progression
        resetModel("empty"); hm::PersistentState e; hm::exportState(e); CHECK(e.progState == hm::ProgressionState::Empty);
        { const Bytes img = encodeState(e); hm::PersistentState d; CHECK(decodeBytes(img, d) == hp::DecodeStatus::Ok && !d.hasResult); CHECK(hm::importState(d)); CHECK(hm::progressionState() == hm::ProgressionState::Empty); }
        hm::initializeProgression(); hm::exportState(e);
        { const Bytes img = encodeState(e); hm::PersistentState d; CHECK(decodeBytes(img, d) == hp::DecodeStatus::Ok); resetModel("init2"); CHECK(hm::importState(d)); CHECK(hm::progressionState() == hm::ProgressionState::Initialized && hm::progressionLength() == e.progLength); }
        // worst case size: 12 locked chords with notes, 12 positions
        { hm::PersistentState w = richState(); for (uint8_t c = 0; c < 12; ++c) { w.lockValid[c] = true; w.lockNotesValid[c] = true; w.lockChord[c] = w.progression.chords[c]; memcpy(w.lockNotes[c], w.notes[c], 4); }
          const Bytes img = encodeState(w); CHECK(!img.empty() && img.size() <= hp::kMaxImageSize); printf("largest possible version-1 image: %zu bytes (limit %zu)\n", img.size(), hp::kMaxImageSize); }
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
