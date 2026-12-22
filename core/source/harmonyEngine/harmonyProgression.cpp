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

struct Gen {
    Key key;
    uint8_t target;       // N
    uint8_t adv;
    Rng rng;
    Chord seq[kMaxPositions];
    uint8_t n = 0;

    Gen(const GeneratorParams& p) : key(p.key), target(p.length), adv(p.adventurousness), rng(p.seed) {}

    bool wantSeventh() {
        static const uint8_t pct[5] = {50, 80, 100, 100, 100};
        return rng.chance(pct[adv]);
    }

    static bool same(const Chord& a, const Chord& b) { return a.rootPc == b.rootPc && a.quality == b.quality; }

    bool existsSame(const Chord& c) const {
        for (uint8_t i = 0; i < n; ++i) if (same(seq[i], c)) return true;
        return false;
    }

    void insertAt(uint8_t j, const Chord& c) {
        for (uint8_t i = n; i > j; --i) seq[i] = seq[i - 1];
        seq[j] = c;
        ++n;
    }

    // -------- skeleton
    void skeleton() {
        static const uint8_t bankMaj[5][4] = {{0, 5, 3, 4}, {0, 3, 5, 4}, {0, 2, 3, 4}, {0, 5, 1, 4}, {0, 3, 1, 4}};
        static const uint8_t bankMin[5][4] = {{0, 5, 3, 4}, {0, 2, 3, 6}, {0, 3, 6, 2}, {0, 6, 5, 4}, {0, 3, 6, 4}};
        const uint8_t (*bank)[4] = key.scale == Scale::Major ? bankMaj : bankMin;
        uint8_t k = target < 4 ? target : 4;
        uint8_t degs[4] = {0, 0, 0, 0};
        if (k == 1) {
            degs[0] = 0;
        } else if (k == 2) {
            degs[0] = 0; degs[1] = rng.chance(60) ? 4 : 3;
        } else if (k == 3) {
            const uint8_t t3[3][3] = {{0, 3, 4}, {0, 1, 4}, {0, 5, 4}};
            uint8_t c = static_cast<uint8_t>(rng.below(3));
            for (int i = 0; i < 3; ++i) degs[i] = t3[c][i];
        } else {
            uint8_t c = static_cast<uint8_t>(rng.below(5));
            for (int i = 0; i < 4; ++i) degs[i] = bank[c][i];
        }
        for (uint8_t i = 0; i < k; ++i) {
            Chord c = makeDiatonic(key, degs[i], wantSeventh());
            seq[n++] = c;
        }
        // Minor: a V in the closing position may become the (harmonic-minor) dominant.
        if (key.scale == Scale::NaturalMinor && k >= 2 && seq[k - 1].scaleDegree == 4) {
            static const uint8_t pct[5] = {35, 50, 60, 70, 80};
            if (rng.chance(pct[adv]))
                seq[k - 1] = makeChord(key, seq[k - 1].rootPc, Quality::Dom7, 0, Function::Dominant);
        }
    }

    // -------- expansion operators
    struct Cand { Chord c[2]; uint8_t count; };

    bool insertable(uint8_t slot, const Chord& c) const {
        return c.rootPc != seq[slot - 1].rootPc && c.rootPc != seq[slot].rootPc;
    }

    bool candDiatonicPre(uint8_t slot, Cand& o) {
        const Chord& t = seq[slot];
        if (t.scaleDegree == kNoDegree) return false;
        uint8_t d = static_cast<uint8_t>((t.scaleDegree + 4) % 7);
        o.c[0] = makeDiatonic(key, d, wantSeventh());
        o.count = 1;
        return insertable(slot, o.c[0]);
    }
    bool candStep(uint8_t slot, Cand& o) {
        const Chord& t = seq[slot];
        if (t.scaleDegree == kNoDegree) return false;
        uint8_t d = static_cast<uint8_t>((t.scaleDegree + (rng.chance(50) ? 1 : 6)) % 7);
        o.c[0] = makeDiatonic(key, d, wantSeventh());
        o.count = 1;
        return insertable(slot, o.c[0]);
    }
    static bool resolvable(const Chord& t) {
        return t.quality == Quality::Major || t.quality == Quality::Minor || t.quality == Quality::Maj7 ||
               t.quality == Quality::Min7 || t.quality == Quality::Dom7;
    }
    bool candSecDom(uint8_t slot, Cand& o) {
        const Chord& t = seq[slot];
        if (t.relRoot == 0 || !resolvable(t)) return false;
        o.c[0] = makeChord(key, static_cast<uint8_t>(t.rootPc + 7), Quality::Dom7, 0, Function::SecondaryDominant);
        o.count = 1;
        return insertable(slot, o.c[0]);
    }
    bool candIiV(uint8_t slot, Cand& o) {
        const Chord& t = seq[slot];
        if (t.relRoot == 0 || !resolvable(t)) return false;
        bool minorTarget = t.quality == Quality::Minor || t.quality == Quality::Min7;
        o.c[0] = makeChord(key, static_cast<uint8_t>(t.rootPc + 2),
                           minorTarget ? Quality::HalfDim7 : Quality::Min7, 0, Function::SecondaryPredominant);
        o.c[1] = makeChord(key, static_cast<uint8_t>(t.rootPc + 7), Quality::Dom7, 0, Function::SecondaryDominant);
        o.count = 2;
        // The inserted V follows the inserted ii, not the original predecessor.
        // Keep all three new adjacencies distinct: predecessor -> ii -> V -> target.
        return o.c[0].rootPc != seq[slot - 1].rootPc && o.c[1].rootPc != o.c[0].rootPc &&
               o.c[1].rootPc != t.rootPc;
    }
    bool candBorrowed(uint8_t slot, Cand& o) {
        struct B { uint8_t rel; Quality q; Function f; };
        static const B maj[5] = {{10, Quality::Dom7, Function::Borrowed}, {8, Quality::Maj7, Function::Borrowed},
                                 {5, Quality::Min7, Function::Borrowed}, {3, Quality::Maj7, Function::Borrowed},
                                 {2, Quality::HalfDim7, Function::Borrowed}};
        static const B min[4] = {{7, Quality::Dom7, Function::Dominant}, {5, Quality::Dom7, Function::Borrowed},
                                 {1, Quality::Maj7, Function::Borrowed}, {11, Quality::Dim7, Function::Passing}};
        const B& b = key.scale == Scale::Major ? maj[rng.below(5)] : min[rng.below(4)];
        o.c[0] = makeChord(key, static_cast<uint8_t>(key.tonic + b.rel), b.q, 0, b.f);
        o.count = 1;
        return insertable(slot, o.c[0]);
    }
    bool candDimPass(uint8_t slot, Cand& o) {
        const Chord& t = seq[slot];
        if (!resolvable(t)) return false;
        o.c[0] = makeChord(key, static_cast<uint8_t>(t.rootPc + 11), Quality::Dim7, 0, Function::Passing);
        o.count = 1;
        return insertable(slot, o.c[0]);
    }

    bool expandOnce(bool strict) {
        static const uint8_t W[5][6] = {{6, 0, 0, 0, 0, 4}, {6, 2, 0, 0, 0, 4}, {5, 5, 3, 1, 0, 3},
                                        {3, 5, 4, 4, 1, 2}, {2, 5, 4, 5, 3, 1}};
        for (int attempt = 0; attempt < 24; ++attempt) {
            uint8_t slot = static_cast<uint8_t>(1 + rng.below(n - 1 > 0 ? n - 1 : 1));
            if (slot >= n) slot = static_cast<uint8_t>(n - 1);
            Cand cs[6];
            bool ok[6];
            ok[0] = candDiatonicPre(slot, cs[0]);
            ok[1] = candSecDom(slot, cs[1]);
            ok[2] = (n + 2 <= target) && candIiV(slot, cs[2]);
            ok[3] = candBorrowed(slot, cs[3]);
            ok[4] = candDimPass(slot, cs[4]);
            ok[5] = candStep(slot, cs[5]);
            uint32_t total = 0;
            for (int i = 0; i < 6; ++i) {
                if (ok[i] && strict) {
                    for (uint8_t k = 0; k < cs[i].count; ++k) if (existsSame(cs[i].c[k])) ok[i] = false;
                }
                if (ok[i]) total += W[adv][i];
            }
            if (!total) continue;
            uint32_t r = rng.below(total);
            for (int i = 0; i < 6; ++i) {
                if (!ok[i]) continue;
                if (r < W[adv][i]) {
                    for (uint8_t k = 0; k < cs[i].count; ++k) insertAt(static_cast<uint8_t>(slot + k), cs[i].c[k]);
                    return true;
                }
                r -= W[adv][i];
            }
        }
        return false;
    }

    void expand() {
        while (n < target) {
            if (expandOnce(true)) continue;
            if (expandOnce(false)) continue;
            // guaranteed fallback: any diatonic chord whose root differs from both neighbours
            uint8_t slot = static_cast<uint8_t>(1 + rng.below(n - 1 > 0 ? n - 1 : 1));
            if (slot >= n) slot = static_cast<uint8_t>(n - 1);
            for (uint8_t d = 0; d < 7; ++d) {
                Chord c = makeDiatonic(key, static_cast<uint8_t>((d + slot) % 7), true);
                if (insertable(slot, c)) { insertAt(slot, c); break; }
            }
        }
    }

    // -------- substitutions (same root, so adjacent-root distinctness is preserved,
    // except the tritone substitution which is checked explicitly)
    void substitute() {
        static const uint8_t borrowPct[5] = {0, 0, 15, 25, 30};
        static const uint8_t ttPct[5] = {0, 0, 0, 25, 40};
        for (uint8_t i = 1; i < n; ++i) {
            Chord& c = seq[i];
            if (c.function == Function::SecondaryDominant || c.function == Function::Dominant) {
                if (c.quality == Quality::Dom7 && rng.chance(ttPct[adv])) {
                    uint8_t r = static_cast<uint8_t>((c.rootPc + 6) % 12);
                    bool okPrev = r != seq[i - 1].rootPc;
                    bool okNext = (i + 1 >= n) || r != seq[i + 1].rootPc;
                    if (okPrev && okNext) c = makeChord(key, r, Quality::Dom7, 0, Function::TritoneSub);
                    continue;
                }
            }
            if (!rng.chance(borrowPct[adv])) continue;
            Chord r = c;
            if (key.scale == Scale::Major) {
                if (c.scaleDegree == 3 && c.function == Function::Predominant)
                    r = makeChord(key, c.rootPc, (c.quality == Quality::Maj7 || c.quality == Quality::Dom7) ? Quality::Min7 : Quality::Minor, 0, Function::Borrowed);
                else if (c.scaleDegree == 5 && c.function == Function::Tonic)
                    r = makeChord(key, static_cast<uint8_t>(key.tonic + 8), (c.quality == Quality::Min7) ? Quality::Maj7 : Quality::Major, 0, Function::Borrowed);
            } else {
                if (c.scaleDegree == 3 && c.function == Function::Predominant)
                    r = makeChord(key, c.rootPc, c.quality == Quality::Min7 ? Quality::Dom7 : Quality::Major, 0, Function::Borrowed);
            }
            // the sixth-degree substitution moves the root: keep adjacent roots distinct
            if (r.rootPc != seq[i - 1].rootPc && (i + 1 >= n || r.rootPc != seq[i + 1].rootPc)) c = r;
        }
    }

    // -------- extensions / alterations
    void decorate() {
        static const uint8_t extPct[5] = {0, 15, 40, 55, 65};
        static const uint8_t altPct[5] = {0, 0, 0, 30, 55};
        for (uint8_t i = 0; i < n; ++i) {
            Chord& c = seq[i];
            const bool dom = c.function == Function::Dominant || c.function == Function::SecondaryDominant ||
                             c.function == Function::TritoneSub;
            if (c.quality == Quality::Dom7 && dom && rng.chance(altPct[adv])) {
                static const uint8_t alts[7] = {kFlat9, kSharp9, kSharp11, kFlat13,
                                                kFlat9 | kFlat13, kSharp9 | kFlat13, kFlat9 | kSharp11};
                c.ext = alts[rng.below(7)];
                continue;
            }
            if (!rng.chance(extPct[adv])) continue;
            const Chord before = c;
            switch (c.quality) {
                case Quality::Maj7: {
                    static const uint8_t o[3] = {kExt9, kExt13, kExt9 | kExt13};
                    c.ext = o[rng.below(3)];
                    if (adv >= 3 && rng.chance(30)) c.ext = kSharp11;
                    break;
                }
                case Quality::Min7: {
                    static const uint8_t o[3] = {kExt9, kExt11, kExt9 | kExt11};
                    c.ext = o[rng.below(3)];
                    break;
                }
                case Quality::Dom7: {
                    static const uint8_t o[3] = {kExt9, kExt13, kExt9 | kExt13};
                    c.ext = o[rng.below(3)];
                    break;
                }
                case Quality::HalfDim7: c.ext = kExt11; break;
                default: break;
            }
            // below adventurousness 3 an extension must not leave the key's scale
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
    g.expand();
    g.substitute();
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
