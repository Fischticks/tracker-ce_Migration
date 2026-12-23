#include "harmonyProgression.h"
#include "harmonyTheory.h"

namespace harmonyEngine {

namespace {

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed * 2654435761u : 0x9E3779B9u) { if (!s) s = 0x9E3779B9u; next(); next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    uint32_t below(uint32_t n) { return static_cast<uint32_t>((static_cast<uint64_t>(next()) * n) >> 32); }
    bool chance(uint32_t pct) { return below(100) < pct; }
};

// ---------------------------------------------------------------------------
// Conventional phrase templates, written as scale degrees (0 = I/i ... 6 = vii).
// Generation picks one template per phrase, so every result starts from a progression a musician
// would recognise. Adventurousness then only *substitutes and elaborates* chords inside that skeleton
// (secondary dominants, borrowed chords, tritone substitution, extensions). It never loops phrases.
// Degree 4 in a minor key is the dominant: it becomes a major (or dominant-seventh) V at a cadence.
// ---------------------------------------------------------------------------
struct Tpl { uint8_t n; uint8_t deg[4]; };

// Whole short progressions (length 1..4). Index = length-1 -> list of templates.
const Tpl kFull4Major[] = {{4, {0, 4, 5, 3}}, {4, {0, 5, 3, 4}}, {4, {0, 3, 4, 0}}, {4, {0, 5, 1, 4}},
                           {4, {0, 3, 5, 4}}, {4, {0, 2, 3, 4}}, {4, {0, 3, 1, 4}}};
const Tpl kFull4Minor[] = {{4, {0, 5, 2, 6}}, {4, {0, 6, 5, 6}}, {4, {0, 3, 4, 0}}, {4, {0, 3, 6, 2}},
                           {4, {0, 5, 3, 4}}, {4, {0, 6, 5, 4}}, {4, {0, 3, 5, 4}}};
const Tpl kFull3[] = {{3, {0, 3, 4}}, {3, {0, 1, 4}}, {3, {0, 5, 4}}, {3, {0, 3, 0}}};
const Tpl kFull2[] = {{2, {0, 4}}, {2, {0, 3}}};
// Opening phrases (first chunk of a longer progression): start on I, end open (usually on V / IV).
const Tpl kOpen4Major[] = {{4, {0, 4, 5, 3}}, {4, {0, 5, 3, 4}}, {4, {0, 5, 1, 4}}, {4, {0, 3, 1, 4}}, {4, {0, 2, 3, 4}}, {4, {0, 3, 5, 4}}};
const Tpl kOpen4Minor[] = {{4, {0, 5, 2, 6}}, {4, {0, 6, 5, 6}}, {4, {0, 3, 6, 2}}, {4, {0, 5, 3, 4}}, {4, {0, 6, 5, 4}}};
const Tpl kOpen3[] = {{3, {0, 3, 4}}, {3, {0, 1, 4}}, {3, {0, 5, 4}}, {3, {0, 2, 3}}};
const Tpl kOpen2[] = {{2, {0, 4}}, {2, {0, 3}}};
// Middle phrases: wander (relative minor, subdominant area) and head back toward the dominant.
const Tpl kMid4Major[] = {{4, {5, 3, 0, 4}}, {4, {2, 5, 1, 4}}, {4, {3, 0, 1, 4}}, {4, {5, 1, 4, 5}}, {4, {3, 4, 5, 3}}};
const Tpl kMid4Minor[] = {{4, {5, 6, 0, 4}}, {4, {3, 6, 2, 5}}, {4, {5, 3, 6, 4}}, {4, {2, 5, 3, 4}}};
const Tpl kMid3[] = {{3, {5, 3, 4}}, {3, {1, 4, 5}}, {3, {3, 0, 4}}};
const Tpl kMid2[] = {{2, {3, 4}}, {2, {1, 4}}, {2, {5, 4}}};
// Closing phrases: end on the tonic with a cadence.
const Tpl kClose4Major[] = {{4, {5, 1, 4, 0}}, {4, {3, 1, 4, 0}}, {4, {1, 3, 4, 0}}, {4, {5, 3, 4, 0}}, {4, {3, 5, 4, 0}}};
const Tpl kClose4Minor[] = {{4, {5, 3, 4, 0}}, {4, {3, 6, 4, 0}}, {4, {5, 1, 4, 0}}, {4, {2, 5, 4, 0}}, {4, {6, 5, 4, 0}}};
const Tpl kClose3[] = {{3, {1, 4, 0}}, {3, {3, 4, 0}}, {3, {5, 4, 0}}};
const Tpl kClose2[] = {{2, {4, 0}}, {2, {3, 0}}};
const Tpl kClose1[] = {{1, {0}}};

template <size_t N> struct Bank { const Tpl* t; size_t n; };
template <size_t N> constexpr Bank<N> bank(const Tpl (&a)[N]) { return {a, N}; }

enum Role : uint8_t { Full, Open, Mid, Close };

struct Chunk { uint8_t n; Role role; };

struct Gen {
    Key key;
    uint8_t target;
    uint8_t adv;
    Rng rng;
    Chord seq[kMaxPositions];
    uint8_t degs[kMaxPositions];
    bool dominantFlag[kMaxPositions];
    uint8_t n = 0;

    explicit Gen(const GeneratorParams& p) : key(p.key), target(p.length), adv(p.adventurousness), rng(p.seed) {}

    bool minor() const { return key.scale == Scale::NaturalMinor; }

    bool pick(Role role, uint8_t len, uint8_t& idxOut, const Tpl*& list, size_t& cnt) {
        list = nullptr; cnt = 0;
        switch (role) {
            case Full:
                if (len == 4) { list = minor() ? kFull4Minor : kFull4Major; cnt = minor() ? sizeof kFull4Minor / sizeof(Tpl) : sizeof kFull4Major / sizeof(Tpl); }
                else if (len == 3) { list = kFull3; cnt = sizeof kFull3 / sizeof(Tpl); }
                else if (len == 2) { list = kFull2; cnt = sizeof kFull2 / sizeof(Tpl); }
                else { list = kClose1; cnt = 1; }
                break;
            case Open:
                if (len == 4) { list = minor() ? kOpen4Minor : kOpen4Major; cnt = minor() ? sizeof kOpen4Minor / sizeof(Tpl) : sizeof kOpen4Major / sizeof(Tpl); }
                else if (len == 3) { list = kOpen3; cnt = sizeof kOpen3 / sizeof(Tpl); }
                else if (len == 2) { list = kOpen2; cnt = sizeof kOpen2 / sizeof(Tpl); }
                else { list = kClose1; cnt = 1; }
                break;
            case Mid:
                if (len == 4) { list = minor() ? kMid4Minor : kMid4Major; cnt = minor() ? sizeof kMid4Minor / sizeof(Tpl) : sizeof kMid4Major / sizeof(Tpl); }
                else if (len == 3) { list = kMid3; cnt = sizeof kMid3 / sizeof(Tpl); }
                else if (len == 2) { list = kMid2; cnt = sizeof kMid2 / sizeof(Tpl); }
                else { list = kClose1; cnt = 1; }
                break;
            case Close:
                if (len == 4) { list = minor() ? kClose4Minor : kClose4Major; cnt = minor() ? sizeof kClose4Minor / sizeof(Tpl) : sizeof kClose4Major / sizeof(Tpl); }
                else if (len == 3) { list = kClose3; cnt = sizeof kClose3 / sizeof(Tpl); }
                else if (len == 2) { list = kClose2; cnt = sizeof kClose2 / sizeof(Tpl); }
                else { list = kClose1; cnt = 1; }
                break;
        }
        idxOut = static_cast<uint8_t>(rng.below(static_cast<uint32_t>(cnt)));
        return list != nullptr;
    }

    void splitChunks(Chunk* c, uint8_t& count) {
        count = 0;
        uint8_t rem = target;
        uint8_t sizes[6]; uint8_t k = 0;
        while (rem > 0) {
            uint8_t s;
            if (rem <= 4) s = rem;
            else if (rem == 5 || rem == 6) s = 3;
            else s = 4;
            sizes[k++] = s;
            rem = static_cast<uint8_t>(rem - s);
        }
        for (uint8_t i = 0; i < k; ++i) {
            Role r = (k == 1) ? Full : (i == 0 ? Open : (i == k - 1 ? Close : Mid));
            c[count++] = {sizes[i], r};
        }
    }

    // True when appending this template after the current chain would repeat a root at the seam.
    bool seamOk(const Tpl& t) const { return n == 0 || degs[n - 1] != t.deg[0]; }

    bool alreadyUsed(const Tpl& t, uint8_t start) const {
        for (uint8_t s = 0; s + t.n <= start; ++s) {
            bool same = true;
            for (uint8_t i = 0; i < t.n; ++i) if (degs[s + i] != t.deg[i]) { same = false; break; }
            if (same) return true;
        }
        return false;
    }

    void skeleton() {
        Chunk chunks[6]; uint8_t nc = 0;
        splitChunks(chunks, nc);
        for (uint8_t ci = 0; ci < nc; ++ci) {
            const Tpl* list; size_t cnt; uint8_t idx = 0;
            pick(chunks[ci].role, chunks[ci].n, idx, list, cnt);
            const Tpl* chosen = &list[idx];
            for (uint8_t tries = 0; tries < cnt; ++tries) {
                const Tpl& t = list[(idx + tries) % cnt];
                if (seamOk(t) && !alreadyUsed(t, n)) { chosen = &t; break; }
            }
            for (uint8_t i = 0; i < chosen->n && n < kMaxPositions; ++i) { degs[n] = chosen->deg[i]; dominantFlag[n] = false; ++n; }
        }
        // A seam can still repeat a root when every alternative did; break it by stepping the chord.
        for (uint8_t i = 1; i < n; ++i)
            if (degs[i] == degs[i - 1]) degs[i] = static_cast<uint8_t>((degs[i] + 3) % 7);
        static const uint8_t seventhPct[5] = {40, 70, 90, 100, 100};
        for (uint8_t i = 0; i < n; ++i) {
            const bool nextIsTonic = (i + 1 < n && degs[i + 1] == 0) || i + 1 == n;
            const bool seventh = rng.chance(seventhPct[adv]);
            seq[i] = makeDiatonic(key, degs[i], seventh);
            // The dominant is a major chord with a leading tone, in minor as well.
            if (minor() && degs[i] == 4 && (nextIsTonic || rng.chance(50))) {
                seq[i] = makeChord(key, seq[i].rootPc, seventh || nextIsTonic ? Quality::Dom7 : Quality::Major, 0, Function::Dominant);
                if (!seventh && nextIsTonic && !rng.chance(50)) seq[i] = makeChord(key, seq[i].rootPc, Quality::Major, 0, Function::Dominant);
                dominantFlag[i] = true;
            }
            // Dominant sevenths in major are the diatonic V7 already; keep V a Dom7 at cadences.
            if (!minor() && degs[i] == 4 && nextIsTonic && rng.chance(60))
                seq[i] = makeChord(key, seq[i].rootPc, Quality::Dom7, 0, Function::Dominant);
            // The last chord of a progression is a tonic seventh (maj7/m7) or triad, never a dominant.
        }
    }

    static bool resolvable(const Chord& t) {
        return t.quality == Quality::Major || t.quality == Quality::Minor || t.quality == Quality::Maj7 ||
               t.quality == Quality::Min7 || t.quality == Quality::Dom7;
    }

    bool rootsDistinctAround(uint8_t i, uint8_t rootPc) const {
        if (i > 0 && seq[i - 1].rootPc == rootPc) return false;
        if (i + 1 < n && seq[i + 1].rootPc == rootPc) return false;
        return true;
    }

    // -------- substitutions and elaborations (length-preserving)
    void elaborate() {
        static const uint8_t secDomPct[5] = {0, 18, 30, 40, 50};
        static const uint8_t borrowPct[5] = {0, 0, 22, 35, 45};
        static const uint8_t ttPct[5] = {0, 0, 0, 25, 40};
        uint8_t secDomMax = adv >= 3 ? 2 : 1;
        uint8_t secDoms = 0;
        // 1. secondary dominants: V7 of the following chord replaces the chord before it
        for (uint8_t i = 1; i + 1 < n && secDoms < secDomMax; ++i) {
            const Chord& target = seq[i + 1];
            const Chord& cur = seq[i];
            if (!rng.chance(secDomPct[adv])) continue;
            if (target.relRoot == 0 || !resolvable(target)) continue;                  // never V/I
            if (target.scaleDegree == kNoDegree) continue;
            if (cur.function == Function::Dominant || cur.function == Function::Tonic) {
                if (cur.function == Function::Dominant) continue;
            }
            const uint8_t r = static_cast<uint8_t>((target.rootPc + 7) % 12);
            if (!rootsDistinctAround(i, r)) continue;
            // keep the surprise musical: only before ii, IV, V or vi (degrees 1,3,4,5)
            const uint8_t d = target.scaleDegree;
            if (!(d == 1 || d == 3 || d == 4 || d == 5)) continue;
            seq[i] = makeChord(key, r, Quality::Dom7, 0, Function::SecondaryDominant);
            ++secDoms;
        }
        // 2. borrowed chords and the tritone substitution
        for (uint8_t i = 1; i < n; ++i) {
            Chord& c = seq[i];
            const bool beforeTonic = i + 1 < n && seq[i + 1].relRoot == 0;
            if (c.function == Function::Dominant && c.quality == Quality::Dom7 && beforeTonic && rng.chance(ttPct[adv])) {
                const uint8_t r = static_cast<uint8_t>((c.rootPc + 6) % 12);
                if (rootsDistinctAround(i, r)) c = makeChord(key, r, Quality::Dom7, 0, Function::TritoneSub);
                continue;
            }
            if (!rng.chance(borrowPct[adv])) continue;
            if (!minor()) {
                // minor iv in place of IV (before I or V), bVI in place of vi
                if (c.scaleDegree == 3 && c.function == Function::Predominant && (c.quality == Quality::Major || c.quality == Quality::Maj7)) {
                    c = makeChord(key, c.rootPc, c.quality == Quality::Maj7 ? Quality::Min7 : Quality::Minor, 0, Function::Borrowed);
                } else if (adv >= 3 && c.scaleDegree == 5 && i + 1 < n && seq[i + 1].function != Function::Tonic) {
                    const uint8_t r = static_cast<uint8_t>((key.tonic + 8) % 12);
                    if (rootsDistinctAround(i, r))
                        c = makeChord(key, r, c.quality == Quality::Min7 ? Quality::Maj7 : Quality::Major, 0, Function::Borrowed);
                } else if (adv >= 3 && c.function == Function::Dominant && beforeTonic) {
                    const uint8_t r = static_cast<uint8_t>((key.tonic + 10) % 12);       // bVII7 "backdoor" before I
                    if (rootsDistinctAround(i, r)) c = makeChord(key, r, Quality::Dom7, 0, Function::Borrowed);
                }
            } else {
                // major IV (dorian colour) instead of iv, never at a cadence
                if (adv >= 3 && c.scaleDegree == 3 && !beforeTonic && c.function == Function::Predominant)
                    c = makeChord(key, c.rootPc, c.quality == Quality::Min7 ? Quality::Dom7 : Quality::Major, 0, Function::Borrowed);
            }
        }
    }

    // -------- extensions / alterations
    void decorate() {
        static const uint8_t extPct[5] = {0, 8, 22, 35, 45};
        static const uint8_t altPct[5] = {0, 0, 0, 25, 45};
        for (uint8_t i = 0; i < n; ++i) {
            Chord& c = seq[i];
            const bool first = i == 0;
            const bool dom = c.function == Function::Dominant || c.function == Function::SecondaryDominant ||
                             c.function == Function::TritoneSub;
            if (c.quality == Quality::Dom7 && dom && !first && rng.chance(altPct[adv])) {
                static const uint8_t alts[5] = {kFlat9, kSharp9, kSharp11, kFlat13, kFlat9 | kFlat13};
                c.ext = alts[rng.below(5)];
                continue;
            }
            if (first || !rng.chance(extPct[adv])) continue;     // the opening tonic stays plain
            const Chord before = c;
            switch (c.quality) {
                case Quality::Maj7: c.ext = rng.chance(60) ? kExt9 : kExt13; break;
                case Quality::Min7: c.ext = rng.chance(60) ? kExt9 : kExt11; break;
                case Quality::Dom7: c.ext = rng.chance(60) ? kExt9 : kExt13; break;
                case Quality::HalfDim7: c.ext = kExt11; break;
                default: break;
            }
            if (adv < 3 && isDiatonic(before, key) && !isDiatonic(c, key)) c.ext = before.ext;
        }
    }
};

} // namespace

Status generateProgression(const GeneratorParams& p, Progression& out) {
    if (!validateKey(p.key)) return Status::InvalidKey;
    if (p.length < 1 || p.length > kMaxPositions) return Status::InvalidLength;
    if (p.adventurousness > 4) return Status::InvalidParam;
    Gen g(p);
    g.skeleton();
    g.elaborate();
    g.decorate();
    Progression r;
    r.key = p.key;
    r.length = g.n;
    r.usedMask = static_cast<uint16_t>((1u << g.n) - 1u);
    for (uint8_t i = 0; i < g.n; ++i) r.chords[i] = g.seq[i];
    out = r;
    return Status::Ok;
}

} // namespace harmonyEngine
