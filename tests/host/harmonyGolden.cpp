// Harmony engine golden-output guard.
//   harmonyGolden dump   > golden.txt   : one line per case (case id, status, chord hash, note hash)
//   harmonyGolden check golden.txt      : regenerate every case and compare; exit code 1 on any difference
// The golden file in tests/host/golden/ was produced from firmware commit 0565f9e (before the scale
// generalization). It covers Major and Natural minor only, so any change to those paths is detected.
#include "harmonyEngine.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace harmonyEngine;

static harmonyEngine::Workspace ws;

static uint64_t fnv(uint64_t h, uint8_t b) { return (h ^ b) * 1099511628211ull; }

struct CaseOut { char id[96]; Status st; uint64_t ch, nh; };

static CaseOut run(const char* id, const Request& req, bool preset, uint8_t presetIdx) {
    static Result res;
    res = Result();
    Status st = preset ? generatePreset(presetIdx, req, ws, res) : generate(req, ws, res);
    CaseOut o; snprintf(o.id, sizeof(o.id), "%s", id); o.st = st;
    uint64_t ch = 1469598103934665603ull, nh = ch;
    if (st == Status::Ok) {
        const Progression& p = res.progression;
        ch = fnv(ch, p.length);
        for (uint8_t i = 0; i < p.length; ++i) {
            const Chord& c = p.chords[i];
            ch = fnv(ch, c.rootPc); ch = fnv(ch, static_cast<uint8_t>(c.quality)); ch = fnv(ch, c.ext);
            ch = fnv(ch, static_cast<uint8_t>(c.function)); ch = fnv(ch, c.scaleDegree); ch = fnv(ch, c.relRoot); ch = fnv(ch, c.bassPc);
            for (uint8_t v = 0; v < kVoices; ++v) nh = fnv(nh, res.voicing[i].notes[v]);
        }
        nh = fnv(nh, static_cast<uint8_t>(res.diag.spacing)); nh = fnv(nh, static_cast<uint8_t>(res.diag.bassStyle));
    }
    o.ch = ch; o.nh = nh;
    return o;
}

template <class F> static void forAll(F&& f) {
    static const uint8_t lens[] = {1, 2, 3, 4, 5, 6, 8, 12};
    char id[96];
    for (uint8_t scale = 0; scale < 2; ++scale)
        for (uint8_t key = 0; key < 12; ++key) {
            for (uint8_t len : lens)
                for (uint8_t adv = 0; adv < 5; ++adv)
                    for (uint32_t seed = 1; seed <= 3; ++seed) {
                        Request r; r.generator.key = {key, static_cast<Scale>(scale)};
                        r.generator.length = len; r.generator.adventurousness = adv; r.generator.seed = seed;
                        r.voicing.voicingSeed = seed;
                        snprintf(id, sizeof(id), "gen k%u s%u n%u a%u seed%u", key, scale, len, adv, seed);
                        f(id, r, false, 0);
                    }
            // Classic profile, canonical voicing, per-chord optimization
            for (uint32_t seed = 1; seed <= 3; ++seed) {
                Request r; r.generator.key = {key, static_cast<Scale>(scale)};
                r.generator.length = 8; r.generator.adventurousness = 2; r.generator.seed = seed;
                r.voicing.profile = ScoreProfile::Classic;
                snprintf(id, sizeof(id), "classic k%u s%u seed%u", key, scale, seed);
                f(id, r, false, 0);
                r.voicing.profile = ScoreProfile::Musical; r.voicing.optimizeProgression = false; r.voicing.voicingSeed = 0;
                snprintf(id, sizeof(id), "perchord k%u s%u seed%u", key, scale, seed);
                f(id, r, false, 0);
            }
            // anchors: structural-style (every third) and a single interior anchor
            for (uint32_t seed = 1; seed <= 3; ++seed) {
                Request r; r.generator.key = {key, static_cast<Scale>(scale)};
                r.generator.length = 12; r.generator.adventurousness = 3; r.generator.seed = seed;
                r.voicing.voicingSeed = seed;
                static const uint8_t deg[4] = {0, 4, 5, 3};
                for (int i = 0; i < 4; ++i) {
                    r.generator.anchors.mask |= static_cast<uint16_t>(1u << (i * 3));
                    r.generator.anchors.chord[i * 3] = chordForStep(r.generator.key, deg[i], deg[i] == 4 ? kStepDominant : 0);
                }
                snprintf(id, sizeof(id), "anchor4 k%u s%u seed%u", key, scale, seed);
                f(id, r, false, 0);
                Request q; q.generator.key = r.generator.key; q.generator.length = 6; q.generator.adventurousness = 2; q.generator.seed = seed;
                q.voicing.voicingSeed = seed;
                q.generator.anchors.mask = 1u << 3; q.generator.anchors.chord[3] = chordForStep(q.generator.key, 1, kStepSeventh);
                snprintf(id, sizeof(id), "anchor1 k%u s%u seed%u", key, scale, seed);
                f(id, q, false, 0);
            }
            for (uint8_t p = 0; p < 7; ++p) {                      // the 7 baseline presets: later presets (Task 14) are outside the frozen baseline
                Request r; r.generator.key = {key, static_cast<Scale>(scale)}; r.voicing.voicingSeed = 7;
                snprintf(id, sizeof(id), "preset%u k%u s%u", p, key, scale);
                f(id, r, true, p);
            }
        }
}

int main(int argc, char** argv) {
    if (argc >= 2 && !strcmp(argv[1], "dump")) {
        forAll([](const char* id, const Request& r, bool pr, uint8_t pi) {
            CaseOut o = run(id, r, pr, pi);
            printf("%s|%u|%016llx|%016llx\n", o.id, static_cast<unsigned>(o.st), (unsigned long long)o.ch, (unsigned long long)o.nh);
        });
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "check")) {
        FILE* f = fopen(argv[2], "r");
        if (!f) { fprintf(stderr, "cannot open %s\n", argv[2]); return 2; }
        std::vector<std::string> lines; char buf[256];
        while (fgets(buf, sizeof(buf), f)) { std::string s(buf); while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); lines.push_back(s); }
        fclose(f);
        size_t idx = 0, bad = 0, chordDiff = 0, noteDiff = 0;
        forAll([&](const char* id, const Request& r, bool pr, uint8_t pi) {
            CaseOut o = run(id, r, pr, pi);
            char cur[256]; snprintf(cur, sizeof(cur), "%s|%u|%016llx|%016llx", o.id, static_cast<unsigned>(o.st), (unsigned long long)o.ch, (unsigned long long)o.nh);
            if (idx >= lines.size() || lines[idx] != cur) {
                ++bad;
                if (idx < lines.size()) {
                    if (lines[idx].substr(0, lines[idx].find('|')) == o.id) {
                        // find which hash differs
                        std::string a = lines[idx], b = cur;
                        size_t p1 = a.find('|'), p2 = a.find('|', p1 + 1), p3 = a.find('|', p2 + 1);
                        if (a.substr(p2 + 1, p3 - p2 - 1) != b.substr(p2 + 1, p3 - p2 - 1)) ++chordDiff; else ++noteDiff;
                    }
                }
                if (bad <= 10) printf("DIFF  %s\n  golden: %s\n  now:    %s\n", o.id, idx < lines.size() ? lines[idx].c_str() : "(missing)", cur);
            }
            ++idx;
        });
        if (idx != lines.size()) { printf("case count differs: %zu now, %zu golden\n", idx, lines.size()); ++bad; }
        printf("golden check: %zu cases, %zu differ (chord hash %zu, voicing-only %zu)\n", idx, bad, chordDiff, noteDiff);
        return bad ? 1 : 0;
    }
    fprintf(stderr, "usage: harmonyGolden dump | check <file>\n");
    return 2;
}
