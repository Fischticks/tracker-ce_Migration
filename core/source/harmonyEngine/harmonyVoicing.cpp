#include "harmonyVoicing.h"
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

struct PosCtx {
    uint8_t roles[12];
    uint16_t reqMask, prefMask;
    uint8_t rootPc, fifthPc;
    uint8_t low, high;
    uint8_t quality;       // Quality enum value
    bool musical;
    uint32_t seed;         // 0 = no variation
    uint8_t pos;
};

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

int16_t ownTermsCtx(const uint8_t c[kVoices], const PosCtx& x, const ScoreWeights& w, int16_t t[kTermCount]) {
    int a = c[0], b = c[1], cc = c[2], d = c[3];
    int g[3] = {b - a, cc - b, d - cc};
    int span = (d - a) - w.spanFree;
    t[0] = static_cast<int16_t>((span > 0 ? span : 0) * w.wSpan);
    int gs = 0, clash = 0, mud = 0;
    for (int i = 0; i < 3; ++i) {
        int e = g[i] - w.gapFree;
        if (e > 0) gs += e;
        if (g[i] == 1) ++clash;
        if (c[i] < w.mudBelow && g[i] < w.mudGap) ++mud;
    }
    t[1] = static_cast<int16_t>(gs * w.wGap);
    t[2] = static_cast<int16_t>(clash * w.wClash * (x.musical ? 3 : 1));   // minor seconds sound harsh in pad chords
    t[3] = static_cast<int16_t>(mud * w.wMud);
    int sum = a + b + cc + d;
    t[4] = static_cast<int16_t>((absi(sum - 2 * (x.low + x.high)) / 4) * w.wReg);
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
        // Lowest note: the root is the conventional bass; inversions cost a little, a seventh or
        // colour tone in the bass costs more.
        const int rel = (a - x.rootPc + 120) % 12;
        int bass;
        if (rel == 0) bass = 0;
        else if (x.roles[a % 12] == 0) bass = w.wBassOther;
        else if (rel == 3 || rel == 4) bass = w.wBassThird;
        else if (a % 12 == x.fifthPc) bass = w.wBassFifth;
        else if (rel == 9 || rel == 10 || rel == 11) bass = w.wBassSeventh;
        else bass = w.wBassOther;
        t[7] = static_cast<int16_t>(bass);
        t[8] = (present & (1u << x.rootPc)) ? 0 : w.wRoot;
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
             ScoreProfile profile, uint32_t seed, uint8_t pos) {
    chordRoles(chord, x.roles);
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

inline Trans transRaw(const uint8_t* a, const uint8_t* b, const FreedomProfile& f, bool musical,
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
    if (!musical) {
        t.common = -f.commonTone * stay;
        t.convex = f.convexW ? (f.convexW * sq) / 4 : 0;
        return t;
    }
    // Rows that stay put are good in moderation (a held common tone), static in quantity.
    static const int8_t kStay[5] = {0, -2, 3, 8, 20};
    int st = kStay[stay];
    if (st > 0) st = (st * f.staticMul) / 2;
    t.common = st + resolutionBonus(a, b, ca, cb);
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
                     uint32_t voicingSeed, uint8_t position) {
    PosCtx x;
    initCtx(x, chord, low, high, w, profile, voicingSeed, position);
    return ownTermsCtx(cand, x, w, terms);
}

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
        vp.retainPerBucket > 4)
        return fail(out, Status::InvalidParam, 0xFF);
    for (uint8_t l = 0; l < nLayers; ++l)
        if (!validateChord(prog.chords[order[l]])) return fail(out, Status::InvalidChord, order[l]);

    const uint32_t limit = vp.maxWork ? vp.maxWork : kDefaultMaxWork;
    const bool musical = vp.profile == ScoreProfile::Musical;
    const FreedomProfile fp = musical ? freedomProfileMusical(vp.voiceLeadingFreedom) : freedomProfile(vp.voiceLeadingFreedom);
    const ScoreWeights& w = vp.weights;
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
        initCtx(x, chord, vp.low, vp.high, w, vp.profile, vp.voicingSeed, pos);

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

        for (int i = 0; i < 144; ++i) ws.bucketCount[i] = 0;
        const uint8_t m = vp.retainPerBucket;
        uint32_t valid = 0;
        const uint16_t req = x.reqMask;

        for (int i = 0; i < n; ++i) {
            if (++work > limit) goto work_limit;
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
        if (!vp.optimizeProgression) {
            for (uint8_t l = 0; l < nLayers; ++l) {
                uint16_t best = 0;
                for (uint16_t j = 1; j < ws.count[l]; ++j)
                    if (ws.cand[l][j].own < ws.cand[l][best].own) best = j;
                sel[l] = best;
            }
        } else {
            for (uint16_t j = 0; j < ws.count[0]; ++j) ws.dpPrev[j] = fp.ownMul * ws.cand[0][j].own;
            for (uint8_t l = 1; l < nLayers; ++l) {
                for (uint16_t j = 0; j < ws.count[l]; ++j) {
                    work += ws.count[l - 1];
                    if (work > limit) goto work_limit;
                    int32_t best = 0;
                    uint16_t bi = 0;
                    for (uint16_t i = 0; i < ws.count[l - 1]; ++i) {
                        Trans t = transRaw(ws.cand[l - 1][i].n, ws.cand[l][j].n, fp, musical, prog.chords[order[l - 1]], prog.chords[order[l]]);
                        int32_t v = ws.dpPrev[i] + transScalar(t, fp);
                        if (i == 0 || v < best) { best = v; bi = i; }
                    }
                    ws.dpCur[j] = best + fp.ownMul * ws.cand[l][j].own;
                    ws.pred[l][j] = bi;
                }
                for (uint16_t j = 0; j < ws.count[l]; ++j) ws.dpPrev[j] = ws.dpCur[j];
            }
            uint8_t last = static_cast<uint8_t>(nLayers - 1);
            uint16_t bj = 0;
            for (uint16_t j = 1; j < ws.count[last]; ++j)
                if (ws.dpPrev[j] < ws.dpPrev[bj]) bj = j;
            objective = ws.dpPrev[bj];
            sel[last] = bj;
            for (int l = last; l > 0; --l) sel[l - 1] = ws.pred[l][sel[l]];
        }
        out.diag.dpWork = work - enumWork;

        // ---- write output + diagnostics for the chosen path
        int32_t recomputed = 0;
        for (uint8_t l = 0; l < nLayers; ++l) {
            const uint8_t pos = order[l];
            VoicedPosition& vpn = out.voicing[pos];
            const Workspace::Cand& c = ws.cand[l][sel[l]];
            for (int v = 0; v < kVoices; ++v) vpn.notes[v] = c.n[v];
            vpn.ownCost = ownCostTerms(c.n, prog.chords[pos], vp.low, vp.high, w, vpn.terms, vp.profile, vp.voicingSeed, pos);
            recomputed += fp.ownMul * vpn.ownCost;
            if (l > 0) {
                Trans t = transRaw(ws.cand[l - 1][sel[l - 1]].n, c.n, fp, musical, prog.chords[order[l - 1]], prog.chords[pos]);
                vpn.transMove = static_cast<int16_t>(t.move);
                vpn.transCommon = static_cast<int16_t>(t.common);
                vpn.transConvex = static_cast<int16_t>(t.convex);
                recomputed += transScalar(t, fp);
            }
        }
        out.diag.objective = vp.optimizeProgression ? objective : recomputed;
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
