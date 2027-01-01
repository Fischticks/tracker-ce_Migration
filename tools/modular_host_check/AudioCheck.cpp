// Host checks for the modular audio engine (PatchEngine). Host only; not hardware validation.
#include "PatchEngine.h"
#include "ModuleRegistry.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>
using namespace modular::model;
using namespace modular::audio;
static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

constexpr float kSr = 44117.647f;
// Catalog type ids and port keys (see ModuleRegistry.cpp).
enum { kOut = 0x10, kOsc = 0x11, kLfo = 0x12, kSvf = 0x13, kVca = 0x14, kAdsr = 0x15, kNoise = 0x16,
       kEnv = 0x17, kValue = 0x18, kInv = 0x19 };

static ModuleId add(PatchModel& m, int type, int col, int row, int page = 0)
{
    Edit e; e.kind = EditKind::kAddModule; e.type = ModuleTypeRef{ (uint16_t)type, 1 };
    e.page = page; e.column = col; e.row = row;
    return m.apply(e) == EditResult::kOk ? m.lastAddedModuleId() : kInvalidModuleId;
}
static bool conn(PatchModel& m, ModuleId s, int sp, ModuleId d, int dp, float strength = 1.0f)
{
    Edit e; e.kind = EditKind::kConnect;
    e.connection.srcModule = s; e.connection.srcPort = sp; e.connection.dstModule = d;
    e.connection.dstPort = dp; e.connection.strength = strength;
    return m.apply(e) == EditResult::kOk;
}
static void set(PatchModel& m, ModuleId id, int key, float v)
{
    Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
    CHECK(m.apply(e) == EditResult::kOk);
}
// Osc values: 1 freq, 2 duty, 3 wave.  Output: 1 gain.  SVF: 1 freq, 2 reso.  VCA: 1 level.
// ADSR: 1 A, 2 D, 3 S, 4 R.  LFO: 1 freq, 2 wave, 3 range.  Value: 1 value, 2 range.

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


static void wireOscOut(PatchModel& m, ModuleId* osc, ModuleId* out)
{
    *osc = add(m, kOsc, 0, 0);
    *out = add(m, kOut, 6, 0);
    conn(m, *osc, 20, *out, 10);
    conn(m, *osc, 20, *out, 11);
}

int main()
{
    // registry <-> engine agreement: every catalog type is known to the engine by its id and the
    // input/output ordinals the engine assumes
    {
        struct T { int id; const char* name; int inputs; int outputs; } t[] = {
            { kOut, "Output", 3, 0 }, { kOsc, "Osc", 3, 1 }, { kLfo, "LFO", 1, 1 },
            { kSvf, "SV Filter", 3, 3 }, { kVca, "VCA", 2, 1 }, { kAdsr, "ADSR", 5, 1 },
            { kNoise, "Noise", 0, 1 }, { kEnv, "Env Fol", 3, 1 }, { kValue, "Value", 1, 1 },
            { kInv, "CV Inv", 1, 1 } };
        for (auto& x : t)
        {
            const ModuleTypeDescriptor* d = findModuleType(ModuleTypeRef{ (uint16_t)x.id, 1 });
            CHECK(d && std::strcmp(d->name, x.name) == 0);
            int in = 0, out = 0;
            for (int i = 0; i < d->portCount; ++i) (d->ports[i].direction == PortDirection::kInput ? in : out)++;
            CHECK(in == x.inputs && out == x.outputs && in <= kMaxInputs && out <= kMaxOutputs);
            int params = 0; for (int b = 0; b < d->blockCount; ++b) params += d->blocks[b].role == BlockRole::kParameter;
            CHECK(params <= kMaxParams);
        }
    }

    // silence before any sync, with an empty patch, and with an unconnected Output
    {
        Rig r; auto v = r.run(2); CHECK(peak(v) == 0.0f);
        PatchModel m; r.eng.sync(m); v = r.run(2); CHECK(peak(v) == 0.0f);
        add(m, kOut, 0, 0); r.eng.sync(m); v = r.run(2); CHECK(peak(v) == 0.0f);
    }

    // Osc -> Output: pitch, calibrated level at 0 dB, both channels; L-only goes left only
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        r.eng.sync(m);
        std::vector<float> R; auto L = r.run(172, &R); // ~0.5 s
        CHECK(finite(L));
        CHECK(upCrossings(L) >= 215 && upCrossings(L) <= 225);        // 440 Hz * 0.5 s = 220
        CHECK(peak(L) > 0.095f && peak(L) < 0.1001f);                   // -20 dBFS at unity
        CHECK(L == R);
        // gain: +20 dB reaches full scale region, -20 dB is a tenth, -100 dB is silence
        set(m, out, 1, 20.0f); r.eng.sync(m); auto hot = r.run(20); CHECK(peak(hot, 512) > 0.8f && peak(hot) <= 1.0f);
        set(m, out, 1, -20.0f); r.eng.sync(m); auto quiet = r.run(20); CHECK(peak(quiet, 512) > 0.009f && peak(quiet, 512) < 0.0105f);
        set(m, out, 1, -100.0f); r.eng.sync(m); auto off = r.run(20); CHECK(peak(off, 512) == 0.0f);
    }
    {
        PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), out = add(m, kOut, 6, 0);
        conn(m, o, 20, out, 10); r.eng.sync(m);
        std::vector<float> R; auto L = r.run(20, &R); CHECK(peak(L) > 0.05f && peak(R) == 0.0f);
    }

    // All waveforms bounded with energy; duty cycle skews the square wave
    for (int w = 0; w < 4; ++w)
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        set(m, o, 3, (float)w); set(m, o, 1, 1000.0f);
        r.eng.sync(m); auto L = r.run(40);
        CHECK(finite(L) && peak(L) > 0.03f && peak(L) <= 0.11f);
    }
    {
        auto mean = [](float duty) {
            PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
            set(m, o, 3, 0.0f); set(m, o, 1, 200.0f); set(m, o, 2, duty);
            r.eng.sync(m); auto L = r.run(60); double a = 0; for (size_t i = 1000; i < L.size(); ++i) a += L[i];
            return (float)(a / (L.size() - 1000));
        };
        CHECK(std::fabs(mean(50.0f)) < 0.004f);
        CHECK(mean(25.0f) < -0.03f && mean(75.0f) > 0.03f);
    }

    // SV Filter: LP / HP / BP outputs; cutoff CV; negative and zero strength
    {
        auto level = [](int outPort, float cutoff) {
            PatchModel m; Rig r;
            ModuleId o = add(m, kOsc, 0, 0), f = add(m, kSvf, 0, 1), out = add(m, kOut, 0, 2);
            conn(m, o, 20, f, 10); conn(m, f, outPort, out, 10); conn(m, f, outPort, out, 11);
            set(m, o, 3, 2.0f); set(m, o, 1, 1500.0f); set(m, f, 1, cutoff); set(m, out, 1, 20.0f);
            r.eng.sync(m); auto L = r.run(60); return rms(L, 2000);
        };
        float lpLow = level(20, 200.0f), lpHigh = level(20, 15000.0f), hp = level(21, 6000.0f), hpLow = level(21, 100.0f);
        float bp = level(22, 1500.0f), bpOff = level(22, 60.0f);
        CHECK(lpLow < lpHigh * 0.25f);
        CHECK(hp > 0.02f && hpLow > 0.02f);
        CHECK(bp > bpOff * 2.0f);

        auto sweep = [](float strength) {
            PatchModel m; Rig r;
            ModuleId o = add(m, kOsc, 0, 0), f = add(m, kSvf, 0, 1), out = add(m, kOut, 0, 2), l = add(m, kLfo, 6, 1);
            conn(m, o, 20, f, 10); conn(m, f, 20, out, 10); conn(m, f, 20, out, 11);
            CHECK(conn(m, l, 20, f, 101, strength));
            set(m, o, 3, 2.0f); set(m, o, 1, 800.0f); set(m, f, 1, 600.0f); set(m, l, 1, 4.0f); set(m, out, 1, 20.0f);
            r.eng.sync(m); auto L = r.run(344);
            float lo = 1e9f, hi = 0;
            for (size_t i = 0; i + 1024 <= L.size(); i += 1024)
            { std::vector<float> w(L.begin() + i, L.begin() + i + 1024); float e = rms(w); lo = std::fmin(lo, e); hi = std::fmax(hi, e); }
            return hi / std::fmax(lo, 1e-6f);
        };
        CHECK(sweep(0.3f) > 1.5f);   // audible sweep
        CHECK(sweep(-0.3f) > 1.5f);  // negative strength also sweeps
        CHECK(sweep(0.0f) < 1.2f);   // zero strength: no modulation
    }

    // FM input and CV into the oscillator's frequency block change the output
    {
        PatchModel m; Rig r0; ModuleId o, out; wireOscOut(m, &o, &out);
        r0.eng.sync(m); auto plain = r0.run(60);
        ModuleId l = add(m, kLfo, 0, 1); set(m, l, 1, 5.0f);
        CHECK(conn(m, l, 20, o, 10, 0.5f));
        Rig r1; r1.eng.sync(m); auto fm = r1.run(60);
        CHECK(finite(fm) && fm != plain);
        Edit d; d.kind = EditKind::kDisconnect; d.connection.srcModule = l; d.connection.srcPort = 20; d.connection.dstModule = o; d.connection.dstPort = 10; m.apply(d);
        CHECK(conn(m, l, 20, o, 101, 0.2f));
        Rig r2; r2.eng.sync(m); auto cv = r2.run(60);
        CHECK(finite(cv) && cv != plain && cv != fm);
    }

    // ADSR + VCA: gate from a Value module
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), v = add(m, kVca, 0, 1), e = add(m, kAdsr, 0, 2), g = add(m, kValue, 6, 2), out = add(m, kOut, 6, 0);
        conn(m, o, 20, v, 10); conn(m, e, 20, v, 101); conn(m, g, 20, e, 10);
        conn(m, v, 20, out, 10); conn(m, v, 20, out, 11);
        set(m, o, 1, 500.0f); set(m, e, 1, 20.0f); set(m, e, 2, 50.0f); set(m, e, 3, 50.0f); set(m, e, 4, 100.0f);
        set(m, out, 1, 20.0f);
        r.eng.sync(m); auto silent = r.run(20); CHECK(peak(silent) == 0.0f);      // gate off
        set(m, g, 1, 100.0f); r.eng.sync(m);                                       // gate on
        auto on = r.run(60);
        CHECK(peak(on) > 0.5f);
        std::vector<float> tail(on.end() - 1024, on.end()); CHECK(rms(tail) > 0.15f && rms(tail) < 0.45f); // sustain ~ 50 %
        set(m, g, 1, 0.0f); r.eng.sync(m);                                         // gate off: release ~100 ms
        auto rel = r.run(120);
        std::vector<float> end(rel.end() - 512, rel.end()); CHECK(peak(end) == 0.0f || peak(end) < 0.002f);
        CHECK(peak(rel) > 0.1f);
        // Value bipolar + Invert: -1 -> +1 after inversion
        PatchModel m2; Rig r2; ModuleId v2 = add(m2, kValue, 0, 0), iv = add(m2, kInv, 3, 0), out2 = add(m2, kOut, 6, 1);
        conn(m2, v2, 20, iv, 10); conn(m2, iv, 20, out2, 10); conn(m2, iv, 20, out2, 11);
        set(m2, v2, 2, 1.0f); set(m2, v2, 1, 0.0f); r2.eng.sync(m2); auto inv = r2.run(4);
        CHECK(inv[200] > 0.08f && inv[200] < 0.1f);
    }

    // Noise and envelope follower
    {
        PatchModel m; Rig r; ModuleId n = add(m, kNoise, 0, 0), out = add(m, kOut, 6, 0);
        conn(m, n, 20, out, 10); conn(m, n, 20, out, 11); r.eng.sync(m); auto L = r.run(40);
        CHECK(finite(L) && rms(L) > 0.03f && rms(L) < 0.08f);
        PatchModel m2; Rig r2; ModuleId o = add(m2, kOsc, 0, 0), e = add(m2, kEnv, 0, 1), v = add(m2, kValue, 5, 1), out2 = add(m2, kOut, 6, 0);
        conn(m2, o, 20, e, 10); conn(m2, e, 20, out2, 10); conn(m2, e, 20, out2, 11); (void)v;
        set(m2, out2, 1, 20.0f); r2.eng.sync(m2); auto f = r2.run(60);
        std::vector<float> tail(f.end() - 512, f.end()); CHECK(rms(tail) > 0.3f); // follows a full-scale sine (~0.64 mean)
    }

    // Feedback cycle is stable and finite (edge closing the cycle is delayed)
    {
        PatchModel m; Rig r;
        ModuleId o = add(m, kOsc, 0, 0), f = add(m, kSvf, 0, 1), out = add(m, kOut, 0, 2);
        conn(m, o, 20, f, 10); conn(m, f, 20, out, 10);
        CHECK(conn(m, f, 20, f, 101, 0.4f)); // filter output -> its own cutoff
        CHECK(conn(m, f, 20, o, 10, 0.4f));  // and into the oscillator's FM
        r.eng.sync(m);
        const Compiled* c = r.eng.published();
        CHECK(c && c->nodeCount == 3);
        int delayed = 0; for (int i = 0; i < c->edgeCount; ++i) delayed += c->edges[i].delayed;
        CHECK(delayed >= 1);
        auto L = r.run(300); CHECK(finite(L) && peak(L) <= 1.0f);
    }

    // Unreached modules are not rendered; deleting silences
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        add(m, kLfo, 0, 2);
        r.eng.sync(m);
        CHECK(r.eng.published()->nodeCount == 3);
        uint8_t ordered = 0; while (ordered < kMaxModules && r.eng.published()->order[ordered] != 0xFF) ++ordered;
        CHECK(ordered == 2);
        Edit d; d.kind = EditKind::kRemoveModule; d.moduleId = o; m.apply(d);
        r.eng.sync(m); auto v = r.run(4); CHECK(peak(v) == 0.0f);
    }

    // Randomised edit / render stress over the whole catalog: always finite and within +-1
    {
        PatchModel m; Rig r; std::srand(11);
        std::vector<ModuleId> ids;
        for (int it = 0; it < 6000; ++it)
        {
            int op = std::rand() % 7;
            if (op == 0 && ids.size() < 24) {
                ModuleId id = add(m, 0x10 + std::rand() % 10, std::rand() % 8, std::rand() % 4, std::rand() % 4);
                if (id) ids.push_back(id);
            } else if (op == 1 && !ids.empty()) {
                size_t k = std::rand() % ids.size(); Edit d; d.kind = EditKind::kRemoveModule; d.moduleId = ids[k];
                if (m.apply(d) == EditResult::kOk) ids.erase(ids.begin() + k);
            } else if ((op == 2 || op == 3) && ids.size() > 1) {
                ModuleId a = ids[std::rand() % ids.size()], b = ids[std::rand() % ids.size()];
                const ModuleTypeDescriptor* ta = findModuleType(m.findModule(a)->type);
                const ModuleTypeDescriptor* tb = findModuleType(m.findModule(b)->type);
                conn(m, a, ta->ports[std::rand() % ta->portCount].key, b, tb->ports[std::rand() % tb->portCount].key,
                     (std::rand() % 201 - 100) / 100.0f);
            } else if (op == 4 && !ids.empty()) {
                Edit se; se.kind = EditKind::kSetValue; se.moduleId = ids[std::rand() % ids.size()]; se.key = 1 + std::rand() % 4;
                se.value = (float)(std::rand() % 2000) / 10.0f - 50.0f; m.apply(se);
            } else if (op == 5 && m.connectionCount() > 0) {
                Edit se; se.kind = EditKind::kSetStrength; se.connection = m.connectionAt(std::rand() % m.connectionCount());
                se.connection.strength = (std::rand() % 201 - 100) / 100.0f; m.apply(se);
            }
            r.eng.sync(m);
            auto v = r.run(1);
            if (!finite(v) || peak(v) > 1.0001f) { CHECK(false); break; }
        }
        CHECK(true);
    }

    std::printf("work size %zu bytes\n", sizeof(Work));
    std::printf("audio check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
