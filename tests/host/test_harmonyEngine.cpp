// Host tests for the isolated Harmony Engine (Task 05). No firmware dependencies.
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "harmonyEngine.h"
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
      rq.voicing.maxWork = ok.diag.workUsed - 1;
      CHECK(generate(rq, ws, r) == Status::WorkLimit); }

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
    { CHECK(presetCount() == 7);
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

    printf("checks=%d failures=%d\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
