// Musical evaluation harness for the Harmony Engine (host only). Prints chord identities and voicings
// plus repeated-note / movement metrics for repeatable (key, scale, length, adventurousness, freedom, seed)
// configurations. Uses only the public engine API, so it can be built against an older engine copy.
//   build: g++ -std=c++17 -O2 -I<engine dir> tests/host/harmonyEval.cpp <engine dir>/*.cpp -o harmonyEval
//   usage: harmonyEval list | stats [classic]
#include <cstdio>
#include <cstring>
#include <string>
#include "harmonyEngine.h"
using namespace harmonyEngine;
static Workspace ws;
static const char* kN[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
struct Cfg { const char* name; uint8_t key; Scale sc; uint8_t len, adv, fr; uint32_t seed; };
struct M { int maxStaticRun = 0, transitions = 0, static2 = 0, static3 = 0, sumMove = 0, maxLeap = 0, rootless = 0, bassNotRoot = 0, n = 0, leapsOver7 = 0; };
static M metrics(const Result& r) {
    M m; int run = 0; const Progression& p = r.progression;
    for (int c = 0; c < p.length; ++c) {
        const uint8_t* a = r.voicing[c].notes; ++m.n;
        bool root = false; for (int v = 0; v < 4; ++v) if (a[v] % 12 == p.chords[c].rootPc) root = true;
        if (!root) ++m.rootless;
        if (a[0] % 12 != p.chords[c].rootPc) ++m.bassNotRoot;
        if (!c) continue;
        const uint8_t* b = r.voicing[c - 1].notes; int same = 0;
        for (int v = 0; v < 4; ++v) { int d = a[v] > b[v] ? a[v] - b[v] : b[v] - a[v]; if (!d) ++same; m.sumMove += d; if (d > m.maxLeap) m.maxLeap = d; if (d > 7) ++m.leapsOver7; }
        ++m.transitions; if (same >= 2) ++m.static2; if (same >= 3) ++m.static3;
        if (same >= 2) { ++run; if (run + 1 > m.maxStaticRun) m.maxStaticRun = run + 1; } else run = 0;
    }
    return m;
}
static void show(const Cfg& c, bool classic) {
    Request rq; rq.generator.key = {c.key, c.sc}; rq.generator.length = c.len; rq.generator.adventurousness = c.adv;
    rq.generator.seed = c.seed; rq.voicing.voiceLeadingFreedom = c.fr;
#ifdef HE_NEW
    rq.voicing.profile = classic ? ScoreProfile::Classic : ScoreProfile::Musical;
#else
    (void)classic;
#endif
    Result r; Status s = generate(rq, ws, r);
    printf("%s  [key %s %s len %u adv %u freedom %u seed %u]%s\n", c.name, kN[c.key], c.sc == Scale::Major ? "maj" : "min", c.len, c.adv, c.fr, c.seed, s == Status::Ok ? "" : " FAILED");
    if (s != Status::Ok) return;
    for (int p = 0; p < r.progression.length; ++p) {
        char rn[24], cn[24]; romanName(r.progression.chords[p], r.progression.key, rn, 24); chordName(r.progression.chords[p], r.progression.key, cn, 24);
        const uint8_t* n = r.voicing[p].notes;
        printf("  %2d %-12s %-12s %3d %3d %3d %3d  (%s%d %s%d %s%d %s%d)\n", p + 1, rn, cn, n[0], n[1], n[2], n[3], kN[n[0]%12], n[0]/12-1, kN[n[1]%12], n[1]/12-1, kN[n[2]%12], n[2]/12-1, kN[n[3]%12], n[3]/12-1);
    }
    M m = metrics(r);
    printf("  metrics: longest static run (>=2 rows unchanged) = %d chords, transitions with >=2 static rows %d/%d, >=3 static %d, mean L1/transition %.1f, max leap %d, leaps>7 %d, rootless %d/%d, bass!=root %d/%d\n",
           m.maxStaticRun, m.static2, m.transitions, m.static3, m.transitions ? double(m.sumMove) / m.transitions : 0.0, m.maxLeap, m.leapsOver7, m.rootless, m.n, m.bassNotRoot, m.n);
}
int main(int argc, char** argv) {
    bool classic = argc > 2 && !strcmp(argv[2], "classic");
    if (argc >= 2 && !strcmp(argv[1], "list")) {
        const Cfg cs[] = {
            {"A conventional major, default settings", 0, Scale::Major, 4, 0, 2, 11},
            {"B conventional minor", 9, Scale::NaturalMinor, 4, 0, 2, 12},
            {"C eight chords, default", 0, Scale::Major, 8, 2, 2, 21},
            {"D tight voice leading (common tones)", 7, Scale::Major, 8, 2, 0, 41},
            {"E free voice leading (more movement)", 7, Scale::Major, 8, 2, 4, 41},
            {"F twelve chords minor", 2, Scale::NaturalMinor, 12, 2, 2, 31},
            {"G adventurous 1 (adv 4, freedom 2)", 5, Scale::Major, 8, 4, 2, 51},
            {"G adventurous 2 (adv 0, freedom 2, same seed)", 5, Scale::Major, 8, 0, 2, 51},
        };
        for (const Cfg& c : cs) { show(c, classic); puts(""); }
        return 0;
    }
#ifdef HE_NEW
    if (argc >= 2 && !strcmp(argv[1], "presets")) {
        for (int minor = 0; minor < 2; ++minor)
            for (uint8_t i = 0; i < presetCount(); ++i) {
                Request rq; rq.generator.key = {static_cast<uint8_t>(minor ? 9 : 0), minor ? Scale::NaturalMinor : Scale::Major};
                rq.voicing.voicingSeed = 1;
                Result r; Status st = generatePreset(i, rq, ws, r);
                printf("PRESET %s in %s [freedom 2, voicingSeed 1]%s\n", preset(i).longName, minor ? "A natural minor" : "C major", st == Status::Ok ? "" : " FAILED");
                if (st != Status::Ok) continue;
                for (int p = 0; p < r.progression.length; ++p) {
                    char rn[24], cn[24]; romanName(r.progression.chords[p], r.progression.key, rn, 24); chordName(r.progression.chords[p], r.progression.key, cn, 24);
                    const uint8_t* n = r.voicing[p].notes;
                    printf("  %2d %-8s %-8s %3d %3d %3d %3d  (%s%d %s%d %s%d %s%d)\n", p + 1, rn, cn, n[0], n[1], n[2], n[3], kN[n[0]%12], n[0]/12-1, kN[n[1]%12], n[1]/12-1, kN[n[2]%12], n[2]/12-1, kN[n[3]%12], n[3]/12-1);
                }
                M m = metrics(r);
                printf("  metrics: longest static run %d, >=2-static transitions %d/%d, mean L1 %.1f, max leap %d, bass!=root %d/%d\n", m.maxStaticRun, m.static2, m.transitions, m.transitions ? double(m.sumMove) / m.transitions : 0.0, m.maxLeap, m.bassNotRoot, m.n);
            }
        return 0;
    }
#endif
    if (argc >= 2 && !strcmp(argv[1], "stats")) {
        for (int fr = 0; fr <= 4; ++fr) {
            long tr = 0, s2 = 0, s3 = 0, mv = 0, rl = 0, n = 0, bnr = 0, lp = 0; int worst = 0, runs = 0; double avgRun = 0;
            for (uint32_t seed = 1; seed <= 60; ++seed) for (int sc = 0; sc < 2; ++sc) {
                Request rq; rq.generator.key = {static_cast<uint8_t>(seed % 12), static_cast<Scale>(sc)}; rq.generator.length = 8;
                rq.generator.adventurousness = 2; rq.generator.seed = seed; rq.voicing.voiceLeadingFreedom = fr;
#ifdef HE_NEW
                rq.voicing.profile = classic ? ScoreProfile::Classic : ScoreProfile::Musical;
#endif
                Result r; if (generate(rq, ws, r) != Status::Ok) continue; M m = metrics(r);
                tr += m.transitions; s2 += m.static2; s3 += m.static3; mv += m.sumMove; rl += m.rootless; n += m.n; bnr += m.bassNotRoot; lp += m.leapsOver7;
                if (m.maxStaticRun > worst) { worst = m.maxStaticRun; } avgRun += m.maxStaticRun; ++runs;
            }
            printf("freedom %d: >=2-static transitions %.1f%%, >=3-static %.1f%%, mean L1 %.1f, leaps>7 per 100 transitions %.1f, longest static run worst %d avg %.2f, rootless %.1f%%, bass!=root %.1f%%\n",
                   fr, 100.0 * s2 / tr, 100.0 * s3 / tr, double(mv) / tr, 100.0 * lp / tr, worst, avgRun / runs, 100.0 * rl / n, 100.0 * bnr / n);
        }
        return 0;
    }
    return 2;
}
