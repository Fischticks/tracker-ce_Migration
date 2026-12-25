// Musical evaluation + audition tool for the Harmony Engine (host only; not part of the firmware).
//   build: g++ -std=c++20 -O2 -Icore/source/harmonyEngine tests/host/harmonyMusic.cpp core/source/harmonyEngine/*.cpp -o harmonyMusic
//          (add -DHE_PREV to build against the previous engine copy: anchors/slash/personality features are compiled out)
//   usage: harmonyMusic suite <outdir>     curated examples -> <outdir>/examples.txt and <outdir>/midi/*.mid
//          harmonyMusic scales <outdir>    three examples per tonal collection (key C) -> examples.txt + midi/*.mid
//          harmonyMusic cadences <outdir>  the same harmony start closed with each cadence (Auto + 6 kinds), several scales
//          harmonyMusic revoice <outdir>   one progression re-voiced several times (chords identical, voicing changes)
//          harmonyMusic stats [seeds]      aggregate diagnostics (not a measure of musical quality by themselves)
// Nothing here has been listened to unless the report says so: MIDI files are provided for auditioning.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include "harmonyEngine.h"
using namespace harmonyEngine;
static Workspace ws;
static const char* kN[12] = {"C","Db","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
static std::string nm(int midi) { char b[8]; snprintf(b, sizeof b, "%s%d", kN[midi % 12], midi / 12 - 1); return b; }

struct Ex {
    const char* title; uint8_t key; Scale sc; uint8_t len, adv, fr; uint32_t seed;
    uint32_t vseed;                 // voicing personality seed (0 = canonical)
    uint16_t anchorMask; uint8_t anchorDeg[12]; bool anchorSev[12];   // anchors by scale degree (0..6), seventh flag
    int spacing, bass;              // -1 = auto
};

static int adjSemitones(const uint8_t* n) { int c = 0; for (int i = 0; i < 3; ++i) if (n[i + 1] - n[i] == 1) ++c; return c; }

static void writeMidi(const char* path, const Result& r, int loops) {
    std::vector<uint8_t> t;
    auto vlq = [&](uint32_t v) { uint8_t b[5]; int n = 0; b[n++] = v & 0x7F; while ((v >>= 7)) b[n++] = 0x80 | (v & 0x7F); while (n) t.push_back(b[--n]); };
    // tempo 90 bpm = 666666 us/qn
    vlq(0); t.push_back(0xFF); t.push_back(0x51); t.push_back(3); t.push_back(0x0A); t.push_back(0x2C); t.push_back(0x2A);
    const uint32_t bar = 480 * 4;
    for (int l = 0; l < loops; ++l)
        for (int p = 0; p < r.progression.length; ++p) {
            for (int v = 0; v < 4; ++v) { vlq(0); t.push_back(0x90); t.push_back(r.voicing[p].notes[v]); t.push_back(v == 0 ? 90 : 72); }
            for (int v = 0; v < 4; ++v) { vlq(v == 0 ? bar - 20 : 0); t.push_back(0x80); t.push_back(r.voicing[p].notes[v]); t.push_back(0); }
            vlq(20); t.push_back(0xFF); t.push_back(0x01); t.push_back(0);   // padding event keeps bar length exact
        }
    vlq(0); t.push_back(0xFF); t.push_back(0x2F); t.push_back(0);
    FILE* f = fopen(path, "wb"); if (!f) return;
    const uint8_t hd[] = {'M','T','h','d',0,0,0,6,0,0,0,1,0x01,0xE0};
    fwrite(hd, 1, sizeof hd, f);
    const uint8_t th[] = {'M','T','r','k', uint8_t(t.size() >> 24), uint8_t(t.size() >> 16), uint8_t(t.size() >> 8), uint8_t(t.size())};
    fwrite(th, 1, sizeof th, f); fwrite(t.data(), 1, t.size(), f); fclose(f);
}

static int g_ending = -1;     // -1 = automatic; 0..5 = forced cadence (cadences mode)
static bool run(const Ex& e, Result& r, Status& st) {
    Request rq; rq.generator.key = {e.key, e.sc}; rq.generator.length = e.len; rq.generator.adventurousness = e.adv;
    rq.generator.seed = e.seed; rq.voicing.voiceLeadingFreedom = e.fr;
#ifndef HE_PREV
    rq.voicing.voicingSeed = e.vseed;
    if (g_ending >= 0) rq.generator.ending = (uint8_t)g_ending;
    if (e.spacing >= 0) rq.voicing.spacing = (uint8_t)e.spacing;
    if (e.bass >= 0) rq.voicing.bassStyle = (uint8_t)e.bass;
    for (int i = 0; i < e.len; ++i) if ((e.anchorMask >> i) & 1) {
        rq.generator.anchors.mask |= 1u << i;
        rq.generator.anchors.chord[i] = makeDiatonic(rq.generator.key, e.anchorDeg[i], e.anchorSev[i]);
    }
#else
    (void)0;
#endif
    st = generate(rq, ws, r);
    return st == Status::Ok;
}

static void show(FILE* out, const Ex& e, const char* midiPath) {
    Result r; Status st; bool ok = run(e, r, st);
    fprintf(out, "%s  [key %s %s len %u level %u freedom %u seed %u vseed %u]%s\n", e.title, kN[e.key], scaleName(e.sc), e.len, e.adv + 1, e.fr + 1, e.seed, e.vseed, ok ? "" : " FAILED");
    if (!ok) { fprintf(out, "  status %s (position %u)\n\n", statusName(st), r.diag.failedPosition); return; }
#ifndef HE_PREV
    static const char* sp[] = {"Balanced","Close","Open","Split","Cluster"};
    fprintf(out, "  character: spacing %s, bass %s; loop passes %u, seam move %d\n", sp[r.diag.spacing], r.diag.bassStyle ? "Linear" : "Root", r.diag.seamPasses, r.diag.seamMove);
#endif
    for (int p = 0; p < r.progression.length; ++p) {
        char rn[24], cn[24]; romanName(r.progression.chords[p], r.progression.key, rn, 24); chordName(r.progression.chords[p], r.progression.key, cn, 24);
        const uint8_t* n = r.voicing[p].notes;
        const Chord& c = r.progression.chords[p];
        const int rel = (n[0] - c.rootPc + 120) % 12;
        const char* inv = rel == 0 ? "root" : (rel == 3 || rel == 4) ? "3rd in bass" : (rel >= 6 && rel <= 8) ? "5th in bass" : (rel >= 9) ? "7th in bass" : "color in bass";
        bool hasRoot = false; for (int v = 0; v < 4; ++v) if (n[v] % 12 == c.rootPc) hasRoot = true;
        char flags[64] = ""; if (!hasRoot) strcat(flags, " rootless"); if (adjSemitones(n)) strcat(flags, " m2");
        fprintf(out, "  %2d %-14s %-14s %s %s %s %s  span %2d  %s%s\n", p + 1, rn, cn, nm(n[0]).c_str(), nm(n[1]).c_str(), nm(n[2]).c_str(), nm(n[3]).c_str(), n[3] - n[0], inv, flags);
    }
    // loop seam
    const uint8_t* a = r.voicing[r.progression.length - 1].notes; const uint8_t* b = r.voicing[0].notes;
    int l1 = 0; for (int v = 0; v < 4; ++v) l1 += abs((int)a[v] - (int)b[v]);
    fprintf(out, "  loop seam (last->first): L1 %d, bass %s -> %s\n\n", l1, nm(a[0]).c_str(), nm(b[0]).c_str());
    if (midiPath) writeMidi(midiPath, r, 2);
}

int main(int argc, char** argv) {
    if (argc >= 3 && !strcmp(argv[1], "suite")) {
        std::string dir = argv[2];
        std::string cmd = "mkdir -p " + dir + "/midi"; if (system(cmd.c_str())) return 1;
        FILE* f = fopen((dir + "/examples.txt").c_str(), "w"); if (!f) return 1;
        const Ex none = {"", 0, Scale::Major, 0, 0, 0, 0, 0, 0, {}, {}, -1, -1};
        struct Named { Ex e; const char* file; };
        std::vector<Named> v;
        auto add = [&](const char* title, uint8_t key, Scale sc, uint8_t len, uint8_t adv, uint8_t fr, uint32_t seed, uint32_t vseed, const char* file) {
            Ex e = none; e.title = title; e.key = key; e.sc = sc; e.len = len; e.adv = adv; e.fr = fr; e.seed = seed; e.vseed = vseed; v.push_back({e, file}); return &v.back().e; };
        add("S01 major, 4 chords, level 1", 0, Scale::Major, 4, 0, 2, 3, 0, "s01_major4_adv1");
        add("S02 major, 4 chords, other seed", 0, Scale::Major, 4, 0, 2, 4, 0, "s02_major4_seed4");
        add("S03 major, 4 chords, other seed", 0, Scale::Major, 4, 0, 2, 5, 0, "s03_major4_seed5");
        add("S04 minor, 4 chords", 9, Scale::NaturalMinor, 4, 0, 2, 7, 0, "s04_minor4");
        add("S05 minor, 4 chords, other seed", 9, Scale::NaturalMinor, 4, 0, 2, 8, 0, "s05_minor4_seed8");
        add("S06 major, 8 chords, level 3", 7, Scale::Major, 8, 2, 2, 21, 0, "s06_major8_adv3");
        add("S07 major, 8 chords, level 3, personality seed 5", 7, Scale::Major, 8, 2, 2, 21, 5, "s07_major8_persona5");
        add("S08 major, 8 chords, level 3, personality seed 9", 7, Scale::Major, 8, 2, 2, 21, 9, "s08_major8_persona9");
        add("S09 minor, 8 chords, level 4", 2, Scale::NaturalMinor, 8, 3, 2, 31, 3, "s09_minor8_adv4");
        add("S10 major, 12 chords, level 3", 5, Scale::Major, 12, 2, 2, 41, 2, "s10_major12");
        add("S11 minor, 12 chords, level 4", 4, Scale::NaturalMinor, 12, 3, 2, 42, 4, "s11_minor12");
        add("S12 major, 6 chords, level 5", 10, Scale::Major, 6, 4, 2, 51, 6, "s12_major6_adv5");
        add("S13 major, 5 chords, level 2", 0, Scale::Major, 5, 1, 2, 61, 7, "s13_major5");
        add("S14 major, 3 chords", 0, Scale::Major, 3, 1, 2, 71, 0, "s14_major3");
        add("S15 major, 2 chords", 0, Scale::Major, 2, 1, 2, 72, 0, "s15_major2");
        add("S16 tight voice leading (freedom 1)", 7, Scale::Major, 8, 2, 0, 81, 0, "s16_freedom1");
        add("S17 free voice leading (freedom 5)", 7, Scale::Major, 8, 2, 4, 81, 0, "s17_freedom5");
        // different personalities on the same harmony
        for (int sp = 0; sp < 5; ++sp) {
            static char t[5][80], fl[5][40];
            snprintf(t[sp], 80, "P%d same harmony, spacing %s", sp + 1, (const char*[]){"Balanced","Close","Open","Split","Cluster"}[sp]);
            snprintf(fl[sp], 40, "p%d_spacing_%d", sp + 1, sp);
            Ex* e = add(t[sp], 0, Scale::Major, 4, 1, 2, 3, 1, fl[sp]); e->spacing = sp; e->bass = 0;
        }
        { static char t[] = "P6 same harmony, Linear bass style"; Ex* e = add(t, 0, Scale::Major, 4, 1, 2, 3, 1, "p6_linear_bass"); e->spacing = 0; e->bass = 1; }
        // anchors
        { static char t[] = "A1 anchors: first=Imaj7, last=V7 (open end), 6 chords"; Ex* e = add(t, 0, Scale::Major, 6, 2, 2, 11, 0, "a1_first_last"); e->anchorMask = 1 | (1 << 5); e->anchorDeg[0] = 0; e->anchorSev[0] = true; e->anchorDeg[5] = 4; e->anchorSev[5] = true; }
        { static char t[] = "A2 anchors: first=I, 4th=vi, last=I (8 chords)"; Ex* e = add(t, 0, Scale::Major, 8, 2, 2, 12, 0, "a2_three_anchors"); e->anchorMask = 1 | (1 << 3) | (1 << 7); e->anchorDeg[0] = 0; e->anchorDeg[3] = 5; e->anchorDeg[7] = 0; }
        { static char t[] = "A3 minor: first=i7, 4th=iv, last=v (8 chords)"; Ex* e = add(t, 9, Scale::NaturalMinor, 8, 2, 2, 13, 0, "a3_minor_anchors"); e->anchorMask = 1 | (1 << 3) | (1 << 7); e->anchorDeg[0] = 0; e->anchorSev[0] = true; e->anchorDeg[3] = 3; e->anchorDeg[7] = 4; }
        { static char t[] = "A4 anchor only the last chord = IV"; Ex* e = add(t, 0, Scale::Major, 4, 1, 2, 14, 0, "a4_last_IV"); e->anchorMask = 1 << 3; e->anchorDeg[3] = 3; }
        { static char t[] = "A5 anchor only the first chord = vi"; Ex* e = add(t, 0, Scale::Major, 4, 1, 2, 15, 0, "a5_first_vi"); e->anchorMask = 1; e->anchorDeg[0] = 5; }
        { static char t[] = "A6 first=I, last=V7 (12 chords)"; Ex* e = add(t, 3, Scale::Major, 12, 2, 2, 16, 3, "a6_long_two_anchors"); e->anchorMask = 1 | (1 << 11); e->anchorDeg[0] = 0; e->anchorDeg[11] = 4; e->anchorSev[11] = true; }
        for (auto& n : v) show(f, n.e, (dir + "/midi/" + n.file + ".mid").c_str());
        fclose(f);
        printf("wrote %zu examples\n", v.size());
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "cadences")) {
        std::string dir = argv[2];
        std::string cmd = "mkdir -p " + dir + "/midi"; if (system(cmd.c_str())) return 1;
        FILE* f = fopen((dir + "/examples.txt").c_str(), "w"); if (!f) return 1;
        static const char* kn[] = {"Auto", "Authentic", "Plagal", "Modal", "Half", "Deceptive", "Soft"};
        struct Cx { Scale sc; uint32_t seed; };
        static const Cx cx[] = {{Scale::Major, 5}, {Scale::NaturalMinor, 8}, {Scale::Dorian, 4}, {Scale::Phrygian, 2}, {Scale::HarmonicMinor, 6}, {Scale::Lydian, 3}};
        static char titles[6 * 7][96]; static char files[6 * 7][64]; int n = 0;
        for (const Cx& c : cx)
            for (int k = 0; k < 7; ++k) {
                g_ending = k - 1;
                snprintf(titles[n], sizeof titles[n], "%s, cadence %s", scaleName(c.sc), kn[k]);
                snprintf(files[n], sizeof files[n], "cad_%d_%s_s%u", (int)c.sc, kn[k], c.seed);
                Ex e = {titles[n], 0, c.sc, 6, 1, 2, c.seed, c.seed, 0, {}, {}, -1, -1};
                show(f, e, (dir + "/midi/" + files[n] + ".mid").c_str());
                ++n;
            }
        g_ending = -1; fclose(f);
        printf("wrote %d examples\n", n);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "revoice")) {
        std::string dir = argv[2];
        std::string cmd = "mkdir -p " + dir + "/midi"; if (system(cmd.c_str())) return 1;
        FILE* f = fopen((dir + "/examples.txt").c_str(), "w"); if (!f) return 1;
        struct Rx { Scale sc; uint8_t len, adv; uint32_t seed; };
        static const Rx rx[] = {{Scale::Major, 8, 3, 21}, {Scale::Dorian, 4, 2, 11}, {Scale::NaturalMinor, 8, 3, 7}};
        int n = 0;
        for (const Rx& x : rx) {
            Request rq; rq.generator.key = {0, x.sc}; rq.generator.length = x.len; rq.generator.adventurousness = x.adv; rq.generator.seed = x.seed;
            rq.voicing.voicingSeed = x.seed; rq.voicing.voiceLeadingFreedom = 2;
            Result base; if (generate(rq, ws, base) != Status::Ok) continue;
            for (int k = 0; k < 4; ++k) {
                Result r = base; VoicingParams vp = rq.voicing;
                if (k) { vp.voicingSeed = x.seed * 2654435761u + (uint32_t)k * 40503u; if (revoice(base.progression, vp, ws, r) != Status::Ok) continue; }
                char title[96]; snprintf(title, sizeof title, "%s, %u chords, %s", scaleName(x.sc), x.len, k ? "revoice" : "as generated");
                fprintf(f, "%s #%d  [seed %u, voicing seed %u]\n", title, k, x.seed, vp.voicingSeed);
                static const char* sp[] = {"Balanced","Close","Open","Split","Cluster"};
                fprintf(f, "  character: spacing %s, bass %s\n", sp[r.diag.spacing], r.diag.bassStyle ? "Linear" : "Root");
                for (int p = 0; p < r.progression.length; ++p) {
                    char rn[24], cn[24]; romanName(r.progression.chords[p], r.progression.key, rn, 24); chordName(r.progression.chords[p], r.progression.key, cn, 24);
                    const uint8_t* nn = r.voicing[p].notes;
                    fprintf(f, "  %2d %-14s %-14s %s %s %s %s\n", p + 1, rn, cn, nm(nn[0]).c_str(), nm(nn[1]).c_str(), nm(nn[2]).c_str(), nm(nn[3]).c_str());
                }
                fprintf(f, "\n");
                char path[256]; snprintf(path, sizeof path, "%s/midi/revoice_%d_%d.mid", dir.c_str(), (int)x.sc, k);
                writeMidi(path, r, 2); ++n;
            }
        }
        fclose(f); printf("wrote %d examples\n", n); return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "scales")) {
        std::string dir = argv[2];
        std::string cmd = "mkdir -p " + dir + "/midi"; if (system(cmd.c_str())) return 1;
        FILE* f = fopen((dir + "/examples.txt").c_str(), "w"); if (!f) return 1;
        struct Setup { uint8_t len, adv; uint32_t seed; const char* tag; };
        static const Setup setups[] = {{4, 1, 3, "4 chords, level 2"}, {4, 2, 11, "4 chords, level 3"}, {8, 2, 21, "8 chords, level 3"}};
        static char titles[8 * 3][96]; static char files[8 * 3][64]; int n = 0;
        for (int sc = 0; sc < (int)Scale::kCount; ++sc)
            for (const Setup& su : setups) {
                snprintf(titles[n], sizeof titles[n], "%s, %s", scaleName((Scale)sc), su.tag);
                snprintf(files[n], sizeof files[n], "%s_%d_%uc_l%u_s%u", "scale", sc, su.len, su.adv + 1, su.seed);
                Ex e = {titles[n], 0, (Scale)sc, su.len, su.adv, 2, su.seed, su.seed, 0, {}, {}, -1, -1};
                show(f, e, (dir + "/midi/" + files[n] + ".mid").c_str());
                ++n;
            }
        fclose(f);
        printf("wrote %d examples\n", n);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "stats")) {
        const int seeds = argc > 2 ? atoi(argv[2]) : 60;
        long tr = 0, st2 = 0, st3 = 0, mv = 0, n = 0, bnr = 0, m2 = 0, rootless = 0, sw = 0, bsteps = 0, bstay = 0, bleapbig = 0, leaps7 = 0, seamL1 = 0, seams = 0, seamStatic = 0;
        int worst = 0; long endTonic = 0, endV = 0, endOther = 0, totalProg = 0; long slashPlanned = 0;
        long close7 = 0;
        for (uint32_t seed = 1; seed <= (uint32_t)seeds; ++seed) for (int sc = 0; sc < 2; ++sc) for (int len : {4, 8}) {
            Ex e = {"", (uint8_t)(seed % 12), (Scale)sc, (uint8_t)len, 2, 2, seed, seed, 0, {}, {}, getenv("HM_SPACING") ? atoi(getenv("HM_SPACING")) : -1, getenv("HM_BASS") ? atoi(getenv("HM_BASS")) : -1};
            if (getenv("HM_VSEED0")) e.vseed = 0;
            if (getenv("HM_ADV")) e.adv = (uint8_t)atoi(getenv("HM_ADV"));
            if (getenv("HM_FR")) e.fr = (uint8_t)atoi(getenv("HM_FR"));
            Result r; Status s; if (!run(e, r, s)) continue; ++totalProg;
            const Progression& p = r.progression;
            const Chord& lc = p.chords[p.length - 1];
            if (lc.relRoot == 0) ++endTonic; else if (lc.function == Function::Dominant) ++endV; else ++endOther;
            int run2 = 0; uint16_t seen = 0; (void)seen;
            for (int c = 0; c < p.length; ++c) {
                const uint8_t* a = r.voicing[c].notes; ++n;
#ifndef HE_PREV
                if (p.chords[c].bassPc != kNoBass) ++slashPlanned;
#endif
                if (a[0] % 12 != p.chords[c].rootPc) ++bnr;
                bool root = false; for (int v = 0; v < 4; ++v) if (a[v] % 12 == p.chords[c].rootPc) root = true; if (!root) ++rootless;
                m2 += adjSemitones(a); if (adjSemitones(a)) ++close7;
                if (!c) continue;
                const uint8_t* b = r.voicing[c - 1].notes; int same = 0;
                for (int v = 0; v < 4; ++v) { int d = abs((int)a[v] - (int)b[v]); if (!d) ++same; mv += d; if (d > 7) ++leaps7; }
                int bd = abs((int)a[0] - (int)b[0]); if (bd == 0) ++bstay; else if (bd <= 2) ++bsteps; else if (bd > 7) ++bleapbig;
                ++tr; if (same >= 2) { ++st2; ++run2; if (run2 + 1 > worst) worst = run2 + 1; } else run2 = 0; if (same >= 3) ++st3;
            }
            { const uint8_t* a = r.voicing[p.length - 1].notes; const uint8_t* b = r.voicing[0].notes; int same = 0, l1 = 0;
              for (int v = 0; v < 4; ++v) { int d = abs((int)a[v] - (int)b[v]); l1 += d; if (!d) ++same; } seamL1 += l1; ++seams; if (same >= 2) ++seamStatic; }
            sw += 0;
        }
        printf("planned slash chords %.1f%% of chords\n", 100.0 * slashPlanned / (n ? n : 1));
        printf("programs %ld, chords %ld, transitions %ld\n", totalProg, n, tr);
        printf("transitions keeping >=2 rows: %.1f%% (>=3: %.1f%%), worst run %d\n", 100.0 * st2 / tr, 100.0 * st3 / tr, worst);
        printf("mean L1/transition %.1f, leaps>7 %.1f per 100 row-moves-transitions %.2f\n", double(mv) / tr, 100.0 * leaps7 / tr, 100.0 * leaps7 / (tr * 4));
        printf("bass: not root %.1f%%, stepwise %.1f%%, repeated %.1f%%, leap>7 %.1f%% of transitions\n", 100.0 * bnr / n, 100.0 * bsteps / tr, 100.0 * bstay / tr, 100.0 * bleapbig / tr);
        printf("voicings with an adjacent semitone: %.1f%%, rootless %.1f%%\n", 100.0 * close7 / n, 100.0 * rootless / n);
        printf("loop seam: mean L1 %.1f, seam keeps >=2 rows %.1f%%\n", double(seamL1) / seams, 100.0 * seamStatic / seams);
        printf("progression endings: tonic %.1f%%, dominant %.1f%%, other %.1f%%\n", 100.0 * endTonic / totalProg, 100.0 * endV / totalProg, 100.0 * endOther / totalProg);
        return 0;
    }
    return 2;
}
