#include "harmonyVoicing.h"
#include "harmonyInfluence.h"
#include "harmonyTheory.h"

namespace harmonyEngine {

namespace {

constexpr uint32_t kDefaultMaxWork = 4000000;

inline int pop12(uint32_t v) {
    int n = 0;
    while (v) { v &= v - 1; ++n; }
    return n;
}

inline int absi(int v) { return v < 0 ? -v : v; }

struct SpacingDef {
    int8_t spanLo, spanHi;      // preferred total span (semitones)
    int8_t wLo, wHi;            // cost per semitone below / above the preferred span
    int8_t gapFree;             // gaps beyond this cost 2 per semitone
    int8_t g0Lo, g0Hi, wG0;     // preferred bass -> second voice gap (wG0 == 0: unconstrained)
    int8_t upperMax, wUpper;    // preferred maximum span of the upper three voices (wUpper == 0: unconstrained)
    bool cluster;               // tolerate adjacent semitones
    int8_t regShift;            // target register centre relative to the middle of the global range (semitones)
    int8_t shape;               // 0 none; 2 / 3 = Drop 2 / Drop 3 shape wanted (cost w.wShape when not matched)
};
// Balanced reproduces the previous spacing (span free to 12, gap free to 12).
const SpacingDef kSpacing[static_cast<int>(Spacing::kCount)] = {
    {0, 12, 0, 1, 12, 0, 99, 0, 99, 0, false, 0, 0},     // Balanced
    {0, 10, 0, 3, 7, 0, 99, 0, 99, 0, false, -2, 0},      // Close
    {15, 24, 2, 2, 12, 0, 99, 0, 99, 0, false, 0, 0},    // Open
    {0, 24, 0, 1, 12, 7, 12, 2, 11, 2, false, 0, 0},     // Split
    {0, 9, 0, 3, 5, 0, 99, 0, 99, 0, true, -2, 0},        // Cluster
    {12, 18, 2, 2, 12, 0, 99, 0, 99, 0, false, 0, 2},    // Drop2: close voicing, 2nd note from the top dropped an octave
    {14, 19, 2, 2, 12, 0, 99, 0, 99, 0, false, 0, 3},    // Drop3: 3rd note from the top dropped an octave
};

struct PosCtx {
    uint8_t roles[12];
    uint16_t reqMask, prefMask;
    uint8_t rootPc, fifthPc;
    uint8_t low, high;
    uint8_t quality;       // Quality enum value
    bool musical;
    uint32_t seed;         // 0 = no variation
    uint8_t pos;
    uint8_t bassPc;        // kNoBass or the mandatory lowest pitch class
    uint8_t spacing, bassStyle;
    uint8_t stackStep, stackGaps;   // quartal-type identity: wanted gap between adjacent voices and how many such gaps the tones allow
    bool endpoint;         // first or last position: stable (root) bass preferred
    int wRoot;
};

uint32_t mixHash(uint32_t h) { h ^= h >> 16; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return h; }

bool candLess(const Workspace::Cand& a, const Workspace::Cand& b) {
    if (a.own != b.own) return a.own < b.own;
    for (int i = 0; i < kVoices; ++i)
        if (a.n[i] != b.n[i]) return a.n[i] < b.n[i];
    return false;
}
bool notesLess(const Workspace::Cand& a, const Workspace::Cand& b) {
    for (int i = 0; i < kVoices; ++i)
        if (a.n[i] != b.n[i]) return a.n[i] < b.n[i];
    return false;
}

// Drop 2: a close voicing whose second-from-top note was lowered an octave; Drop 3: the third-from-top.
inline bool isDropShape(const uint8_t c[kVoices], int drop) {
    if (c[3] - c[1] > 11) return false;
    return drop == 2 ? (c[2] < c[0] + 12 && c[0] + 12 < c[3]) : (c[1] < c[0] + 12 && c[0] + 12 < c[2]);
}

int16_t ownTermsCtx(const uint8_t c[kVoices], const PosCtx& x, const ScoreWeights& w, int16_t t[kTermCount]) {
    int a = c[0], b = c[1], cc = c[2], d = c[3];
    int g[3] = {b - a, cc - b, d - cc};
    const SpacingDef& sd = kSpacing[x.musical ? x.spacing : 0];
    const int span = d - a;
    int gs = 0, clash = 0, mud = 0;
    const int gapFree = x.musical ? sd.gapFree : w.gapFree;
    for (int i = 0; i < 3; ++i) {
        int e = g[i] - gapFree;
        if (e > 0) gs += e;
        if (g[i] == 1) ++clash;
        if (c[i] < w.mudBelow && g[i] < w.mudGap) ++mud;
    }
    if (!x.musical) {
        int sp = span - w.spanFree;
        t[0] = static_cast<int16_t>((sp > 0 ? sp : 0) * w.wSpan);
        t[2] = static_cast<int16_t>(clash * w.wClash);
    } else {
        int sc = 0;
        if (span > sd.spanHi) sc += (span - sd.spanHi) * sd.wHi;
        if (span < sd.spanLo) sc += (sd.spanLo - span) * sd.wLo;
        if (sd.wG0) {
            if (g[0] < sd.g0Lo) sc += (sd.g0Lo - g[0]) * sd.wG0;
            if (g[0] > sd.g0Hi) sc += (g[0] - sd.g0Hi) * sd.wG0;
        }
        if (sd.wUpper && d - b > sd.upperMax) sc += (d - b - sd.upperMax) * sd.wUpper;
        if (sd.shape && !isDropShape(c, sd.shape)) sc += w.wShape;
        if (x.stackStep) {                       // stack preservation: every missing stacked step costs
            int eq = 0;
            for (int i = 0; i < 3; ++i) if (g[i] == x.stackStep) ++eq;
            if (eq < x.stackGaps) sc += (x.stackGaps - eq) * w.wStack;
        }
        t[0] = static_cast<int16_t>(sc);
        t[2] = static_cast<int16_t>(clash * (sd.cluster ? w.wClashCluster : w.wClashMusical));
    }
    t[1] = static_cast<int16_t>(gs * w.wGap);
    t[3] = static_cast<int16_t>(mud * w.wMud);
    int sum = a + b + cc + d;
    t[4] = static_cast<int16_t>((absi(sum - 2 * (x.low + x.high) - 4 * (x.musical ? sd.regShift : 0)) / 4) * w.wReg);
    uint16_t present = 0;
    uint8_t cnt[12] = {0};
    for (int i = 0; i < kVoices; ++i) {
        present = static_cast<uint16_t>(present | (1u << (c[i] % 12)));
        ++cnt[c[i] % 12];
    }
    t[5] = static_cast<int16_t>(pop12(x.prefMask & ~present) * w.wPref);
    int dbl = 0;
    for (int pc = 0; pc < 12; ++pc) {
        if (cnt[pc] > 1) {
            int wt = pc == x.rootPc ? w.dblRoot : (pc == x.fifthPc ? w.dblFifth : w.dblOther);
            dbl += (cnt[pc] - 1) * wt;
        }
    }
    t[6] = static_cast<int16_t>(dbl);
    t[7] = t[8] = t[9] = 0;
    if (x.musical) {
        // Lowest note. A planned slash bass is the intended bass and costs nothing; otherwise the root is the
        // conventional bass, inversions cost a little (less for the Linear bass style, more at the endpoints),
        // and a seventh or colour tone in the bass costs more.
        int bass;
        if (x.bassPc != kNoBass) {
            bass = 0;
        } else {
            const int rel = (a - x.rootPc + 120) % 12;
            if (rel == 0) bass = 0;
            else if (x.roles[a % 12] == 0) bass = w.wBassOther;
            else if (rel == 3 || rel == 4) bass = x.bassStyle ? (w.wBassThird * 3) / 4 : w.wBassThird;
            else if (a % 12 == x.fifthPc) bass = x.bassStyle ? (w.wBassFifth * 3) / 4 : w.wBassFifth;
            else if (rel == 9 || rel == 10 || rel == 11) bass = w.wBassSeventh;
            else bass = w.wBassOther;
            if (x.endpoint) bass *= w.wEndpointBass;
        }
        t[7] = static_cast<int16_t>(bass);
        t[8] = (present & (1u << x.rootPc)) ? 0 : x.wRoot;
        if (x.seed && w.variationRange > 1) {
            uint32_t h = x.seed * 2654435761u + x.pos * 40503u;
            for (int i = 0; i < kVoices; ++i) h = (h ^ c[i]) * 16777619u;
            h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
            t[9] = static_cast<int16_t>(h % static_cast<uint32_t>(w.variationRange));
        }
    }
    int tot = 0;
    for (int i = 0; i < kTermCount; ++i) tot += t[i];
    return static_cast<int16_t>(tot);
}

void initCtx(PosCtx& x, const Chord& chord, uint8_t low, uint8_t high, const ScoreWeights& w,
             ScoreProfile profile, uint32_t seed, uint8_t pos, uint8_t spacing = 0, uint8_t bassStyle = 0,
             bool endpoint = false, bool audibleExt = false) {
    if (audibleExt) chordRolesAudible(chord, x.roles); else chordRoles(chord, x.roles);
    x.reqMask = x.prefMask = 0;
    for (int i = 0; i < 12; ++i) {
        if (x.roles[i] == 3) x.reqMask = static_cast<uint16_t>(x.reqMask | (1u << i));
        if (x.roles[i] == 2) x.prefMask = static_cast<uint16_t>(x.prefMask | (1u << i));
    }
    x.rootPc = chord.rootPc;
    x.fifthPc = w.dblFifthIsPerfectFifth ? static_cast<uint8_t>((chord.rootPc + 7) % 12) : chordFifthPc(chord);
    x.low = low;
    x.high = high;
    x.quality = static_cast<uint8_t>(chord.quality);
    x.musical = profile == ScoreProfile::Musical;
    x.seed = seed;
    x.pos = pos;
    x.bassPc = x.musical ? chord.bassPc : kNoBass;
    x.spacing = spacing;
    x.bassStyle = bassStyle;
    x.endpoint = endpoint;
    x.stackStep = qualityStackStep(chord.quality);
    x.stackGaps = 0;
    if (x.stackStep) {
        int pcs = 0;
        for (int i = 0; i < 12; ++i) if (x.roles[i] >= 2) ++pcs;
        x.stackGaps = static_cast<uint8_t>(pcs - 1 > 3 ? 3 : (pcs - 1 < 0 ? 0 : pcs - 1));
    }
    // Rootless voicings (3-5-7-9 style) are justified on coloured seventh chords; elsewhere the root is wanted.
    const bool seventh = chord.quality == Quality::Maj7 || chord.quality == Quality::Dom7 ||
                         chord.quality == Quality::Min7 || chord.quality == Quality::HalfDim7;
    // (a planned slash chord keeps its root: only a free bass is allowed a rootless colour voicing)
    x.wRoot = (chord.ext && seventh && chord.bassPc == kNoBass) ? w.wRootExt : w.wRoot;
}

struct Trans { int move, common, convex; };

// Musical-profile tendency-tone resolution: a dominant seventh whose root falls a fifth resolves its
// seventh down by step and its third up by step, in the same row.
inline int resolutionBonus(const uint8_t* a, const uint8_t* b, const Chord& ca, const Chord& cb) {
    if (ca.quality != Quality::Dom7 || cb.rootPc != static_cast<uint8_t>((ca.rootPc + 5) % 12)) return 0;
    const int seventh = (ca.rootPc + 10) % 12, third = (ca.rootPc + 4) % 12;
    int bonus = 0;
    for (int i = 0; i < kVoices; ++i) {
        const int d = static_cast<int>(b[i]) - static_cast<int>(a[i]);
        if (a[i] % 12 == seventh && (d == -1 || d == -2)) bonus -= 2;
        if (a[i] % 12 == third && d == 1) bonus -= 2;
    }
    return bonus;
}

// Bass-line shape between two consecutive positions (Musical profile). Its own logic, separate from the upper
// voices: stepwise motion is rewarded (a line), repeats and fourth/fifth root motion are neutral (continuity,
// root movement), and awkward leaps (tritone, sixths, sevenths) cost a little. Leaps beyond a fifth are also
// charged by the per-row leap penalty.
inline int bassMotion(int a0, int b0, const ScoreWeights& w, bool linear) {
    const int d = absi(a0 - b0);
    switch (d % 12 + (d >= 12 ? 12 : 0)) {
        case 1: case 2: return -(linear ? w.wStepBass + 1 : w.wStepBass);
        case 6: return w.wBassTritone;
        case 8: case 9: return w.wBassSixth;
        case 10: case 11: return w.wBassSeventh2;
        default: return 0;
    }
}

struct TransCtx { bool musical; bool linear; bool planeAll; const ScoreWeights* w; bool guide; };

inline Trans transRaw(const uint8_t* a, const uint8_t* b, const FreedomProfile& f, const TransCtx& tc,
                      const Chord& ca, const Chord& cb) {
    int l1 = 0, sq = 0, stay = 0;
    int leap = 0;
    static const uint8_t kLeapFree[kVoices] = {7, 4, 4, 3};   // bass may leap further; top voice sings
    for (int i = 0; i < kVoices; ++i) {
        int d = absi(static_cast<int>(a[i]) - static_cast<int>(b[i]));
        l1 += d;
        if (d == 0) ++stay;
        sq += d * d;
        if (d > kLeapFree[i]) leap += (d - kLeapFree[i]) * (d - kLeapFree[i]);
    }
    Trans t;
    t.move = l1;
    if (!tc.musical) {
        t.common = -f.commonTone * stay;
        t.convex = f.convexW ? (f.convexW * sq) / 4 : 0;
        return t;
    }
    // Rows that stay put are good in moderation (a held common tone), static in quantity.
    static const int8_t kStay[5] = {0, -2, 3, 8, 20};
    int st = kStay[stay];
    if (st > 0) st = (st * f.staticMul) / 2;
    t.common = st + resolutionBonus(a, b, ca, cb) + bassMotion(a[0], b[0], *tc.w, tc.linear);
    // Parallel shape (planing): the whole chord slides by one interval to a new root of the same quality.
    if (ca.quality == cb.quality && ca.rootPc != cb.rootPc && (tc.planeAll || qualityPlanes(ca.quality))) {
        const int d0 = static_cast<int>(b[0]) - static_cast<int>(a[0]);
        if (d0 != 0 && static_cast<int>(b[1]) - a[1] == d0 && static_cast<int>(b[2]) - a[2] == d0 && static_cast<int>(b[3]) - a[3] == d0)
            t.common -= tc.w->wPlane;
    }
    // Guide-tone line: a 3rd or 7th moving by step into the 7th or 3rd of the next chord (influence profiles only).
    if (tc.guide) {
        uint8_t t3a, t7a, t3b, t7b;
        guideTones(ca, t3a, t7a);
        guideTones(cb, t3b, t7b);
        for (int i = 0; i < kVoices; ++i) {
            const int d = absi(static_cast<int>(b[i]) - static_cast<int>(a[i]));
            if (d < 1 || d > 2) continue;
            const uint8_t pa = a[i] % 12, pb = b[i] % 12;
            if ((pa == t7a && pb == t3b) || (pa == t3a && pb == t7b)) t.common -= tc.w->wGuide;
        }
    }
    t.convex = leap;
    return t;
}

inline int transScalar(const Trans& t, const FreedomProfile& f) {
    return f.moveMul * (t.move + t.common + t.convex);
}

void clearResult(Result& out) {
    for (uint8_t p = 0; p < kMaxPositions; ++p) out.voicing[p] = VoicedPosition();
    out.diag.objective = 0;
}

Status fail(Result& out, Status s, uint8_t pos) {
    clearResult(out);
    out.status = s;
    out.diag.failedPosition = pos;
    return s;
}

} // namespace

Persona personaFor(const VoicingParams& vp) {
    Persona p{Spacing::Balanced, BassStyle::Root};
    if (vp.profile != ScoreProfile::Musical) return p;
    if (vp.voicingSeed && vp.influence != InfluenceNone) {
        // Influence profile: its own persona mix and bass style (data in harmonyInfluence.cpp).
        const InfluenceProfile& ip = influenceProfile(vp.influence);
        const uint32_t h = mixHash(vp.voicingSeed ^ 0x5bd1e995u);
        const uint32_t r = (h >> 8) % 100, q = (h >> 20) % 100;
        uint32_t acc = 0;
        p.spacing = Spacing::Balanced;
        for (uint8_t k = 0; k < 7; ++k) { acc += ip.persona[k]; if (r < acc) { p.spacing = static_cast<Spacing>(k); break; } }
        p.bass = q < ip.linearBassPct ? BassStyle::Linear : BassStyle::Root;
    } else if (vp.voicingSeed) {
        const uint32_t h = mixHash(vp.voicingSeed ^ 0x5bd1e995u);
        const uint32_t r = (h >> 8) % 100, q = (h >> 20) % 100;
        // Balanced 35 / Close 20 / Open 20 / Split 20 / Cluster 5; Linear bass 30 %.
        if (vp.extendedPersonas) {
            // Balanced 25 / Close 12 / Open 14 / Split 12 / Cluster 5 / Drop 2 16 / Drop 3 16
            const uint32_t r2 = (h >> 8) % 100;
            p.spacing = r2 < 25 ? Spacing::Balanced : r2 < 37 ? Spacing::Close : r2 < 51 ? Spacing::Open : r2 < 63 ? Spacing::Split
                      : r2 < 68 ? Spacing::Cluster : r2 < 84 ? Spacing::Drop2 : Spacing::Drop3;
        } else
        p.spacing = r < 35 ? Spacing::Balanced : r < 55 ? Spacing::Close : r < 75 ? Spacing::Open : r < 95 ? Spacing::Split : Spacing::Cluster;
        p.bass = q < 30 ? BassStyle::Linear : BassStyle::Root;
    }
    if (vp.spacing != kAuto && vp.spacing < static_cast<uint8_t>(Spacing::kCount)) p.spacing = static_cast<Spacing>(vp.spacing);
    if (vp.bassStyle != kAuto && vp.bassStyle < static_cast<uint8_t>(BassStyle::kCount)) p.bass = static_cast<BassStyle>(vp.bassStyle);
    return p;
}

FreedomProfile freedomProfile(uint8_t freedom) {
    // PROVISIONAL mapping of the user-facing "voice-leading freedom" control (Classic profile).
    switch (freedom) {
        case 0: return {1, 4, 2, 1, 2};   // tight
        case 1: return {1, 2, 2, 0, 2};
        case 2: return {1, 1, 0, 0, 2};   // default (matches prototype "L1")
        case 3: return {2, 1, 0, 0, 2};
        default: return {4, 1, 0, 0, 2};  // free
    }
}

FreedomProfile freedomProfileMusical(uint8_t freedom) {
    // Musical profile. ownMul : moveMul balances voicing quality against movement; staticMul/2 scales the
    // static-row penalty: tight voice leading tolerates held rows, free voice leading discourages them.
    switch (freedom) {
        case 0: return {1, 3, 0, 0, 1};
        case 1: return {1, 2, 0, 0, 1};
        case 2: return {1, 1, 0, 0, 2};   // default
        case 3: return {1, 1, 0, 0, 3};
        default: return {2, 1, 0, 0, 4};
    }
}

int16_t ownCostTerms(const uint8_t cand[kVoices], const Chord& chord, uint8_t low, uint8_t high,
                     const ScoreWeights& w, int16_t terms[kTermCount], ScoreProfile profile,
                     uint32_t voicingSeed, uint8_t position, uint8_t spacing, uint8_t bassStyle, bool endpoint) {
    PosCtx x;
    initCtx(x, chord, low, high, w, profile, voicingSeed, position, spacing, bassStyle, endpoint);
    return ownTermsCtx(cand, x, w, terms);
}

namespace {

constexpr int32_t kInf = 1 << 28;
constexpr uint8_t kSeamStarts = 6;

struct DpState {
    Workspace& ws;
    const Progression& prog;
    const uint8_t* order;
    uint8_t nLayers;
    const FreedomProfile& fp;
    const TransCtx& tc;
    uint32_t limit;
    uint32_t& work;
};

// One forward pass over the retained layers. start < 0: free first layer. start >= 0: first layer restricted to
// that candidate. seam: add the last -> first transition (requires start >= 0). Returns false on WorkLimit.
bool runPass(DpState& d, int start, bool seam, uint16_t* sel, int32_t& objective) {
    Workspace& ws = d.ws;
    for (uint16_t j = 0; j < ws.count[0]; ++j)
        ws.dpPrev[j] = (start < 0 || j == start) ? d.fp.ownMul * ws.cand[0][j].own : kInf;
    for (uint8_t l = 1; l < d.nLayers; ++l) {
        const Chord& ca = d.prog.chords[d.order[l - 1]];
        const Chord& cb = d.prog.chords[d.order[l]];
        for (uint16_t j = 0; j < ws.count[l]; ++j) {
            d.work += (start >= 0 && l == 1) ? 1u : ws.count[l - 1];
            if (d.work > d.limit) return false;
            int32_t best = kInf * 2;
            uint16_t bi = 0;
            for (uint16_t i = 0; i < ws.count[l - 1]; ++i) {
                if (ws.dpPrev[i] >= kInf) continue;
                Trans t = transRaw(ws.cand[l - 1][i].n, ws.cand[l][j].n, d.fp, d.tc, ca, cb);
                int32_t v = ws.dpPrev[i] + transScalar(t, d.fp);
                if (v < best) { best = v; bi = i; }
            }
            ws.dpCur[j] = best >= kInf ? kInf : best + d.fp.ownMul * ws.cand[l][j].own;
            ws.pred[l][j] = bi;
        }
        for (uint16_t j = 0; j < ws.count[l]; ++j) ws.dpPrev[j] = ws.dpCur[j];
    }
    const uint8_t last = static_cast<uint8_t>(d.nLayers - 1);
    int32_t bestV = kInf * 2;
    uint16_t bj = 0;
    for (uint16_t j = 0; j < ws.count[last]; ++j) {
        int32_t v = ws.dpPrev[j];
        if (v >= kInf) continue;
        if (seam) {
            Trans t = transRaw(ws.cand[last][j].n, ws.cand[0][start].n, d.fp, d.tc,
                               d.prog.chords[d.order[last]], d.prog.chords[d.order[0]]);
            v += transScalar(t, d.fp);
        }
        if (v < bestV) { bestV = v; bj = j; }
    }
    objective = bestV;
    sel[last] = bj;
    for (int l = last; l > 0; --l) sel[l - 1] = ws.pred[l][sel[l]];
    return true;
}

} // namespace

Status voiceProgression(const Progression& prog, const VoicingParams& vp, Workspace& ws, Result& out) {
    out.progression = prog;
    out.diag = Diagnostics();
    clearResult(out);
    out.status = Status::InvalidParam;

    // ---- validation
    if (!validateKey(prog.key)) return fail(out, Status::InvalidKey, 0xFF);
    if (prog.usedMask >> kMaxPositions) return fail(out, Status::InvalidLength, 0xFF);
    uint8_t order[kMaxPositions];
    uint8_t nLayers = 0;
    for (uint8_t p = 0; p < kMaxPositions; ++p)
        if (prog.usedMask & (1u << p)) order[nLayers++] = p;
    if (nLayers == 0) return fail(out, Status::InvalidLength, 0xFF);
    if (vp.low >= vp.high || vp.high > 127 || vp.voiceLeadingFreedom > 4 || vp.retainPerBucket < 1 ||
        vp.retainPerBucket > 4 || (vp.pinMask >> kMaxPositions) != 0)
        return fail(out, Status::InvalidParam, 0xFF);
    for (uint8_t l = 0; l < nLayers; ++l)
        if (!validateChord(prog.chords[order[l]])) return fail(out, Status::InvalidChord, order[l]);

    const uint32_t limit = vp.maxWork ? vp.maxWork : kDefaultMaxWork;
    const bool musical = vp.profile == ScoreProfile::Musical;
    const FreedomProfile fp = musical ? freedomProfileMusical(vp.voiceLeadingFreedom) : freedomProfile(vp.voiceLeadingFreedom);
    const InfluenceProfile& ip = influenceProfile(vp.influence);
    ScoreWeights wInfl = vp.weights;                     // influence profiles adjust a private copy of the weights
    if (vp.influence != InfluenceNone) {
        if (ip.wGuide) wInfl.wGuide = ip.wGuide;
        if (ip.wPlane) wInfl.wPlane = ip.wPlane;
        if (ip.wRootExt) wInfl.wRootExt = ip.wRootExt;
    }
    const ScoreWeights& w = wInfl;
    const bool audibleExt = vp.influence != InfluenceNone && ip.audibleExt;
    const Persona persona = personaFor(vp);
    const uint8_t spacingIdx = static_cast<uint8_t>(persona.spacing);
    const uint8_t bassIdx = static_cast<uint8_t>(persona.bass);
    out.diag.spacing = spacingIdx;
    out.diag.bassStyle = bassIdx;
    const TransCtx tc{musical, bassIdx != 0, vp.extendedPersonas || (vp.influence != InfluenceNone && ip.planeAll), &w, musical && w.wGuide != 0};
    uint32_t work = 0;
    uint32_t enumWork = 0;

    // pitches allowed per position are computed on the fly
    uint8_t pitch[128];
    uint16_t bits[128];

    // ---- candidate generation + hard constraints + retention, per position
    for (uint8_t l = 0; l < nLayers; ++l) {
        const uint8_t pos = order[l];
        const Chord& chord = prog.chords[pos];
        PosCtx x;
        initCtx(x, chord, vp.low, vp.high, w, vp.profile, vp.voicingSeed, pos, spacingIdx, bassIdx,
                l == 0 || l + 1 == nLayers, audibleExt && musical && !((vp.pinMask >> pos) & 1u));   // a pinned voicing keeps the rules it was made under

        if ((vp.pinMask >> pos) & 1u) {
            // Exact voicing lock: this layer holds exactly one candidate, the pinned notes. It must pass the same hard
            // rules as a searched candidate.
            const uint8_t* pn = vp.pinNotes[pos];
            uint16_t have = 0;
            bool ok = true;
            for (int v = 0; v < kVoices && ok; ++v) {
                if (pn[v] < vp.low || pn[v] > vp.high || !x.roles[pn[v] % 12] || (v > 0 && pn[v] <= pn[v - 1])) ok = false;
                else have = static_cast<uint16_t>(have | (1u << (pn[v] % 12)));
            }
            if (!ok || (x.reqMask & ~have) || (x.bassPc != kNoBass && pn[0] % 12 != x.bassPc))
                return fail(out, Status::ImpossiblePosition, pos);
            Workspace::Cand c;
            for (int v = 0; v < kVoices; ++v) c.n[v] = pn[v];
            int16_t t[kTermCount];
            c.own = ownTermsCtx(c.n, x, w, t);
            ws.cand[l][0] = c;
            ws.count[l] = 1;
            out.voicing[pos].validCandidates = 1;
            out.voicing[pos].retained = 1;
            ++out.diag.validTotal;
            ++out.diag.retainedTotal;
            if (out.diag.maxRetained < 1) out.diag.maxRetained = 1;
            enumWork = work;
            continue;
        }

        int n = 0;
        uint16_t seen = 0;
        for (int p = vp.low; p <= vp.high; ++p) {
            if (!x.roles[p % 12]) continue;
            pitch[n] = static_cast<uint8_t>(p);
            bits[n] = (x.roles[p % 12] == 3) ? static_cast<uint16_t>(1u << (p % 12)) : 0;
            seen = static_cast<uint16_t>(seen | (1u << (p % 12)));
            ++n;
        }
        // static conflicts
        if (x.reqMask & ~seen) return fail(out, Status::ImpossiblePosition, pos);  // required unplaceable
        if (n < kVoices) return fail(out, Status::ImpossiblePosition, pos);        // too few pitches
        if (x.bassPc != kNoBass && !(seen & (1u << x.bassPc))) return fail(out, Status::ImpossiblePosition, pos);

        for (int i = 0; i < 144; ++i) ws.bucketCount[i] = 0;
        const uint8_t m = vp.retainPerBucket;
        uint32_t valid = 0;
        const uint16_t req = x.reqMask;

        for (int i = 0; i < n; ++i) {
            if (++work > limit) goto work_limit;
            if (x.bassPc != kNoBass && pitch[i] % 12 != x.bassPc) continue;     // slash chord: bass is fixed
            { const uint16_t ci = bits[i];
              if (pop12(req & ~ci) > 3) continue;
              for (int j = i + 1; j < n; ++j) {
                  if (++work > limit) goto work_limit;
                  const uint16_t cj = ci | bits[j];
                  if (pop12(req & ~cj) > 2) continue;
                  for (int k = j + 1; k < n; ++k) {
                      if (++work > limit) goto work_limit;
                      const uint16_t ck = cj | bits[k];
                      if (pop12(req & ~ck) > 1) continue;
                      for (int q = k + 1; q < n; ++q) {
                          if (++work > limit) goto work_limit;
                          if (req & ~(ck | bits[q])) continue;
                          Workspace::Cand c;
                          c.n[0] = pitch[i]; c.n[1] = pitch[j]; c.n[2] = pitch[k]; c.n[3] = pitch[q];
                          int16_t t[kTermCount];
                          c.own = ownTermsCtx(c.n, x, w, t);
                          ++valid;
                          const int key = (c.n[0] % 12) * 12 + (c.n[3] % 12);
                          Workspace::Cand* bk = ws.bucket[key];
                          uint8_t& cnt = ws.bucketCount[key];
                          if (cnt < m) {
                              int at = cnt++;
                              while (at > 0 && candLess(c, bk[at - 1])) { bk[at] = bk[at - 1]; --at; }
                              bk[at] = c;
                          } else if (candLess(c, bk[m - 1])) {
                              int at = m - 1;
                              while (at > 0 && candLess(c, bk[at - 1])) { bk[at] = bk[at - 1]; --at; }
                              bk[at] = c;
                          }
                      }
                  }
              }
            }
        }
        enumWork = work;
        if (valid == 0) return fail(out, Status::ImpossiblePosition, pos);

        // collect retained candidates, canonical lexicographic order (determinism)
        uint16_t cntAll = 0;
        for (int key = 0; key < 144; ++key)
            for (int i = 0; i < ws.bucketCount[key]; ++i) {
                if (cntAll >= Workspace::kMaxRetain) break;
                ws.cand[l][cntAll++] = ws.bucket[key][i];
            }
        for (int i = 1; i < cntAll; ++i) {
            Workspace::Cand v = ws.cand[l][i];
            int at = i;
            while (at > 0 && notesLess(v, ws.cand[l][at - 1])) { ws.cand[l][at] = ws.cand[l][at - 1]; --at; }
            ws.cand[l][at] = v;
        }
        ws.count[l] = cntAll;
        out.voicing[pos].validCandidates = valid;
        out.voicing[pos].retained = cntAll;
        out.diag.validTotal += valid;
        out.diag.retainedTotal += cntAll;
        if (cntAll > out.diag.maxRetained) out.diag.maxRetained = cntAll;
    }

    // ---- selection
    {
        uint16_t sel[kMaxPositions];
        int32_t objective = 0;
        bool seamUsed = false;
        if (!vp.optimizeProgression) {
            for (uint8_t l = 0; l < nLayers; ++l) {
                uint16_t best = 0;
                for (uint16_t j = 1; j < ws.count[l]; ++j)
                    if (ws.cand[l][j].own < ws.cand[l][best].own) best = j;
                sel[l] = best;
            }
        } else {
            DpState ds{ws, prog, order, nLayers, fp, tc, limit, work};
            // Pass 0: the plain linear optimum.
            if (!runPass(ds, -1, false, sel, objective)) goto work_limit;
            out.diag.linearWork = work;
            // Loop-aware passes: the progression repeats, so the last -> first transition matters. The exact
            // cyclic optimum is approximated by fixing the first position to a few promising candidates (the
            // linear optimum's own start plus the lowest-own-cost ones) and charging the seam. The number of
            // passes shrinks to what the work budget allows; with no budget left the linear result stands.
            if (musical && vp.loop && nLayers >= 2) {
                uint32_t passCost = 0;
                for (uint8_t l = 1; l < nLayers; ++l) passCost += static_cast<uint32_t>(ws.count[l]) * ws.count[l - 1];
                uint16_t starts[kSeamStarts];
                uint8_t ns = 0;
                starts[ns++] = sel[0];
                // lowest-own candidates of layer 0 (stable by index), skipping the one already taken
                bool taken[Workspace::kMaxRetain] = {};
                taken[sel[0]] = true;
                while (ns < kSeamStarts) {
                    int bi = -1;
                    for (uint16_t j = 0; j < ws.count[0]; ++j)
                        if (!taken[j] && (bi < 0 || ws.cand[0][j].own < ws.cand[0][bi].own)) bi = j;
                    if (bi < 0) break;
                    taken[bi] = true;
                    starts[ns++] = static_cast<uint16_t>(bi);
                }
                int32_t bestObj = 0;
                uint16_t bestSel[kMaxPositions];
                bool have = false;
                for (uint8_t si = 0; si < ns; ++si) {
                    // each restricted pass costs at most passCost (usually far less); stop when the budget is short
                    if (work + passCost > limit && have) break;
                    if (work + passCost > limit) break;
                    uint16_t s2[kMaxPositions];
                    int32_t obj2;
                    if (!runPass(ds, starts[si], true, s2, obj2)) goto work_limit;
                    if (obj2 < kInf && (!have || obj2 < bestObj)) {
                        bestObj = obj2; have = true;
                        for (uint8_t l = 0; l < nLayers; ++l) bestSel[l] = s2[l];
                    }
                    ++out.diag.seamPasses;
                }
                if (have) {
                    objective = bestObj;
                    for (uint8_t l = 0; l < nLayers; ++l) sel[l] = bestSel[l];
                    seamUsed = true;
                }
            }
        }
        out.diag.dpWork = work - enumWork;

        // ---- write output + diagnostics for the chosen path
        int32_t recomputed = 0;
        for (uint8_t l = 0; l < nLayers; ++l) {
            const uint8_t pos = order[l];
            VoicedPosition& vpn = out.voicing[pos];
            const Workspace::Cand& c = ws.cand[l][sel[l]];
            for (int v = 0; v < kVoices; ++v) vpn.notes[v] = c.n[v];
            vpn.ownCost = ownCostTerms(c.n, prog.chords[pos], vp.low, vp.high, w, vpn.terms, vp.profile, vp.voicingSeed,
                                       pos, spacingIdx, bassIdx, l == 0 || l + 1 == nLayers);
            recomputed += fp.ownMul * vpn.ownCost;
            if (l > 0) {
                Trans t = transRaw(ws.cand[l - 1][sel[l - 1]].n, c.n, fp, tc, prog.chords[order[l - 1]], prog.chords[pos]);
                vpn.transMove = static_cast<int16_t>(t.move);
                vpn.transCommon = static_cast<int16_t>(t.common);
                vpn.transConvex = static_cast<int16_t>(t.convex);
                recomputed += transScalar(t, fp);
            }
        }
        if (musical && nLayers >= 2) {
            // Seam diagnostics (reported whether or not the optimizer used it).
            Trans t = transRaw(ws.cand[nLayers - 1][sel[nLayers - 1]].n, ws.cand[0][sel[0]].n, fp, tc,
                               prog.chords[order[nLayers - 1]], prog.chords[order[0]]);
            out.diag.seamMove = static_cast<int16_t>(t.move);
            out.diag.seamCost = static_cast<int16_t>(transScalar(t, fp));
            if (seamUsed) recomputed += transScalar(t, fp);
        }
        out.diag.objective = (vp.optimizeProgression && !seamUsed) ? objective : (seamUsed ? objective : recomputed);
    }
    out.diag.workUsed = work;
    out.diag.enumWork = enumWork;
    out.diag.failedPosition = 0xFF;
    out.status = Status::Ok;
    return Status::Ok;

work_limit:
    fail(out, Status::WorkLimit, 0xFF);
    out.diag.workUsed = work;
    return Status::WorkLimit;
}

} // namespace harmonyEngine
