#include "harmonyProgression.h"
#include "harmonyInfluence.h"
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
// Structure of a generated progression (musicality pass):
//   * Position 0 establishes the tonic (unless the user anchored it).
//   * Long progressions (> 4 chords, no anchors) are built from conventional 4-chord phrase templates:
//     an opening phrase that leaves the tonic, middle phrases that wander and head back toward the
//     dominant, then a closing phrase.
//   * The closing phrase (and every gap between user anchors) is filled by a small root-motion "grammar":
//     a deterministic sampler over the seven diatonic degrees that prefers fourth/fifth root motion, steps
//     and third-related chords, forbids repeated roots, and must land on the next fixed chord.
//   * The ending is chosen from six kinds (authentic, plagal, modal, half/open, deceptive, soft). The
//     choice weighs the first chord of the progression because the pattern LOOPS: the last -> first
//     root motion should work, so a tonic ending (which repeats the opening tonic at the seam) is only one
//     option among several.
//   * Adventurousness only substitutes and elaborates inside this skeleton, gated by phrase position.
// Degree code 7 = bVII (borrowed, major keys only). Degree 4 in a minor key is the dominant: it becomes
// a major (or dominant-seventh) V at a cadence.
// ---------------------------------------------------------------------------
struct Tpl { uint8_t n; uint8_t deg[4]; };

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

template <size_t N> constexpr size_t countOf(const Tpl (&)[N]) { return N; }

enum EndKind : uint8_t { EndAuth, EndPlagal, EndModal, EndHalf, EndDecept, EndSoft, kEndKinds };
struct Tail { uint8_t n; uint8_t deg[3]; };

// Root-motion preference by upward interval in semitones (cost; -1 = forbidden repeat).
const int8_t kRootCost[12] = {-1, 3, 1, 2, 2, 0, 4, 1, 1, 1, 2, 3};
// ---------------------------------------------------------------------------
// Per-scale generation data. Everything the generator needs to know about a tonal collection lives here, so a new
// scale is a new row (plus its template lists) rather than a new branch in the generator.
//   nodeCost   connector preference per degree (0 favoured .. 6 rare; 7 = never chosen by the connector)
//   templates  phrase skeletons (degrees are indices into the scale; 7 = borrowed bVII, major only)
//   tails      the degrees that close the progression for each ending kind
//   dom        how degree V is realised: none (the scale's own chord), raised to a major/dominant chord at a
//              cadence (natural minor), or a dominant seventh when it resolves to the tonic
//   borrow     which borrowed-chord substitutions elaborate() may use
// Major and Natural minor reproduce the original generator exactly (guarded by the golden-output test).
// ---------------------------------------------------------------------------
enum DomMode : uint8_t { DomNone, DomRaise, DomSeventh };
enum BorrowMode : uint8_t { BorrowNone, BorrowMajor, BorrowMinor };
struct TplList { const Tpl* p; uint8_t n; };
#define TL(x) {x, static_cast<uint8_t>(sizeof(x) / sizeof((x)[0]))}

// Dorian: i IV bVII / v colour
const Tpl kDorO4[] = {{4, {0, 3, 6, 3}}, {4, {0, 6, 3, 4}}, {4, {0, 2, 6, 3}}, {4, {0, 1, 3, 6}}};
const Tpl kDorM4[] = {{4, {3, 6, 2, 3}}, {4, {1, 3, 6, 3}}, {4, {6, 3, 2, 6}}, {4, {2, 1, 3, 6}}};
const Tpl kDorO3[] = {{3, {0, 3, 6}}, {3, {0, 6, 3}}, {3, {0, 2, 3}}};
const Tpl kDorM3[] = {{3, {1, 3, 6}}, {3, {2, 3, 6}}, {3, {6, 3, 2}}};
const Tpl kDorO2[] = {{2, {0, 3}}, {2, {0, 6}}};
const Tpl kDorM2[] = {{2, {3, 6}}, {2, {6, 3}}};
// Mixolydian: I bVII IV
const Tpl kMixO4[] = {{4, {0, 6, 3, 6}}, {4, {0, 3, 6, 3}}, {4, {0, 3, 1, 6}}, {4, {0, 5, 3, 6}}};
const Tpl kMixM4[] = {{4, {3, 6, 0, 3}}, {4, {5, 3, 6, 3}}, {4, {1, 3, 6, 0}}, {4, {6, 3, 5, 3}}};
const Tpl kMixO3[] = {{3, {0, 6, 3}}, {3, {0, 3, 6}}, {3, {0, 5, 3}}};
const Tpl kMixM3[] = {{3, {3, 6, 0}}, {3, {5, 3, 6}}, {3, {1, 3, 6}}};
const Tpl kMixO2[] = {{2, {0, 6}}, {2, {0, 3}}};
const Tpl kMixM2[] = {{2, {3, 6}}, {2, {6, 3}}};
// Lydian: I II V
const Tpl kLydO4[] = {{4, {0, 1, 0, 4}}, {4, {0, 1, 5, 4}}, {4, {0, 4, 1, 4}}, {4, {0, 2, 1, 4}}};
const Tpl kLydM4[] = {{4, {5, 1, 4, 0}}, {4, {2, 1, 5, 4}}, {4, {1, 4, 5, 1}}, {4, {4, 5, 1, 4}}};
const Tpl kLydO3[] = {{3, {0, 1, 4}}, {3, {0, 5, 1}}, {3, {0, 4, 1}}};
const Tpl kLydM3[] = {{3, {5, 1, 4}}, {3, {1, 4, 5}}, {3, {2, 1, 4}}};
const Tpl kLydO2[] = {{2, {0, 1}}, {2, {0, 4}}};
const Tpl kLydM2[] = {{2, {1, 4}}, {2, {5, 1}}};
// Phrygian: i bII bvii bVI
const Tpl kPhrO4[] = {{4, {0, 1, 0, 6}}, {4, {0, 1, 2, 3}}, {4, {0, 6, 5, 1}}, {4, {0, 5, 6, 1}}};
const Tpl kPhrM4[] = {{4, {3, 1, 0, 6}}, {4, {5, 6, 1, 0}}, {4, {2, 3, 1, 6}}, {4, {1, 2, 5, 6}}};
const Tpl kPhrO3[] = {{3, {0, 1, 6}}, {3, {0, 3, 1}}, {3, {0, 5, 1}}};
const Tpl kPhrM3[] = {{3, {1, 3, 6}}, {3, {5, 6, 1}}, {3, {2, 3, 1}}};
const Tpl kPhrO2[] = {{2, {0, 1}}, {2, {0, 6}}};
const Tpl kPhrM2[] = {{2, {1, 6}}, {2, {3, 1}}};
// Harmonic minor: i iv V VI (no ii dim / vii dim skeletons)
const Tpl kHarO4[] = {{4, {0, 3, 4, 5}}, {4, {0, 5, 3, 4}}, {4, {0, 3, 5, 4}}, {4, {0, 5, 4, 3}}};
const Tpl kHarM4[] = {{4, {5, 3, 0, 4}}, {4, {3, 0, 5, 4}}, {4, {3, 5, 0, 4}}, {4, {5, 0, 3, 4}}};
const Tpl kHarO3[] = {{3, {0, 3, 4}}, {3, {0, 5, 4}}, {3, {0, 5, 3}}};
const Tpl kHarM3[] = {{3, {5, 3, 4}}, {3, {3, 5, 4}}, {3, {3, 0, 4}}};
const Tpl kHarO2[] = {{2, {0, 4}}, {2, {0, 3}}};
const Tpl kHarM2[] = {{2, {3, 4}}, {2, {5, 4}}};
// Melodic minor: i ii IV V
const Tpl kMelO4[] = {{4, {0, 3, 4, 3}}, {4, {0, 1, 4, 3}}, {4, {0, 4, 3, 4}}, {4, {0, 3, 1, 4}}};
const Tpl kMelM4[] = {{4, {3, 1, 4, 0}}, {4, {1, 3, 4, 3}}, {4, {3, 4, 1, 4}}, {4, {4, 3, 0, 4}}};
const Tpl kMelO3[] = {{3, {0, 3, 4}}, {3, {0, 1, 4}}, {3, {0, 3, 1}}};
const Tpl kMelM3[] = {{3, {3, 1, 4}}, {3, {1, 4, 3}}, {3, {3, 0, 4}}};
const Tpl kMelO2[] = {{2, {0, 4}}, {2, {0, 3}}};
const Tpl kMelM2[] = {{2, {3, 4}}, {2, {1, 4}}};

struct GenScale {
    uint8_t nodeCost[7];
    TplList open4, mid4, open3, mid3, open2, mid2;
    Tail auth, plagal, decept;
    Tail modalShort, modalLong; uint8_t modalLongPct;    // modalLongPct 255: the long form is never used (and no random draw is made)
    uint8_t halfTarget, halfShortPct, halfLeadA, halfLeadB;
    uint8_t soft[3];
    uint8_t modalFloor;                                  // minimum weight of the modal ending (it is native to the modal scales)
    bool modalBorrowed;                                  // the modal ending borrows chords (so it is excluded at the lowest level)
    DomMode dom;
    BorrowMode borrow;
};

//                nodeCost            open4/mid4                         open3/mid3                         open2/mid2
//                auth        plagal      decept      modalShort   modalLong       pct  halfT sPct leadA leadB  soft        floor borrowed dom          borrow
const GenScale kGenScale[static_cast<int>(Scale::kCount)] = {
    // Major
    {{1, 0, 2, 0, 0, 0, 7}, TL(kOpen4Major), TL(kMid4Major), TL(kOpen3), TL(kMid3), TL(kOpen2), TL(kMid2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {4, 5, 0}}, {2, {7, 0, 0}}, {3, {7, 3, 0}}, 45, 4, 55, 1, 3, {3, 5, 1}, 0, true, DomSeventh, BorrowMajor},
    // Natural minor
    {{1, 7, 1, 0, 2, 0, 1}, TL(kOpen4Minor), TL(kMid4Minor), TL(kOpen3), TL(kMid3), TL(kOpen2), TL(kMid2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {4, 5, 0}}, {2, {6, 0, 0}}, {2, {6, 0, 0}}, 255, 4, 55, 3, 5, {3, 5, 2}, 7, false, DomRaise, BorrowMinor},
    // Dorian: IV and bVII are the colour; the cadence is IV-i or bVII-i
    {{1, 0, 1, 0, 2, 7, 1}, TL(kDorO4), TL(kDorM4), TL(kDorO3), TL(kDorM3), TL(kDorO2), TL(kDorM2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {4, 2, 0}}, {2, {6, 0, 0}}, {3, {6, 3, 0}}, 45, 3, 55, 1, 6, {3, 6, 2}, 14, false, DomNone, BorrowNone},
    // Mixolydian: bVII-I is the signature cadence
    {{1, 0, 7, 0, 2, 0, 0}, TL(kMixO4), TL(kMixM4), TL(kMixO3), TL(kMixM3), TL(kMixO2), TL(kMixM2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {6, 5, 0}}, {2, {6, 0, 0}}, {3, {6, 3, 0}}, 45, 6, 55, 1, 3, {3, 5, 6}, 20, false, DomNone, BorrowNone},
    // Lydian: the major II (and its II-I step) is the colour; there is no usable IV
    {{1, 0, 2, 7, 0, 0, 2}, TL(kLydO4), TL(kLydM4), TL(kLydO3), TL(kLydM3), TL(kLydO2), TL(kLydM2),
     {2, {4, 0, 0}}, {2, {1, 0, 0}}, {2, {4, 5, 0}}, {2, {1, 0, 0}}, {3, {1, 4, 0}}, 45, 4, 55, 1, 5, {1, 5, 2}, 10, false, DomNone, BorrowNone},
    // Phrygian: bII-i is the signature cadence; the fifth degree is diminished and is not used
    {{1, 0, 1, 0, 7, 0, 2}, TL(kPhrO4), TL(kPhrM4), TL(kPhrO3), TL(kPhrM3), TL(kPhrO2), TL(kPhrM2),
     {2, {6, 0, 0}}, {2, {3, 0, 0}}, {2, {1, 5, 0}}, {2, {1, 0, 0}}, {3, {1, 3, 0}}, 45, 6, 55, 3, 5, {3, 5, 1}, 20, false, DomNone, BorrowNone},
    // Harmonic minor: the raised seventh gives a true V (and the diminished vii / augmented III as rare colours)
    {{1, 4, 5, 0, 0, 0, 4}, TL(kHarO4), TL(kHarM4), TL(kHarO3), TL(kHarM3), TL(kHarO2), TL(kHarM2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {4, 5, 0}}, {2, {5, 0, 0}}, {3, {5, 4, 0}}, 45, 4, 55, 3, 5, {3, 5, 3}, 7, false, DomSeventh, BorrowMinor},
    // Melodic minor (ascending collection): major IV and V, minor i and ii
    {{1, 0, 5, 0, 0, 5, 5}, TL(kMelO4), TL(kMelM4), TL(kMelO3), TL(kMelM3), TL(kMelO2), TL(kMelM2),
     {2, {4, 0, 0}}, {2, {3, 0, 0}}, {2, {4, 3, 0}}, {2, {3, 0, 0}}, {3, {3, 4, 0}}, 45, 4, 55, 1, 3, {3, 1, 3}, 0, false, DomSeventh, BorrowNone},
};

inline uint32_t weightOfCost(int c) {
    static const uint32_t W[8] = {81, 27, 9, 3, 1, 1, 1, 0};
    return c < 0 ? 0u : W[c > 7 ? 7 : c];
}

struct Gen {
    Key key;
    uint8_t target;
    uint8_t adv;
    Rng rng;
    Rng rng2;                           // Expanded-vocabulary stream: separate so Diatonic output never depends on it
    uint8_t vocab;
    uint8_t influence;
    Anchors anchors;
    Chord seq[kMaxPositions];
    uint8_t degs[kMaxPositions];
    bool fixed[kMaxPositions];          // chord identity decided before elaboration (anchor or opening tonic)
    bool userAnchor[kMaxPositions];
    bool planned[kMaxPositions];        // Task 12: chord decided by structural planning (approach, ii, departure, bridge); later passes keep it
    uint8_t n = 0;
    uint8_t endKind = EndHalf;
    uint8_t forcedEnd = 0xFF;           // GeneratorParams::ending (0xFF = automatic)
    uint8_t flavour = 0xFF;             // Task 17 cadence flavour (EndingTritone ...), applied after decorate()
    uint8_t dens = 100;                 // Expanded density (percent): Light 50, Expanded 100, Rich 160
    uint8_t tailFirst = 0xFF;           // first position of a forced cadence tail (kept as written)
    uint8_t useCount[8] = {0, 0, 0, 0, 0, 0, 0, 0};   // how often each degree (7 = bVII) is already in the progression

    explicit Gen(const GeneratorParams& p) : key(p.key), target(p.length), adv(p.adventurousness), rng(p.seed), rng2(p.seed ^ 0xA5C3E1B7u), vocab(p.vocabulary), influence(p.influence), anchors(p.anchors), forcedEnd(p.ending >= kEndKinds && p.ending != 0xFF ? static_cast<uint8_t>(EndAuth) : p.ending) {
        if (p.ending >= kEndKinds && p.ending != 0xFF) flavour = p.ending;
        dens = p.vocabulary == VocabExpandedLight ? 50 : (p.vocabulary == VocabExpandedRich ? 160 : 100);
        n = target;
        for (uint8_t i = 0; i < kMaxPositions; ++i) { degs[i] = kNoDegree; fixed[i] = userAnchor[i] = planned[i] = false; }
    }

    const GenScale& prof() const { return kGenScale[static_cast<int>(key.scale)]; }
    uint8_t degRoot(uint8_t d) const {
        return d == 7 ? static_cast<uint8_t>((key.tonic + 10) % 12) : scaleDegreeRoot(key, d);
    }
    uint8_t rootOfPos(uint8_t i) const { return degs[i] == kNoDegree ? seq[i].rootPc : degRoot(degs[i]); }

    uint64_t rand64() { return (static_cast<uint64_t>(rng.next()) << 32) | rng.next(); }
    uint8_t pickWeighted(const uint64_t* w, uint8_t cnt) {
        uint64_t tot = 0;
        for (uint8_t i = 0; i < cnt; ++i) tot += w[i];
        if (!tot) return 0;
        uint64_t r = rand64() % tot;
        for (uint8_t i = 0; i < cnt; ++i) { if (r < w[i]) return i; r -= w[i]; }
        return static_cast<uint8_t>(cnt - 1);
    }

    static uint32_t T(uint8_t fromPc, uint8_t toPc) { return weightOfCost(kRootCost[(toPc + 12 - fromPc) % 12]); }
    // node preference; degrees already used in this progression are progressively less attractive (variety)
    uint32_t N(uint8_t d) const { return weightOfCost(prof().nodeCost[d]) * 54u / (1u + 2u * useCount[d] * useCount[d]); }

    // Sample g diatonic degrees leading from root fromPc to root toPc (neither endpoint is written).
    void connect(uint8_t fromPc, uint8_t toPc, uint8_t g, uint8_t* out) {
        if (!g) return;
        uint64_t f[kMaxPositions][7];
        for (uint8_t d = 0; d < 7; ++d) f[0][d] = static_cast<uint64_t>(T(fromPc, degRoot(d))) * N(d);
        for (uint8_t k = 1; k < g; ++k) {
            uint64_t mx = 0;
            for (uint8_t d = 0; d < 7; ++d) {
                uint64_t sum = 0;
                for (uint8_t p = 0; p < 7; ++p) sum += f[k - 1][p] * T(degRoot(p), degRoot(d));
                f[k][d] = sum * N(d);
                if (f[k][d] > mx) mx = f[k][d];
            }
            if (mx > (1ull << 30))
                for (uint8_t d = 0; d < 7; ++d) if (f[k][d]) { f[k][d] >>= 16; if (!f[k][d]) f[k][d] = 1; }
        }
        uint64_t w[7];
        for (uint8_t d = 0; d < 7; ++d) w[d] = f[g - 1][d] * T(degRoot(d), toPc);
        uint64_t tot = 0;
        for (uint8_t d = 0; d < 7; ++d) tot += w[d];
        if (!tot) {                                   // cannot happen with 7 states; stay deterministic anyway
            uint8_t cur = fromPc;
            for (uint8_t k = 0; k < g; ++k) { out[k] = static_cast<uint8_t>((k + 1) % 7); cur = degRoot(out[k]); }
            (void)cur;
            return;
        }
        uint8_t d = pickWeighted(w, 7);
        out[g - 1] = d;
        for (int k = g - 1; k > 0; --k) {
            for (uint8_t p = 0; p < 7; ++p) w[p] = f[k - 1][p] * T(degRoot(p), degRoot(d));
            d = pickWeighted(w, 7);
            out[k - 1] = d;
        }
    }

    // ------------------------------------------------------------ ending kinds
    Tail tailFor(uint8_t kind) {
        const GenScale& g = prof();
        Tail t{1, {0, 0, 0}};
        switch (kind) {
            case EndAuth: t = g.auth; break;
            case EndPlagal: t = g.plagal; break;
            case EndModal:
                t = g.modalShort;
                if (g.modalLongPct != 255 && rng.chance(g.modalLongPct)) t = g.modalLong;
                break;
            case EndHalf:
                if (rng.chance(g.halfShortPct)) t = {1, {g.halfTarget, 0, 0}};
                else t = {2, {rng.chance(50) ? g.halfLeadA : g.halfLeadB, g.halfTarget, 0}};
                break;
            case EndDecept: t = g.decept; break;
            default: {                                                         // soft continuation
                const uint8_t r = static_cast<uint8_t>(rng.below(100));
                t = {1, {g.soft[r < 42 ? 0 : (r < 84 ? 1 : 2)], 0, 0}};
            } break;
        }
        return t;
    }

    uint8_t chooseEndKind(uint8_t firstPc) {
        static const uint8_t W[5][kEndKinds] = {{34, 10, 0, 34, 6, 16}, {30, 10, 4, 30, 10, 16}, {24, 8, 8, 26, 14, 20},
                                                {19, 8, 13, 22, 16, 22}, {14, 8, 16, 20, 18, 24}};
        uint64_t w[kEndKinds];
        for (uint8_t k = 0; k < kEndKinds; ++k) {
            uint32_t wt = W[adv][k];
            if (k == EndModal && wt < prof().modalFloor) wt = prof().modalFloor;
            // loop seam: weigh the ending's last chord -> first chord root motion
            const GenScale& gs = prof();
            uint8_t lastDeg = k == EndAuth || k == EndPlagal || k == EndModal ? 0 : (k == EndHalf ? gs.halfTarget : (k == EndDecept ? gs.decept.deg[gs.decept.n - 1] : gs.soft[0]));
            const int c = kRootCost[(firstPc + 12 - degRoot(lastDeg)) % 12];
            const uint32_t factor = c < 0 ? 2 : (4 - (c > 3 ? 3 : c));          // repeated tonic at the seam: allowed, not favoured
            w[k] = static_cast<uint64_t>(wt) * factor;
        }
        return pickWeighted(w, kEndKinds);
    }

    // ------------------------------------------------------------ skeleton
    struct Chunk { uint8_t n; bool open; };

    bool seamOk(const Tpl& t, uint8_t at) const { return at == 0 || degs[at - 1] != t.deg[0]; }
    bool alreadyUsed(const Tpl& t, uint8_t start) const {
        for (uint8_t s = 0; s + t.n <= start; ++s) {
            bool same = true;
            for (uint8_t i = 0; i < t.n; ++i) if (degs[s + i] != t.deg[i]) { same = false; break; }
            if (same) return true;
        }
        return false;
    }

    const Tpl* pickTemplate(bool open, uint8_t len, uint8_t at) {
        const GenScale& g = prof();
        const TplList& tl = open ? (len == 4 ? g.open4 : (len == 3 ? g.open3 : g.open2))
                                 : (len == 4 ? g.mid4 : (len == 3 ? g.mid3 : g.mid2));
        const Tpl* list = tl.p; const size_t cnt = tl.n;
        const size_t idx = rng.below(static_cast<uint32_t>(cnt));
        for (size_t tries = 0; tries < cnt; ++tries) {
            const Tpl& t = list[(idx + tries) % cnt];
            if (seamOk(t, at) && !alreadyUsed(t, at)) return &t;
        }
        return &list[idx];
    }

    void countUse(uint8_t d) { if (d < 8) ++useCount[d]; }

    void skeleton() {
        // 1. user anchors
        for (uint8_t i = 0; i < n; ++i) {
            if (!((anchors.mask >> i) & 1u)) continue;
            seq[i] = anchors.chord[i];          // identity, including a validated slash bass
            seq[i].scaleDegree = scaleDegreeOfPc(key, seq[i].rootPc);
            seq[i].relRoot = static_cast<uint8_t>((seq[i].rootPc + 12 - key.tonic) % 12);
            degs[i] = seq[i].scaleDegree;
            fixed[i] = userAnchor[i] = true;
            countUse(degs[i]);
        }
        const bool anyAnchor = anchors.mask != 0;
        // 2. position 0 establishes the centre
        if (!fixed[0]) {
            uint8_t d0 = 0;
            if (n > 1 && fixed[1] && seq[1].rootPc == degRoot(0)) d0 = rng.chance(60) ? 4 : 3;   // anchor is I: pick up into it
            degs[0] = d0;
            fixed[0] = true;
            countUse(d0);
        }
        // 3. long, unanchored progressions: phrase templates for every phrase but the last
        uint8_t filled = 0;                 // positions 0..filled-1 have degrees
        if (!anyAnchor && n > 4) {
            uint8_t rem = n; uint8_t sizes[6]; uint8_t k = 0;
            while (rem > 0) {
                uint8_t s = rem <= 4 ? rem : (rem == 5 || rem == 6 ? 3 : 4);
                sizes[k++] = s; rem = static_cast<uint8_t>(rem - s);
            }
            uint8_t at = 0;
            for (uint8_t ci = 0; ci + 1 < k; ++ci) {
                const Tpl* t = pickTemplate(ci == 0, sizes[ci], at);
                for (uint8_t i = 0; i < t->n && at < n; ++i) { degs[at] = t->deg[i]; if (at > 0) countUse(t->deg[i]); ++at; }
            }
            filled = at;
            for (uint8_t i = 0; i < filled; ++i) fixed[i] = true;
        }
        // 4. connect consecutive fixed positions
        int prev = -1;
        for (uint8_t i = 0; i < n; ++i) {
            if (!fixed[i]) continue;
            if (prev >= 0 && i - prev > 1) {
                uint8_t tmp[kMaxPositions];
                connect(rootOfPos(static_cast<uint8_t>(prev)), rootOfPos(i), static_cast<uint8_t>(i - prev - 1), tmp);
                for (uint8_t k = 0; k < i - prev - 1; ++k) { degs[prev + 1 + k] = tmp[k]; countUse(tmp[k]); }
            }
            prev = i;
        }
        // 5. ending after the last fixed position
        const uint8_t q = static_cast<uint8_t>(prev);
        const uint8_t r = static_cast<uint8_t>(n - 1 - q);
        if (r > 0) fillEnding(q, r);
        // positions with a degree but no chord yet are realised below
        for (uint8_t i = 1; i < n; ++i)           // never repeat a root unless the user anchored both
            if (!(userAnchor[i] && userAnchor[i - 1]) && !userAnchor[i] && i < tailFirst && degs[i] == degs[i - 1] && degs[i] != kNoDegree)
                degs[i] = static_cast<uint8_t>((degs[i] + 3) % 7);
        realise();
    }

    void fillEnding(uint8_t q, uint8_t r) {
        const uint8_t firstPc = rootOfPos(0);
        uint8_t degTmp[kMaxPositions];
        Tail tail{1, {0, 0, 0}};
        uint8_t tl = 1, g = 0;
        if (forcedEnd != 0xFF) {
            // User-selected cadence: keep the kind. Draw its variants a few times and prefer one that does not repeat
            // the previous chord's root; if none avoids it, the repeat is accepted (the cadence stays valid).
            const uint8_t prevRoot = rootOfPos(q);
            for (uint8_t attempt = 0; attempt < 8; ++attempt) {
                tail = tailFor(forcedEnd);
                tl = tail.n < r ? tail.n : r;
                g = static_cast<uint8_t>(r - tl);
                if (g || degRoot(tail.deg[tail.n - tl]) != prevRoot) break;
            }
            const uint8_t* td = tail.deg + (tail.n - tl);
            if (g) connect(prevRoot, degRoot(td[0]), g, degTmp);
            for (uint8_t k = 0; k < g; ++k) { degs[q + 1 + k] = degTmp[k]; countUse(degTmp[k]); }
            for (uint8_t k = 0; k < tl; ++k) { degs[q + 1 + g + k] = td[k]; countUse(td[k]); }
            tailFirst = static_cast<uint8_t>(q + 1 + g);
            endKind = forcedEnd;
            return;
        }
        uint8_t kind = chooseEndKind(firstPc);
        for (uint8_t attempt = 0; attempt <= kEndKinds; ++attempt) {
            tail = tailFor(kind);
            tl = tail.n < r ? tail.n : r;
            g = static_cast<uint8_t>(r - tl);
            const uint8_t* td = tail.deg + (tail.n - tl);
            const uint8_t prevRoot = rootOfPos(q);
            const bool ok = !(g == 0 && degRoot(td[0]) == prevRoot);        // a repeated root at the join is not allowed
            if (ok || attempt == kEndKinds) {
                if (g) connect(prevRoot, degRoot(td[0]), g, degTmp);
                for (uint8_t k = 0; k < g; ++k) { degs[q + 1 + k] = degTmp[k]; countUse(degTmp[k]); }
                for (uint8_t k = 0; k < tl; ++k) { degs[q + 1 + g + k] = td[k]; countUse(td[k]); }
                break;
            }
            kind = static_cast<uint8_t>((kind + 1) % kEndKinds);
            if (kind == EndModal && adv == 0 && prof().modalBorrowed) kind = EndHalf;   // borrowed chords are not conventional at level 1
        }
        endKind = kind;
    }

    // ------------------------------------------------------------ chords
    void realise() {
        static const uint8_t seventhPct[5] = {40, 70, 90, 100, 100};
        for (uint8_t i = 0; i < n; ++i) {
            if (userAnchor[i]) continue;
            const uint8_t d = degs[i];
            const bool nextIsTonic = (i + 1 < n ? rootOfPos(static_cast<uint8_t>(i + 1)) : rootOfPos(0)) == degRoot(0);
            const bool seventh = rng.chance(seventhPct[adv]);
            if (d == 7) {                                         // bVII (borrowed), major keys
                seq[i] = makeChord(key, degRoot(7), Quality::Major, 0, Function::Borrowed);
                if (seventh && i + 1 < n && nextIsTonic && rng.chance(40)) seq[i].quality = Quality::Dom7;
                continue;
            }
            seq[i] = makeDiatonic(key, d, seventh);
            // Rare colours of the harmonic/melodic minor family: the minor-major seventh and the augmented major seventh are
            // plain triads most of the time (these qualities do not occur in Major / Natural minor, so no existing result changes).
            if (seq[i].quality == Quality::MinMaj7 && !rng.chance(static_cast<uint32_t>(adv) * 12u)) seq[i].quality = Quality::Minor;
            if (seq[i].quality == Quality::Maj7Sharp5 && !rng.chance(static_cast<uint32_t>(adv) * 20u)) seq[i].quality = Quality::Augmented;
            if (prof().dom == DomRaise && d == 4 && (nextIsTonic || rng.chance(50))) {
                seq[i] = makeChord(key, seq[i].rootPc, seventh || nextIsTonic ? Quality::Dom7 : Quality::Major, 0, Function::Dominant);
                if (!seventh && nextIsTonic && !rng.chance(50)) seq[i] = makeChord(key, seq[i].rootPc, Quality::Major, 0, Function::Dominant);
            }
            if (prof().dom == DomSeventh && d == 4 && nextIsTonic && rng.chance(60))
                seq[i] = makeChord(key, seq[i].rootPc, Quality::Dom7, 0, Function::Dominant);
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
    bool isLastTonicEnding() const { return seq[n - 1].relRoot == 0; }

    // -------- substitutions and elaborations (length-preserving, never touch user anchors)
    void elaborate() {
        static const uint8_t secDomPct[5] = {0, 18, 30, 40, 50};
        static const uint8_t borrowPct[5] = {0, 0, 22, 35, 45};
        static const uint8_t ttPct[5] = {0, 0, 0, 25, 40};
        const uint8_t secDomMax = adv >= 3 ? 2 : 1;
        uint8_t secDoms = 0;
        // 1. secondary dominants build tension toward the NEXT chord (not on the opening tonic, never V/I)
        for (uint8_t i = 1; i + 1 < n && secDoms < secDomMax; ++i) {
            if (userAnchor[i]) continue;
            const Chord& target = seq[i + 1];
            const Chord& cur = seq[i];
            if (!rng.chance(secDomPct[adv])) continue;
            if (target.relRoot == 0 || !resolvable(target)) continue;
            if (target.scaleDegree == kNoDegree) continue;
            if (cur.function == Function::Dominant) continue;
            const uint8_t r = static_cast<uint8_t>((target.rootPc + 7) % 12);
            if (!rootsDistinctAround(i, r)) continue;
            if (prof().dom == DomNone && r == key.tonic) continue;                  // a tonic-rooted dominant would leave a modal centre
            const uint8_t d = target.scaleDegree;
            if (!(d == 1 || d == 3 || d == 4 || d == 5)) continue;                    // ii, IV, V, vi
            seq[i] = makeChord(key, r, Quality::Dom7, 0, Function::SecondaryDominant);
            ++secDoms;
        }
        // 2. borrowed chords (colour at a cadence or turn) and the tritone substitution (authentic cadence only)
        for (uint8_t i = 1; i < n; ++i) {
            if (userAnchor[i]) continue;
            Chord& c = seq[i];
            const bool beforeTonic = i + 1 < n && seq[i + 1].relRoot == 0;
            if (c.function == Function::Dominant && c.quality == Quality::Dom7 && beforeTonic && rng.chance(ttPct[adv])) {
                const uint8_t r = static_cast<uint8_t>((c.rootPc + 6) % 12);
                if (rootsDistinctAround(i, r)) c = makeChord(key, r, Quality::Dom7, 0, Function::TritoneSub);
                continue;
            }
            if (!rng.chance(borrowPct[adv])) continue;
            if (prof().borrow == BorrowMajor) {
                // minor iv in place of IV where it leads to I (bittersweet plagal) or closes the loop on iv
                if (c.scaleDegree == 3 && c.function == Function::Predominant && (c.quality == Quality::Major || c.quality == Quality::Maj7) &&
                    (beforeTonic || i + 1 == n)) {
                    c = makeChord(key, c.rootPc, c.quality == Quality::Maj7 ? Quality::Min7 : Quality::Minor, 0, Function::Borrowed);
                } else if (adv >= 3 && c.scaleDegree == 5 && i + 1 < n && seq[i + 1].function != Function::Tonic) {
                    const uint8_t r = static_cast<uint8_t>((key.tonic + 8) % 12);
                    if (rootsDistinctAround(i, r))
                        c = makeChord(key, r, c.quality == Quality::Min7 ? Quality::Maj7 : Quality::Major, 0, Function::Borrowed);
                } else if (adv >= 3 && c.function == Function::Dominant && beforeTonic && endKind == EndAuth) {
                    const uint8_t r = static_cast<uint8_t>((key.tonic + 10) % 12);       // bVII7 "backdoor" before I
                    if (rootsDistinctAround(i, r)) c = makeChord(key, r, Quality::Dom7, 0, Function::Borrowed);
                }
            } else if (prof().borrow == BorrowMinor) {
                if (adv >= 3 && c.scaleDegree == 3 && !beforeTonic && c.function == Function::Predominant)
                    c = makeChord(key, c.rootPc, c.quality == Quality::Min7 ? Quality::Dom7 : Quality::Major, 0, Function::Borrowed);
            }
        }
    }

    // -------- extensions / alterations, chosen by role in the phrase
    void decorate() {
        static const uint8_t extPct[5] = {0, 8, 22, 35, 45};
        static const uint8_t altPct[5] = {0, 0, 0, 25, 45};
        for (uint8_t i = 0; i < n; ++i) {
            if (userAnchor[i]) continue;
            Chord& c = seq[i];
            const bool dom = c.function == Function::Dominant || c.function == Function::SecondaryDominant ||
                             c.function == Function::TritoneSub;
            const bool last = i + 1 == n;
            // tension chords: alterations that lean into the resolution (not on a plain open ending)
            if (c.quality == Quality::Dom7 && dom && i > 0 && !(last && endKind == EndHalf) && rng.chance(altPct[adv])) {
                static const uint8_t alts[5] = {kFlat9, kSharp9, kSharp11, kFlat13, kFlat9 | kFlat13};
                c.ext = alts[rng.below(5)];
                continue;
            }
            if (i == 0) continue;                                // the opening tonic stays plain
            uint8_t pct = extPct[adv];
            if (last && adv >= 2) pct = static_cast<uint8_t>(pct + 10);   // the arrival chord may carry colour
            if (!rng.chance(pct)) continue;
            const Chord before = c;
            switch (c.quality) {
                case Quality::Maj7:
                    c.ext = rng.chance(60) ? kExt9 : kExt13;
                    // Lydian signature: the raised eleventh, wherever the scale itself contains it
                    if (key.scale == Scale::Lydian && (scaleMask(key) & (1u << ((c.rootPc + 6) % 12))) && rng.chance(80)) c.ext = kSharp11;
                    break;
                case Quality::Min7:
                    c.ext = rng.chance(60) ? kExt9 : kExt11;
                    // Dorian signature: the natural sixth over the tonic minor chord; Phrygian: the flat ninth
                    if (c.relRoot == 0 && key.scale == Scale::Dorian && rng.chance(80)) c.ext = kExt13;
                    if (c.relRoot == 0 && key.scale == Scale::Phrygian && rng.chance(80)) c.ext = kFlat9;
                    break;
                case Quality::Dom7: c.ext = rng.chance(60) ? kExt9 : kExt13; break;
                case Quality::HalfDim7: c.ext = kExt11; break;
                default: break;
            }
            if (adv < 3 && isDiatonic(before, key) && !isDiatonic(c, key)) c.ext = before.ext;
        }
    }

    // -------- Expanded vocabulary (Task 08). Runs only for VocabExpanded, draws only from rng2, and never touches
    // user anchors, the opening chord, a forced cadence tail or the closing chord. Each Expanded chord carries the
    // Function that says WHY it is there. Probabilities have a non-zero floor at adventurousness 0 and rise only
    // modestly with it: the vocabulary decides what is allowed, adventurousness how readily it is chosen.
    // Structural gap planning (Task 11): before each structural chord the free slots become a way TO it. The slot
    // directly before is an approach (V7 of it, leading-tone diminished seventh, or tritone substitute); with two free
    // slots before it a V7 approach is preceded by its ii (or iiø). Runs before the random families, which skip these
    // chords because their Function is not "plain".
    void approachInto(uint8_t j) {
        auto freeSlot = [&](int i) { return i >= 1 && !userAnchor[i] && !fixed[i] && !planned[i] && static_cast<uint8_t>(i) < tailFirst; };
        const Chord tgt = seq[j];
        const int a = j - 1;
        if (!freeSlot(a) || !resolvable(tgt)) return;
        struct Opt { uint8_t root; Quality q; Function f; };
        const Opt opts[3] = {{static_cast<uint8_t>((tgt.rootPc + 7) % 12), Quality::Dom7, Function::Approach},
                             {static_cast<uint8_t>((tgt.rootPc + 11) % 12), Quality::Dim7, Function::Approach},
                             {static_cast<uint8_t>((tgt.rootPc + 1) % 12), Quality::Dom7, Function::TritoneSub}};
        // Weighted choice: a base weight by target quality (a minor target leans on its dominant and the diminished
        // approach, a major one on the dominant and the tritone substitute), scaled by the influence profile.
        const bool minorTarget = tgt.quality == Quality::Minor || tgt.quality == Quality::Min7;
        const uint8_t base[3] = {4, static_cast<uint8_t>(minorTarget ? 3 : 2), static_cast<uint8_t>(minorTarget ? 2 : 3)};
        Opt feas[3]; uint32_t wt[3]; uint32_t total = 0; uint8_t m = 0;
        for (uint8_t k = 0; k < 3; ++k) if (rootsDistinctAround(static_cast<uint8_t>(a), opts[k].root)) {
            feas[m] = opts[k]; wt[m] = static_cast<uint32_t>(base[k]) * ip().approachMul[k]; total += wt[m]; ++m;
        }
        if (!m || !total) return;
        uint32_t roll = rng2.below(total);
        uint8_t sel = 0;
        while (sel + 1 < m && roll >= wt[sel]) { roll -= wt[sel]; ++sel; }
        const Opt pick = feas[sel];
        seq[a] = makeChord(key, pick.root, pick.q, 0, pick.f);
        planned[a] = true;
        if (pick.q == Quality::Dom7 && pick.f == Function::Approach && freeSlot(a - 1)) {      // ii - V of the target
            const uint8_t r = static_cast<uint8_t>((tgt.rootPc + 2) % 12);
            if (rootsDistinctAround(static_cast<uint8_t>(a - 1), r)) {
                seq[a - 1] = makeChord(key, r, minorTarget ? Quality::HalfDim7 : Quality::Min7, 0, Function::Approach);
                planned[a - 1] = true;
            }
        }
    }
    static bool kQDefSeventh(Quality q) {
        return q == Quality::Maj7 || q == Quality::Dom7 || q == Quality::Min7 || q == Quality::HalfDim7 || q == Quality::Dim7 ||
               q == Quality::MinMaj7 || q == Quality::Maj7Sharp5 || q == Quality::Dom7Sus4;
    }
    // Cadence flavour (Task 17): the penultimate chord of an authentic close is replaced; skipped when it is an anchor or
    // the closing chord is not the tonic, or the root would repeat a neighbour (the plain authentic close stays).
    void flavourEnding() {
        if (flavour == 0xFF || n < 2) return;
        const uint8_t i = static_cast<uint8_t>(n - 2);
        if (userAnchor[i] || fixed[i] || planned[i] || seq[n - 1].rootPc != key.tonic) return;
        const uint8_t off = flavour == EndingTritone ? 1 : (flavour == EndingBackdoor ? 10 : 5);
        const uint8_t r = static_cast<uint8_t>((key.tonic + off) % 12);
        if (!rootsDistinctAround(i, r)) return;
        const bool seventh = kQDefSeventh(seq[i].quality);
        if (flavour == EndingMinorPlagal) seq[i] = makeChord(key, r, seventh ? Quality::Min7 : Quality::Minor, 0, Function::Borrowed);
        else seq[i] = makeChord(key, r, Quality::Dom7, 0, flavour == EndingTritone ? Function::TritoneSub : Function::Borrowed);
        planned[i] = true;
    }
    void structuralGaps() {
        uint8_t lastStruct = 0xFF;
        for (uint8_t j = 1; j < n; ++j) {
            if (!((anchors.structMask >> j) & 1u) || !userAnchor[j]) continue;
            approachInto(j);
            lastStruct = j;
        }
        // Target for the final tail (Task 12): the closing section (the forced cadence tail, else the last chord) is a
        // target too, so the slots before it lead into it unless a cadence dominant already does.
        if (lastStruct == 0xFF) return;
        const uint8_t t = tailFirst < n ? tailFirst : static_cast<uint8_t>(n - 1);
        if (t > lastStruct + 1 && !userAnchor[t - 1] && seq[t - 1].function != Function::Dominant) approachInto(t);
    }

    // Departure (Task 12): the chord right after a structural chord is chosen to LEAVE it smoothly: the diatonic chord
    // (triad, or seventh when the structural chord is one) sharing the most pitch classes with it, a root motion of a
    // fourth or fifth breaking ties. Measured motivation: leaving a structural chord was the roughest transition.
    void departures() {
        auto freeSlot = [&](int i) { return i >= 1 && i + 1 < n && !userAnchor[i] && !fixed[i] && !planned[i] && static_cast<uint8_t>(i) < tailFirst; };
        for (uint8_t j = 0; j + 2 < n; ++j) {
            if (!((anchors.structMask >> j) & 1u) || !userAnchor[j]) continue;
            const uint8_t d = static_cast<uint8_t>(j + 1);
            if (!freeSlot(d)) continue;
            const Chord from = seq[j];
            const uint16_t fm = chordToneMask(from);
            const bool sev = kQDefSeventh(from.quality);
            Chord best[2]; int bs[2] = {-1, -1};
            for (uint8_t deg = 0; deg < 7; ++deg) {
                const Chord c = makeDiatonic(key, deg, sev);
                if (!validateChord(c) || c.rootPc == from.rootPc || !rootsDistinctAround(d, c.rootPc)) continue;
                const uint8_t mv = static_cast<uint8_t>((c.rootPc + 12 - from.rootPc) % 12);
                const int score = 3 * __builtin_popcount(fm & chordToneMask(c)) + (mv == 5 || mv == 7 ? 1 : 0);
                if (score > bs[0]) { bs[1] = bs[0]; best[1] = best[0]; bs[0] = score; best[0] = c; }
                else if (score > bs[1]) { bs[1] = score; best[1] = c; }
            }
            if (bs[0] < 0) continue;
            const uint8_t m = bs[1] >= 0 && bs[1] >= bs[0] - 1 ? 2 : 1;                    // the runner-up only when nearly as smooth
            seq[d] = best[rng2.below(m)];
            planned[d] = true;
        }
    }
    // Bridge (Task 12): a free slot between two determined neighbours (a departure and an approach, say) becomes the
    // diatonic chord sharing the most pitch classes with both, so a three-slot gap is planned end to end.
    void bridges() {
        for (uint8_t i = 1; i + 1 < n; ++i) {
            if (userAnchor[i] || fixed[i] || planned[i] || i >= tailFirst) continue;
            const bool pl = planned[i - 1] || userAnchor[i - 1], nx = planned[i + 1] || userAnchor[i + 1];
            if (!pl || !nx || !(planned[i - 1] || planned[i + 1])) continue;
            const Chord a = seq[i - 1], b = seq[i + 1];
            const bool sev = kQDefSeventh(a.quality) || kQDefSeventh(b.quality);
            const uint16_t am = chordToneMask(a), bm = chordToneMask(b);
            Chord best; int bs = -1;
            for (uint8_t deg = 0; deg < 7; ++deg) {
                const Chord c = makeDiatonic(key, deg, sev);
                if (!validateChord(c) || c.rootPc == a.rootPc || c.rootPc == b.rootPc || !rootsDistinctAround(i, c.rootPc)) continue;
                const uint16_t cm = chordToneMask(c);
                const int score = 2 * (__builtin_popcount(am & cm) + __builtin_popcount(bm & cm));
                if (score > bs) { bs = score; best = c; }
            }
            if (bs < 0) continue;
            seq[i] = best;
            planned[i] = true;
        }
    }

    // Families (data-light but table-shaped: trigger condition -> replacement identity + role):
    //   Approach     ii (or iiø) of a dominant target; leading-tone diminished seventh below a triad/seventh target
    //   Prolongation a plain dominant becomes a suspended dominant (7sus4)
    //   Sustain      a plain tonic/predominant chord becomes an in-scale sus2/sus4/quartal chord on the SAME root
    static bool rootBottom(Quality q) {
        return q == Quality::Sus2 || q == Quality::Sus4 || q == Quality::Dom7Sus4 || q == Quality::Quartal3 || q == Quality::Quartal4;
    }
    const InfluenceProfile& ip() const { return influenceProfile(influence); }
    bool tonicMinor() const { return (scaleMask(key) >> ((key.tonic + 3) % 12)) & 1u; }
    void expand() {
        structuralGaps();
        departures();
        bridges();
        const uint8_t maxEach = static_cast<uint8_t>(dens < 100 ? 1 : (n >= 8 ? 2 : 1) + (dens > 100 ? 1 : 0));
        auto pct = [&](uint32_t x) { const uint32_t v = x * dens / 100; return v > 95 ? 95u : v; };
        uint8_t appr = 0, pro = 0, sus = 0;
        for (uint8_t i = 1; i + 1 < n; ++i) {
            if (userAnchor[i] || fixed[i] || planned[i] || i >= tailFirst) continue;
            const Chord cur = seq[i], tgt = seq[i + 1];
            const bool plain = (cur.function == Function::Tonic || cur.function == Function::Predominant || cur.function == Function::Passing) &&
                               cur.ext == 0 && cur.bassPc == kNoBass;
            if (plain && appr < maxEach && rng2.chance(pct(static_cast<uint32_t>(24 + 4 * adv + ip().approachBonus)))) {
                const bool tgtDominant = tgt.function == Function::Dominant && tgt.scaleDegree == 4 &&
                                         (tgt.quality == Quality::Dom7 || tgt.quality == Quality::Major);
                if (tgtDominant) {
                    const uint8_t r = static_cast<uint8_t>((tgt.rootPc + 7) % 12);
                    if (rootsDistinctAround(i, r)) {
                        seq[i] = makeChord(key, r, tonicMinor() ? Quality::HalfDim7 : Quality::Min7, 0, Function::Approach);
                        ++appr; continue;
                    }
                } else if (resolvable(tgt) && rng2.chance(50)) {
                    const uint8_t r = static_cast<uint8_t>((tgt.rootPc + 11) % 12);
                    if (rootsDistinctAround(i, r)) {
                        seq[i] = makeChord(key, r, Quality::Dim7, 0, Function::Approach);
                        ++appr; continue;
                    }
                }
            }
            if (cur.function == Function::Dominant && cur.ext == 0 && cur.bassPc == kNoBass &&
                (cur.quality == Quality::Dom7 || cur.quality == Quality::Major) && pro < maxEach &&
                rng2.chance(pct(static_cast<uint32_t>(30 + 3 * adv)))) {
                seq[i] = makeChord(key, cur.rootPc, Quality::Dom7Sus4, 0, Function::Prolongation);
                ++pro; continue;
            }
            if (plain && sus < maxEach && (cur.quality == Quality::Major || cur.quality == Quality::Minor ||
                                           cur.quality == Quality::Maj7 || cur.quality == Quality::Min7) &&
                rng2.chance(pct(static_cast<uint32_t>(22 + 3 * adv)))) {
                static const Quality opts[4] = {Quality::Sus2, Quality::Sus4, Quality::Quartal3, Quality::Quartal4};
                Chord cand[4];
                uint8_t m = 0;
                for (uint8_t k = 0; k < 4; ++k) {
                    const Chord c = makeChord(key, cur.rootPc, opts[k], 0, Function::Sustain);
                    if ((chordToneMask(c) & ~scaleMask(key)) == 0) cand[m++] = c;       // in-scale stacks only
                }
                if (m) { seq[i] = cand[rng2.below(m)]; ++sus; }
            }
        }
    }

    // -------- Influence profiles (Task 10). Both passes use rng2 only, so influence None never changes anything.
    // Planing (Expanded only: the shape leaves the scale): three consecutive chords of one planable quality whose roots
    // step by a fixed interval. Never touches anchors, the opening chord, a forced-cadence tail or the closing chord.
    void planing() {
        if (n < 5 || !ip().planingPct || !rng2.chance(ip().planingPct)) return;
        uint8_t cand[kMaxPositions], m = 0;
        for (uint8_t s = 1; s + 3 < n; ++s) {                           // s+2 <= n-2: the last chord is kept
            bool ok = true;
            for (uint8_t k = 0; k < 3 && ok; ++k) ok = !userAnchor[s + k] && !fixed[s + k] && !planned[s + k] && (s + k) < tailFirst && seq[s + k].bassPc == kNoBass;
            if (ok) cand[m++] = s;
        }
        if (!m) return;
        const uint8_t s = cand[rng2.below(m)];
        static const Quality qs[5] = {Quality::Major, Quality::Maj7, Quality::Dom7, Quality::Sus4, Quality::Quartal3};
        static const int8_t steps[4] = {-2, 2, -1, 1};
        const Quality q = qs[rng2.below(5)];
        const uint8_t k0 = static_cast<uint8_t>(rng2.below(4));
        for (uint8_t t = 0; t < 4; ++t) {
            const int d = steps[(k0 + t) % 4];
            const uint8_t r0 = seq[s].rootPc, r1 = static_cast<uint8_t>((r0 + d + 12) % 12), r2 = static_cast<uint8_t>((r0 + 2 * d + 24) % 12);
            if (r2 == seq[s + 3].rootPc) continue;
            seq[s] = makeChord(key, r0, q, 0, Function::Planing);
            seq[s + 1] = makeChord(key, r1, q, 0, Function::Planing);
            seq[s + 2] = makeChord(key, r2, q, 0, Function::Planing);
            return;
        }
    }
    // Colour: a plain triad or seventh chord receives a 9th (a 13th on dominants for profiles that want it). Only an
    // extension that lies in the key's scale is added, so colour does not leave the key.
    void colour() {
        const InfluenceProfile& p = ip();
        const uint16_t sm = scaleMask(key);
        for (uint8_t i = 0; i < n; ++i) {
            if (userAnchor[i] || seq[i].ext || seq[i].bassPc != kNoBass || seq[i].function == Function::Planing) continue;   // a planed run keeps its pure shape
            const Quality q = seq[i].quality;
            if (!(q == Quality::Major || q == Quality::Minor || q == Quality::Maj7 || q == Quality::Min7 || q == Quality::Dom7)) continue;
            if (!rng2.chance(p.colourPct)) continue;
            const bool dom = q == Quality::Dom7;
            const uint8_t order[2] = {static_cast<uint8_t>(dom && p.colourDom13 ? kExt13 : kExt9), static_cast<uint8_t>(dom && p.colourDom13 ? kExt9 : kExt13)};
            for (uint8_t k = 0; k < (dom ? 2 : 1); ++k) {
                const uint8_t iv = order[k] == kExt9 ? 2 : 9;
                if (!((sm >> ((seq[i].rootPc + iv) % 12)) & 1u)) continue;
                Chord c = seq[i]; c.ext = order[k];
                if (validateChord(c)) { seq[i] = c; break; }
            }
        }
    }

    // -------- planned bass line: a stepwise inversion line or a tonic pedal (slash chords)
    static int pcStep(int a, int b) { const int d = (a - b + 12) % 12; return d > 6 ? 12 - d : d; }

    uint8_t bassOf(uint8_t i) const { return seq[i].bassPc != kNoBass ? seq[i].bassPc : seq[i].rootPc; }

    uint8_t thirdPc(const Chord& c) const {
        Chord b = c; b.ext = 0; b.bassPc = kNoBass;
        const uint16_t m = chordToneMask(b);
        for (int iv = 3; iv <= 4; ++iv) if (m & (1u << ((c.rootPc + iv) % 12))) return static_cast<uint8_t>((c.rootPc + iv) % 12);
        return kNoBass;
    }

    // A slash bass must be placeable: a chord tone, and (with four voices) the chord's required pitch classes plus
    // the bass must fit. Altered chords with four required tones therefore only accept a bass that is one of them.
    static bool bassFeasible(const Chord& c, uint8_t pc) {
        uint8_t roles[12];
        chordRoles(c, roles);
        if (roles[pc % 12] == 0) return false;
        int req = 0;
        for (int i = 0; i < 12; ++i) if (roles[i] == 3) ++req;
        return roles[pc % 12] == 3 || req <= 3;
    }

    void planBass() {
        static const uint8_t planPct[5] = {0, 22, 38, 50, 60};
        if (n < 3 || !rng.chance(planPct[adv])) return;
        if (rng.chance(75)) {
            uint8_t used = 0;
            for (uint8_t i = 1; i + 1 < n && used < 2; ++i) {
                if (userAnchor[i] || seq[i].bassPc != kNoBass || rootBottom(seq[i].quality)) continue;   // sus / quartal keep the root at the bottom
                const uint8_t pb = bassOf(static_cast<uint8_t>(i - 1)), nb = seq[i + 1].rootPc;
                if (pcStep(pb, seq[i].rootPc) <= 2) continue;                  // already stepwise
                const uint8_t cands[2] = {thirdPc(seq[i]), chordFifthPc(seq[i])};
                for (uint8_t k = 0; k < 2; ++k) {
                    const uint8_t alt = cands[k];
                    if (alt == kNoBass || alt == seq[i].rootPc || !bassFeasible(seq[i], alt)) continue;
                    const int s1 = pcStep(pb, alt), s2 = pcStep(alt, nb);
                    if (s1 < 1 || s1 > 2) continue;
                    if (!(s2 >= 1 && s2 <= 2) && !(s2 >= 5)) continue;         // continue the line or leap away by 4th/5th
                    if (!rng.chance(75)) break;
                    seq[i].bassPc = alt;
                    ++used;
                    break;
                }
            }
        } else {
            // tonic pedal under the opening chords: a run (max 4) of chords that all contain the tonic as root,
            // third or fifth (a pedal under a seventh or colour tone is too sour to plan)
            const uint8_t tonic = key.tonic;
            uint8_t run = 0;
            while (run < n && run < 4) {
                const Chord& c = seq[run];
                const bool ok = c.rootPc == tonic || (!rootBottom(c.quality) && (thirdPc(c) == tonic || chordFifthPc(c) == tonic) && bassFeasible(c, tonic));
                if (!ok) break;
                ++run;
            }
            if (run < 3) return;
            for (uint8_t i = 1; i < run; ++i)
                if (!userAnchor[i] && seq[i].rootPc != tonic) seq[i].bassPc = tonic;
        }
    }
};

} // namespace

Status generateProgression(const GeneratorParams& p, Progression& out, uint8_t* failedPosition) {
    if (failedPosition) *failedPosition = 0xFF;
    if (!validateKey(p.key)) return Status::InvalidKey;
    if (p.length < 1 || p.length > kMaxPositions) return Status::InvalidLength;
    if (p.adventurousness > 4) return Status::InvalidParam;
    if (p.ending != kEndingAuto && p.ending >= kEndingCount) return Status::InvalidParam;
    if (p.vocabulary >= kVocabCount || p.influence >= kInfluenceCount) return Status::InvalidParam;
    // anchors: inside the progression, valid chord identities
    if (p.anchors.mask >> p.length) {
        if (failedPosition)
            for (uint8_t i = p.length; i < 16; ++i) if ((p.anchors.mask >> i) & 1u) { *failedPosition = i < 0xFF ? i : 0xFF; break; }
        return Status::InvalidAnchor;
    }
    for (uint8_t i = 0; i < p.length; ++i) {
        if (!((p.anchors.mask >> i) & 1u)) continue;
        const Chord& c = p.anchors.chord[i];
        if (!validateChord(c)) { if (failedPosition) *failedPosition = i; return Status::InvalidAnchor; }
    }
    // An influence with weak functional closure turns an Automatic cadence into Modal or Soft (deterministic from the seed).
    GeneratorParams pp = p;
    if (p.influence != InfluenceNone && influenceProfile(p.influence).softEnding && p.ending == kEndingAuto && p.length >= 3)
        pp.ending = ((p.seed * 2654435761u) >> 16) & 1u ? EndingModal : EndingSoft;
    Gen g(pp);
    g.skeleton();
    g.elaborate();
    g.decorate();
    g.flavourEnding();
    if (g.vocab != VocabDiatonic) g.expand();
    if (g.vocab != VocabDiatonic && g.influence != InfluenceNone) g.planing();
    if (g.influence != InfluenceNone) g.colour();
    g.planBass();
    Progression r;
    r.key = p.key;
    r.length = g.n;
    r.usedMask = static_cast<uint16_t>((1u << g.n) - 1u);
    for (uint8_t i = 0; i < g.n; ++i) r.chords[i] = g.seq[i];
    out = r;
    return Status::Ok;
}

} // namespace harmonyEngine
