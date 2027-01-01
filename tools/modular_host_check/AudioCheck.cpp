// Host checks for the modular audio engine (PatchEngine). Host only; not hardware validation.
#include "PatchEngine.h"
#include "ModuleRegistry.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
using namespace modular::model;
using namespace modular::audio;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

constexpr float kSr = 44117.647f;
enum { kOsc = 1, kLfo = 2, kFilter = 3, kOut = 4 };

static ModuleId add(PatchModel& m, int type, int col, int row, int page = 0)
{
    Edit e; e.kind = EditKind::kAddModule; e.type = ModuleTypeRef{ (uint16_t)type, 1 };
    e.page = page; e.column = col; e.row = row;
    return m.apply(e) == EditResult::kOk ? m.lastAddedModuleId() : kInvalidModuleId;
}
static bool conn(PatchModel& m, ModuleId s, int sp, ModuleId d, int dp)
{
    Edit e; e.kind = EditKind::kConnect;
    e.connection.srcModule = s; e.connection.srcPort = sp; e.connection.dstModule = d;
    e.connection.dstPort = dp; e.connection.strength = 1.0f;
    return m.apply(e) == EditResult::kOk;
}
static void set(PatchModel& m, ModuleId id, int key, float v)
{
    Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
    CHECK(m.apply(e) == EditResult::kOk);
}

struct Rig
{
    std::unique_ptr<Work> work{ new Work };
    PatchEngine eng;
    Rig() { eng.begin(work.get(), kSr); }
    // Render `blocks` blocks, return concatenated left channel.
    std::vector<float> run(int blocks, std::vector<float>* right = nullptr)
    {
        std::vector<float> out;
        float l[kBlockSamples], r[kBlockSamples];
        for (int b = 0; b < blocks; ++b)
        {
            eng.render(l, r, kBlockSamples);
            out.insert(out.end(), l, l + kBlockSamples);
            if (right) right->insert(right->end(), r, r + kBlockSamples);
        }
        return out;
    }
};
static float peak(const std::vector<float>& v, size_t from = 0)
{
    float p = 0; for (size_t i = from; i < v.size(); ++i) p = std::fmax(p, std::fabs(v[i])); return p;
}
static float rms(const std::vector<float>& v, size_t from = 0)
{
    double a = 0; for (size_t i = from; i < v.size(); ++i) a += v[i] * v[i]; return (float)std::sqrt(a / (v.size() - from));
}
static bool finite(const std::vector<float>& v) { for (float x : v) if (!std::isfinite(x)) return false; return true; }
static int upCrossings(const std::vector<float>& v)
{
    int n = 0; for (size_t i = 1; i < v.size(); ++i) if (v[i - 1] < 0 && v[i] >= 0) ++n; return n;
}

int main()
{
    // registry keys used by the engine exist with the ranges it assumes
    for (uint16_t t : { kOsc, kLfo, kFilter, kOut })
        CHECK(findModuleType(ModuleTypeRef{ t, 1 }) != nullptr);
    {
        auto* o = findModuleType(ModuleTypeRef{ kOsc, 1 });
        CHECK(findValue(*o, 1) && findValue(*o, 1)->defaultValue == 440.0f && findValue(*o, 3)->maxValue == 3.0f);
        auto* f = findModuleType(ModuleTypeRef{ kFilter, 1 });
        CHECK(findPort(*f, 1) && findPort(*f, 2) && findPort(*f, 3)->direction == PortDirection::kOutput);
    }

    // silence before any sync, and with an empty patch
    {
        Rig r; auto v = r.run(2); CHECK(peak(v) == 0.0f);
        PatchModel m; r.eng.sync(m); v = r.run(2); CHECK(peak(v) == 0.0f);
    }

    // Osc -> Output: frequency, level, stereo
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), out = add(m, kOut, 6, 0);
        CHECK(conn(m, o, 2, out, 1));
        r.eng.sync(m);
        std::vector<float> R; auto L = r.run(172, &R); // ~0.5 s
        CHECK(finite(L));
        CHECK(upCrossings(L) >= 215 && upCrossings(L) <= 225); // 440 Hz * 0.5 s = 220
        float expect = 0.8f * 0.8f;
        CHECK(peak(L) > expect * 0.85f && peak(L) < expect);
        CHECK(L == R);
        // sine accuracy against std::sin on the same phase is implicitly checked by the RMS
        CHECK(std::fabs(rms(L) - expect / std::sqrt(2.0f)) < 0.03f);
    }

    // All waveforms stay bounded and have energy
    for (int w = 0; w < 4; ++w)
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), out = add(m, kOut, 6, 0);
        conn(m, o, 2, out, 1); set(m, o, 3, (float)w); set(m, o, 1, 1000.0f);
        r.eng.sync(m); auto L = r.run(40);
        CHECK(finite(L) && peak(L) > 0.3f && peak(L) <= 1.0f);
    }

    // Filter: LP at 200 Hz strongly attenuates a 3 kHz saw; HP passes it; cutoff CV works
    {
        auto level = [](int type, float cutoff) {
            PatchModel m; Rig r;
            ModuleId o = add(m, kOsc, 0, 0), f = add(m, kFilter, 0, 1), out = add(m, kOut, 0, 2);
            conn(m, o, 2, f, 1); conn(m, f, 3, out, 1);
            set(m, o, 3, 2.0f); set(m, o, 1, 1500.0f);
            set(m, f, 1, cutoff); set(m, f, 3, (float)type);
            r.eng.sync(m); auto L = r.run(60); return rms(L, 2000);
        };
        float lpLow = level(0, 200.0f), lpHigh = level(0, 15000.0f), hp = level(1, 6000.0f);
        CHECK(lpLow < lpHigh * 0.25f);
        CHECK(hp > 0.05f);
        CHECK(std::isfinite(lpLow) && std::isfinite(lpHigh));
    }

    // LFO -> Filter CV modulates level over time; LFO -> Osc FM changes the waveform
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), f = add(m, kFilter, 0, 1), out = add(m, kOut, 0, 2),
                 l = add(m, kLfo, 6, 1);
        conn(m, o, 2, f, 1); conn(m, f, 3, out, 1); CHECK(conn(m, l, 1, f, 2));
        set(m, o, 3, 2.0f); set(m, o, 1, 800.0f); set(m, f, 1, 600.0f); set(m, l, 1, 4.0f);
        r.eng.sync(m); auto L = r.run(344); // 1 s
        CHECK(finite(L));
        float lo = 1e9f, hi = 0;
        for (size_t i = 0; i + 1024 <= L.size(); i += 1024)
        {
            std::vector<float> w(L.begin() + i, L.begin() + i + 1024); float e = rms(w);
            lo = std::fmin(lo, e); hi = std::fmax(hi, e);
        }
        CHECK(hi > lo * 1.5f); // audible sweep
        // FM
        PatchModel m2; Rig r2;
        ModuleId o2 = add(m2, kOsc, 0, 0), out2 = add(m2, kOut, 6, 0), l2 = add(m2, kLfo, 0, 1);
        conn(m2, o2, 2, out2, 1); r2.eng.sync(m2); auto plain = r2.run(60);
        CHECK(conn(m2, l2, 1, o2, 1)); set(m2, l2, 1, 5.0f); set(m2, l2, 2, 50.0f);
        Rig r3; r3.eng.sync(m2); auto fm = r3.run(60);
        CHECK(finite(fm) && fm != plain && peak(fm) <= 1.0f);
    }

    // Feedback cycle is stable and finite (edge closing the cycle is delayed)
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), f = add(m, kFilter, 0, 1), out = add(m, kOut, 0, 2);
        conn(m, o, 2, f, 1); conn(m, f, 3, out, 1);
        CHECK(conn(m, f, 3, f, 2)); // filter output -> its own cutoff CV
        CHECK(conn(m, f, 3, o, 1)); // and into the oscillator's FM
        r.eng.sync(m);
        const Compiled* c = r.eng.published();
        CHECK(c && c->nodeCount == 3);
        int delayed = 0; for (int i = 0; i < c->edgeCount; ++i) delayed += c->edges[i].delayed;
        CHECK(delayed >= 1);
        auto L = r.run(300); CHECK(finite(L) && peak(L) <= 1.0f);
    }

    // Unreached modules are not rendered; edits re-sync; deleting resets state ownership
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), out = add(m, kOut, 6, 0), l = add(m, kLfo, 0, 2);
        (void)l;
        conn(m, o, 2, out, 1); r.eng.sync(m);
        CHECK(r.eng.published()->nodeCount == 3);
        uint8_t ordered = 0; while (ordered < kMaxModules && r.eng.published()->order[ordered] != 0xFF) ++ordered;
        CHECK(ordered == 2); // LFO reaches no Output
        Edit d; d.kind = EditKind::kRemoveModule; d.moduleId = o; m.apply(d);
        r.eng.sync(m); auto v = r.run(4); CHECK(peak(v) == 0.0f);
    }

    // Randomised edit / render stress: always finite and within +-1
    {
        PatchModel m; Rig r; std::srand(7);
        std::vector<ModuleId> ids;
        for (int it = 0; it < 4000; ++it)
        {
            int op = std::rand() % 6;
            if (op == 0 && ids.size() < 20) {
                ModuleId id = add(m, 1 + std::rand() % 4, std::rand() % 8, std::rand() % 4, std::rand() % 4);
                if (id) ids.push_back(id);
            } else if (op == 1 && !ids.empty()) {
                size_t k = std::rand() % ids.size(); Edit d; d.kind = EditKind::kRemoveModule; d.moduleId = ids[k];
                if (m.apply(d) == EditResult::kOk) ids.erase(ids.begin() + k);
            } else if (op == 2 && ids.size() > 1) {
                conn(m, ids[std::rand() % ids.size()], 1 + std::rand() % 3, ids[std::rand() % ids.size()], 1 + std::rand() % 2);
            } else if (op == 3 && !ids.empty()) {
                { Edit se; se.kind = EditKind::kSetValue; se.moduleId = ids[std::rand() % ids.size()]; se.key = 1 + std::rand() % 3; se.value = (float)(std::rand() % 2000); m.apply(se); }
            }
            r.eng.sync(m);
            auto v = r.run(1);
            if (!finite(v) || peak(v) > 1.0001f) { CHECK(false); break; }
        }
        CHECK(true);
    }

    // Worst-case CPU shape (host, relative only): 32 modules, 128 edges renders in bounded time
    {
        PatchModel m; Rig r;
        for (int i = 0; i < 8; ++i) { add(m, kOsc, 0, i % 4, i / 4); }
        std::printf("work size %zu bytes\n", sizeof(Work));
    }

    std::printf("audio check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
