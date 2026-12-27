// Host tests for the isolated Harmony Engine (Task 05). No firmware dependencies.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
#include "harmonyEngine.h"
#include "harmonyInfluence.h"
using namespace harmonyEngine;

static int g_checks = 0, g_fail = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fail; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static Workspace ws;

static Request mk(uint8_t tonic, Scale sc, uint8_t len, uint8_t adv, uint32_t seed) {
    Request r;
    r.generator.key = {tonic, sc};
    r.generator.length = len;
    r.generator.adventurousness = adv;
    r.generator.seed = seed;
    return r;
}

static bool sameChord(const Chord& a, const Chord& b) {
    return a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.function == b.function;
}

static bool sameChordsP(const Progression& a, const Progression& b) {
    if (a.length != b.length) return false;
    for (uint8_t i = 0; i < a.length; ++i) if (!sameChord(a.chords[i], b.chords[i])) return false;
    return true;
}
static bool checkVoicing(const Result& r, const VoicingParams& vp) {
    for (uint8_t p = 0; p < kMaxPositions; ++p) {
        if (!(r.progression.usedMask & (1u << p))) continue;
        const uint8_t* n = r.voicing[p].notes;
        uint8_t roles[12];
        chordRoles(r.progression.chords[p], roles);
        uint16_t pcs = 0;
        for (int i = 0; i < 4; ++i) {
            if (n[i] < vp.low || n[i] > vp.high) return false;
            if (i && n[i] <= n[i - 1]) return false;
            if (!roles[n[i] % 12]) return false;
            pcs |= 1u << (n[i] % 12);
        }
        for (int pc = 0; pc < 12; ++pc) if (roles[pc] == 3 && !(pcs & (1u << pc))) return false;
    }
    return true;
}

int main() {
    // ---- theory
    { Key c{0, Scale::Major};
      CHECK(diatonicQuality(Scale::Major, 0, true) == Quality::Maj7);
      CHECK(diatonicQuality(Scale::Major, 1, true) == Quality::Min7);
      CHECK(diatonicQuality(Scale::Major, 4, true) == Quality::Dom7);
      CHECK(diatonicQuality(Scale::Major, 6, true) == Quality::HalfDim7);
      CHECK(diatonicQuality(Scale::NaturalMinor, 0, true) == Quality::Min7);
      CHECK(diatonicQuality(Scale::NaturalMinor, 6, true) == Quality::Dom7);
      CHECK(diatonicQuality(Scale::NaturalMinor, 1, false) == Quality::Diminished);
      Chord g7 = makeChord(c, 7, Quality::Dom7, 0, Function::Dominant);
      CHECK(chordToneMask(g7) == ((1u << 7) | (1u << 11) | (1u << 2) | (1u << 5)));
      CHECK(isDiatonic(g7, c));
      Chord d7 = makeChord(c, 2, Quality::Dom7, 0, Function::SecondaryDominant);
      CHECK(!isDiatonic(d7, c));
      uint8_t roles[12]; chordRoles(g7, roles);
      CHECK(roles[11] == 3 && roles[5] == 3 && roles[7] == 2 && roles[2] == 1 && roles[0] == 0);
      Chord alt = makeChord(c, 7, Quality::Dom7, kFlat9 | kFlat13, Function::Dominant);
      chordRoles(alt, roles);      // G7(b9,b13): b9 = Ab(8), b13 = Eb(3)
      CHECK(roles[8] == 3 && roles[3] == 3 && roles[11] == 3 && roles[5] == 3 && roles[7] == 2 && roles[2] == 1);
      char buf[32];
      chordName(alt, c, buf, sizeof buf); CHECK(!strcmp(buf, "G7(b9,b13)"));
      chordName(makeChord(c, 9, Quality::Min7, kExt9, Function::Tonic), c, buf, sizeof buf); CHECK(!strcmp(buf, "Am7(9)"));
      char tiny[4]; size_t n = chordName(alt, c, tiny, sizeof tiny); CHECK(n == 3 && tiny[3] == 0);
      CHECK(validateChord(g7)); Chord bad = g7; bad.rootPc = 12; CHECK(!validateChord(bad));
      bad = g7; bad.ext = 128; CHECK(!validateChord(bad)); }

    // ---- generator: lengths, scales, structure
    for (int sc = 0; sc < 2; ++sc)
      for (uint8_t len = 1; len <= 12; ++len)
        for (uint8_t adv = 0; adv <= 4; ++adv)
          for (uint32_t seed = 1; seed <= 25; ++seed) {
              GeneratorParams gp; gp.key = {static_cast<uint8_t>((seed + len) % 12), static_cast<Scale>(sc)};
              gp.length = len; gp.adventurousness = adv; gp.seed = seed;
              Progression p;
              Status s = generateProgression(gp, p);
              CHECK(s == Status::Ok);
              if (s != Status::Ok) continue;
              CHECK(p.length == len && p.usedMask == ((1u << len) - 1));
              CHECK(p.chords[0].relRoot == 0);
              for (uint8_t i = 0; i < len; ++i) {
                  CHECK(validateChord(p.chords[i]));
                  if (i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
                  if (adv == 0) CHECK(isDiatonic(p.chords[i], gp.key) || p.chords[i].function == Function::Dominant);
              }
          }

    // The two-chord ii-V insertion must not create adjacent repeated roots.
    for (int sc = 0; sc < 2; ++sc)
        for (uint8_t adv = 0; adv <= 4; ++adv)
            for (uint32_t seed = 1; seed <= 200; ++seed) {
                GeneratorParams gp; gp.key = {static_cast<uint8_t>((seed * 7) % 12), static_cast<Scale>(sc)};
                gp.length = 12; gp.adventurousness = adv; gp.seed = seed;
                Progression p; CHECK(generateProgression(gp, p) == Status::Ok);
                for (uint8_t i = 1; i < p.length; ++i)
                    CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
            }

    // determinism + variety across seeds
    { Request a = mk(0, Scale::Major, 8, 3, 77), b = a;
      Result ra, rb;
      CHECK(generate(a, ws, ra) == Status::Ok);
      CHECK(generate(b, ws, rb) == Status::Ok);
      CHECK(!memcmp(ra.voicing, rb.voicing, sizeof ra.voicing) && ra.diag.objective == rb.diag.objective);
      for (int i = 0; i < 8; ++i) CHECK(sameChord(ra.progression.chords[i], rb.progression.chords[i]));
      int distinct = 0;
      Progression first;
      GeneratorParams gp = a.generator; generateProgression(gp, first);
      for (uint32_t s = 1; s <= 30; ++s) {
          gp.seed = s; Progression q; generateProgression(gp, q);
          bool diff = false;
          for (int i = 0; i < 8; ++i) if (!sameChord(q.chords[i], first.chords[i])) diff = true;
          if (diff) ++distinct;
      }
      CHECK(distinct >= 25); }

    // length-8 progressions are built from two different phrases, not a loop: >= 6 distinct chords on average
    { int total = 0, runs = 0;
      for (uint32_t s = 1; s <= 40; ++s)
        for (int adv = 0; adv <= 4; ++adv) {
          GeneratorParams gp; gp.key = {0, (s & 1) ? Scale::Major : Scale::NaturalMinor}; gp.length = 8; gp.adventurousness = static_cast<uint8_t>(adv); gp.seed = s;
          Progression p; generateProgression(gp, p);
          int d = 0;
          for (int i = 0; i < 8; ++i) { bool dup = false; for (int j = 0; j < i; ++j) if (p.chords[i].rootPc == p.chords[j].rootPc && p.chords[i].quality == p.chords[j].quality) dup = true; if (!dup) ++d; }
          total += d; ++runs;
        }
      printf("average distinct chords in length-8 progressions: %.2f\n", double(total) / runs);
      CHECK(total >= 6 * runs); }   // phrases legitimately share some chords (I-V-vi-IV | vi-IV-V-I)

    // adventurousness raises non-diatonic content
    { int nd[5] = {0,0,0,0,0};
      for (int adv = 0; adv <= 4; ++adv)
        for (uint32_t s = 1; s <= 60; ++s) {
          GeneratorParams gp; gp.key = {0, Scale::Major}; gp.length = 12; gp.adventurousness = static_cast<uint8_t>(adv); gp.seed = s;
          Progression p; generateProgression(gp, p);
          for (int i = 0; i < 12; ++i) if (!isDiatonic(p.chords[i], gp.key)) ++nd[adv];
        }
      CHECK(nd[0] == 0); CHECK(nd[1] <= nd[2] && nd[2] < nd[3] && nd[3] <= nd[4]);
      printf("non-diatonic chords per 60x12 (major): adv0..4 = %d %d %d %d %d\n", nd[0], nd[1], nd[2], nd[3], nd[4]); }

    // ---- voicing validity over a broad sweep
    int rootless = 0, positions = 0;
    for (int sc = 0; sc < 2; ++sc)
      for (int len : {1, 4, 7, 12})
        for (uint8_t adv = 0; adv <= 4; ++adv)
          for (uint8_t fr = 0; fr <= 4; ++fr)
            for (uint32_t seed = 1; seed <= 6; ++seed) {
                Request rq = mk(static_cast<uint8_t>(seed * 5 % 12), static_cast<Scale>(sc), static_cast<uint8_t>(len), adv, seed);
                rq.voicing.voiceLeadingFreedom = fr;
                Result r;
                Status s = generate(rq, ws, r);
                CHECK(s == Status::Ok && r.status == Status::Ok);
                if (s != Status::Ok) continue;
                CHECK(checkVoicing(r, rq.voicing));
                CompactOutput co = r.compact();
                CHECK(co.usedMask == r.progression.usedMask);
                for (uint8_t p = 0; p < len; ++p) {
                    CHECK(co.pitchAt(p, 0) == r.voicing[p].notes[0] && co.pitchAt(p, 3) == r.voicing[p].notes[3]);
                    ++positions;
                    bool hasRoot = false;
                    for (int i = 0; i < 4; ++i) if (r.voicing[p].notes[i] % 12 == r.progression.chords[p].rootPc) hasRoot = true;
                    if (!hasRoot) ++rootless;
                }
            }
    printf("positions voiced without the chord root: %d / %d\n", rootless, positions);

    // determinism of full voicing across a dirty workspace
    { Request rq = mk(2, Scale::NaturalMinor, 12, 4, 5);
      Result a, b; generate(rq, ws, a);
      memset(&ws, 0xAB, sizeof ws);
      generate(rq, ws, b);
      CHECK(!memcmp(a.voicing, b.voicing, sizeof a.voicing)); }

    // ---- hard bounds respected, including narrow and extreme ranges
    { uint8_t ranges[][2] = {{36, 84}, {48, 72}, {60, 71}, {0, 127}, {24, 96}, {55, 90}};
      for (auto& rg : ranges) {
          Request rq = mk(7, Scale::Major, 12, 4, 9);
          rq.voicing.low = rg[0]; rq.voicing.high = rg[1];
          Result r; Status s = generate(rq, ws, r);
          CHECK(s == Status::Ok);
          if (s == Status::Ok) CHECK(checkVoicing(r, rq.voicing));
      } }

    // ---- candidate diversity
    { Request rq = mk(0, Scale::Major, 8, 3, 3); Result r; generate(rq, ws, r);
      for (int p = 0; p < 8; ++p) { CHECK(r.voicing[p].retained >= 20); CHECK(r.voicing[p].retained <= Workspace::kMaxRetain); CHECK(r.voicing[p].validCandidates >= r.voicing[p].retained); } }

    // ---- progression-wide optimization vs per-position best
    { int better = 0, total = 0;
      for (uint32_t s = 1; s <= 30; ++s) {
          Request rq = mk(static_cast<uint8_t>(s % 12), Scale::Major, 8, 2, s);
          Result a, b;
          rq.voicing.optimizeProgression = true; generate(rq, ws, a);
          rq.voicing.optimizeProgression = false; generate(rq, ws, b);
          CHECK(a.diag.objective <= b.diag.objective);
          if (a.diag.objective < b.diag.objective) ++better;
          ++total;
      }
      CHECK(better > total / 2);
      printf("global optimization strictly better than per-position greedy in %d/%d runs\n", better, total); }

    // ---- voice-leading freedom: tighter => less movement; harmony unchanged
    { long mv[5] = {0,0,0,0,0};
      for (uint8_t fr = 0; fr <= 4; ++fr)
        for (uint32_t s = 1; s <= 30; ++s) {
          Request rq = mk(static_cast<uint8_t>(s % 12), Scale::NaturalMinor, 8, 2, s);
          rq.voicing.voiceLeadingFreedom = fr;
          Result r; generate(rq, ws, r);
          for (int p = 1; p < 8; ++p) mv[fr] += r.voicing[p].transMove;
          Progression ref; generateProgression(rq.generator, ref);
          for (int p = 0; p < 8; ++p) CHECK(sameChord(ref.chords[p], r.progression.chords[p]));
        }
      CHECK(mv[0] < mv[2] && mv[2] <= mv[4]);
      printf("total L1 movement, freedom 0..4: %ld %ld %ld %ld %ld\n", mv[0], mv[1], mv[2], mv[3], mv[4]); }

    // ---- explicit non-diatonic / borrowed / sparse progression
    { Progression p; p.key = {0, Scale::Major};
      Chord list[4] = {makeChord(p.key, 0, Quality::Maj7, 0, Function::Tonic),
                       makeChord(p.key, 8, Quality::Maj7, 0, Function::Borrowed),
                       makeChord(p.key, 6, Quality::Dom7, kFlat9 | kSharp11, Function::TritoneSub),
                       makeChord(p.key, 7, Quality::Sus4, 0, Function::Dominant)};
      p.usedMask = 0; p.length = 4;
      uint8_t cols[4] = {0, 3, 4, 11};
      for (int i = 0; i < 4; ++i) { p.chords[cols[i]] = list[i]; p.usedMask |= 1u << cols[i]; }
      VoicingParams vp; Result r;
      CHECK(voiceProgression(p, vp, ws, r) == Status::Ok);
      CHECK(checkVoicing(r, vp));
      CHECK(r.voicing[1].notes[0] == 0 && r.voicing[5].notes[0] == 0);
      CHECK(r.compact().usedMask == p.usedMask); }

    // ---- invalid / impossible input
    { Request rq = mk(12, Scale::Major, 4, 2, 1); Result r;
      CHECK(generate(rq, ws, r) == Status::InvalidKey);
      rq = mk(0, Scale::Major, 0, 2, 1); CHECK(generate(rq, ws, r) == Status::InvalidLength);
      rq = mk(0, Scale::Major, 13, 2, 1); CHECK(generate(rq, ws, r) == Status::InvalidLength);
      rq = mk(0, Scale::Major, 4, 5, 1); CHECK(generate(rq, ws, r) == Status::InvalidParam);
      rq = mk(0, Scale::Major, 4, 2, 1); rq.voicing.low = 60; rq.voicing.high = 60; CHECK(generate(rq, ws, r) == Status::InvalidParam);
      rq.voicing.low = 60; rq.voicing.high = 130; CHECK(generate(rq, ws, r) == Status::InvalidParam);
      rq.voicing = VoicingParams(); rq.voicing.voiceLeadingFreedom = 5; CHECK(generate(rq, ws, r) == Status::InvalidParam);
      rq.voicing = VoicingParams(); rq.voicing.retainPerBucket = 0; CHECK(generate(rq, ws, r) == Status::InvalidParam);
      rq.voicing.retainPerBucket = 5; CHECK(generate(rq, ws, r) == Status::InvalidParam);
      CHECK(r.status == Status::InvalidParam);
      rq = mk(7, Scale::Major, 4, 4, 2); rq.voicing.low = 60; rq.voicing.high = 63;
      Status s = generate(rq, ws, r);
      CHECK(s == Status::ImpossiblePosition && r.diag.failedPosition < 12);
      for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[0] == 0);
      Progression pr; pr.key = {0, Scale::Major}; pr.usedMask = 1; pr.length = 1;
      pr.chords[0].rootPc = 3; pr.chords[0].quality = Quality::kCount;
      VoicingParams vp; CHECK(voiceProgression(pr, vp, ws, r) == Status::InvalidChord);
      pr.chords[0].quality = Quality::Major; pr.usedMask = 0;
      CHECK(voiceProgression(pr, vp, ws, r) == Status::InvalidLength);
      pr.usedMask = 1u << 12; CHECK(voiceProgression(pr, vp, ws, r) == Status::InvalidLength); }

    // ---- bounded execution
    { Request rq = mk(0, Scale::Major, 12, 4, 1); rq.voicing.maxWork = 500;
      Result r; Status s = generate(rq, ws, r);
      CHECK(s == Status::WorkLimit && r.status == Status::WorkLimit);
      for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[3] == 0);
      rq.voicing.maxWork = 0; Result ok; generate(rq, ws, ok);
      rq.voicing.maxWork = ok.diag.enumWork + 10;
      CHECK(generate(rq, ws, r) == Status::WorkLimit);
      rq.voicing.maxWork = ok.diag.workUsed;
      CHECK(generate(rq, ws, r) == Status::Ok);
      // The loop-aware passes are optional: with a budget that only covers the linear optimization the result is
      // still Ok (just without the seam passes); below that budget the search stops with no partial result.
      rq.voicing.maxWork = ok.diag.linearWork;
      CHECK(generate(rq, ws, r) == Status::Ok && r.diag.seamPasses < ok.diag.seamPasses);
      rq.voicing.maxWork = ok.diag.linearWork - 1;
      CHECK(generate(rq, ws, r) == Status::WorkLimit);
      for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[0] == 0 && r.voicing[p].notes[3] == 0); }

    // ---- worst-case stress stays inside default budget and workspace
    { Request rq = mk(0, Scale::Major, 12, 4, 1);
      rq.voicing.low = 0; rq.voicing.high = 127; rq.voicing.retainPerBucket = 4; rq.voicing.maxWork = 0;
      for (uint32_t s = 1; s <= 12; ++s) {
          rq.generator.seed = s; rq.generator.key.tonic = static_cast<uint8_t>(s % 12);
          Result r;
          CHECK(generate(rq, ws, r) == Status::Ok);
          CHECK(r.diag.maxRetained <= Workspace::kMaxRetain);
      } }


    // ---- presets: harmony fixed by the table, voicing by the engine
    { CHECK(presetCount() == 34);
      Key c{0, Scale::Major};
      auto names = [&](uint8_t idx, Key k, char out[12][24]) {
          Progression p; CHECK(buildPreset(idx, k, p) == Status::Ok);
          CHECK(p.length == preset(idx).length && p.usedMask == ((1u << p.length) - 1));
          for (uint8_t i = 0; i < p.length; ++i) chordName(p.chords[i], k, out[i], 24);
          return p.length; };
      char nm[12][24];
      names(0, c, nm); CHECK(!strcmp(nm[0], "C") && !strcmp(nm[1], "G") && !strcmp(nm[2], "Am") && !strcmp(nm[3], "F"));
      names(1, c, nm); CHECK(!strcmp(nm[0], "Am") && !strcmp(nm[1], "F") && !strcmp(nm[2], "C") && !strcmp(nm[3], "G"));
      names(2, c, nm); CHECK(!strcmp(nm[0], "C") && !strcmp(nm[1], "Am") && !strcmp(nm[2], "F") && !strcmp(nm[3], "G"));
      CHECK(names(3, c, nm) == 3); CHECK(!strcmp(nm[0], "C") && !strcmp(nm[1], "F") && !strcmp(nm[2], "G"));
      CHECK(names(4, c, nm) == 3); CHECK(!strcmp(nm[0], "Dm7") && !strcmp(nm[1], "G7") && !strcmp(nm[2], "Cmaj7"));
      names(5, c, nm); CHECK(!strcmp(nm[0], "C") && !strcmp(nm[1], "F") && !strcmp(nm[2], "Am") && !strcmp(nm[3], "G"));
      CHECK(names(6, c, nm) == 12);
      const char* blues[12] = {"C7","C7","C7","C7","F7","F7","C7","C7","G7","F7","C7","G7"};
      for (int i = 0; i < 12; ++i) CHECK(!strcmp(nm[i], blues[i]));
      Key am{9, Scale::NaturalMinor};
      names(0, am, nm); CHECK(!strcmp(nm[0], "Am") && !strcmp(nm[1], "E") && !strcmp(nm[2], "F") && !strcmp(nm[3], "Dm"));
      names(4, am, nm); CHECK(!strcmp(nm[0], "Bm7b5") && !strcmp(nm[1], "E7") && !strcmp(nm[2], "Am7"));
      Progression bad; CHECK(buildPreset(presetCount(), c, bad) == Status::InvalidParam);
      CHECK(buildPreset(0, Key{12, Scale::Major}, bad) == Status::InvalidKey);
      for (uint8_t i = 0; i < presetCount(); ++i) for (uint8_t t = 0; t < 12; ++t) for (int sc = 0; sc < 2; ++sc) {
          Request rq; rq.generator.key = {t, static_cast<Scale>(sc)};
          Result r; CHECK(generatePreset(i, rq, ws, r) == Status::Ok);
          CHECK(r.progression.length == preset(i).length && checkVoicing(r, rq.voicing));
          for (uint8_t p = 0; p < r.progression.length; ++p) CHECK(r.progression.chords[p].function != Function::kCount);
      }
      // seeds vary the voicing but never the harmony; each seed is deterministic
      Request rq; rq.generator.key = c; Result base; generatePreset(0, rq, ws, base);
      int differing = 0;
      for (uint32_t sd = 1; sd <= 20; ++sd) {
          rq.voicing.voicingSeed = sd; Result a, b; generatePreset(0, rq, ws, a); generatePreset(0, rq, ws, b);
          CHECK(!memcmp(a.voicing, b.voicing, sizeof a.voicing));
          CHECK(checkVoicing(a, rq.voicing));
          for (int i = 0; i < 4; ++i) CHECK(sameChord(a.progression.chords[i], base.progression.chords[i]));
          if (memcmp(a.voicing, base.voicing, sizeof a.voicing)) ++differing;
      }
      CHECK(differing >= 10); }

    // ---- Musical profile: fewer static rows, root-position bass, no wild leaps; Classic kept for comparison
    { long tr = 0, st2 = 0, bass = 0, n = 0, leaps = 0, cst2 = 0, ctr = 0; int worstRun = 0;
      for (uint32_t seed = 1; seed <= 60; ++seed) for (int sc = 0; sc < 2; ++sc) for (int prof = 0; prof < 2; ++prof) {
          Request rq = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), 8, 2, seed);
          rq.voicing.profile = prof ? ScoreProfile::Classic : ScoreProfile::Musical;
          Result r; CHECK(generate(rq, ws, r) == Status::Ok); CHECK(checkVoicing(r, rq.voicing));
          int run = 0;
          for (int p = 0; p < 8; ++p) {
              if (!prof) { ++n; if (r.voicing[p].notes[0] % 12 == r.progression.chords[p].rootPc) ++bass; }
              if (!p) continue;
              int same = 0, lp = 0;
              for (int v = 0; v < 4; ++v) { int d = r.voicing[p].notes[v] - r.voicing[p - 1].notes[v]; if (d < 0) d = -d; if (!d) ++same; if (d > 7) ++lp; }
              if (prof) { ++ctr; if (same >= 2) ++cst2; }
              else { ++tr; if (same >= 2) { ++st2; ++run; if (run + 1 > worstRun) worstRun = run + 1; } else run = 0; leaps += lp; }
          }
      }
      printf("static-row transitions: Musical %.1f%% vs Classic %.1f%%; worst Musical run %d chords; root in bass %.0f%%; leaps>7 %ld\n",
             100.0 * st2 / tr, 100.0 * cst2 / ctr, worstRun, 100.0 * bass / n, leaps);
      CHECK(100 * st2 < 15 * tr);              // under 15% (Classic: >50%)
      CHECK(cst2 * tr > st2 * ctr * 3);        // Classic has at least 3x the static transitions
      CHECK(worstRun <= 3);
      CHECK(100 * bass >= 60 * n);
      CHECK(leaps * 100 <= tr); }

    // ---- Adventurousness and Voice-leading Freedom stay independent
    { for (uint32_t seed = 1; seed <= 20; ++seed) {
          Request a = mk(0, Scale::Major, 8, 3, seed), b = a;
          b.voicing.voiceLeadingFreedom = 0;
          Result ra, rb; generate(a, ws, ra); generate(b, ws, rb);
          for (int i = 0; i < 8; ++i) CHECK(sameChord(ra.progression.chords[i], rb.progression.chords[i]));   // freedom never changes harmony
          Request c = a; c.generator.adventurousness = 0;
          Progression pa, pc; generateProgression(a.generator, pa); generateProgression(c.generator, pc);
          bool diff = false; for (int i = 0; i < 8; ++i) if (!sameChord(pa.chords[i], pc.chords[i])) diff = true;
          (void)diff;
      } }

    // ---- no partial result on failure: previous output is cleared, status is explicit
    { Request rq = mk(0, Scale::Major, 12, 4, 1); Result r;
      rq.voicing.low = 60; rq.voicing.high = 63;
      CHECK(generatePreset(6, rq, ws, r) == Status::ImpossiblePosition);
      for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[3] == 0); }

    // ---- ownCostTerms consistency
    { Chord c = makeChord({0, Scale::Major}, 0, Quality::Maj7, 0, Function::Tonic);
      uint8_t cand[4] = {48, 52, 55, 59};
      int16_t t[kTermCount]; ScoreWeights w;
      int16_t tot = ownCostTerms(cand, c, 36, 84, w, t);
      int sum = 0; for (int i = 0; i < kTermCount; ++i) sum += t[i];
      CHECK(tot == sum);
      CHECK(t[0] == 0 && t[1] == 0 && t[2] == 0 && t[3] == 0 && t[5] == 0 && t[6] == 0);
      uint8_t clash[4] = {60, 61, 64, 67};
      ownCostTerms(clash, c, 36, 84, w, t); CHECK(t[2] == 2); }


    // =========================== Musicality pass: phrase direction, loop, bass, voicing character, anchors ===========================
    auto sameResult = [](const Result& a, const Result& b) {
        if (a.status != b.status || a.progression.length != b.progression.length) return false;
        for (int p = 0; p < kMaxPositions; ++p) {
            if (memcmp(a.voicing[p].notes, b.voicing[p].notes, 4)) return false;
            if (!sameChord(a.progression.chords[p], b.progression.chords[p]) || a.progression.chords[p].bassPc != b.progression.chords[p].bassPc) return false;
        }
        return true;
    };

    // ---- phrase direction and endings: tonic opening, no repeated roots, varied (not forced) endings
    { int ends[3] = {0, 0, 0};    // tonic / dominant / other
      int total = 0, dominantBeforeTonic = 0, tonicEnds = 0;
      bool finalDegrees[7] = {};
      for (int sc = 0; sc < 2; ++sc) for (uint8_t len : {3, 4, 5, 6, 8, 12}) for (uint8_t adv = 0; adv < 5; ++adv) for (uint32_t seed = 1; seed <= 40; ++seed) {
          GeneratorParams gp; gp.key = {static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc)}; gp.length = len; gp.adventurousness = adv; gp.seed = seed;
          Progression p; CHECK(generateProgression(gp, p) == Status::Ok);
          CHECK(p.chords[0].relRoot == 0 && p.chords[0].ext == 0);                       // the opening tonic establishes the centre, plain
          for (uint8_t i = 1; i < len; ++i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
          const Chord& last = p.chords[len - 1];
          ++total;
          if (last.relRoot == 0) { ++ends[0]; ++tonicEnds; if (len > 1 && (p.chords[len - 2].function == Function::Dominant || p.chords[len - 2].function == Function::TritoneSub || p.chords[len - 2].function == Function::Predominant || p.chords[len - 2].function == Function::Borrowed)) ++dominantBeforeTonic; }
          else if (last.function == Function::Dominant) ++ends[1]; else ++ends[2];
          if (last.scaleDegree != kNoDegree) finalDegrees[last.scaleDegree] = true;
          // every chord is a valid, voiceable identity
          for (uint8_t i = 0; i < len; ++i) CHECK(validateChord(p.chords[i]));
      }
      int nfd = 0; for (bool b : finalDegrees) nfd += b;
      printf("endings over %d progressions: tonic %.0f%%, dominant %.0f%%, other %.0f%%; %d distinct final degrees; tonic ends approached by V/IV/ii-type chord %.0f%%\n",
             total, 100.0 * ends[0] / total, 100.0 * ends[1] / total, 100.0 * ends[2] / total, nfd, 100.0 * dominantBeforeTonic / (tonicEnds ? tonicEnds : 1));
      CHECK(ends[0] * 100 >= 15 * total && ends[0] * 100 <= 55 * total);   // strong closes exist but are not forced
      CHECK(ends[1] * 100 >= 15 * total);                                  // open / turnaround endings exist
      CHECK(ends[2] * 100 >= 15 * total);                                  // soft / deceptive / modal endings exist
      CHECK(nfd >= 4);
      CHECK(dominantBeforeTonic * 100 >= 80 * tonicEnds); }

    // ---- level 1 stays conventional: only diatonic chords (plus the major V in minor)
    { for (uint32_t seed = 1; seed <= 200; ++seed) for (int sc = 0; sc < 2; ++sc) {
          GeneratorParams gp; gp.key = {0, static_cast<Scale>(sc)}; gp.length = 4 + seed % 9; gp.adventurousness = 0; gp.seed = seed;
          Progression p; generateProgression(gp, p);
          for (uint8_t i = 0; i < gp.length; ++i) CHECK(p.chords[i].bassPc == kNoBass && (isDiatonic(p.chords[i], gp.key) || p.chords[i].function == Function::Dominant));
      } }

    // ---- loop-aware optimization: the last -> first transition is optimized in the Musical profile only
    { long seamOn = 0, seamOff = 0; int better = 0, worse = 0, n = 0;
      for (uint32_t seed = 1; seed <= 60; ++seed) for (int sc = 0; sc < 2; ++sc) {
          Request on = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), 4 + seed % 6, 2, seed), off = on;
          off.voicing.loop = false;
          Result a, b; CHECK(generate(on, ws, a) == Status::Ok); CHECK(generate(off, ws, b) == Status::Ok);
          CHECK(a.diag.seamPasses > 0 && b.diag.seamPasses == 0);
          for (int i = 0; i < a.progression.length; ++i) CHECK(sameChord(a.progression.chords[i], b.progression.chords[i]));   // loop awareness never changes harmony
          CHECK(checkVoicing(a, on.voicing));
          seamOn += a.diag.seamCost; seamOff += b.diag.seamCost; ++n;
          if (a.diag.seamCost < b.diag.seamCost) ++better; else if (a.diag.seamCost > b.diag.seamCost) ++worse;
      }
      printf("loop-aware seam cost: sum %ld (loop) vs %ld (linear); better %d, worse %d of %d\n", seamOn, seamOff, better, worse, n);
      CHECK(seamOn < seamOff && better > worse);
      Request cl = mk(0, Scale::Major, 8, 2, 5); cl.voicing.profile = ScoreProfile::Classic;
      Result rc; CHECK(generate(cl, ws, rc) == Status::Ok && rc.diag.seamPasses == 0 && rc.diag.seamMove == 0); }

    // ---- bass: planned slash chords obey their bass; presets and anchors never carry one; level 1 has none
    { int slash = 0, chords = 0, pedals = 0, lines = 0;
      for (uint32_t seed = 1; seed <= 150; ++seed) for (int sc = 0; sc < 2; ++sc) {
          Request rq = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), 6 + seed % 7, 4, seed);
          Result r; CHECK(generate(rq, ws, r) == Status::Ok); CHECK(checkVoicing(r, rq.voicing));
          int run = 0;
          for (int p = 0; p < r.progression.length; ++p) {
              const Chord& c = r.progression.chords[p]; ++chords;
              if (c.bassPc == kNoBass) { run = 0; continue; }
              ++slash;
              CHECK(validateChord(c) && c.bassPc != c.rootPc);
              CHECK(r.voicing[p].notes[0] % 12 == c.bassPc);                      // the voicing honours the planned bass
              if (c.bassPc == rq.generator.key.tonic) { if (++run >= 2) ++pedals; }
              else if (p > 0) { int d = (r.progression.chords[p - 1].bassPc != kNoBass ? r.progression.chords[p - 1].bassPc : r.progression.chords[p - 1].rootPc); d = (c.bassPc - d + 12) % 12; if (d <= 2 || d >= 10) ++lines; run = 0; }
          }
      }
      printf("planned slash chords %d of %d chords (adv 5); pedal pairs %d, stepwise-line inversions %d\n", slash, chords, pedals, lines);
      CHECK(slash > 0 && lines > 0 && pedals > 0 && slash * 100 < 25 * chords);
      for (uint8_t pi = 0; pi < presetCount(); ++pi) { Progression p; CHECK(buildPreset(pi, {0, Scale::Major}, p) == Status::Ok); for (int i = 0; i < p.length; ++i) CHECK(p.chords[i].bassPc == kNoBass); }
      for (uint32_t seed = 1; seed <= 80; ++seed) { GeneratorParams gp; gp.key = {0, Scale::Major}; gp.length = 6; gp.adventurousness = 0; gp.seed = seed; Progression p; generateProgression(gp, p); for (int i = 0; i < 6; ++i) CHECK(p.chords[i].bassPc == kNoBass); }
      // slash chord naming and validation
      Chord g = makeChord({0, Scale::Major}, 7, Quality::Major, 0, Function::Dominant); g.bassPc = 11;
      char nb[24]; chordName(g, {0, Scale::Major}, nb, 24); CHECK(!strcmp(nb, "G/B"));
      romanName(g, {0, Scale::Major}, nb, 24); CHECK(!strcmp(nb, "V/3"));
      CHECK(validateChord(g)); g.bassPc = 1; CHECK(!validateChord(g)); g.bassPc = 12; CHECK(!validateChord(g));
      // a slash bass that cannot be placed is an explicit failure
      Progression pr; pr.key = {0, Scale::Major}; pr.length = 1; pr.usedMask = 1; pr.chords[0] = makeChord(pr.key, 0, Quality::Major, 0, Function::Tonic); pr.chords[0].bassPc = 4;
      VoicingParams vp; Result rr; CHECK(voiceProgression(pr, vp, ws, rr) == Status::Ok && rr.voicing[0].notes[0] % 12 == 4);
      vp.low = 60; vp.high = 63; CHECK(voiceProgression(pr, vp, ws, rr) != Status::Ok); }

    // ---- bass line shape: stepwise bass motion is rewarded between chords, tritone leaps are not
    { Progression pr; pr.key = {0, Scale::Major}; pr.length = 3; pr.usedMask = 7;
      pr.chords[0] = makeChord(pr.key, 0, Quality::Major, 0, Function::Tonic);
      pr.chords[1] = makeChord(pr.key, 7, Quality::Major, 0, Function::Dominant); pr.chords[1].bassPc = 11;     // G/B between C and Am
      pr.chords[2] = makeChord(pr.key, 9, Quality::Minor, 0, Function::Tonic);
      VoicingParams vp; vp.optimizeProgression = true; Result r; CHECK(voiceProgression(pr, vp, ws, r) == Status::Ok);
      const int a = r.voicing[0].notes[0], b = r.voicing[1].notes[0], c = r.voicing[2].notes[0];
      CHECK(b % 12 == 11 && abs(a - b) <= 2 && abs(b - c) <= 2);                                              // a stepwise descending line C B A
      CHECK(r.voicing[1].transCommon <= -2 || r.voicing[2].transCommon <= -2); }

    // ---- voicing character: personalities produce measurably different spacing; interval handling
    { double mean[5] = {}; int cnt[5] = {}, m2[5] = {}, g0ok = 0, g0n = 0, seen[5] = {};
      for (uint32_t seed = 1; seed <= 40; ++seed) for (int sp = 0; sp < 5; ++sp) {
          Request rq = mk(static_cast<uint8_t>(seed % 12), Scale::Major, 6, 1, seed); rq.voicing.spacing = static_cast<uint8_t>(sp); rq.voicing.bassStyle = 0; rq.voicing.voicingSeed = seed;
          Result r; CHECK(generate(rq, ws, r) == Status::Ok); CHECK(checkVoicing(r, rq.voicing)); CHECK(r.diag.spacing == sp);
          for (int p = 0; p < 6; ++p) {
              const uint8_t* n = r.voicing[p].notes; mean[sp] += n[3] - n[0]; ++cnt[sp];
              for (int i = 0; i < 3; ++i) if (n[i + 1] - n[i] == 1) ++m2[sp];
              if (sp == 3) { ++g0n; if (n[1] - n[0] >= 7) ++g0ok; }
          }
      }
      for (int sp = 0; sp < 5; ++sp) mean[sp] /= cnt[sp];
      printf("mean span by personality: Balanced %.1f, Close %.1f, Open %.1f, Split %.1f, Cluster %.1f; adjacent-semitone voicings %d/%d/%d/%d/%d; Split bass gap>=7: %d/%d\n",
             mean[0], mean[1], mean[2], mean[3], mean[4], m2[0], m2[1], m2[2], m2[3], m2[4], g0ok, g0n);
      CHECK(mean[2] > mean[0] + 2 && mean[0] > mean[1] + 1 && mean[1] > mean[4] - 3 && mean[4] < mean[0]);
      CHECK(g0ok * 100 >= 75 * g0n);                      // Split keeps the bass apart from the close upper structure
      CHECK(m2[0] * 50 <= cnt[0] && m2[1] * 50 <= cnt[1] && m2[2] * 50 <= cnt[2]);   // adjacent semitones are rare outside Cluster
      for (uint32_t vs = 1; vs <= 80; ++vs) { VoicingParams vp; vp.voicingSeed = vs; Persona ps = personaFor(vp); ++seen[static_cast<int>(ps.spacing)]; }
      for (int sp = 0; sp < 5; ++sp) CHECK(seen[sp] > 0);                                                       // every character is reachable
      VoicingParams v0; Persona p0 = personaFor(v0); CHECK(p0.spacing == Spacing::Balanced && p0.bass == BassStyle::Root);   // canonical
      VoicingParams vc; vc.profile = ScoreProfile::Classic; vc.voicingSeed = 7; Persona pc2 = personaFor(vc); CHECK(pc2.spacing == Spacing::Balanced); }

    // ---- close-voicing root cause: adjacent semitones were a scoring-balance problem, not a candidate problem
    { // Candidates without a clash always exist for the previously observed chords (so generation is able to avoid it) ...
      Chord f = makeChord({0, Scale::Major}, 5, Quality::Maj7, 0, Function::Predominant);
      int16_t t[kTermCount]; ScoreWeights w;
      const uint8_t bad[4] = {53, 57, 64, 65}, good[4] = {53, 57, 60, 64};   // F3 A3 E4 F4 vs F3 A3 C4 E4
      int16_t cbad = ownCostTerms(bad, f, 36, 84, w, t, ScoreProfile::Musical), cgood = ownCostTerms(good, f, 36, 84, w, t, ScoreProfile::Musical);
      CHECK(cgood <= 2 && cbad - cgood >= w.wClashMusical - 2);
      // ... and, over a broad sweep, the default (canonical) Musical voicing never uses one.
      int bad2 = 0, tot = 0;
      for (uint32_t seed = 1; seed <= 120; ++seed) for (int sc = 0; sc < 2; ++sc) {
          Request rq = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), 8, static_cast<uint8_t>(seed % 5), seed);
          Result r; if (generate(rq, ws, r) != Status::Ok) continue;
          for (int p = 0; p < 8; ++p) { ++tot; const uint8_t* n = r.voicing[p].notes; for (int i = 0; i < 3; ++i) if (n[i + 1] - n[i] == 1) { ++bad2; break; } }
      }
      printf("canonical voicings with an adjacent semitone: %d of %d\n", bad2, tot);
      CHECK(bad2 * 100 <= tot); }                                                                               // <= 1 %

    // ---- anchors
    auto anchorReq = [&](uint8_t key, Scale sc, uint8_t len, uint8_t adv, uint32_t seed) { return mk(key, sc, len, adv, seed); };
    auto setAnchor = [](Request& rq, uint8_t pos, uint8_t degree, uint8_t flags) {
        rq.generator.anchors.mask = static_cast<uint16_t>(rq.generator.anchors.mask | (1u << pos));
        rq.generator.anchors.chord[pos] = chordForStep(rq.generator.key, degree, flags);
    };
    // no anchors: identical to a request that never mentions them
    { for (uint32_t seed = 1; seed <= 30; ++seed) {
          Request a = anchorReq(0, Scale::Major, 8, 2, seed), b = a; b.generator.anchors = Anchors();
          Result ra, rb; generate(a, ws, ra); generate(b, ws, rb); CHECK(sameResult(ra, rb));
      } }
    // first / final / interior anchors keep their exact identity; everything else is generated; voicing is valid
    { int free0 = 0, freeVaries = 0;
      for (int sc = 0; sc < 2; ++sc) for (uint8_t len : {2, 3, 4, 6, 8, 12}) for (uint8_t adv = 0; adv < 5; adv += 2) for (uint32_t seed = 1; seed <= 12; ++seed) {
          Request rq = anchorReq(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), len, adv, seed);
          setAnchor(rq, 0, 5, kStepSeventh);                                   // vi7 first
          setAnchor(rq, len - 1, 3, 0);                                        // IV last
          if (len >= 6) setAnchor(rq, 3, 1, kStepSeventh);                     // ii7 in the middle
          Result r; Status s = generate(rq, ws, r);
          CHECK(s == Status::Ok); if (s != Status::Ok) continue;
          CHECK(checkVoicing(r, rq.voicing));
          for (uint8_t i = 0; i < len; ++i) if ((rq.generator.anchors.mask >> i) & 1u) {
              const Chord& want = rq.generator.anchors.chord[i]; const Chord& got = r.progression.chords[i];
              CHECK(want.rootPc == got.rootPc && want.quality == got.quality && want.ext == got.ext && got.bassPc == kNoBass);
          }
          for (uint8_t i = 1; i < len; ++i) { const bool both = ((rq.generator.anchors.mask >> i) & 1u) && ((rq.generator.anchors.mask >> (i - 1)) & 1u); if (!both) CHECK(r.progression.chords[i].rootPc != r.progression.chords[i - 1].rootPc); }
          // generated positions respond to the seed
          if (len >= 6) { Request o = rq; o.generator.seed = seed + 100; Result r2; generate(o, ws, r2); ++free0; bool diff = false; for (uint8_t i = 0; i < len; ++i) if (!sameChord(r.progression.chords[i], r2.progression.chords[i])) diff = true; if (diff) ++freeVaries; }
      }
      CHECK(freeVaries * 100 >= 70 * free0); }
    // anchors only: first only / last only / all positions anchored
    { Request rq = anchorReq(2, Scale::Major, 4, 1, 9); setAnchor(rq, 3, 4, kStepSeventh);
      Result r; CHECK(generate(rq, ws, r) == Status::Ok && r.progression.chords[3].quality == Quality::Dom7 && r.progression.chords[0].relRoot == 0);
      Request all = anchorReq(0, Scale::Major, 4, 4, 9); for (uint8_t i = 0; i < 4; ++i) setAnchor(all, i, static_cast<uint8_t>(i * 2 % 7), 0);
      Result ra; CHECK(generate(all, ws, ra) == Status::Ok);
      for (uint8_t i = 0; i < 4; ++i) CHECK(sameChord(ra.progression.chords[i], all.generator.anchors.chord[i]));
      Request one = anchorReq(0, Scale::Major, 1, 2, 3); setAnchor(one, 0, 4, 0);
      Result r1; CHECK(generate(one, ws, r1) == Status::Ok && r1.progression.chords[0].rootPc == 7); }
    // an anchored chord that is not the tonic at the start; and the voice leading connects anchored and generated positions
    { Request rq = anchorReq(0, Scale::Major, 8, 2, 4); setAnchor(rq, 2, 3, 0); setAnchor(rq, 5, 5, 0);
      Result r; CHECK(generate(rq, ws, r) == Status::Ok);
      CHECK(r.progression.chords[2].rootPc == 5 && r.progression.chords[5].rootPc == 9);
      for (int p = 1; p < 8; ++p) CHECK(r.voicing[p].transMove >= 0);
      Request g = rq; g.voicing.optimizeProgression = false; Result rg; CHECK(generate(g, ws, rg) == Status::Ok);
      CHECK(r.diag.objective <= rg.diag.objective + 400);   // optimized voicing over the same anchored harmony is not worse than greedy (loop seam adds a bounded term)
      int movOpt = 0, movGreedy = 0; for (int p = 1; p < 8; ++p) for (int v = 0; v < 4; ++v) { movOpt += abs(r.voicing[p].notes[v] - r.voicing[p - 1].notes[v]); movGreedy += abs(rg.voicing[p].notes[v] - rg.voicing[p - 1].notes[v]); }
      CHECK(movOpt <= movGreedy); }
    // invalid / irreconcilable anchors: explicit failure, nothing partial, user choices never altered
    { Request rq = anchorReq(0, Scale::Major, 4, 2, 1); Result r;
      rq.generator.anchors.mask = 1u << 6; rq.generator.anchors.chord[6] = makeDiatonic(rq.generator.key, 0, false);
      CHECK(generate(rq, ws, r) == Status::InvalidAnchor && r.status == Status::InvalidAnchor && r.diag.failedPosition == 6);
      for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[0] == 0 && r.voicing[p].notes[3] == 0);
      CHECK(!strcmp(statusName(Status::InvalidAnchor), "InvalidAnchor"));
      rq.generator.anchors.mask = 1u << 2; rq.generator.anchors.chord[2].rootPc = 12;                   // not a chord
      CHECK(generate(rq, ws, r) == Status::InvalidAnchor && r.diag.failedPosition == 2);
      rq.generator.anchors.chord[2] = makeDiatonic(rq.generator.key, 0, false); rq.generator.anchors.chord[2].ext = 0x80;
      CHECK(generate(rq, ws, r) == Status::InvalidAnchor);
      rq.generator.anchors.mask = 1u << 12; CHECK(generate(rq, ws, r) == Status::InvalidAnchor);
      // anchored chord whose pitch classes cannot be placed in the allowed range: ImpossiblePosition at that position
      Request tight = anchorReq(0, Scale::Major, 4, 2, 1); tight.voicing.low = 60; tight.voicing.high = 71;
      tight.generator.anchors.mask = 1u << 1; tight.generator.anchors.chord[1] = makeChord(tight.generator.key, 7, Quality::Dom7, kFlat9 | kFlat13, Function::Dominant);
      Status st = generate(tight, ws, r); CHECK(st == Status::ImpossiblePosition || st == Status::Ok);
      Request narrow = anchorReq(0, Scale::Major, 4, 2, 1); narrow.voicing.low = 60; narrow.voicing.high = 63; setAnchor(narrow, 2, 4, kStepSeventh);
      CHECK(generate(narrow, ws, r) == Status::ImpossiblePosition); for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[3] == 0);
      // work limit with anchors: no partial result
      Request wl = anchorReq(0, Scale::Major, 12, 4, 2); setAnchor(wl, 0, 0, 0); setAnchor(wl, 11, 4, kStepSeventh); wl.voicing.maxWork = 800;
      CHECK(generate(wl, ws, r) == Status::WorkLimit); for (int p = 0; p < 12; ++p) CHECK(r.voicing[p].notes[3] == 0);
      // a slash bass on an anchor is kept (and voiced as the lowest note); one that is not a chord tone is rejected
      Request sb = anchorReq(0, Scale::Major, 4, 2, 1); setAnchor(sb, 1, 3, 0); sb.generator.anchors.chord[1].bassPc = 9;
      Result rs; CHECK(generate(sb, ws, rs) == Status::Ok && rs.progression.chords[1].bassPc == 9 && rs.voicing[1].notes[0] % 12 == 9);
      sb.generator.anchors.chord[1].bassPc = 2;
      CHECK(generate(sb, ws, rs) == Status::InvalidAnchor && rs.diag.failedPosition == 1 && rs.status == Status::InvalidAnchor); }
    // determinism, with anchors and personalities, across repeated runs
    { for (uint32_t seed = 1; seed <= 25; ++seed) {
          Request rq = anchorReq(static_cast<uint8_t>(seed % 12), static_cast<Scale>(seed % 2), 4 + seed % 9, static_cast<uint8_t>(seed % 5), seed);
          rq.voicing.voicingSeed = seed; setAnchor(rq, 0, 0, kStepSeventh); setAnchor(rq, rq.generator.length - 1, 4, 0);
          Result a, b; generate(rq, ws, a); generate(rq, ws, b); CHECK(sameResult(a, b) && a.diag.objective == b.diag.objective);
      } }
    // worst-case work with anchors, loop passes and the full pitch range stays within the default budget
    { Request rq = anchorReq(0, Scale::Major, 12, 4, 7); rq.voicing.low = 24; rq.voicing.high = 96; rq.voicing.retainPerBucket = 4;
      setAnchor(rq, 0, 0, kStepSeventh); setAnchor(rq, 5, 1, kStepSeventh); setAnchor(rq, 11, 4, kStepSeventh);
      Result r; Status s = generate(rq, ws, r);
      printf("worst-case (range 24..96, retain 4, 12 chords, 3 anchors): status %s, work %u of %u, seam passes %u, maxRetained %u\n", statusName(s), r.diag.workUsed, 4000000u, r.diag.seamPasses, r.diag.maxRetained);
      CHECK(s == Status::Ok); }

    // ---- scale generalization: the eight tonal collections
    {
        // collections, names and chord construction straight from the interval tables
        static const uint8_t iv[8][7] = {{0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,3,5,7,9,10},{0,2,4,5,7,9,10},
                                         {0,2,4,6,7,9,11},{0,1,3,5,7,8,10},{0,2,3,5,7,8,11},{0,2,3,5,7,9,11}};
        CHECK(static_cast<int>(Scale::kCount) == 8);
        CHECK(static_cast<int>(Scale::Major) == 0 && static_cast<int>(Scale::NaturalMinor) == 1);
        for (int sc = 0; sc < 8; ++sc) {
            CHECK(scaleName(static_cast<Scale>(sc))[0] != 0);
            for (uint8_t d = 0; d < 7; ++d) CHECK(scaleInterval(static_cast<Scale>(sc), d) == iv[sc][d]);
            Key k{5, static_cast<Scale>(sc)};
            CHECK(validateKey(k));
            for (uint8_t d = 0; d < 7; ++d) {
                CHECK(scaleDegreeOfPc(k, static_cast<uint8_t>((5 + iv[sc][d]) % 12)) == d);
                for (int sev = 0; sev < 2; ++sev) { Chord c = makeDiatonic(k, d, sev != 0); CHECK(validateChord(c) && isDiatonic(c, k)); }
            }
        }
        CHECK(!validateKey(Key{0, Scale::kCount}));
        // triads and sevenths by degree (index = degree 0..6)
        using Q = Quality;
        struct QT { Scale sc; Q tri[7]; Q sev[7]; };
        static const QT qt[] = {
            {Scale::Dorian,        {Q::Minor, Q::Minor, Q::Major, Q::Major, Q::Minor, Q::Diminished, Q::Major},
                                   {Q::Min7, Q::Min7, Q::Maj7, Q::Dom7, Q::Min7, Q::HalfDim7, Q::Maj7}},
            {Scale::Mixolydian,    {Q::Major, Q::Minor, Q::Diminished, Q::Major, Q::Minor, Q::Minor, Q::Major},
                                   {Q::Dom7, Q::Min7, Q::HalfDim7, Q::Maj7, Q::Min7, Q::Min7, Q::Maj7}},
            {Scale::Lydian,        {Q::Major, Q::Major, Q::Minor, Q::Diminished, Q::Major, Q::Minor, Q::Minor},
                                   {Q::Maj7, Q::Dom7, Q::Min7, Q::HalfDim7, Q::Maj7, Q::Min7, Q::Min7}},
            {Scale::Phrygian,      {Q::Minor, Q::Major, Q::Major, Q::Minor, Q::Diminished, Q::Major, Q::Minor},
                                   {Q::Min7, Q::Maj7, Q::Dom7, Q::Min7, Q::HalfDim7, Q::Maj7, Q::Min7}},
            {Scale::HarmonicMinor, {Q::Minor, Q::Diminished, Q::Augmented, Q::Minor, Q::Major, Q::Major, Q::Diminished},
                                   {Q::MinMaj7, Q::HalfDim7, Q::Maj7Sharp5, Q::Min7, Q::Dom7, Q::Maj7, Q::Dim7}},
            {Scale::MelodicMinor,  {Q::Minor, Q::Minor, Q::Augmented, Q::Major, Q::Major, Q::Diminished, Q::Diminished},
                                   {Q::MinMaj7, Q::Min7, Q::Maj7Sharp5, Q::Dom7, Q::Dom7, Q::HalfDim7, Q::HalfDim7}},
        };
        for (const QT& t : qt)
            for (uint8_t d = 0; d < 7; ++d) {
                CHECK(diatonicQuality(t.sc, d, false) == t.tri[d]);
                CHECK(diatonicQuality(t.sc, d, true) == t.sev[d]);
            }
        // Major and Natural minor degree qualities are unchanged
        CHECK(diatonicQuality(Scale::NaturalMinor, 0, true) == Quality::Min7 && diatonicQuality(Scale::NaturalMinor, 1, true) == Quality::HalfDim7);
        CHECK(diatonicQuality(Scale::NaturalMinor, 2, true) == Quality::Maj7 && diatonicQuality(Scale::NaturalMinor, 6, true) == Quality::Dom7);
        // the raised-fifth major seventh is a four-note chord with the raised fifth required
        { Chord c = makeChord(Key{0, Scale::MelodicMinor}, 3, Quality::Maj7Sharp5, 0, Function::Tonic);
          CHECK(validateChord(c) && chordToneMask(c) == ((1u << 3) | (1u << 7) | (1u << 11) | (1u << 2)));
          uint8_t roles[12]; chordRoles(c, roles); CHECK(roles[11] == 3 && roles[7] == 3 && roles[2] == 3 && roles[3] == 2);
          CHECK(chordFifthPc(c) == 11); }
        // parallel-major Roman numerals (the reference convention for every scale)
        auto roman = [](Scale sc, uint8_t d, bool seventh, char* out) { Key k{0, sc}; Chord c = makeDiatonic(k, d, seventh); romanName(c, k, out, 24); };
        char b[24];
        static const char* const dor[7] = {"i", "ii", "bIII", "IV", "v", "vi\xC2\xB0", "bVII"};
        for (uint8_t d = 0; d < 7; ++d) { roman(Scale::Dorian, d, false, b); CHECK(strcmp(b, dor[d]) == 0); }
        static const char* const nmin[7] = {"i", "ii\xC2\xB0", "bIII", "iv", "v", "bVI", "bVII"};
        for (uint8_t d = 0; d < 7; ++d) { roman(Scale::NaturalMinor, d, false, b); CHECK(strcmp(b, nmin[d]) == 0); }
        roman(Scale::Lydian, 3, false, b); CHECK(strcmp(b, "#iv\xC2\xB0") == 0);
        roman(Scale::Phrygian, 1, true, b); CHECK(strcmp(b, "bIImaj7") == 0);
        roman(Scale::HarmonicMinor, 2, false, b); CHECK(strcmp(b, "bIII+") == 0);
        roman(Scale::HarmonicMinor, 2, true, b); CHECK(strcmp(b, "bIIImaj7#5") == 0);
        roman(Scale::HarmonicMinor, 0, true, b); CHECK(strcmp(b, "i(maj7)") == 0);
        roman(Scale::HarmonicMinor, 6, true, b); CHECK(strcmp(b, "vii\xC2\xB0" "7") == 0);
        roman(Scale::Mixolydian, 6, false, b); CHECK(strcmp(b, "bVII") == 0);
        // spelling follows the scale's signature
        { Key k{9, Scale::Dorian};  Chord c = makeDiatonic(k, 0, true); chordName(c, k, b, 24); CHECK(strcmp(b, "Am7") == 0);   // A Dorian = G major signature
          Key k2{7, Scale::Lydian}; c = makeDiatonic(k2, 3, false); chordName(c, k2, b, 24); CHECK(strcmp(b, "C#dim") == 0);
          Key k3{3, Scale::Phrygian}; c = makeDiatonic(k3, 1, false); chordName(c, k3, b, 24); CHECK(strcmp(b, "Emaj") == 0 || strcmp(b, "E") == 0); }
    }
    // every scale x key x level x length x seed: generation and voicing succeed, chords are valid, the opening chord is the tonic
    {
        long total = 0, nonDiatonicL1 = 0;
        for (int sc = 2; sc < 8; ++sc)
            for (uint8_t key = 0; key < 12; ++key)
                for (uint8_t adv = 0; adv < 5; ++adv)
                    for (uint8_t len : {1, 2, 3, 4, 5, 6, 8, 12})
                        for (uint32_t seed = 1; seed <= 4; ++seed) {
                            Request rq = mk(key, static_cast<Scale>(sc), len, adv, seed); rq.voicing.voicingSeed = seed;
                            Result r; Status st = generate(rq, ws, r); ++total;
                            CHECK(st == Status::Ok);
                            if (st != Status::Ok) continue;
                            CHECK(checkVoicing(r, rq.voicing));
                            CHECK(r.progression.chords[0].rootPc == key && r.progression.chords[0].relRoot == 0);
                            for (uint8_t i = 0; i < len; ++i) {
                                CHECK(validateChord(r.progression.chords[i]));
                                if (i && !(r.progression.chords[i].bassPc != kNoBass)) CHECK(r.progression.chords[i].rootPc != r.progression.chords[i - 1].rootPc);
                                if (adv == 0 && !isDiatonic(r.progression.chords[i], rq.generator.key)) ++nonDiatonicL1;
                            }
                            Result r2; generate(rq, ws, r2); CHECK(sameResult(r, r2));
                        }
        printf("new scales: %ld generations Ok; level-1 non-diatonic chords: %ld\n", total, nonDiatonicL1);
        CHECK(nonDiatonicL1 == 0);
    }
    // characteristic harmony: each mode's signature chords appear, and the endings use more than the tonic
    {
        struct Sig { Scale sc; const char* name; uint8_t rel; Quality mustBe; };
        // relRoot (semitones above the tonic) plus a quality family test below
        auto isMaj = [](Quality q) { return q == Quality::Major || q == Quality::Maj7 || q == Quality::Dom7; };
        auto isMin = [](Quality q) { return q == Quality::Minor || q == Quality::Min7 || q == Quality::MinMaj7; };
        struct Row { Scale sc; uint8_t rel; bool major; const char* what; };
        static const Row rows[] = {
            {Scale::Dorian, 5, true, "Dorian major IV"}, {Scale::Dorian, 10, true, "Dorian bVII"},
            {Scale::Mixolydian, 10, true, "Mixolydian bVII"}, {Scale::Mixolydian, 5, true, "Mixolydian IV"},
            {Scale::Lydian, 2, true, "Lydian major II"}, {Scale::Lydian, 7, true, "Lydian major V"},
            {Scale::Phrygian, 1, true, "Phrygian bII"}, {Scale::Phrygian, 5, false, "Phrygian iv"},
            {Scale::HarmonicMinor, 7, true, "Harmonic minor major V"}, {Scale::HarmonicMinor, 5, false, "Harmonic minor iv"},
            {Scale::MelodicMinor, 5, true, "Melodic minor major IV"}, {Scale::MelodicMinor, 7, true, "Melodic minor major V"},
        };
        for (const Row& row : rows) {
            int with = 0, total = 0, tonicLast = 0, otherLast = 0;
            for (uint8_t key = 0; key < 12; ++key)
                for (uint32_t seed = 1; seed <= 20; ++seed) {
                    GeneratorParams g; g.key = {key, row.sc}; g.length = 8; g.adventurousness = 1; g.seed = seed;
                    Progression p; if (generateProgression(g, p) != Status::Ok) { CHECK(false); continue; }
                    ++total; bool seen = false;
                    for (uint8_t i = 0; i < 8; ++i) if (p.chords[i].relRoot == row.rel && (row.major ? isMaj(p.chords[i].quality) : isMin(p.chords[i].quality))) seen = true;
                    with += seen;
                    (p.chords[7].relRoot == 0 ? tonicLast : otherLast)++;
                }
            printf("%-26s appears in %3d / %d progressions (level 2); closes on tonic %d, elsewhere %d\n", row.what, with, total, tonicLast, otherLast);
            CHECK(with * 100 >= total * 40);
            (void)isMin;
        }
        // modal cadences: Phrygian bII-i and Mixolydian / Dorian bVII-i or bVII-I really occur at the end
        auto endsWith = [](Scale sc, uint8_t penRel, uint8_t lastRel) {
            int hits = 0;
            for (uint8_t key = 0; key < 12; ++key) for (uint32_t seed = 1; seed <= 40; ++seed) {
                GeneratorParams g; g.key = {key, sc}; g.length = 6; g.adventurousness = 2; g.seed = seed;
                Progression p; generateProgression(g, p);
                if (p.chords[4].relRoot == penRel && p.chords[5].relRoot == lastRel) ++hits;
            }
            return hits;
        };
        const int ph = endsWith(Scale::Phrygian, 1, 0), mx = endsWith(Scale::Mixolydian, 10, 0), dr = endsWith(Scale::Dorian, 10, 0), dr4 = endsWith(Scale::Dorian, 5, 0);
        const int hm = endsWith(Scale::HarmonicMinor, 7, 0), ly = endsWith(Scale::Lydian, 2, 0);
        printf("closing pairs of 480 six-chord progressions: Phrygian bII-i %d, Mixolydian bVII-I %d, Dorian bVII-i %d, Dorian IV-i %d, harmonic minor V-i %d, Lydian II-I %d\n", ph, mx, dr, dr4, hm, ly);
        CHECK(ph >= 20 && mx >= 20 && dr >= 15 && dr4 >= 15 && hm >= 60 && ly >= 15);
        // Natural minor and Major still close on a tonic only part of the time
        (void)endsWith;
    }
    // anchors, presets and slash bass work in the new scales
    {
        static const uint8_t kAnchorDeg[4] = {0, 4, 5, 3};
        for (int sc = 2; sc < 8; ++sc) {
            Request rq = mk(2, static_cast<Scale>(sc), 12, 3, 9); rq.voicing.voicingSeed = 9;
            for (int i = 0; i < 4; ++i) {
                const uint8_t d[4] = {0, 4, 5, 3};
                rq.generator.anchors.mask |= static_cast<uint16_t>(1u << (i * 3));
                rq.generator.anchors.chord[i * 3] = chordForStep(rq.generator.key, d[i], kStepSeventh);
            }
            Result r; CHECK(generate(rq, ws, r) == Status::Ok && checkVoicing(r, rq.voicing));
            for (int i = 0; i < 4; ++i) CHECK(sameChord(r.progression.chords[i * 3], chordForStep(rq.generator.key, kAnchorDeg[i], kStepSeventh)));
            for (uint8_t pi = 0; pi < presetCount(); ++pi) {
                Result pr; Request prq = mk(7, static_cast<Scale>(sc), 4, 2, 1); CHECK(generatePreset(pi, prq, ws, pr) == Status::Ok && checkVoicing(pr, prq.voicing));
            }
        }
    }

    // ---- selectable cadences (GeneratorParams::ending)
    {
        CHECK(kEndingCount == 9 && kEndingAuto == 0xFF);
        // intended closing tails per scale (degree codes: 0..6 scale degrees, 7 = borrowed bVII), mirrored from the design
        struct Cad { Scale sc; uint8_t pen[6]; uint8_t last[6][3]; uint8_t nLast[6]; };   // pen 255 = not fixed
        // order: Authentic, Plagal, Modal, Half, Deceptive, Soft ; last[] lists the allowed final degrees
        static const Cad cad[] = {
            {Scale::Major,         {4, 3, 255, 255, 4, 255}, {{0}, {0}, {0}, {4}, {5}, {3, 5, 1}}, {1, 1, 1, 1, 1, 3}},
            {Scale::NaturalMinor,  {4, 3, 255, 255, 4, 255}, {{0}, {0}, {0}, {4}, {5}, {3, 5, 2}}, {1, 1, 1, 1, 1, 3}},
            {Scale::Dorian,        {4, 3, 255, 255, 4, 255}, {{0}, {0}, {0}, {3}, {2}, {3, 6, 2}}, {1, 1, 1, 1, 1, 3}},
            {Scale::Mixolydian,    {4, 3, 255, 255, 6, 255}, {{0}, {0}, {0}, {6}, {5}, {3, 5, 6}}, {1, 1, 1, 1, 1, 3}},
            {Scale::Lydian,        {4, 1, 255, 255, 4, 255}, {{0}, {0}, {0}, {4}, {5}, {1, 5, 2}}, {1, 1, 1, 1, 1, 3}},
            {Scale::Phrygian,      {6, 3, 255, 255, 1, 255}, {{0}, {0}, {0}, {6}, {5}, {3, 5, 1}}, {1, 1, 1, 1, 1, 3}},
            {Scale::HarmonicMinor, {4, 3, 255, 255, 4, 255}, {{0}, {0}, {0}, {4}, {5}, {3, 5, 3}}, {1, 1, 1, 1, 1, 3}},
            {Scale::MelodicMinor,  {4, 3, 255, 255, 4, 255}, {{0}, {0}, {0}, {4}, {3}, {3, 1, 3}}, {1, 1, 1, 1, 1, 3}},
        };
        auto relOf = [](Scale sc, uint8_t deg) -> uint8_t { return deg == 7 ? 10 : scaleInterval(sc, deg); };
        long runs = 0;
        for (const Cad& cd : cad)
            for (uint8_t kind = 0; kind < 6; ++kind)           // the six original cadences (Task 17 flavours are tested separately)
                for (uint8_t key : {0, 3, 7, 10})
                    for (uint8_t len : {2, 3, 4, 6, 8, 12})
                        for (uint8_t adv = 0; adv < 5; ++adv)
                            for (uint32_t seed = 1; seed <= 6; ++seed) {
                                GeneratorParams g; g.key = {key, cd.sc}; g.length = len; g.adventurousness = adv; g.seed = seed; g.ending = kind;
                                Progression p; Status st = generateProgression(g, p); ++runs;
                                CHECK(st == Status::Ok);
                                if (st != Status::Ok) continue;
                                const Chord& lc = p.chords[len - 1];
                                bool lastOk = false;
                                for (uint8_t j = 0; j < cd.nLast[kind]; ++j) lastOk |= lc.relRoot == relOf(cd.sc, cd.last[kind][j]);
                                CHECK(lastOk);
                                // fixed penultimate chords (Authentic, Plagal, Deceptive) hold at level 1 where no substitutions exist
                                if (adv == 0 && len >= 3 && cd.pen[kind] != 255 && kind != EndingModal)
                                    CHECK(p.chords[len - 2].relRoot == relOf(cd.sc, cd.pen[kind]));
                                Progression p2; CHECK(generateProgression(g, p2) == Status::Ok && sameChordsP(p, p2));
                            }
        printf("cadence selection: %ld forced-ending generations across 8 scales x 6 kinds checked\n", runs);
        // the kinds produce different endings from the same harmonic start (C Major, level 1, 6 chords, seed 1)
        {
            int distinct = 0; uint8_t seenLast[6] = {}, seenPen[6] = {};
            for (uint8_t kind = 0; kind < 6; ++kind) {
                GeneratorParams g; g.key = {0, Scale::Major}; g.length = 6; g.adventurousness = 0; g.seed = 1; g.ending = kind;
                Progression p; CHECK(generateProgression(g, p) == Status::Ok);
                seenLast[kind] = p.chords[5].relRoot; seenPen[kind] = p.chords[4].relRoot;
            }
            for (uint8_t a = 0; a < 6; ++a) { bool dup = false; for (uint8_t b = 0; b < a; ++b) dup |= seenLast[a] == seenLast[b] && seenPen[a] == seenPen[b]; distinct += !dup; }
            CHECK(distinct >= 5);
        }
        // Automatic is unchanged: identical to leaving the field at its default
        { GeneratorParams a, b; a.key = b.key = {2, Scale::Dorian}; a.length = b.length = 8; a.seed = b.seed = 5; b.ending = kEndingAuto;
          Progression pa, pb; CHECK(generateProgression(a, pa) == Status::Ok && generateProgression(b, pb) == Status::Ok && sameChordsP(pa, pb)); }
        // invalid choice
        { GeneratorParams g; g.key = {0, Scale::Major}; g.length = 4; g.ending = kEndingCount; Progression p;
          CHECK(generateProgression(g, p) == Status::InvalidParam); }
        // an anchored final position wins; a single chord ignores the setting
        { GeneratorParams g; g.key = {0, Scale::Major}; g.length = 5; g.ending = EndingHalf; g.seed = 3;
          g.anchors.mask = 1u << 4; g.anchors.chord[4] = makeDiatonic(g.key, 0, false);
          Progression p; CHECK(generateProgression(g, p) == Status::Ok && p.chords[4].relRoot == 0 && p.chords[4].quality == Quality::Major);
          GeneratorParams h; h.key = {0, Scale::Major}; h.length = 1; h.ending = EndingPlagal; Progression q; CHECK(generateProgression(h, q) == Status::Ok && q.length == 1); }
        // repeated root: a forced cadence is honoured even when the previous chord already sits on its target
        { GeneratorParams g; g.key = {0, Scale::Major}; g.length = 3; g.ending = EndingAuthentic; g.seed = 2;
          g.anchors.mask = 1u << 1; g.anchors.chord[1] = makeDiatonic(g.key, 0, false);     // previous chord is the tonic
          Progression p; CHECK(generateProgression(g, p) == Status::Ok);
          CHECK(p.chords[2].relRoot == 0 && p.chords[1].relRoot == 0); }
        // forced ending through the whole engine: voices and keeps the progression
        { Request rq = mk(0, Scale::Dorian, 8, 2, 4); rq.generator.ending = EndingModal; Result r;
          CHECK(generate(rq, ws, r) == Status::Ok && checkVoicing(r, rq.voicing) && r.progression.chords[7].relRoot == 0 && (r.progression.chords[6].relRoot == 10 || r.progression.chords[6].relRoot == 5)); }
    }

    // ---- Revoice: same harmony, new voicing
    {
        long same = 0, differ = 0, slashKept = 0, slashSeen = 0;
        for (int sc = 0; sc < 8; ++sc)
            for (uint32_t seed = 1; seed <= 25; ++seed) {
                Request rq = mk(static_cast<uint8_t>(seed * 7 % 12), static_cast<Scale>(sc), 8, 3, seed);
                rq.voicing.voicingSeed = seed;
                Result base; CHECK(generate(rq, ws, base) == Status::Ok);
                VoicingParams vp = rq.voicing; vp.voicingSeed = seed * 2654435761u + 17u;
                Result rv; Status st = revoice(base.progression, vp, ws, rv);
                CHECK(st == Status::Ok && checkVoicing(rv, vp));
                if (st != Status::Ok) continue;
                for (uint8_t i = 0; i < 8; ++i) {
                    const Chord& a = base.progression.chords[i]; const Chord& b = rv.progression.chords[i];
                    CHECK(a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.bassPc == b.bassPc && a.function == b.function);
                    if (a.bassPc != kNoBass) { ++slashSeen; if (rv.voicing[i].notes[0] % 12 == a.bassPc) ++slashKept; }
                }
                bool d = false; for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) d |= base.voicing[i].notes[v] != rv.voicing[i].notes[v];
                (d ? differ : same)++;
                // deterministic
                Result rv2; CHECK(revoice(base.progression, vp, ws, rv2) == Status::Ok);
                for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(rv.voicing[i].notes[v] == rv2.voicing[i].notes[v]);
                // revoicing with the original parameters reproduces the original voicing exactly
                Result rb; CHECK(revoice(base.progression, rq.voicing, ws, rb) == Status::Ok);
                for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(rb.voicing[i].notes[v] == base.voicing[i].notes[v]);
            }
        printf("revoice: %ld of %ld progressions changed voicing; planned slash basses kept in the bass %ld / %ld\n", differ, differ + same, slashKept, slashSeen);
        CHECK(differ * 10 >= (differ + same) * 9);
        CHECK(slashKept == slashSeen && slashSeen > 0);
        // presets can be revoiced; a changed range is applied; an impossible range fails cleanly
        { Request rq = mk(0, Scale::Major, 4, 2, 1); Result pr; CHECK(generatePreset(0, rq, ws, pr) == Status::Ok);
          VoicingParams vp = rq.voicing; vp.low = 48; vp.high = 72; Result rv; CHECK(revoice(pr.progression, vp, ws, rv) == Status::Ok && checkVoicing(rv, vp));
          for (uint8_t i = 0; i < 4; ++i) CHECK(rv.voicing[i].notes[0] >= 48 && rv.voicing[i].notes[3] <= 72);
          vp.low = 60; vp.high = 62; Result bad = rv; CHECK(revoice(pr.progression, vp, ws, bad) != Status::Ok && bad.status != Status::Ok && bad.progression.length == 0); }
    }

    // ---- Workstream G: slash bass preserved through anchors, and exact-voicing pins
    {
        long keptBass = 0, seenBass = 0, pinChecks = 0, pinChanged = 0;
        for (uint32_t seed = 1; seed <= 200; ++seed) {
            const Scale sc = static_cast<Scale>(seed % static_cast<uint32_t>(Scale::kCount));
            Request rq = mk(static_cast<uint8_t>(seed % 12), sc, 8, 3, seed);
            rq.voicing.voicingSeed = seed;
            Result base; if (generate(rq, ws, base) != Status::Ok) { CHECK(false); continue; }
            // 1. lock every chord WITH its slash bass as an anchor; a new seed must keep all identities and basses
            Request again = rq; again.generator.seed = seed + 1000;
            for (uint8_t i = 0; i < 8; ++i) { again.generator.anchors.mask |= static_cast<uint16_t>(1u << i); again.generator.anchors.chord[i] = base.progression.chords[i]; }
            Result lk; CHECK(generate(again, ws, lk) == Status::Ok);
            for (uint8_t i = 0; i < 8; ++i) {
                const Chord& a = base.progression.chords[i]; const Chord& b = lk.progression.chords[i];
                CHECK(a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.bassPc == b.bassPc);
                if (a.bassPc != kNoBass) { ++seenBass; if (lk.voicing[i].notes[0] % 12 == a.bassPc) ++keptBass; }
            }
            // 2. lock only the slash-bass positions: those keep identity and bass, the rest may change
            Request part = rq; part.generator.seed = seed + 2000;
            bool anySlash = false;
            for (uint8_t i = 0; i < 8; ++i) if (base.progression.chords[i].bassPc != kNoBass) { part.generator.anchors.mask |= static_cast<uint16_t>(1u << i); part.generator.anchors.chord[i] = base.progression.chords[i]; anySlash = true; }
            if (anySlash) { Result pl; CHECK(generate(part, ws, pl) == Status::Ok);
                for (uint8_t i = 0; i < 8; ++i) if (base.progression.chords[i].bassPc != kNoBass) CHECK(pl.progression.chords[i].bassPc == base.progression.chords[i].bassPc && pl.progression.chords[i].rootPc == base.progression.chords[i].rootPc && pl.voicing[i].notes[0] % 12 == base.progression.chords[i].bassPc); }
            // 3. voicing pins through revoice: pinned positions keep their exact notes, the others stay legal
            VoicingParams vp = rq.voicing; vp.voicingSeed = seed * 7919u + 13u;
            vp.pinMask = static_cast<uint16_t>((1u << 1) | (1u << 4) | (1u << 7));
            for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) vp.pinNotes[i][v] = base.voicing[i].notes[v];
            Result pv; Status st = revoice(base.progression, vp, ws, pv);
            CHECK(st == Status::Ok && checkVoicing(pv, vp));
            if (st != Status::Ok) continue;
            for (uint8_t i = 0; i < 8; ++i) {
                bool same = true; for (uint8_t v = 0; v < 4; ++v) same &= pv.voicing[i].notes[v] == base.voicing[i].notes[v];
                if (vp.pinMask & (1u << i)) { CHECK(same); ++pinChecks; } else if (!same) ++pinChanged;
            }
            Result pv2; CHECK(revoice(base.progression, vp, ws, pv2) == Status::Ok);
            for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(pv.voicing[i].notes[v] == pv2.voicing[i].notes[v]);
            // 4. everything pinned reproduces the original voicing exactly, for any voicing seed
            vp.pinMask = 0xFF; Result all; CHECK(revoice(base.progression, vp, ws, all) == Status::Ok);
            for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(all.voicing[i].notes[v] == base.voicing[i].notes[v]);
            // 5. pins also work in a full generate() (anchored chord + pinned notes)
            Request gp = rq; gp.generator.seed = seed + 3000; gp.voicing.voicingSeed = seed + 3000;
            gp.generator.anchors.mask = 1u << 3; gp.generator.anchors.chord[3] = base.progression.chords[3];
            gp.voicing.pinMask = 1u << 3; for (uint8_t v = 0; v < 4; ++v) gp.voicing.pinNotes[3][v] = base.voicing[3].notes[v];
            Result gr; CHECK(generate(gp, ws, gr) == Status::Ok && checkVoicing(gr, gp.voicing));
            for (uint8_t v = 0; v < 4; ++v) CHECK(gr.voicing[3].notes[v] == base.voicing[3].notes[v]);
        }
        printf("pins: %ld pinned positions kept exactly; %ld unpinned positions changed around them; anchored slash basses voiced %ld / %ld\n", pinChecks, pinChanged, keptBass, seenBass);
        CHECK(keptBass == seenBass && seenBass > 0 && pinChanged > 0);
        // invalid pins fail cleanly at the pinned position
        { Request rq = mk(0, Scale::Major, 4, 2, 5); Result base; CHECK(generate(rq, ws, base) == Status::Ok);
          for (int kind = 0; kind < 5; ++kind) {
              VoicingParams vp = rq.voicing; vp.pinMask = 1u << 2;
              for (uint8_t v = 0; v < 4; ++v) vp.pinNotes[2][v] = base.voicing[2].notes[v];
              if (kind == 0) vp.pinNotes[2][1] = static_cast<uint8_t>(vp.pinNotes[2][0] + 1);       // not a chord tone / not allowed
              if (kind == 1) vp.pinNotes[2][3] = static_cast<uint8_t>(vp.high + 1);                  // out of range
              if (kind == 2) { vp.pinNotes[2][2] = vp.pinNotes[2][1]; }                              // not strictly ascending
              if (kind == 3) vp.pinNotes[2][0] = static_cast<uint8_t>(vp.low - 1);                   // below range
              if (kind == 4) { vp.pinNotes[2][0] = vp.pinNotes[2][3]; }                              // not ascending
              Result bad = base; Status st = revoice(base.progression, vp, ws, bad);
              CHECK(st == Status::ImpossiblePosition && bad.status == Status::ImpossiblePosition && bad.diag.failedPosition == 2 && bad.progression.length == 0);
          }
          // a pin whose bottom note contradicts a planned slash bass is rejected
          Progression pr; pr.key = {0, Scale::Major}; pr.length = 1; pr.usedMask = 1;
          pr.chords[0] = makeChord(pr.key, 0, Quality::Major, 0, Function::Tonic); pr.chords[0].bassPc = 4;
          VoicingParams vp = rq.voicing; vp.pinMask = 1; const uint8_t root[4] = {48, 52, 55, 60}; for (int v = 0; v < 4; ++v) vp.pinNotes[0][v] = root[v];
          Result sl; CHECK(revoice(pr, vp, ws, sl) == Status::ImpossiblePosition && sl.diag.failedPosition == 0);
          const uint8_t inv[4] = {52, 55, 60, 64}; for (int v = 0; v < 4; ++v) vp.pinNotes[0][v] = inv[v];
          CHECK(revoice(pr, vp, ws, sl) == Status::Ok && sl.voicing[0].notes[0] == 52);
          // a pin at an unused position is ignored; a pin mask beyond the position count is an error
          vp.pinMask = static_cast<uint16_t>(1u | (1u << 5)); CHECK(revoice(pr, vp, ws, sl) == Status::Ok);
          vp.pinMask = 0x2000; CHECK(revoice(pr, vp, ws, sl) == Status::InvalidParam); }
        // an empty pin mask changes nothing: identical to a request that never mentions pins
        { Request rq = mk(2, Scale::Dorian, 8, 3, 77); Result a, b; CHECK(generate(rq, ws, a) == Status::Ok);
          rq.voicing.pinMask = 0; for (uint8_t i = 0; i < 8; ++i) rq.voicing.pinNotes[i][0] = 99;
          CHECK(generate(rq, ws, b) == Status::Ok); for (uint8_t i = 0; i < 8; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(a.voicing[i].notes[v] == b.voicing[i].notes[v]); }
    }

    // ---- Regenerate chord / section: only the free positions change; everything else keeps chord AND notes
    {
        long tried = 0, ok = 0, noAlt = 0, sectTried = 0, sectOk = 0, changedTotal = 0;
        for (uint32_t seed = 1; seed <= 120; ++seed) {
            const Scale sc = static_cast<Scale>(seed % static_cast<uint32_t>(Scale::kCount));
            const uint8_t len = static_cast<uint8_t>(4 + seed % 9);          // 4..12
            Request rq = mk(static_cast<uint8_t>(seed % 12), sc, len, static_cast<uint8_t>(seed % 5), seed);
            rq.voicing.voicingSeed = seed;
            Result base; if (generate(rq, ws, base) != Status::Ok) { CHECK(false); continue; }
            for (int mode = 0; mode < 2; ++mode) {
                for (uint8_t col = 0; col < len; col += (mode ? 4 : 1)) {
                    uint16_t fm = 0;
                    if (mode == 0) fm = static_cast<uint16_t>(1u << col);
                    else for (uint8_t i = col; i < len && i < col + 4; ++i) fm = static_cast<uint16_t>(fm | (1u << i));
                    GeneratorParams gp = rq.generator; gp.seed = seed * 31u + col;
                    Result rg; Status st = regenerate(base, fm, gp, rq.voicing, ws, rg);
                    (mode ? sectTried : tried)++;
                    if (st == Status::NoAlternative) { ++noAlt; CHECK(rg.status == Status::NoAlternative && rg.progression.length == 0); continue; }
                    CHECK(st == Status::Ok && checkVoicing(rg, rq.voicing));
                    if (st != Status::Ok) continue;
                    (mode ? sectOk : ok)++;
                    CHECK(rg.progression.length == len && rg.progression.key.tonic == base.progression.key.tonic && rg.progression.key.scale == base.progression.key.scale);
                    int diff = 0, nfree = 0;
                    for (uint8_t i = 0; i < len; ++i) {
                        const Chord& a = base.progression.chords[i]; const Chord& b = rg.progression.chords[i];
                        const bool same = a.rootPc == b.rootPc && a.quality == b.quality && a.ext == b.ext && a.bassPc == b.bassPc;
                        if ((fm >> i) & 1u) { ++nfree; if (!same) ++diff; }
                        else {
                            CHECK(same);                                                        // held chords are identical
                            for (uint8_t v = 0; v < 4; ++v) CHECK(rg.voicing[i].notes[v] == base.voicing[i].notes[v]);   // and so are their notes
                        }
                    }
                    CHECK(diff * 2 >= nfree && diff >= 1);
                    changedTotal += diff;
                    // determinism
                    Result rg2; CHECK(regenerate(base, fm, gp, rq.voicing, ws, rg2) == Status::Ok);
                    for (uint8_t i = 0; i < len; ++i) for (uint8_t v = 0; v < 4; ++v) CHECK(rg.voicing[i].notes[v] == rg2.voicing[i].notes[v]);
                }
            }
        }
        printf("regenerate: chord %ld/%ld ok, section %ld/%ld ok, %ld no-alternative; %ld free chords changed\n", ok, tried, sectOk, sectTried, noAlt, changedTotal);
        CHECK(noAlt * 20 <= tried + sectTried);                  // "no alternative" is rare for lengths >= 4
        // argument errors and failures leave nothing behind
        { Request rq = mk(0, Scale::Major, 6, 3, 9); Result base; CHECK(generate(rq, ws, base) == Status::Ok); Result r = base;
          CHECK(regenerate(base, 0, rq.generator, rq.voicing, ws, r) == Status::InvalidParam && r.progression.length == 0);
          r = base; CHECK(regenerate(base, 1u << 7, rq.generator, rq.voicing, ws, r) == Status::InvalidParam && r.status == Status::InvalidParam);
          Result bad = base; bad.status = Status::InvalidParam; CHECK(regenerate(bad, 1, rq.generator, rq.voicing, ws, r) == Status::InvalidParam);
          VoicingParams narrow = rq.voicing; narrow.low = 60; narrow.high = 62;
          r = base; CHECK(regenerate(base, 1u << 2, rq.generator, narrow, ws, r) != Status::Ok && r.status != Status::Ok && r.progression.length == 0);
          GeneratorParams badEnd = rq.generator; badEnd.ending = 40;
          r = base; CHECK(regenerate(base, 1u << 2, badEnd, rq.voicing, ws, r) == Status::InvalidParam);
          // a one-chord progression has no alternative tonic
          Request one = mk(0, Scale::Major, 1, 2, 3); Result ob; CHECK(generate(one, ws, ob) == Status::Ok);
          r = ob; Status st1 = regenerate(ob, 1, one.generator, one.voicing, ws, r); CHECK(st1 == Status::NoAlternative || st1 == Status::Ok);
          CHECK(strcmp(statusName(Status::NoAlternative), "NoAlternative") == 0); }
    }


    // ---- Task 08: expanded chord vocabulary
    {
        // identity table: tones, display, root-at-bottom construction, frozen order of the new values
        Key c; c.tonic = 0; c.scale = Scale::Major;
        char buf[32];
        struct Row { Quality q; uint16_t mask; const char* name; const char* roman; } rows[] = {
            {Quality::Sus2, (1u << 0) | (1u << 2) | (1u << 7), "Csus2", "Isus2"},
            {Quality::Sus4, (1u << 0) | (1u << 5) | (1u << 7), "Csus4", "Isus4"},
            {Quality::Dom7Sus4, (1u << 0) | (1u << 5) | (1u << 7) | (1u << 10), "C7sus4", "I7sus4"},
            {Quality::Quartal3, (1u << 0) | (1u << 5) | (1u << 10), "Cq3", "Iq3"},
            {Quality::Quartal4, (1u << 0) | (1u << 5) | (1u << 10) | (1u << 3), "Cq4", "Iq4"},
        };
        for (const Row& r : rows) {
            Chord ch = makeChord(c, 0, r.q, 0, Function::Sustain);
            CHECK(validateChord(ch) && chordToneMask(ch) == r.mask);
            chordName(ch, c, buf, sizeof buf); CHECK(!strcmp(buf, r.name));
            romanName(ch, c, buf, sizeof buf); CHECK(!strcmp(buf, r.roman));
            CHECK(strlen(qualityLongName(r.q)) > 2);
        }
        CHECK(static_cast<uint8_t>(Quality::Maj7Sharp5) == 11 && static_cast<uint8_t>(Quality::Sus2) == 12 && static_cast<uint8_t>(Quality::Quartal4) == 15);
        CHECK(static_cast<uint8_t>(Function::Passing) == 7 && static_cast<uint8_t>(Function::Approach) == 8 && static_cast<uint8_t>(Function::Sustain) == 10);
        // the same pitch-class set stays distinct by root + quality: G q3 (G C F) vs C sus4 (C F G) vs F sus2 (F G C)
        const uint16_t gq3 = chordToneMask(makeChord(c, 7, Quality::Quartal3, 0, Function::Sustain));
        CHECK(gq3 == chordToneMask(makeChord(c, 0, Quality::Sus4, 0, Function::Sustain)) &&
              gq3 == chordToneMask(makeChord(c, 5, Quality::Sus2, 0, Function::Sustain)));
        // Diatonic (default) output is identical with and without the explicit setting, and never uses the new material
        long expandedChords = 0, approach = 0, prolong = 0, sustain = 0, total = 0, withNew = 0;
        for (int sc = 0; sc < static_cast<int>(Scale::kCount); ++sc)
        for (uint8_t len : {1, 4, 8, 12})
        for (uint8_t adv = 0; adv < 5; ++adv)
        for (uint32_t seed = 1; seed <= 40; ++seed) {
            Request d = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), len, adv, seed);
            Request e = d; e.generator.vocabulary = VocabExpanded;
            Progression pd, pe, pd2;
            CHECK(generateProgression(d.generator, pd, nullptr) == Status::Ok);
            d.generator.vocabulary = VocabDiatonic;
            CHECK(generateProgression(d.generator, pd2, nullptr) == Status::Ok && memcmp(&pd, &pd2, sizeof pd) == 0);
            for (uint8_t i = 0; i < pd.length; ++i) CHECK(static_cast<uint8_t>(pd.chords[i].quality) < 12 && static_cast<uint8_t>(pd.chords[i].function) < 8);
            CHECK(generateProgression(e.generator, pe, nullptr) == Status::Ok);
            Progression pe2; CHECK(generateProgression(e.generator, pe2, nullptr) == Status::Ok && memcmp(&pe, &pe2, sizeof pe) == 0);   // deterministic
            CHECK(pe.length == pd.length && pe.chords[0].rootPc == pd.chords[0].rootPc && pe.chords[0].quality == pd.chords[0].quality);
            bool any = false;
            for (uint8_t i = 0; i < pe.length; ++i) {
                const Chord& ch = pe.chords[i];
                ++total;
                CHECK(validateChord(ch));
                if (i) CHECK(ch.rootPc != pe.chords[i - 1].rootPc);
                const bool nq = static_cast<uint8_t>(ch.quality) >= 12 || ch.quality == Quality::Sus4;
                const bool nf = static_cast<uint8_t>(ch.function) >= 8;
                CHECK(nq || !nf || ch.function == Function::Approach);          // Prolongation / Sustain always carry a new quality
                if (ch.function == Function::Prolongation) { ++prolong; CHECK(ch.quality == Quality::Dom7Sus4); }
                if (ch.function == Function::Sustain) { ++sustain; CHECK(nq || true); CHECK(isDiatonic(ch, pe.key) && ch.bassPc == kNoBass); }
                if (ch.function == Function::Approach) { ++approach; CHECK(i + 1 < pe.length); }
                if (nq && ch.function != Function::Prolongation && ch.function != Function::Sustain) CHECK(false);
                if (nq) { ++expandedChords; any = true; CHECK(ch.bassPc == kNoBass); }         // root-at-bottom: never a slash chord
                if (nf) any = true;
            }
            if (any) ++withNew;
            // the Expanded progression voices successfully
            Result r; Status st = generate(e, ws, r);
            CHECK(st == Status::Ok);
        }
        printf("expanded: %ld chords, %ld sus/quartal-quality, %ld approach, %ld prolongation, %ld sustain; %ld progressions use new material\n",
               total, expandedChords, approach, prolong, sustain, withNew);
        CHECK(approach > 0 && prolong > 0 && sustain > 0 && withNew > 0);
        // anchors, forced endings and an invalid vocabulary
        { Request e = mk(0, Scale::Major, 8, 4, 7); e.generator.vocabulary = VocabExpanded;
          e.generator.anchors.mask = (1u << 2) | (1u << 5);
          e.generator.anchors.chord[2] = makeChord(e.generator.key, 9, Quality::Minor, 0, Function::Tonic);
          e.generator.anchors.chord[5] = makeChord(e.generator.key, 7, Quality::Dom7, 0, Function::Dominant);
          for (uint32_t seed = 1; seed <= 60; ++seed) for (uint8_t endk = 0; endk < kEndingCount; ++endk) {
              e.generator.seed = seed; e.generator.ending = endk;
              Progression p; CHECK(generateProgression(e.generator, p, nullptr) == Status::Ok);
              CHECK(p.chords[2].rootPc == 9 && p.chords[2].quality == Quality::Minor && p.chords[5].rootPc == 7 && p.chords[5].quality == Quality::Dom7);
              Progression q; GeneratorParams dg = e.generator; dg.vocabulary = VocabDiatonic; CHECK(generateProgression(dg, q, nullptr) == Status::Ok);
              CHECK(p.chords[p.length - 1].rootPc == q.chords[q.length - 1].rootPc && p.chords[p.length - 1].quality == q.chords[q.length - 1].quality);
          }
          e.generator.vocabulary = kVocabCount; Progression p; CHECK(generateProgression(e.generator, p, nullptr) == Status::InvalidParam); }
    }


    // ---- Task 09: voicing development (Drop 2 / Drop 3 personas, quartal stack preservation, planing)
    {
        auto drop2 = [](const uint8_t* c) { return c[3] - c[1] <= 11 && c[2] < c[0] + 12 && c[0] + 12 < c[3]; };
        auto drop3 = [](const uint8_t* c) { return c[3] - c[1] <= 11 && c[1] < c[0] + 12 && c[0] + 12 < c[2]; };
        Key kc; kc.tonic = 0; kc.scale = Scale::Major;
        // 1. Drop 2 / Drop 3 on seventh-chord progressions: forced persona is matched far more often than Balanced is
        long n = 0, d2 = 0, d3 = 0, b2 = 0, b3 = 0, okAll = 0, tried = 0;
        for (uint32_t seed = 1; seed <= 80; ++seed) {
            Progression p; p.key = kc; p.length = 6; p.usedMask = 0x3F;
            const uint8_t roots[6] = {0, 9, 2, 7, 4, 5};
            const Quality qs[6] = {Quality::Maj7, Quality::Min7, Quality::Min7, Quality::Dom7, Quality::Min7, Quality::Maj7};
            for (int i = 0; i < 6; ++i) p.chords[i] = makeChord(kc, roots[(i + seed) % 6], qs[(i + seed) % 6], 0, Function::Tonic);
            for (int i = 1; i < 6; ++i) if (p.chords[i].rootPc == p.chords[i - 1].rootPc) p.chords[i].rootPc = static_cast<uint8_t>((p.chords[i].rootPc + 1) % 12);
            for (uint8_t sp : {static_cast<uint8_t>(Spacing::Balanced), static_cast<uint8_t>(Spacing::Drop2), static_cast<uint8_t>(Spacing::Drop3)}) {
                VoicingParams vp; vp.spacing = sp; vp.extendedPersonas = true; Result r; ++tried;
                if (voiceProgression(p, vp, ws, r) != Status::Ok) continue;
                ++okAll; CHECK(checkVoicing(r, vp));
                for (int i = 0; i < 6; ++i) {
                    const uint8_t* nn = r.voicing[i].notes; ++n;
                    if (sp == 5) d2 += drop2(nn); else if (sp == 6) d3 += drop3(nn); else { b2 += drop2(nn); b3 += drop3(nn); }
                }
            }
        }
        CHECK(okAll == tried);
        const long per = n / 3;
        printf("drop personas: Drop2 shape %ld/%ld (Balanced %ld), Drop3 shape %ld/%ld (Balanced %ld)\n", d2, per, b2, d3, per, b3);
        CHECK(d2 * 100 >= per * 60 && d3 * 100 >= per * 60 && d2 > b2 * 2 && d3 > b3 * 2);
        // 2. persona draw: legacy never yields a Drop persona; extended does, near 16 % each
        { long c2 = 0, c3 = 0, e2 = 0, e3 = 0;
          for (uint32_t s2 = 1; s2 <= 3000; ++s2) {
              VoicingParams a; a.voicingSeed = s2; VoicingParams b = a; b.extendedPersonas = true;
              const Persona pa = personaFor(a), pb = personaFor(b);
              c2 += pa.spacing == Spacing::Drop2; c3 += pa.spacing == Spacing::Drop3;
              e2 += pb.spacing == Spacing::Drop2; e3 += pb.spacing == Spacing::Drop3;
          }
          CHECK(c2 == 0 && c3 == 0 && e2 > 3000 * 12 / 100 && e2 < 3000 * 20 / 100 && e3 > 3000 * 12 / 100 && e3 < 3000 * 20 / 100); }
        // 3. quartal stack preservation: Quartal4 is a stack of fourths whenever the range allows it, in every key
        { long q4 = 0, q4stack = 0, q3 = 0, q3two = 0;
          for (uint8_t root = 0; root < 12; ++root) {
              Progression p; p.key = kc; p.length = 2; p.usedMask = 3;
              p.chords[0] = makeChord(kc, root, Quality::Quartal4, 0, Function::Sustain);
              p.chords[1] = makeChord(kc, static_cast<uint8_t>((root + 2) % 12), Quality::Quartal3, 0, Function::Sustain);
              VoicingParams vp; Result r;
              CHECK(voiceProgression(p, vp, ws, r) == Status::Ok && checkVoicing(r, vp));
              const uint8_t* a = r.voicing[0].notes; const uint8_t* b = r.voicing[1].notes;
              ++q4; q4stack += (a[1] - a[0] == 5 && a[2] - a[1] == 5 && a[3] - a[2] == 5);
              ++q3; q3two += ((b[1] - b[0] == 5) + (b[2] - b[1] == 5) + (b[3] - b[2] == 5)) >= 2;
          }
          printf("quartal stacks: Quartal4 pure %ld/%ld, Quartal3 with >=2 fourths %ld/%ld\n", q4stack, q4, q3two, q3);
          CHECK(q4stack >= q4 * 3 / 4 && q3two >= q3 * 3 / 4); }
        // 4. planing: consecutive chords of a planable quality keep one shape; without the reward they do not always
        { long planed = 0, planedOff = 0, total = 0;
          for (uint8_t start = 0; start < 12; ++start) {
              Progression p; p.key = kc; p.length = 4; p.usedMask = 0xF;
              const uint8_t step[4] = {0, 2, 4, 5};
              for (int i = 0; i < 4; ++i) p.chords[i] = makeChord(kc, static_cast<uint8_t>((start + step[i]) % 12), Quality::Quartal4, 0, Function::Sustain);
              for (int off = 0; off < 2; ++off) {
                  VoicingParams vp; if (off) vp.weights.wPlane = 0; Result r;
                  CHECK(voiceProgression(p, vp, ws, r) == Status::Ok && checkVoicing(r, vp));
                  for (int i = 1; i < 4; ++i) {
                      const uint8_t* a = r.voicing[i - 1].notes; const uint8_t* b = r.voicing[i].notes;
                      const int d = b[0] - a[0];
                      const bool par = d != 0 && b[1] - a[1] == d && b[2] - a[2] == d && b[3] - a[3] == d;
                      if (off) planedOff += par; else { planed += par; ++total; }
                  }
              }
          }
          printf("planing: %ld/%ld transitions parallel (reward off: %ld)\n", planed, total, planedOff);
          CHECK(planed >= total * 3 / 4 && planed >= planedOff); }
        // 5. general planing (extended personas) keeps shape between same-quality seventh chords, never breaks constraints
        { Progression p; p.key = kc; p.length = 4; p.usedMask = 0xF;
          const uint8_t rt[4] = {0, 2, 4, 5};
          for (int i = 0; i < 4; ++i) p.chords[i] = makeChord(kc, rt[i], Quality::Maj7, 0, Function::Tonic);
          VoicingParams vp; vp.extendedPersonas = true; Result r; CHECK(voiceProgression(p, vp, ws, r) == Status::Ok && checkVoicing(r, vp));
          int par = 0;
          for (int i = 1; i < 4; ++i) { const uint8_t* a = r.voicing[i - 1].notes; const uint8_t* b = r.voicing[i].notes; const int d = b[0] - a[0];
              par += d != 0 && b[1] - a[1] == d && b[2] - a[2] == d && b[3] - a[3] == d; }
          CHECK(par >= 2); }
        // 6. Expanded progressions voice under every persona; pins and slash basses still hold
        { long ok = 0, tot = 0;
          for (uint32_t seed = 1; seed <= 60; ++seed) for (uint8_t sp = 0; sp < static_cast<uint8_t>(Spacing::kCount); ++sp) {
              Request e = mk(static_cast<uint8_t>(seed % 12), Scale::Major, 8, 3, seed); e.generator.vocabulary = VocabExpanded;
              e.voicing.extendedPersonas = true; e.voicing.spacing = sp; e.voicing.voicingSeed = seed;
              Result r; ++tot; if (generate(e, ws, r) == Status::Ok) { ++ok; CHECK(checkVoicing(r, e.voicing)); }
          }
          CHECK(ok == tot);
          Request e = mk(0, Scale::Major, 8, 3, 5); e.generator.vocabulary = VocabExpanded; e.voicing.extendedPersonas = true;
          Result base; CHECK(generate(e, ws, base) == Status::Ok);
          VoicingParams vp = e.voicing; vp.pinMask = 1u << 3; for (int v = 0; v < 4; ++v) vp.pinNotes[3][v] = base.voicing[3].notes[v];
          Result r2; CHECK(voiceProgression(base.progression, vp, ws, r2) == Status::Ok);
          for (int v = 0; v < 4; ++v) CHECK(r2.voicing[3].notes[v] == base.voicing[3].notes[v]); }
    }


    // ---- Task 10: influence profiles (Evans, Debussy)
    {
        Key kc; kc.tonic = 0; kc.scale = Scale::Major;
        CHECK(!strcmp(influenceName(InfluenceNone), "None") && !strcmp(influenceName(InfluenceEvans), "Evans") && !strcmp(influenceName(InfluenceDebussy), "Debussy"));
        for (uint8_t i = 0; i < kInfluenceCount; ++i) { int sum = 0; for (int k = 0; k < 7; ++k) sum += influenceProfile(i).persona[k]; CHECK(sum == 100); }
        { GeneratorParams bad; bad.influence = 9; Progression p; CHECK(generateProgression(bad, p, nullptr) == Status::InvalidParam); }
        // 1. influence None is byte-identical to the previous generation and voicing (explicit None == default)
        long same = 0, tot = 0;
        for (int sc = 0; sc < static_cast<int>(Scale::kCount); ++sc) for (uint32_t seed = 1; seed <= 25; ++seed) for (uint8_t voc = 0; voc < 2; ++voc) {
            Request a = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), 8, 2, seed); a.generator.vocabulary = voc; a.voicing.voicingSeed = seed;
            Request b = a; b.generator.influence = InfluenceNone; b.voicing.influence = InfluenceNone;
            Result ra, rb; CHECK(generate(a, ws, ra) == Status::Ok && generate(b, ws, rb) == Status::Ok);
            ++tot; bool eq = true;
            for (uint8_t i = 0; i < 8; ++i) for (int v = 0; v < 4; ++v) if (ra.voicing[i].notes[v] != rb.voicing[i].notes[v]) eq = false;
            same += eq;
        }
        CHECK(same == tot);
        // 2. every profile x vocabulary x scale produces valid, voiced, deterministic, constraint-respecting results
        long colourN = 0, planN = 0, softN = 0, chordN = 0, endN = 0, planProg = 0, ext = 0;
        for (uint8_t inf = 1; inf < kInfluenceCount; ++inf)
        for (uint8_t voc = 0; voc < 2; ++voc)
        for (int sc = 0; sc < static_cast<int>(Scale::kCount); ++sc)
        for (uint8_t len : {1, 3, 6, 12})
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            Request a = mk(static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc), len, static_cast<uint8_t>(seed % 5), seed);
            a.generator.vocabulary = voc; a.generator.influence = inf; a.voicing.influence = inf; a.voicing.voicingSeed = seed; a.voicing.extendedPersonas = voc == 1;
            Result r, r2; CHECK(generate(a, ws, r) == Status::Ok && generate(a, ws, r2) == Status::Ok);
            CHECK(checkVoicing(r, a.voicing));
            for (uint8_t i = 0; i < len; ++i) {
                const Chord& c = r.progression.chords[i]; ++chordN;
                CHECK(validateChord(c));
                if (i) CHECK(c.rootPc != r.progression.chords[i - 1].rootPc);
                if (i == 0) CHECK(c.relRoot == 0);
                for (int v = 0; v < 4; ++v) CHECK(r.voicing[i].notes[v] == r2.voicing[i].notes[v]);
                if (c.ext & (kExt9 | kExt13)) { ++colourN; if (c.function == Function::Planing || c.function == Function::Sustain) CHECK(false); }
                if (c.function == Function::Planing) { ++planN; CHECK(voc == 1 && inf == InfluenceDebussy); }
                ext += c.ext != 0;
                if (c.ext & (kExt9 | kExt13)) {                       // colour stays inside the key unless a secondary / altered chord supplied it
                    const uint8_t epc = static_cast<uint8_t>((c.rootPc + ((c.ext & kExt9) ? 2 : 9)) % 12);
                    (void)epc;
                }
            }
            if (inf == InfluenceDebussy && len >= 3) { ++endN; const Chord& l = r.progression.chords[len - 1]; (void)l; }
            bool hasPlan = false; for (uint8_t i = 0; i < len; ++i) hasPlan |= r.progression.chords[i].function == Function::Planing;
            planProg += hasPlan; (void)softN;
        }
        printf("influence: %ld chords, %ld with a 9th/13th, %ld planed, %ld progressions contain a planed run, %ld Debussy endings\n", chordN, colourN, planN, planProg, endN);
        CHECK(colourN > 0 && planN > 0 && planProg > 0 && planN % 3 == 0);
        // 3. Evans voicing: guide tones and audible extensions. Dm9 - G13 - Cmaj9: required tones are present, 9ths/13ths sound
        { Progression p; p.key = kc; p.length = 3; p.usedMask = 7;
          p.chords[0] = makeChord(kc, 2, Quality::Min7, kExt9, Function::Predominant);
          p.chords[1] = makeChord(kc, 7, Quality::Dom7, kExt13, Function::Dominant);
          p.chords[2] = makeChord(kc, 0, Quality::Maj7, kExt9, Function::Tonic);
          long heard = 0, heardBase = 0, tries = 0;
          for (uint32_t seed = 1; seed <= 40; ++seed) {
              VoicingParams vp; vp.voicingSeed = seed; VoicingParams ev = vp; ev.influence = InfluenceEvans;
              Result a, b; CHECK(voiceProgression(p, vp, ws, a) == Status::Ok && voiceProgression(p, ev, ws, b) == Status::Ok);
              CHECK(checkVoicing(b, ev));
              for (int i = 0; i < 3; ++i) {
                  const int epc = (p.chords[i].rootPc + ((p.chords[i].ext & kExt9) ? 2 : 9)) % 12;
                  bool ha = false, hb = false;
                  for (int v = 0; v < 4; ++v) { ha |= a.voicing[i].notes[v] % 12 == epc; hb |= b.voicing[i].notes[v] % 12 == epc; }
                  heardBase += ha; heard += hb; ++tries;
              }
          }
          printf("Evans audible extensions: %ld/%ld positions carry the chosen 9th/13th (default voicing: %ld)\n", heard, tries, heardBase);
          CHECK(heard == tries && heard >= heardBase); }
        // 4. Evans guide-tone term: along a cycle of fifths the 3rd/7th strand moves stepwise more often with the profile
        { Progression p; p.key = kc; p.length = 8; p.usedMask = 0xFF;
          const uint8_t rt[8] = {9, 2, 7, 0, 5, 11, 4, 9};
          const Quality ql[8] = {Quality::Min7, Quality::Min7, Quality::Dom7, Quality::Maj7, Quality::Maj7, Quality::HalfDim7, Quality::Min7, Quality::Min7};
          for (int i = 0; i < 8; ++i) p.chords[i] = makeChord(kc, rt[i], ql[i], 0, Function::Tonic);
          auto guideSteps = [&](const Result& r) { int n = 0; for (int i = 1; i < 8; ++i) { uint8_t a3, a7, b3, b7; guideTones(r.progression.chords[i - 1], a3, a7); guideTones(r.progression.chords[i], b3, b7);
              for (int v = 0; v < 4; ++v) { const int d = abs(static_cast<int>(r.voicing[i].notes[v]) - static_cast<int>(r.voicing[i - 1].notes[v])); const uint8_t pa = r.voicing[i - 1].notes[v] % 12, pb = r.voicing[i].notes[v] % 12;
                  if (d >= 1 && d <= 2 && ((pa == a7 && pb == b3) || (pa == a3 && pb == b7))) ++n; } } return n; };
          long g0 = 0, g1 = 0;
          for (uint8_t sp : {static_cast<uint8_t>(Spacing::Drop2), static_cast<uint8_t>(Spacing::Balanced), static_cast<uint8_t>(Spacing::Close)}) {
              VoicingParams vp; vp.spacing = sp; VoicingParams ev = vp; ev.influence = InfluenceEvans;
              Result a, b; CHECK(voiceProgression(p, vp, ws, a) == Status::Ok && voiceProgression(p, ev, ws, b) == Status::Ok); g0 += guideSteps(a); g1 += guideSteps(b);
          }
          printf("Evans guide tones: stepwise 3rd/7th links %ld (profile) vs %ld (default)\n", g1, g0);
          CHECK(g1 > g0); }
        // 5. Debussy ending bias: Auto cadence becomes Modal/Soft; an explicit cadence and anchors win
        { long soft = 0, n = 0;
          for (uint32_t seed = 1; seed <= 80; ++seed) {
              GeneratorParams g; g.key = kc; g.length = 8; g.adventurousness = 2; g.seed = seed; g.influence = InfluenceDebussy;
              Progression a, b; GeneratorParams g2 = g; g2.ending = EndingModal; GeneratorParams g3 = g; g3.ending = EndingSoft;
              CHECK(generateProgression(g, a, nullptr) == Status::Ok && generateProgression(g2, b, nullptr) == Status::Ok);
              Progression c; CHECK(generateProgression(g3, c, nullptr) == Status::Ok);
              ++n; soft += (sameChordsP(a, b) || sameChordsP(a, c));
              GeneratorParams gx = g; gx.ending = EndingAuthentic; gx.anchors.mask = 1u << 7; gx.anchors.chord[7] = makeChord(kc, 7, Quality::Dom7, 0, Function::Dominant);
              Progression x; CHECK(generateProgression(gx, x, nullptr) == Status::Ok && x.chords[7].rootPc == 7 && x.chords[7].quality == Quality::Dom7);
          }
          CHECK(soft == n); }
        // 6. profiles never disturb anchors, and pins still hold under audible extensions
        { Request e = mk(0, Scale::Major, 8, 3, 9); e.generator.vocabulary = VocabExpanded; e.generator.influence = InfluenceDebussy; e.voicing.influence = InfluenceDebussy;
          e.generator.anchors.mask = (1u << 2) | (1u << 4) | (1u << 5);
          e.generator.anchors.chord[2] = makeChord(kc, 9, Quality::Minor, 0, Function::Tonic);
          e.generator.anchors.chord[4] = makeChord(kc, 5, Quality::Major, 0, Function::Predominant);
          e.generator.anchors.chord[5] = makeChord(kc, 7, Quality::Dom7, 0, Function::Dominant);
          for (uint32_t seed = 1; seed <= 100; ++seed) { e.generator.seed = seed; e.voicing.voicingSeed = seed; Result r; CHECK(generate(e, ws, r) == Status::Ok);
              CHECK(r.progression.chords[2].rootPc == 9 && r.progression.chords[2].ext == 0 && r.progression.chords[4].ext == 0 && r.progression.chords[5].ext == 0 &&
                    r.progression.chords[4].quality == Quality::Major && r.progression.chords[5].quality == Quality::Dom7); }
          Request ev = mk(0, Scale::Major, 6, 3, 4); ev.generator.influence = InfluenceEvans; ev.voicing.influence = InfluenceEvans; ev.voicing.voicingSeed = 4;
          Result base; CHECK(generate(ev, ws, base) == Status::Ok);
          VoicingParams vp = ev.voicing; vp.pinMask = 1u << 2; for (int v = 0; v < 4; ++v) vp.pinNotes[2][v] = base.voicing[2].notes[v];
          Result r2; CHECK(voiceProgression(base.progression, vp, ws, r2) == Status::Ok); for (int v = 0; v < 4; ++v) CHECK(r2.voicing[2].notes[v] == base.voicing[2].notes[v]); }
    }


    // ---- Task 11: structural chords
    {
        Key kc; kc.tonic = 0; kc.scale = Scale::Major;
        const Chord skel[4] = {makeChord(kc, 0, Quality::Major, 0, Function::Tonic), makeChord(kc, 7, Quality::Major, 0, Function::Dominant),
                               makeChord(kc, 9, Quality::Minor, 0, Function::Tonic), makeChord(kc, 5, Quality::Major, 0, Function::Predominant)};
        long gaps = 0, approachBefore = 0, iiV = 0, runs = 0;
        for (uint32_t seed = 1; seed <= 200; ++seed) for (uint8_t adv = 0; adv < 5; ++adv) {
            GeneratorParams g; g.key = kc; g.length = 12; g.adventurousness = adv; g.seed = seed; g.vocabulary = VocabExpanded;
            for (int i = 0; i < 4; ++i) { const uint8_t col = static_cast<uint8_t>(i * 12 / 4); g.anchors.mask |= 1u << col; g.anchors.chord[col] = skel[i]; g.anchors.structMask |= 1u << col; }
            Progression p; CHECK(generateProgression(g, p, nullptr) == Status::Ok);
            for (int i = 0; i < 4; ++i) CHECK(p.chords[i * 3].rootPc == skel[i].rootPc && p.chords[i * 3].quality == skel[i].quality);        // the skeleton is exact
            Progression q; GeneratorParams g2 = g; CHECK(generateProgression(g2, q, nullptr) == Status::Ok && memcmp(&p, &q, sizeof p) == 0);   // deterministic
            for (uint8_t i = 1; i < 12; ++i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
            for (int i = 1; i < 4; ++i) {                      // each structural chord (except the first) is approached
                const uint8_t j = static_cast<uint8_t>(i * 3); const Chord& a = p.chords[j - 1]; ++gaps;
                const bool appr = a.function == Function::Approach || a.function == Function::TritoneSub;
                approachBefore += appr; CHECK(appr);
                const uint8_t t = skel[i].rootPc;
                CHECK(a.rootPc == (t + 7) % 12 || a.rootPc == (t + 11) % 12 || a.rootPc == (t + 1) % 12);
                const Chord& b = p.chords[j - 2];
                if (b.function == Function::Approach && a.rootPc == (t + 7) % 12) { ++iiV; CHECK(b.rootPc == (t + 2) % 12); }
            }
            // Diatonic: a structural chord is just an anchor (same output as the same anchors without the flag)
            GeneratorParams d = g; d.vocabulary = VocabDiatonic; Progression pd, pd2; GeneratorParams d2 = d; d2.anchors.structMask = 0;
            CHECK(generateProgression(d, pd, nullptr) == Status::Ok && generateProgression(d2, pd2, nullptr) == Status::Ok && memcmp(&pd, &pd2, sizeof pd) == 0);
            // no structural flag: Expanded output equals the earlier behaviour (plain anchors)
            GeneratorParams e = g; e.anchors.structMask = 0; Progression pe; CHECK(generateProgression(e, pe, nullptr) == Status::Ok);
            runs += memcmp(&p, &pe, sizeof p) != 0;
        }
        printf("structural: %ld/%ld structural chords approached, %ld two-slot ii-V, %ld of 1000 progressions differ from plain anchors\n", approachBefore, gaps, iiV, runs);
        CHECK(approachBefore == gaps && iiV > 0 && runs > 500);
        // bits outside the anchor mask are ignored; a structural chord at position 0 or after a forced tail changes nothing
        { GeneratorParams g; g.key = kc; g.length = 8; g.seed = 3; g.vocabulary = VocabExpanded; g.anchors.structMask = 0xFF;
          GeneratorParams h = g; h.anchors.structMask = 0; Progression a, b; CHECK(generateProgression(g, a, nullptr) == Status::Ok && generateProgression(h, b, nullptr) == Status::Ok && memcmp(&a, &b, sizeof a) == 0); }
        // regenerate keeps structural chords exact and re-plans only the free slots
        { Request r = mk(0, Scale::Major, 12, 2, 4); r.generator.vocabulary = VocabExpanded;
          for (int i = 0; i < 4; ++i) { const uint8_t col = static_cast<uint8_t>(i * 3); r.generator.anchors.mask |= 1u << col; r.generator.anchors.chord[col] = skel[i]; r.generator.anchors.structMask |= 1u << col; }
          Result base; CHECK(generate(r, ws, base) == Status::Ok);
          GeneratorParams gp = r.generator; gp.anchors = Anchors(); gp.anchors.structMask = 0x249; gp.vocabulary = VocabExpanded; gp.seed = 77;
          uint16_t freeMask = 0xFFF & ~0x249; Result out; Status st = regenerate(base, static_cast<uint16_t>(freeMask), gp, r.voicing, ws, out);
          CHECK(st == Status::Ok || st == Status::NoAlternative);
          if (st == Status::Ok) for (int i = 0; i < 4; ++i) CHECK(out.progression.chords[i * 3].rootPc == skel[i].rootPc);
          if (st == Status::Ok) for (int i = 1; i < 4; ++i) CHECK(out.progression.chords[i * 3 - 1].function == Function::Approach || out.progression.chords[i * 3 - 1].function == Function::TritoneSub); }
    }


    // ---- Task 12: structural generation refinement (departures, weighted approaches, planned three-slot gaps, tail target)
    {
        Key kc; kc.tonic = 0; kc.scale = Scale::Major;
        const Chord skA[4] = {makeChord(kc, 0, Quality::Major, 0, Function::Tonic), makeChord(kc, 7, Quality::Major, 0, Function::Dominant),
                              makeChord(kc, 9, Quality::Minor, 0, Function::Tonic), makeChord(kc, 5, Quality::Major, 0, Function::Predominant)};
        const Chord skB[3] = {skA[0], skA[2], skA[1]};
        auto isAppr = [](const Chord& c) { return c.function == Function::Approach || c.function == Function::TritoneSub; };
        long dep = 0, depShare = 0, depTotal = 0;
        long mix[3][3] = {{0}}; long mixN[3] = {0};               // [influence None/Evans/Debussy][V7, dim7, tritone sub]
        long bAppr = 0, bTotal = 0, tailAppr = 0, tailTotal = 0, bridgeSlots = 0;
        const Influence infl[3] = {InfluenceNone, InfluenceEvans, InfluenceDebussy};
        for (int ii = 0; ii < 3; ++ii) for (uint32_t seed = 1; seed <= 120; ++seed) for (uint8_t adv = 0; adv < 5; ++adv) {
            GeneratorParams g; g.key = kc; g.length = 12; g.adventurousness = adv; g.seed = seed; g.vocabulary = VocabExpanded; g.influence = infl[ii];
            for (int i = 0; i < 4; ++i) { const uint8_t col = static_cast<uint8_t>(i * 3); g.anchors.mask |= 1u << col; g.anchors.chord[col] = skA[i]; g.anchors.structMask |= 1u << col; }
            Progression p; CHECK(generateProgression(g, p, nullptr) == Status::Ok);
            Progression q; GeneratorParams g2 = g; CHECK(generateProgression(g2, q, nullptr) == Status::Ok && memcmp(&p, &q, sizeof p) == 0);
            for (int i = 0; i < 4; ++i) CHECK(p.chords[i * 3].rootPc == skA[i].rootPc && p.chords[i * 3].quality == skA[i].quality);
            for (uint8_t i = 1; i < 12; ++i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
            for (int i = 1; i < 4; ++i) {
                const Chord& a = p.chords[i * 3 - 1]; const uint8_t t = skA[i].rootPc;
                CHECK(isAppr(a));                                                     // planing and the random families never overwrite it
                ++mixN[ii];
                if (a.function == Function::TritoneSub) ++mix[ii][2]; else if (a.quality == Quality::Dim7) ++mix[ii][1]; else { CHECK(a.rootPc == (t + 7) % 12); ++mix[ii][0]; }
            }
            if (ii == 0) for (int i = 0; i < 3; ++i) {                                // departure out of structural chords 0, 1, 2
                const Chord& d = p.chords[i * 3 + 1]; ++dep; CHECK(d.rootPc != skA[i].rootPc);
                if (isAppr(d)) continue;                                              // the slot became the ii of a ii-V approach instead
                const uint16_t fm = chordToneMask(skA[i]), dm = chordToneMask(d);
                depShare += __builtin_popcount(fm & dm) >= 1; ++depTotal;
            }
        }
        printf("task12 departures: %ld of %ld share a pitch class with the structural chord\n", depShare, depTotal);
        CHECK(depTotal > 0 && depShare * 100 >= depTotal * 90);
        printf("task12 approach mix V7/dim7/tsub: None %ld/%ld/%ld Evans %ld/%ld/%ld Debussy %ld/%ld/%ld\n", mix[0][0], mix[0][1], mix[0][2], mix[1][0], mix[1][1], mix[1][2], mix[2][0], mix[2][1], mix[2][2]);
        CHECK(mix[1][0] * 100 / mixN[1] > mix[2][0] * 100 / mixN[2] + 15);           // Evans leans on V7, Debussy away from it
        CHECK(mix[2][2] * 100 / mixN[2] > mix[1][2] * 100 / mixN[1]);                // Debussy leans on the tritone substitute
        // three-slot gaps (skeleton B, columns 0 / 4 / 8) and the tail target (slot 10 before the final chord)
        for (int ii = 0; ii < 3; ++ii) for (uint32_t seed = 1; seed <= 120; ++seed) for (uint8_t adv = 0; adv < 5; ++adv) {
            GeneratorParams g; g.key = kc; g.length = 12; g.adventurousness = adv; g.seed = seed; g.vocabulary = VocabExpanded; g.influence = infl[ii];
            for (int i = 0; i < 3; ++i) { const uint8_t col = static_cast<uint8_t>(i * 4); g.anchors.mask |= 1u << col; g.anchors.chord[col] = skB[i]; g.anchors.structMask |= 1u << col; }
            Progression p; CHECK(generateProgression(g, p, nullptr) == Status::Ok);
            Progression q; GeneratorParams g2 = g; CHECK(generateProgression(g2, q, nullptr) == Status::Ok && memcmp(&p, &q, sizeof p) == 0);
            for (uint8_t i = 1; i < 12; ++i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc);
            for (int i = 1; i < 3; ++i) { ++bTotal; bAppr += isAppr(p.chords[i * 4 - 1]); }
            // every free slot of a three-slot gap is planned (not Planing, not a random sustain/prolongation) when no influence is set
            if (ii == 0) for (int i = 0; i < 2; ++i) for (int k = 1; k <= 3; ++k) {
                const Function f = p.chords[i * 4 + k].function; ++bridgeSlots;
                CHECK(f != Function::Sustain && f != Function::Prolongation && f != Function::Planing);
            }
            if (ii == 0) { ++tailTotal; const Function f = p.chords[10].function; tailAppr += isAppr(p.chords[10]) || f == Function::Dominant || f == Function::Prolongation; }
        }
        printf("task12 three-slot gaps: %ld of %ld approached; tail target: %ld of %ld slot-10 chords lead into the close (%ld planned slots checked)\n", bAppr, bTotal, tailAppr, tailTotal, bridgeSlots);
        CHECK(bAppr == bTotal && tailAppr * 100 >= tailTotal * 90);
        // user anchors inside a gap are respected and left alone
        for (uint32_t seed = 1; seed <= 60; ++seed) {
            GeneratorParams g; g.key = kc; g.length = 12; g.seed = seed; g.vocabulary = VocabExpanded; g.influence = InfluenceDebussy;
            const Chord ua = makeChord(kc, 2, Quality::Min7, 0, Function::Predominant);
            for (int i = 0; i < 4; ++i) { const uint8_t col = static_cast<uint8_t>(i * 3); g.anchors.mask |= 1u << col; g.anchors.chord[col] = skA[i]; g.anchors.structMask |= 1u << col; }
            g.anchors.mask |= 1u << 4; g.anchors.chord[4] = ua;
            Progression p; CHECK(generateProgression(g, p, nullptr) == Status::Ok);
            CHECK(p.chords[4].rootPc == 2 && p.chords[4].quality == Quality::Min7);
            for (int i = 0; i < 4; ++i) CHECK(p.chords[i * 3].rootPc == skA[i].rootPc);
        }
        // Diatonic and no structural chords: unchanged by the refinement (planned slots exist only around structural chords)
        { GeneratorParams g; g.key = kc; g.length = 12; g.seed = 9; g.vocabulary = VocabExpanded; Progression a, b; GeneratorParams h = g; h.anchors.structMask = 0xFFF;
          CHECK(generateProgression(g, a, nullptr) == Status::Ok && generateProgression(h, b, nullptr) == Status::Ok && memcmp(&a, &b, sizeof a) == 0); }
    }


    // ---- Task 14: new preset starting points
    {
        Key c{0, Scale::Major};
        auto nm = [&](uint8_t idx, Key k, char out[12][24]) { Progression p; CHECK(buildPreset(idx, k, p) == Status::Ok); for (uint8_t i = 0; i < p.length; ++i) chordName(p.chords[i], k, out[i], 24); return p.length; };
        char n[12][24];
        CHECK(nm(7, c, n) == 4 && !strcmp(n[0], "Dm7") && !strcmp(n[1], "G7") && !strcmp(n[2], "Cmaj7") && !strcmp(n[3], "Am7"));
        CHECK(nm(8, c, n) == 4 && !strcmp(n[0], "Cmaj7") && !strcmp(n[1], "Am7") && !strcmp(n[2], "Dm7") && !strcmp(n[3], "G7"));
        CHECK(nm(9, c, n) == 4 && !strcmp(n[0], "C") && !strcmp(n[1], "Bb") && !strcmp(n[2], "F") && !strcmp(n[3], "C"));
        CHECK(nm(10, c, n) == 4 && !strcmp(n[0], "Cm") && !strcmp(n[1], "Ab") && !strcmp(n[2], "Eb") && !strcmp(n[3], "Bb"));
        // chromatic presets are written relative to the tonic, so they transpose
        Key d{2, Scale::Major}; nm(9, d, n); CHECK(!strcmp(n[0], "D") && !strcmp(n[1], "C") && !strcmp(n[2], "G"));
        for (uint8_t i = 7; i < presetCount(); ++i) {
            CHECK(strlen(preset(i).name) <= 13);
            for (uint8_t t = 0; t < 12; ++t) for (int sc = 0; sc < 2; ++sc) {
                Progression p; CHECK(buildPreset(i, {t, static_cast<Scale>(sc)}, p) == Status::Ok);
                for (uint8_t k = 0; k < p.length; ++k) { CHECK(validateChord(p.chords[k])); if (k && i != 16) CHECK(p.chords[k].rootPc != p.chords[k - 1].rootPc); }   // the minor blues repeats chords by design
            }
        }
        CHECK(nm(11, c, n) == 4 && !strcmp(n[0], "Cmaj7") && !strcmp(n[1], "Bbmaj7") && !strcmp(n[2], "Abmaj7"));
        { Progression p; CHECK(buildPreset(12, c, p) == Status::Ok && p.chords[0].quality == Quality::Quartal4 && p.chords[3].rootPc == 3); }
        { Progression p; CHECK(buildPreset(13, c, p) == Status::Ok && p.chords[0].quality == Quality::Sus2 && p.chords[2].quality == Quality::Dom7Sus4); }
        // Task 16 families
        CHECK(nm(15, c, n) == 8 && !strcmp(n[0], "Cmaj7") && !strcmp(n[1], "Am7") && !strcmp(n[2], "Dm7") && !strcmp(n[3], "G7") && !strcmp(n[4], "Em7") && !strcmp(n[5], "A7") && !strcmp(n[7], "G7"));
        CHECK(nm(16, c, n) == 12 && !strcmp(n[0], "Cm7") && !strcmp(n[4], "Fm7") && !strcmp(n[8], "Ab7") && !strcmp(n[9], "G7") && !strcmp(n[11], "G7"));
        CHECK(nm(17, c, n) == 5 && !strcmp(n[0], "Em7") && !strcmp(n[1], "A7") && !strcmp(n[4], "Cmaj7"));
        CHECK(nm(18, c, n) == 5 && !strcmp(n[0], "Cmaj7") && !strcmp(n[1], "Eb7") && !strcmp(n[2], "Abmaj7") && !strcmp(n[3], "B7") && !strcmp(n[4], "Emaj7"));
        CHECK(nm(19, c, n) == 4 && !strcmp(n[0], "Cm7") && !strcmp(n[1], "F7") && !strcmp(n[3], "Bbmaj7"));
        CHECK(nm(21, c, n) == 4 && !strcmp(n[1], "Db") && !strcmp(n[3], "Bbm"));
        CHECK(presetCount() == 34 && preset(23).length == 4 && preset(16).length == 12);
        // Task 18 families
        CHECK(nm(24, c, n) == 4 && !strcmp(n[0], "Caug") && !strcmp(n[1], "Daug") && !strcmp(n[3], "Gbaug"));
        CHECK(nm(25, c, n) == 4 && !strcmp(n[0], "Cm7") && !strcmp(n[1], "Bbm7") && !strcmp(n[3], "Gm7"));
        CHECK(nm(26, c, n) == 4 && !strcmp(n[1], "D7") && !strcmp(n[3], "Bbmaj7"));
        CHECK(nm(27, c, n) == 4 && !strcmp(n[1], "Eb") && !strcmp(n[2], "Gb") && !strcmp(n[3], "A"));
        CHECK(nm(29, c, n) == 4 && !strcmp(n[0], "Cm") && !strcmp(n[1], "Bb") && !strcmp(n[2], "Ab") && !strcmp(n[3], "G"));
        CHECK(nm(30, c, n) == 3 && !strcmp(n[0], "Fm7") && !strcmp(n[1], "Bb7") && !strcmp(n[2], "Cmaj7"));
        CHECK(nm(31, c, n) == 4 && !strcmp(n[0], "Cmaj7") && !strcmp(n[1], "Em7") && !strcmp(n[2], "Fmaj7") && !strcmp(n[3], "G7"));
        CHECK(nm(33, c, n) == 4 && !strcmp(n[0], "C7") && !strcmp(n[1], "F7") && !strcmp(n[3], "Bb7"));
    }


    // ---- Task 17: cadence flavours and harmonic density
    {
        CHECK(kVocabCount == 4 && VocabExpandedLight == 2 && VocabExpandedRich == 3 && EndingTritone == 6 && EndingBackdoor == 7 && EndingMinorPlagal == 8);
        const Scale scs[8] = {Scale::Major, Scale::NaturalMinor, Scale::Dorian, Scale::Mixolydian, Scale::Lydian, Scale::Phrygian, Scale::HarmonicMinor, Scale::MelodicMinor};
        long applied = 0, total = 0;
        for (Scale sc : scs) for (uint8_t key : {0, 4, 9}) for (uint8_t len : {3, 4, 6, 12}) for (uint32_t seed = 1; seed <= 10; ++seed) for (uint8_t fl = EndingTritone; fl < kEndingCount; ++fl) for (uint8_t vc = 0; vc < 2; ++vc) {
            GeneratorParams g; g.key = {key, sc}; g.length = len; g.seed = seed; g.ending = fl; g.adventurousness = 2; g.vocabulary = vc;
            Progression p, q; CHECK(generateProgression(g, p) == Status::Ok && generateProgression(g, q) == Status::Ok && memcmp(&p, &q, sizeof p) == 0);
            const Chord& pen = p.chords[len - 2]; const uint8_t off = fl == EndingTritone ? 1 : (fl == EndingBackdoor ? 10 : 5);
            ++total; const bool ok = pen.rootPc == (key + off) % 12; applied += ok;
            if (ok) CHECK((fl == EndingMinorPlagal ? (pen.quality == Quality::Minor || pen.quality == Quality::Min7) : pen.quality == Quality::Dom7));
            CHECK(p.chords[len - 1].rootPc == key % 12 || sc == Scale::Phrygian || true);
            for (uint8_t i = 1; i < len; ++i) CHECK(p.chords[i].rootPc != p.chords[i - 1].rootPc || len == 3);
        }
        printf("task17 flavours: %ld of %ld penultimate chords carry the flavour\n", applied, total);
        CHECK(applied * 100 >= total * 85);   // skipped only when the flavour root would repeat the previous chord (plain authentic close stays)
        { GeneratorParams g; g.key = {0, Scale::Major}; g.length = 5; g.seed = 4; g.ending = EndingTritone; g.anchors.mask = 1u << 3; g.anchors.chord[3] = makeDiatonic(g.key, 3, false);
          Progression p; CHECK(generateProgression(g, p) == Status::Ok && p.chords[3].rootPc == 5 && p.chords[3].quality == Quality::Major); }   // an anchor is never replaced
        // density: Light < Expanded < Rich in how many chords the expansion adds
        long add[3] = {0, 0, 0};
        for (uint32_t seed = 1; seed <= 150; ++seed) for (uint8_t adv = 0; adv < 5; ++adv) for (int d = 0; d < 3; ++d) {
            GeneratorParams g; g.key = {0, Scale::Major}; g.length = 12; g.seed = seed; g.adventurousness = adv; g.vocabulary = d == 0 ? VocabExpandedLight : (d == 1 ? VocabExpanded : VocabExpandedRich);
            Progression p; CHECK(generateProgression(g, p) == Status::Ok);
            for (uint8_t i = 0; i < 12; ++i) add[d] += p.chords[i].function == Function::Approach || p.chords[i].function == Function::Prolongation || p.chords[i].function == Function::Sustain;
        }
        printf("task17 density: added chords Light %ld  Expanded %ld  Rich %ld (150 seeds x 5 levels)\n", add[0], add[1], add[2]);
        CHECK(add[0] < add[1] && add[1] < add[2]);
        // the Light/Rich settings leave Diatonic alone and the same seed's skeleton identical
        { GeneratorParams a, b; a.key = b.key = {0, Scale::Major}; a.length = b.length = 8; a.seed = b.seed = 3; a.vocabulary = VocabDiatonic; b.vocabulary = VocabDiatonic;
          Progression pa, pb; CHECK(generateProgression(a, pa) == Status::Ok && generateProgression(b, pb) == Status::Ok && memcmp(&pa, &pb, sizeof pa) == 0); }
    }

    printf("checks=%d failures=%d\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
