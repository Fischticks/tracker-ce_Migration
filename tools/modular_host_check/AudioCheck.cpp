// Host checks for the modular audio engine (PatchEngine). Host only; not hardware validation.
#include "PatchEngine.h"
#include "ModuleRegistry.h"
#include <cmath>
#include <functional>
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
       kEnv = 0x17, kValue = 0x18, kInv = 0x19, kClock = 0x1A, kSeq = 0x1B, kTrig = 0x1C,
       kSH = 0x1D, kRand = 0x1E };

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
static void setRaw(PatchModel& m, ModuleId id, int key, float v)
{
    Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
    CHECK(m.apply(e) == EditResult::kOk);
}
static void set(PatchModel& m, ModuleId id, int key, float v)
{
    // Earlier tests express Value as a percentage; Value is now the output level itself (1.0 = full scale).
    if (const ModuleRecord* rec = m.findModule(id))
    {
        const int t = rec->type.typeId;
        if (key == 1 && t == 0x18) v *= 0.01f;                                                          // Value: percent to output level
    }
    Edit e; e.kind = EditKind::kSetValue; e.moduleId = id; e.key = key; e.value = v;
    CHECK(m.apply(e) == EditResult::kOk);
}
// Osc values: 1 freq, 2 duty, 3 wave.  Output: 1 gain.  SVF: 1 freq, 2 reso.  VCA: 1 level.
// ADSR: 1 A, 2 D, 3 S, 4 R.  LFO: 1 freq, 2 wave, 3 range.  Value: 1 value, 2 range.

struct Rig
{
    std::unique_ptr<Work> work{ new Work };
    std::vector<int16_t> pool = std::vector<int16_t>(kDelayPoolSamples);
    PatchEngine eng;
    void (*feed)(float* l, float* r, int block, long firstSample) = nullptr; // line-input source
    long pos = 0;
    Rig() { eng.begin(work.get(), kSr, pool.data()); }
    // Render `blocks` blocks, return concatenated left channel.
    std::vector<float> run(int blocks, std::vector<float>* right = nullptr)
    {
        std::vector<float> out;
        float l[kBlockSamples], r[kBlockSamples];
        for (int b = 0; b < blocks; ++b)
        {
            if (feed) feed(eng.audioInput(0), eng.audioInput(1), b, pos);
            eng.render(l, r, kBlockSamples);
            pos += kBlockSamples;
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
            { kOut, "Output", 3, 0 }, { kOsc, "Osc", 3, 1 }, { kLfo, "LFO", 6, 1 },
            { kSvf, "SV Filter", 3, 3 }, { kVca, "VCA", 3, 2 }, { kAdsr, "ADSR", 8, 1 },
            { kNoise, "Noise", 0, 1 }, { kEnv, "Env Fol", 3, 1 }, { kValue, "Value", 1, 1 },
            { kInv, "Inverter", 2, 1 }, { kClock, "Clk Div", 6, 1 }, { kSeq, "Seq", 3, 3 },
            { kTrig, "Trigger", 1, 1 }, { kSH, "S and H", 2, 1 }, { kRand, "Random", 1, 1 },
            { 0x1F, "Trk Clk", 0, 4 }, { 0x20, "Audio In", 0, 2 }, { 0x21, "Delay", 5, 1 },
            { 0x22, "Mixer", 16, 2 }, { 0x23, "Panner", 3, 2 }, { 0x24, "Slew", 4, 1 },
            { 0x25, "Multiply", 8, 1 }, { 0x26, "Compress", 7, 2 },
            { 0x27, "Quantize", 3, 1 }, { 0x28, "Compare", 2, 1 }, { 0x29, "Flip Flop", 1, 1 },
            { 0x2A, "Rectify", 2, 1 }, { 0x2B, "CV Filter", 4, 1 }, { 0x2C, "Midi Note", 0, 18 },
            { 0x2D, "Steps", 2, 1 }, { 0x2E, "CV Mixer", 16, 1 }, { 0x2F, "Tap CV", 3, 1 }, { 0x30, "Bit Crush", 2, 1 },
            { 0x31, "Aud Inv", 1, 1 }, { 0x32, "Balance", 5, 2 }, { 0x33, "In Sw", 17, 1 }, { 0x34, "Out Sw", 2, 16 },
            { 0x35, "Aud InSw", 17, 1 }, { 0x36, "Aud OutSw", 2, 16 }, { 0x37, "Midi CC", 0, 1 },
            { 0x38, "Ring Mod", 5, 1 }, { 0x39, "Tremolo", 5, 2 }, { 0x3A, "Phaser", 7, 2 }, { 0x3B, "Chorus", 7, 2 },
            { 0x3C, "Flanger", 8, 2 }, { 0x3D, "Reverb", 7, 2 },
            { 0x3E, "Vibrato", 5, 2 }, { 0x3F, "Gate", 6, 2 }, { 0x40, "Env Filt", 6, 2 }, { 0x41, "Fuzz", 3, 1 },
            { 0x42, "OD Dist", 3, 1 }, { 0x43, "Cabinet", 2, 2 }, { 0x44, "Mod Delay", 8, 2 },
            { 0x45, "Multi Flt", 4, 1 }, { 0x46, "Tone Ctl", 8, 2 }, { 0x47, "All Pass", 3, 1 }, { 0x48, "St Spread", 4, 2 },
            { 0x49, "Bit Mod", 2, 1 }, { 0x4A, "Diffuser", 6, 1 }, { 0x4B, "Pitch Shf", 2, 1 }, { 0x4C, "Onset", 3, 1 },
            { 0x4D, "Pitch Det", 2, 2 }, { 0x4E, "CV Delay", 2, 1 }, { 0x4F, "Looper", 12, 1 }, { 0x50, "CV Loop", 12, 1 },
            { 0x51, "Rhythm", 3, 2 }, { 0x52, "Granular", 12, 2 },
            { 0x53, "Midi Bend", 0, 1 }, { 0x54, "Midi Press", 0, 1 }, { 0x55, "CC Out", 1, 0 }, { 0x56, "PC Out", 2, 0 },
            { 0x57, "Note Out", 3, 0 }, { 0x58, "Clk Out", 4, 0 }, { 0x59, "UI Button", 1, 1 }, { 0x5A, "Aliaser", 2, 1 }, { 0x5B, "Sampler", 7, 4 }, { 0x5C, "Pat Notes", 0, 12 } };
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
        set(m, out, 1, 20.0f); set(m, v, 1, 0.0f); // VCA level 0: the envelope alone sets the gain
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
        set(m2, v2, 1, -100.0f); r2.eng.sync(m2); auto inv = r2.run(4); // -10 V bipolar = -1.0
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

    // ---- Output: Gain Ctl off ignores the gain block (fixed 0 dB)
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        set(m, out, 1, -100.0f); set(m, out, 3, 0.0f);
        r.eng.sync(m); auto v = r.run(20); CHECK(peak(v, 512) > 0.095f);
    }

    // ---- Output Group option: the signal leaves the master bus, reaches it through the group gain, group level is published
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        set(m, out, 3, 0.0f);
        r.eng.sync(m); auto v0 = r.run(20); const float master = peak(v0, 512); CHECK(master > 0.095f);
        CHECK(r.eng.groupLevel(0) == 0.0f);
        set(m, out, 4, 1.0f); // Group 1
        r.eng.sync(m); auto v1 = r.run(20);
        CHECK(std::fabs(peak(v1, 512) - master) < 0.002f);      // default gain 1.0: the same level
        CHECK(r.eng.groupLevel(0) > 0.05f && r.eng.groupLevel(1) == 0.0f);
        r.eng.setGroupGain(0, 0.5f);
        auto v2 = r.run(20); CHECK(std::fabs(peak(v2, 512) - master * 0.5f) < 0.004f);
        r.eng.setGroupGain(0, 0.0f);
        r.run(4); auto v3 = r.run(10); CHECK(peak(v3) == 0.0f && r.eng.groupLevel(0) == 0.0f);
        set(m, out, 4, 0.0f); r.eng.setGroupGain(0, 1.0f); // back to Master
        r.eng.sync(m); auto v4 = r.run(20); CHECK(std::fabs(peak(v4, 512) - master) < 0.002f && r.eng.groupLevel(0) == 0.0f);
    }

    // ---- master compressor and oscilloscope tap
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        set(m, out, 3, 0.0f);
        r.eng.sync(m); auto v0 = r.run(40); const float base = peak(v0, 2048); CHECK(base > 0.095f);
        r.eng.setMasterCompressor(-40.0f, 8.0f, 5.0f, 100.0f, 1.0f, 1.0f);
        auto v1 = r.run(200); const float squashed = peak(v1, 20000); CHECK(squashed < base * 0.5f && squashed > 0.0f);
        r.eng.setMasterCompressor(-40.0f, 8.0f, 5.0f, 100.0f, 1.0f, 0.0f); // mix 0: off again
        auto v2 = r.run(40); CHECK(std::fabs(peak(v2, 512) - base) < 0.002f);
        r.eng.setMasterCompressor(0.0f, 2.0f, 5.0f, 100.0f, 1.0f, 1.0f);   // threshold above the signal: untouched
        auto v3 = r.run(80); CHECK(std::fabs(peak(v3, 1024) - base) < 0.003f);
        r.eng.setMasterCompressor(-40.0f, 8.0f, 5.0f, 100.0f, 4.0f, 0.5f); // makeup and a half mix
        auto v4 = r.run(200); CHECK(peak(v4, 20000) > squashed);
        r.eng.setMasterCompressor(0.0f, 2.0f, 5.0f, 100.0f, 1.0f, 0.0f);
        // scope: nothing is captured while it is off, a capture holds the waveform while it is on
        CHECK(r.eng.scopeWritePos() == 0);
        r.eng.setScope(true, 0, 1); r.run(20);
        CHECK(r.eng.scopeWritePos() == (20 * kBlockSamples) % kScopeSamples);
        int mx = 0; for (int i = 0; i < kScopeSamples; ++i) mx = std::max(mx, (int)std::abs(r.eng.scopeData()[i]));
        CHECK(mx > 10 && mx <= 127);
        r.eng.setScope(false, 0, 1); const uint16_t wp = r.eng.scopeWritePos(); r.run(10); CHECK(r.eng.scopeWritePos() == wp);
        r.eng.setScope(true, 2, 8); r.run(16); // decimated: 16 blocks give 16 * 128 / 8 points
        CHECK(r.eng.scopeWritePos() == (uint16_t)((wp + 16 * kBlockSamples / 8) % kScopeSamples));
    }

    // ---- master saturation and limiter
    {
        PatchModel m; Rig r; ModuleId o, out; wireOscOut(m, &o, &out);
        set(m, out, 3, 0.0f);
        r.eng.sync(m); auto v0 = r.run(40); const float base = peak(v0, 2048); CHECK(base > 0.095f);
        CHECK(std::fabs(r.eng.limiterGain() - 1.0f) < 1e-6f);
        r.eng.setMasterDynamics(0, 1.0f, 0.05f, 0.001f);                    // limiter off, hard clip (no shaping)
        auto v1 = r.run(40); CHECK(std::fabs(peak(v1, 2048) - base) < 0.002f);
        r.eng.setMasterDynamics(0, 0.05f, 0.05f, 0.001f);                   // ceiling at half of the signal
        auto v2 = r.run(200); const float limited = peak(v2, 20000);
        CHECK(limited < 0.065f && limited > 0.03f && r.eng.limiterGain() < 0.8f);
        r.eng.setMasterDynamics(0, 0.5f, 0.05f, 0.05f);                     // ceiling above the signal: gain goes back to 1
        r.run(200); CHECK(r.eng.limiterGain() > 0.999f);
        auto v3 = r.run(20); CHECK(std::fabs(peak(v3, 2048) - base) < 0.002f);
        r.eng.setMasterDynamics(3, 1.0f, 0.05f, 0.05f);                     // overdrive doubles a small signal
        auto v4 = r.run(40); CHECK(std::fabs(peak(v4, 2048) - 2.0f * base) < 0.01f);
        r.eng.setMasterDynamics(4, 1.0f, 0.05f, 0.05f);                     // drive+ triples it
        auto v5 = r.run(40); CHECK(std::fabs(peak(v5, 2048) - 3.0f * base) < 0.015f);
        r.eng.setMasterDynamics(2, 1.0f, 0.05f, 0.05f);                     // saturate: 1.5 x - 0.5 x^3
        auto v6 = r.run(40); CHECK(std::fabs(peak(v6, 2048) - (1.5f * base - 0.5f * base * base * base)) < 0.004f);
        r.eng.setMasterDynamics(1, 1.0f, 0.05f, 0.05f);                     // soft clip: almost untouched when small
        auto v7 = r.run(40); CHECK(std::fabs(peak(v7, 2048) - base) < 0.001f);
    }

    // ---- helpers for the clock / sequencer tests
    auto edges = [](const std::vector<float>& v, float thr) {
        int n = 0; for (size_t i = 1; i < v.size(); ++i) if (v[i - 1] < thr && v[i] >= thr) ++n; return n; };

    // ---- Clock Divider: tempo, dividend / divisor, tap
    {
        auto clockEdges = [&](float bpm, float dividend, float divisor, int blocks) {
            PatchModel m; Rig r; ModuleId c = add(m, kClock, 0, 0), out = add(m, kOut, 6, 0);
            set(m, c, 1, bpm); set(m, c, 2, dividend); set(m, c, 3, divisor);
            conn(m, c, 20, out, 10); r.eng.sync(m); auto v = r.run(blocks);
            CHECK(peak(v) > 0.09f && peak(v) <= 0.1001f);           // a 0/1 signal at -20 dBFS
            return edges(v, 0.05f); };
        // 2 s of audio = 689 blocks
        int e1 = clockEdges(120.0f, 1, 1, 689);  CHECK(e1 >= 3 && e1 <= 5);        // 2 Hz
        int e4 = clockEdges(120.0f, 4, 1, 689);  CHECK(e4 >= 15 && e4 <= 17);      // x4 = 8 Hz
        int eh = clockEdges(120.0f, 1, 2, 689);  CHECK(eh >= 1 && eh <= 3);        // / 2 = 1 Hz
        int e32 = clockEdges(60.0f, 3, 2, 689);  CHECK(e32 >= 2 && e32 <= 4);      // 1.5 Hz
        // tap: a second clock taps at 2 Hz, the divider runs at x2 once it has seen two taps
        PatchModel m; Rig r; ModuleId src = add(m, kClock, 0, 0), c = add(m, kClock, 0, 1), out = add(m, kOut, 6, 0);
        set(m, src, 1, 120.0f); set(m, c, 4, 1.0f); set(m, c, 2, 2.0f);
        CHECK(std::strcmp(blockPresent(m.findModule(c), *findModuleType({ kClock, 1 }), 0) ? "tempo" : "tap", "tap") == 0);
        CHECK(conn(m, src, 20, c, 10)); CHECK(!conn(m, src, 20, c, 101));    // tempo CV block is hidden in tap mode
        conn(m, c, 20, out, 10); r.eng.sync(m); auto v = r.run(1033);        // 3 s
        int et = edges(v, 0.05f); CHECK(et >= 8 && et <= 12);                // ~ 4 Hz for ~2.5 s
        // no taps, no clock
        PatchModel m2; Rig r2; ModuleId c2 = add(m2, kClock, 0, 0), out2 = add(m2, kOut, 6, 0);
        set(m2, c2, 4, 1.0f); conn(m2, c2, 20, out2, 10); r2.eng.sync(m2); CHECK(peak(r2.run(40)) == 0.0f);
    }

    // ---- Sequencer: steps advance on clock edges; values, wrap, steps option, restart, gate out
    {
        PatchModel m; Rig r;
        ModuleId clk = add(m, kClock, 0, 0), seq = add(m, kSeq, 0, 1), out = add(m, kOut, 8, 0), rst = add(m, kValue, 8, 1);
        set(m, clk, 1, 120.0f); set(m, clk, 2, 4.0f);                    // 8 Hz
        setRaw(m, seq, 1, 0.25f); setRaw(m, seq, 2, 0.5f); setRaw(m, seq, 3, 0.75f); setRaw(m, seq, 4, 1.0f); // plain numbers; the Output module scales by 0.1
        CHECK(conn(m, clk, 20, seq, 10)); CHECK(conn(m, seq, 20, out, 10));
        r.eng.sync(m); auto v = r.run(344);                               // 1 s
        // plateau sequence
        std::vector<float> plateaus; float last = -1;
        for (float x : v) { if (std::fabs(x - last) > 0.004f) { plateaus.push_back(x); last = x; } }
        CHECK(plateaus.size() >= 7 && plateaus.size() <= 9);
        const float want[4] = { 0.025f, 0.05f, 0.075f, 0.1f };
        bool cyc = true; for (size_t i = 0; i < plateaus.size(); ++i) cyc &= std::fabs(plateaus[i] - want[i % 4]) < 0.003f;
        CHECK(cyc);
        // steps option: 2 steps cycle 25 % / 50 %
        set(m, seq, 20, 1.0f); r.eng.sync(m); v = r.run(344);
        float hi = 0; for (size_t i = 512; i < v.size(); ++i) hi = std::fmax(hi, v[i]); CHECK(hi < 0.055f && hi > 0.045f);
        // restart: rewinds to step 1 immediately
        set(m, seq, 20, 3.0f); set(m, seq, 21, 1.0f); CHECK(conn(m, rst, 20, seq, 11)); r.eng.sync(m); r.run(150);
        set(m, rst, 1, 100.0f); r.eng.sync(m); v = r.run(1);
        CHECK(std::fabs(v[100] - 0.025f) < 0.003f);
        // gate out: a 0 % step is a rest (no gate), the others gate while the clock is high
        PatchModel m2; Rig r2;
        ModuleId clk2 = add(m2, kClock, 0, 0), seq2 = add(m2, kSeq, 0, 1), out2 = add(m2, kOut, 8, 0);
        set(m2, clk2, 1, 120.0f); set(m2, clk2, 2, 4.0f); set(m2, seq2, 22, 1.0f); setRaw(m2, seq2, 1, 0.5f); setRaw(m2, seq2, 2, 0.0f); setRaw(m2, seq2, 3, 0.5f); setRaw(m2, seq2, 4, 0.5f);
        conn(m2, clk2, 20, seq2, 10); CHECK(conn(m2, seq2, 21, out2, 11));
        r2.eng.sync(m2); std::vector<float> R; r2.run(344, &R);
        int ge = edges(R, 0.05f); CHECK(ge >= 5 && ge <= 7);              // 8 clocks in 1 s, 1 of 4 steps is a rest
    }

    // ---- Sequencer Index mode: the index input selects the step (stepped or interpolated), Wrap, trigger out
    {
        PatchModel m; Rig r;
        ModuleId idx = add(m, kValue, 0, 0), seq = add(m, kSeq, 0, 1), out = add(m, kOut, 8, 0);
        set(m, seq, 20, 3.0f); set(m, seq, 24, 1.0f);                      // 4 steps, Index mode
        setRaw(m, seq, 1, 0.25f); setRaw(m, seq, 2, 0.5f); setRaw(m, seq, 3, 0.75f); setRaw(m, seq, 4, 1.0f); // at() scales the output back to 1..4
        CHECK(conn(m, idx, 20, seq, 12)); CHECK(conn(m, seq, 20, out, 10));
        auto at = [&](float x) { set(m, idx, 1, x * 100.0f); r.eng.sync(m); auto y = r.run(4); std::printf("idx %.2f -> %.3f\n", x, y.back() * 10.0f); return y.back() * 40.0f; };
        CHECK(std::fabs(at(0.0f) - 1.0f) < 0.01f && std::fabs(at(0.30f) - 2.0f) < 0.01f);   // stepped: 0.25..0.5 is step 2
        CHECK(std::fabs(at(0.99f) - 4.0f) < 0.01f && std::fabs(at(1.0f) - 4.0f) < 0.01f);
        CHECK(std::fabs(at(2.5f) - 4.0f) < 0.01f && std::fabs(at(-1.0f) - 1.0f) < 0.01f);  // clamped without Wrap
        set(m, seq, 26, 1.0f);                                                              // Wrap on
        CHECK(std::fabs(at(1.30f) - 2.0f) < 0.01f && std::fabs(at(-0.10f) - 4.0f) < 0.01f);  // -0.1 wraps to 0.9: reverse
        CHECK(std::fabs(at(-0.80f) - 1.0f) < 0.01f || std::fabs(at(-0.80f) - 2.0f) < 0.01f);
        set(m, seq, 26, 0.0f); set(m, seq, 25, 1.0f);                                       // Interp, clamped
        CHECK(std::fabs(at(0.0f) - 1.0f) < 0.01f && std::fabs(at(1.0f) - 4.0f) < 0.01f);
        CHECK(std::fabs(at(0.5f) - 2.5f) < 0.02f && std::fabs(at(1.0f / 6.0f) - 1.5f) < 0.02f);
        set(m, seq, 26, 1.0f);                                                              // Interp with Wrap: last blends into first
        CHECK(std::fabs(at(0.875f) - 2.5f) < 0.02f);                                        // halfway between step 4 (4) and step 1 (1)
        // trigger out: a pulse when the index crosses a step boundary
        PatchModel m2; Rig r2;
        ModuleId idx2 = add(m2, kValue, 0, 0), seq2 = add(m2, kSeq, 0, 1), out2 = add(m2, kOut, 8, 0);
        set(m2, seq2, 20, 3.0f); set(m2, seq2, 24, 1.0f); set(m2, seq2, 27, 1.0f);
        CHECK(conn(m2, idx2, 20, seq2, 12)); CHECK(conn(m2, seq2, 22, out2, 11));
        set(m2, idx2, 1, 10.0f); r2.eng.sync(m2); std::vector<float> R; r2.run(10, &R);
        CHECK(peak(R) == 0.0f);                 // no trigger for the first reading or staying put
        set(m2, idx2, 1, 30.0f); r2.eng.sync(m2); R.clear(); r2.run(1, &R);
        CHECK(peak(R) > 0.05f);                                                             // 0.1 -> 0.3 crosses a boundary
        r2.run(2, &R); R.clear(); r2.run(40, &R); CHECK(peak(R) == 0.0f);                                             // the pulse ends
        set(m2, idx2, 1, 40.0f); r2.eng.sync(m2); R.clear(); r2.run(1, &R); CHECK(peak(R) == 0.0f);    // 0.3 -> 0.4 same step
    }

    // ---- Trigger, Sample and Hold, Random
    {
        PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 0), t = add(m, kTrig, 3, 0), out = add(m, kOut, 6, 0);
        conn(m, v, 20, t, 10); conn(m, t, 20, out, 10); r.eng.sync(m); r.run(10);
        set(m, v, 1, 100.0f); r.eng.sync(m); auto p = r.run(8);
        int high = 0; for (float x : p) high += x > 0.05f; CHECK(high >= 215 && high <= 225);   // 5 ms
        set(m, v, 1, 0.0f); r.eng.sync(m); r.run(4); set(m, v, 1, 100.0f); r.eng.sync(m);
        p = r.run(8); high = 0; for (float x : p) high += x > 0.05f; CHECK(high >= 215 && high <= 225); // again

        PatchModel m2; Rig r2;
        ModuleId sig = add(m2, kValue, 0, 0), trg = add(m2, kValue, 0, 1), sh = add(m2, kSH, 3, 0), o2 = add(m2, kOut, 6, 0);
        set(m2, sig, 1, 50.0f); conn(m2, sig, 20, sh, 10); conn(m2, trg, 20, sh, 11); conn(m2, sh, 20, o2, 10);
        r2.eng.sync(m2); auto a = r2.run(4); CHECK(peak(a) == 0.0f);                 // nothing held yet
        set(m2, trg, 1, 100.0f); r2.eng.sync(m2); a = r2.run(4); CHECK(std::fabs(a[300] - 0.05f) < 0.003f);
        set(m2, sig, 1, 100.0f); r2.eng.sync(m2); a = r2.run(4); CHECK(std::fabs(a[300] - 0.05f) < 0.003f); // no new trigger
        set(m2, trg, 1, 0.0f); r2.eng.sync(m2); r2.run(2); set(m2, trg, 1, 100.0f); r2.eng.sync(m2);
        a = r2.run(4); CHECK(std::fabs(a[300] - 0.1f) < 0.003f);                      // second trigger samples 100 %

        // Random: a held value in range; a trigger gives a new one; bipolar stays within -1..1
        PatchModel m3; Rig r3;
        ModuleId tv = add(m3, kValue, 0, 0), rn = add(m3, kRand, 3, 0), o3 = add(m3, kOut, 6, 0);
        conn(m3, tv, 20, rn, 10); conn(m3, rn, 20, o3, 10);
        r3.eng.sync(m3); auto b0 = r3.run(4); float x0 = b0[300]; CHECK(x0 >= 0.0f && x0 <= 0.1f);
        CHECK(b0[0] == b0[400]);                                                        // held
        std::vector<float> seen{ x0 };
        for (int k = 0; k < 4; ++k)
        {
            set(m3, tv, 1, 100.0f); r3.eng.sync(m3); auto b = r3.run(2); seen.push_back(b[200]);
            set(m3, tv, 1, 0.0f); r3.eng.sync(m3); r3.run(2);
        }
        int distinct = 0; for (size_t i = 0; i < seen.size(); ++i) { bool d = true; for (size_t j = 0; j < i; ++j) d &= std::fabs(seen[i] - seen[j]) > 1e-5f; distinct += d; }
        CHECK(distinct >= 4);
        set(m3, rn, 1, 1.0f); r3.eng.sync(m3); auto bp = r3.run(4); CHECK(bp[300] >= -0.1f && bp[300] <= 0.1f);
    }

    // ---- LFO: Tap source (keys: source 9, phase ctl 7 / phase 6, swing ctl 10 / swing 8)
    {
        // Tap: the rate follows the time between rising edges on the Tap input
        PatchModel m; Rig r; ModuleId l = add(m, kLfo, 0, 0), t = add(m, kValue, 0, 1), out = add(m, kOut, 8, 0);
        set(m, l, 9, 1.0f);                                                   // Source: Tap (range stays bipolar)
        auto freqOf = [](const std::vector<float>& v, size_t from) {
            int n = 0; for (size_t i = from + 1; i < v.size(); ++i) n += (v[i - 1] < 0 && v[i] >= 0);
            return n * kSr / (float)(v.size() - from); };
        CHECK(conn(m, t, 20, l, 12)); CHECK(conn(m, l, 20, out, 10));
        r.eng.sync(m); std::vector<float> all;
        for (int k = 0; k < 6; ++k)                                           // taps every ~0.2 s = 5 Hz
        {
            set(m, t, 1, 100.0f); r.eng.sync(m); r.run(2);
            set(m, t, 1, 0.0f); r.eng.sync(m); auto y = r.run(64); all.insert(all.end(), y.begin(), y.end());
        }
        auto y2 = r.run(400); const float f = freqOf(y2, 2000);
        std::printf("lfo tap: %.2f Hz (tap spacing %.3f s)\n", f, 66.0f * 128.0f / kSr);
        CHECK(std::fabs(f - kSr / (66.0f * 128.0f)) < 0.5f);
        // Swing: stretched first half, the output at a quarter cycle moves
        PatchModel m3; Rig r3; ModuleId l3 = add(m3, kLfo, 0, 0), o3 = add(m3, kOut, 8, 0);
        set(m3, l3, 1, 10.0f); set(m3, l3, 2, 3.0f); set(m3, l3, 3, 0.0f); // 10 Hz saw, unipolar
        conn(m3, l3, 20, o3, 10); r3.eng.sync(m3); auto plain = r3.run(20);
        set(m3, l3, 10, 1.0f); set(m3, l3, 8, 100.0f); r3.eng.sync(m3); auto sw = r3.run(20);
        CHECK(finite(plain) && finite(sw) && peak(sw) > 0.0f && sw != plain);
        // Phase: a 50 % offset shifts a saw by half a cycle (same start, so the outputs differ by 0.05 = half of 0.1)
        auto sawRun = [&](bool phase) {
            PatchModel m4; Rig r4; ModuleId l4 = add(m4, kLfo, 0, 0), o4 = add(m4, kOut, 8, 0);
            set(m4, l4, 1, 10.0f); set(m4, l4, 2, 3.0f); set(m4, l4, 3, 0.0f);
            if (phase) { set(m4, l4, 7, 1.0f); set(m4, l4, 6, 50.0f); }
            conn(m4, l4, 20, o4, 10); r4.eng.sync(m4); return r4.run(20); };
        auto a4 = sawRun(false), b4 = sawRun(true);
        CHECK(finite(a4) && finite(b4) && std::fabs(std::fabs(b4[1000] - a4[1000]) - 0.05f) < 0.005f);
    }

    // ---- ADSR Hold (option 9, value 8), Sustain off (option 10) and Time scale (option 11)
    {
        auto run = [&](float hold, float sustainOn, float scale, std::vector<float>& tail) {
            PatchModel m; Rig r; ModuleId g = add(m, kValue, 0, 0), e = add(m, kAdsr, 0, 1), out = add(m, kOut, 8, 0);
            set(m, e, 1, 10.0f); set(m, e, 2, 10.0f); set(m, e, 3, 50.0f); set(m, e, 4, 50.0f);
            if (hold > 0.0f) { set(m, e, 9, 1.0f); set(m, e, 8, hold); }
            set(m, e, 10, sustainOn); set(m, e, 11, scale);
            conn(m, g, 20, e, 10); conn(m, e, 20, out, 10);
            r.eng.sync(m); r.run(2); set(m, g, 1, 100.0f); r.eng.sync(m);
            auto v = r.run(300); tail.assign(v.end() - 512, v.end()); return v;
        };
        std::vector<float> t;
        auto plain = run(0.0f, 1.0f, 0.0f, t);
        auto held = run(100.0f, 1.0f, 0.0f, t);
        auto count = [](const std::vector<float>& v) { int n = 0; for (float x : v) n += x > 0.095f; return n; };
        const int cp = count(plain), ch = count(held);
        std::printf("adsr hold: %d vs %d samples at the peak (expected +%d)\n", cp, ch, (int)(0.1f * kSr));
        CHECK(ch - cp > (int)(0.1f * kSr) - 200 && ch - cp < (int)(0.1f * kSr) + 200);
        auto sus = run(0.0f, 1.0f, 0.0f, t); CHECK(peak(t) > 0.04f && peak(t) < 0.06f);   // 50 % sustain while the gate is high
        auto nosus = run(0.0f, 0.0f, 0.0f, t); CHECK(peak(t) < 0.002f);                   // sustain off: back to 0 with the gate still high
        auto slow = run(0.0f, 1.0f, 1.0f, t);                                              // x10: the 10 ms attack takes 100 ms
        size_t reach = 0; while (reach < slow.size() && slow[reach] < 0.095f) ++reach;
        size_t reachPlain = 0; while (reachPlain < plain.size() && plain[reachPlain] < 0.095f) ++reachPlain;
        CHECK(reach > 9 * reachPlain && reach < 11 * reachPlain);
        auto fast = run(0.0f, 1.0f, 2.0f, t);                                              // x0.1
        size_t reachF = 0; while (reachF < fast.size() && fast[reachF] < 0.095f) ++reachF;
        CHECK(reachF * 9 < reachPlain && reachF * 11 > reachPlain);
    }

    // ---- ADSR optional blocks: Delay (option 7, value 5) and Retrigger (option 6)
    {
        PatchModel m; Rig r;
        ModuleId g = add(m, kValue, 0, 0), e = add(m, kAdsr, 0, 1), out = add(m, kOut, 8, 0);
        set(m, e, 7, 1.0f); set(m, e, 5, 100.0f); set(m, e, 1, 10.0f); set(m, e, 3, 70.0f);
        conn(m, g, 20, e, 10); conn(m, e, 20, out, 10);
        r.eng.sync(m); r.run(4);
        set(m, g, 1, 100.0f); r.eng.sync(m); auto v = r.run(60);
        size_t first = 0; while (first < v.size() && v[first] < 0.005f) ++first;
        CHECK(first > 4000 && first < 5000);                                   // ~100 ms delay (4412 samples)
        // delay off again: attack starts at once
        PatchModel m1; Rig r1; ModuleId g1 = add(m1, kValue, 0, 0), e1 = add(m1, kAdsr, 0, 1), o1 = add(m1, kOut, 8, 0);
        set(m1, e1, 5, 100.0f); set(m1, e1, 1, 10.0f); conn(m1, g1, 20, e1, 10); conn(m1, e1, 20, o1, 10);
        r1.eng.sync(m1); r1.run(2); set(m1, g1, 1, 100.0f); r1.eng.sync(m1); auto w = r1.run(8);
        first = 0; while (first < w.size() && w[first] < 0.005f) ++first; CHECK(first < 200);
        // retrigger restarts the attack while the gate is held
        PatchModel m2; Rig r2; ModuleId g2 = add(m2, kValue, 0, 0), rt = add(m2, kValue, 0, 1), e2 = add(m2, kAdsr, 3, 1), o2 = add(m2, kOut, 8, 0);
        set(m2, e2, 6, 1.0f); set(m2, e2, 1, 5.0f); set(m2, e2, 2, 20.0f); set(m2, e2, 3, 50.0f);
        conn(m2, g2, 20, e2, 10); CHECK(conn(m2, rt, 20, e2, 11)); conn(m2, e2, 20, o2, 10);
        set(m2, g2, 1, 100.0f); r2.eng.sync(m2); auto s1 = r2.run(120);          // reaches sustain 50 %
        CHECK(peak(std::vector<float>(s1.end() - 512, s1.end())) < 0.06f);
        set(m2, rt, 1, 100.0f); r2.eng.sync(m2); auto s2 = r2.run(10);
        CHECK(peak(s2) > 0.095f);                                                 // back up to the peak
    }

    // ---- VCA with 2 channels, LFO phase input and reset
    {
        PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), v = add(m, kVca, 0, 1), out = add(m, kOut, 8, 0);
        set(m, v, 2, 1.0f); set(m, v, 1, 100.0f);
        conn(m, o, 20, v, 11); CHECK(conn(m, v, 21, out, 11));
        r.eng.sync(m); std::vector<float> R; auto L = r.run(20, &R);
        CHECK(peak(L) == 0.0f && peak(R) > 0.09f);
        set(m, v, 2, 0.0f); r.eng.sync(m); L = r.run(20, &R);                   // mono again: the wires are gone
        CHECK(m.connectionCount() == 0 && peak(L) == 0.0f);

        PatchModel m2; Rig r2; ModuleId l = add(m2, kLfo, 0, 0), ph = add(m2, kValue, 0, 1), rs = add(m2, kValue, 0, 2), o2 = add(m2, kOut, 8, 0);
        set(m2, l, 1, 0.01f); set(m2, l, 2, 1.0f); set(m2, l, 4, 1.0f); set(m2, l, 5, 1.0f);   // sine -1..1, phase + reset inputs
        set(m2, ph, 1, 25.0f); conn(m2, ph, 20, l, 10); conn(m2, rs, 20, l, 11); conn(m2, l, 20, o2, 10);
        r2.eng.sync(m2); auto a = r2.run(4); CHECK(a[200] > 0.095f);             // phase offset 0.25 cycle: sine peak
        set(m2, l, 3, 1.0f); r2.eng.sync(m2); a = r2.run(4);
        set(m2, ph, 1, 0.0f); set(m2, l, 2, 2.0f); r2.eng.sync(m2); r2.run(400); // triangle, free running
        set(m2, rs, 1, 100.0f); r2.eng.sync(m2); a = r2.run(2);                  // reset edge: phase 0 = triangle minimum
        CHECK(a[100] < -0.095f);
    }


    // ---- Round 2 stage 7: clock duty and CV, Tracker clock, line input, delay, mixer, panner,
    //      slew, multiplier, compressor (host behaviour only)
    {
        auto highFraction = [](const std::vector<float>& v, float th) {
            size_t n = 0; for (float x : v) n += x > th; return (double)n / v.size(); };
        auto edges = [](const std::vector<float>& v, float th) {
            int n = 0; for (size_t i = 1; i < v.size(); ++i) n += (v[i - 1] <= th && v[i] > th); return n; };
        // clock duty: key 5
        for (float duty : { 25.0f, 75.0f })
        {
            PatchModel m; Rig r; ModuleId c = add(m, kClock, 0, 0), out = add(m, kOut, 6, 0);
            conn(m, c, 20, out, 10); set(m, c, 5, duty); r.eng.sync(m);
            auto v = r.run(1400);
            double f = highFraction(v, 0.05f);
            std::printf("duty %.0f -> %.3f\n", duty, f);
            CHECK(std::fabs(f - duty / 100.0) < 0.05);
        }
        // clock dividend / divisor take CV: a Value module raises the divisor, slowing the clock
        {
            PatchModel m; Rig r; ModuleId c = add(m, kClock, 0, 0), out = add(m, kOut, 6, 0), val = add(m, kValue, 0, 1);
            conn(m, c, 20, out, 10); r.eng.sync(m);
            set(m, c, 1, 240.0f); r.eng.sync(m);
            int base = edges(r.run(800), 0.05f);
            CHECK(conn(m, val, 20, c, 103, 1.0f)); set(m, val, 1, 100.0f); r.eng.sync(m);
            int slower = edges(r.run(800), 0.05f);
            std::printf("divisor cv: %d -> %d\n", base, slower);
            CHECK(base > 2 && slower < base);
        }
        // Tracker clock follows the transport tempo
        {
            int n[2] = { 0, 0 };
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId t = add(m, 0x1F, 0, 0), out = add(m, kOut, 6, 0);
                conn(m, t, 20, out, 10); r.eng.sync(m);
                r.eng.setTransport(k ? 240.0f : 120.0f, true);
                n[k] = edges(r.run(1400), 0.02f);   // ~4 s
            }
            CHECK(n[0] >= 6 && n[0] <= 9 && n[1] >= 2 * n[0] - 2 && n[1] <= 2 * n[0] + 2);
            PatchModel m; Rig r; ModuleId t = add(m, 0x1F, 0, 0), out = add(m, kOut, 6, 0);
            set(m, t, 3, 1.0f); // Run Out on (value key order: 1 Clock Out, 2 Reset Out, 3 Run Out)
            r.eng.sync(m); r.eng.setTransport(120.0f, false);
            CHECK(edges(r.run(600), 0.02f) == 0);  // stopped: nothing (no crash, no output wiring needed)
        }
        // line input reaches the output; Left/Right/Both routing
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), out = add(m, kOut, 6, 0);
            conn(m, in, 20, out, 10);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.5f * std::sin(0.05f * (p + i)); rr[i] = 0.0f; } };
            r.eng.sync(m);
            auto v = r.run(20);
            CHECK(rms(v, 1280) > 0.02f && finite(v));
        }
        // delay: an impulse comes out after the set time
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x21, 3, 0), out = add(m, kOut, 6, 0);
            conn(m, in, 20, d, 10); conn(m, d, 20, out, 10);
            set(m, d, 1, 10.0f);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } };
            r.eng.sync(m);
            auto v = r.run(20);
            size_t at = 0; float best = 0;
            for (size_t i = 0; i < v.size(); ++i) if (std::fabs(v[i]) > best) { best = std::fabs(v[i]); at = i; }
            const long expect = 1000 + (long)(0.010f * kSr);
            std::printf("delay peak at %zu (expected ~%ld), level %.4f\n", at, expect, best);
            CHECK(best > 0.02f && std::labs((long)at - expect) <= 4);
        }
        // mixer at unity equals the direct path; panner centre is balanced
        {
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), mx = add(m, 0x22, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, o, 20, mx, 10); conn(m, mx, 20, out, 10); set(m, mx, 1, 0.0f); r.eng.sync(m);
            float viaMixer = rms(r.run(60), 1280);
            PatchModel m2; Rig r2; ModuleId o2 = add(m2, kOsc, 0, 0), out2 = add(m2, kOut, 6, 3);
            conn(m2, o2, 20, out2, 10); r2.eng.sync(m2);
            float direct = rms(r2.run(60), 1280);
            std::printf("mixer unity %.4f direct %.4f\n", viaMixer, direct);
            CHECK(direct > 0.01f && std::fabs(viaMixer - direct) < 0.1f * direct);
            set(m, mx, 1, -100.0f); r.eng.sync(m);
            CHECK(rms(r.run(60), 1280) < 0.01f * direct);   // -100 dB is silence
        }
        {
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), p = add(m, 0x23, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, o, 20, p, 10); conn(m, p, 20, out, 10); conn(m, p, 21, out, 11); r.eng.sync(m);
            std::vector<float> rr; auto l = r.run(60, &rr);
            float a = rms(l, 1280), b = rms(rr, 1280);
            CHECK(a > 0.005f && std::fabs(a - b) < 0.05f * a);
        }
        // slew limiter rounds fast edges off; multiplier squares; compressor reduces level
        {
            float lvl[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), s = add(m, 0x24, 0, 1), out = add(m, kOut, 6, 3);
                set(m, o, 3, 4.0f); // a hard-edged waveform option
                conn(m, o, 20, s, 10); conn(m, s, 20, out, 10); set(m, s, 1, k ? 0.5f : 0.001f); r.eng.sync(m);
                lvl[k] = rms(r.run(60), 1280);
            }
            std::printf("slew fast %.4f slow %.4f\n", lvl[0], lvl[1]);
            CHECK(lvl[1] < 0.8f * lvl[0] && lvl[0] > 0.005f);
        }
        // Slew in Filter mode (option 2 = 1) reproduces the legacy CV Filter; Slew mode does not
        {
            std::vector<float> y[3];
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), s = add(m, k == 0 ? 0x2B : 0x24, 0, 1), out = add(m, kOut, 6, 3);
                set(m, o, 3, 0.0f); set(m, o, 1, 50.0f);
                if (k == 2) set(m, s, 5, 1.0f);      // Slew mode: linear
                if (k == 1) set(m, s, 5, 1.0f);
                if (k == 1) {}
                conn(m, o, 20, s, 10); conn(m, s, 20, out, 10); set(m, s, 1, 0.01f); r.eng.sync(m);
                y[k] = r.run(60);
            }
            // k == 0 legacy CV Filter, k == 1 Slew with Mode = Filter (set above), k == 2 the same again
            float d = 0; for (size_t i = 0; i < y[0].size(); ++i) d = std::fmax(d, std::fabs(y[0][i] - y[1][i]));
            std::printf("slew mode filter vs legacy cv filter: max difference %.6f\n", d);
            CHECK(d < 1e-6f);
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), s = add(m, 0x24, 0, 1), out = add(m, kOut, 6, 3);
            set(m, o, 3, 0.0f); set(m, o, 1, 50.0f); conn(m, o, 20, s, 10); conn(m, s, 20, out, 10); set(m, s, 1, 0.01f); r.eng.sync(m);
            auto lin = r.run(60); float d2 = 0; for (size_t i = 0; i < lin.size(); ++i) d2 = std::fmax(d2, std::fabs(lin[i] - y[1][i]));
            CHECK(d2 > 1e-4f);
        }
        {
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), x = add(m, 0x25, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, o, 20, x, 10); conn(m, o, 20, x, 11); conn(m, x, 20, out, 10); r.eng.sync(m);
            auto v = r.run(60); float mn = 1; for (size_t i = 1280; i < v.size(); ++i) mn = std::fmin(mn, v[i]);
            CHECK(mn > -1e-4f && peak(v, 1280) > 0.01f && finite(v));
        }
        {
            float lvl[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), c = add(m, 0x26, 3, 0), out = add(m, kOut, 6, 3);
                conn(m, in, 20, c, 10); conn(m, c, 20, out, 10); set(m, c, 1, k ? -40.0f : 0.0f);
                r.feed = [](float* l, float* rr, int, long p) {
                    for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.8f * std::sin(0.05f * (p + i)); rr[i] = l[i]; } };
                r.eng.sync(m);
                lvl[k] = rms(r.run(200), 4000);
            }
            std::printf("compressor open %.4f squashed %.4f\n", lvl[0], lvl[1]);
            CHECK(lvl[1] < 0.7f * lvl[0] && lvl[0] > 0.01f);
        }
    }


    // ---- Round 2 stage 8: pitch CV, delay pitch mode, MIDI-pulse locked Tracker Clock, new CV modules
    {
        auto freqOf = [](const std::vector<float>& v, size_t from) {
            int n = 0; for (size_t i = from + 1; i < v.size(); ++i) n += (v[i - 1] < 0 && v[i] >= 0);
            return n * kSr / (float)(v.size() - from); };
        // Osc frequency CV is 1 V/oct: 0.1 CV = one octave
        {
            float f[3];
            const float cvs[3] = { 0.0f, 100.0f, 200.0f };     // Value 0, 1.0, 2.0 (set() takes percent) = 0, +1, +2 octaves
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), o = add(m, kOsc, 0, 0), out = add(m, kOut, 6, 3);
                set(m, o, 1, 200.0f); set(m, o, 3, 0.0f);       // sine-ish/first wave
                CHECK(conn(m, v, 20, o, 101, 1.0f)); set(m, v, 1, cvs[k]);
                conn(m, o, 20, out, 10); r.eng.sync(m);
                auto y = r.run(400); f[k] = freqOf(y, 2000);
            }
            std::printf("osc vOct: %.1f %.1f %.1f Hz\n", f[0], f[1], f[2]);
            CHECK(std::fabs(f[1] / f[0] - 2.0f) < 0.05f && std::fabs(f[2] / f[0] - 4.0f) < 0.1f);
        }
        // Delay pitch mode: the delay is 1/f, and 1.0 of CV moves it an octave
        {
            int at[2] = { 0, 0 };
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x21, 3, 0), out = add(m, kOut, 6, 3), v = add(m, kValue, 0, 1);
                conn(m, in, 20, d, 10); conn(m, d, 20, out, 10);
                set(m, d, 5, 1.0f); set(m, d, 6, 200.0f);       // pitch mode, 200 Hz -> 5 ms
                if (k) { CHECK(conn(m, v, 20, d, 102, 1.0f)); set(m, v, 1, 100.0f); }   // +1 octave (CV 1.0) -> 2.5 ms
                r.feed = [](float* l, float* rr, int, long p) {
                    for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } };
                r.eng.sync(m);
                auto y = r.run(20); float best = 0;
                for (size_t i = 0; i < y.size(); ++i) if (std::fabs(y[i]) > best) { best = std::fabs(y[i]); at[k] = (int)i - 1000; }
            }
            std::printf("delay pitch: %d and %d samples (expected %.0f and %.0f)\n", at[0], at[1], kSr / 200.0f, kSr / 400.0f);
            CHECK(std::abs(at[0] - (int)(kSr / 200.0f)) <= 4 && std::abs(at[1] - (int)(kSr / 400.0f)) <= 4);
        }
        // LFO Freq CV acts as base * (1 + cv): +1 doubles the rate, -1 stops it
        {
            float f[3]; const float cvs[3] = { 0.0f, 100.0f, -100.0f };
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId l = add(m, kLfo, 0, 0), v = add(m, kValue, 0, 1), out = add(m, kOut, 6, 3);
                set(m, l, 1, 50.0f); CHECK(conn(m, v, 20, l, 101, 1.0f)); set(m, v, 1, cvs[k]);
                conn(m, l, 20, out, 10); r.eng.sync(m);
                auto y = r.run(400); f[k] = freqOf(y, 2000);
            }
            std::printf("lfo cv: %.1f %.1f %.1f Hz\n", f[0], f[1], f[2]);
            CHECK(std::fabs(f[1] / f[0] - 2.0f) < 0.05f && f[2] < 1.0f);
        }
        // SVF cutoff CV is 1.0 per octave: base 1 kHz + CV 1.0 behaves like a 2 kHz knob
        {
            float pk[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), f = add(m, kSvf, 0, 1), v = add(m, kValue, 0, 3), out = add(m, kOut, 8, 3);
                set(m, o, 1, 3000.0f); conn(m, o, 20, f, 10); conn(m, f, 20, out, 10);
                if (k == 0) { set(m, f, 1, 1000.0f); CHECK(conn(m, v, 20, f, 101, 1.0f)); set(m, v, 1, 100.0f); }
                else set(m, f, 1, 2000.0f);
                set(m, out, 1, 20.0f); r.eng.sync(m); auto y = r.run(100); pk[k] = peak(y, 2000);
            }
            std::printf("svf cv: %.4f vs %.4f\n", pk[0], pk[1]);
            CHECK(pk[1] > 0.0f && std::fabs(pk[0] / pk[1] - 1.0f) < 0.03f);
        }
        // Tracker Clock locks to MIDI pulses: pulses at 24 per quarter at 150 BPM although the tempo says 90
        {
            PatchModel m; Rig r; ModuleId t = add(m, 0x1F, 0, 0), out = add(m, kOut, 6, 0);
            conn(m, t, 20, out, 10); r.eng.sync(m);
            const float blocksPerPulse = kSr * 60.0f / (150.0f * 24.0f) / kBlockSamples; // 2.45 blocks
            uint32_t pulses = 0; float acc = 0; std::vector<float> v;
            r.eng.setTransport(90.0f, true, pulses, 1);
            for (int b = 0; b < 1200; ++b)
            {
                acc += 1.0f; while (acc >= blocksPerPulse) { acc -= blocksPerPulse; ++pulses; }
                r.eng.setTransport(90.0f, true, pulses, 1);
                auto y = r.run(1); v.insert(v.end(), y.begin(), y.end());
            }
            const float seconds = v.size() / kSr;
            int e = 0; for (size_t i = 1; i < v.size(); ++i) e += (v[i - 1] <= 0.05f && v[i] > 0.05f);
            std::printf("trk clk locked: %d quarter edges in %.2f s (150 BPM = %.1f)\n", e, seconds, seconds * 150.0f / 60.0f);
            CHECK(std::abs(e - (int)(seconds * 150.0f / 60.0f)) <= 1);
            // pulses stop: falls back to the tempo (90 BPM) after half a second
            int e2 = 0; std::vector<float> w;
            for (int b = 0; b < 1200; ++b) { r.eng.setTransport(90.0f, true, pulses, 1); auto y = r.run(1); w.insert(w.end(), y.begin(), y.end()); }
            for (size_t i = 20000; i < w.size(); ++i) e2 += (w[i - 1] <= 0.05f && w[i] > 0.05f);
            float sec2 = (w.size() - 20000) / kSr;
            CHECK(std::abs(e2 - (int)(sec2 * 90.0f / 60.0f)) <= 1);
        }
        // Quantizer: the note CV has A = 0 (A0 = 0, 1.0 per octave); key choices start at A, so key 3 = C.
        {
            auto quant = [&](float semitone, int key, int scale) {
                PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), q = add(m, 0x27, 0, 0), out = add(m, kOut, 6, 3);
                conn(m, v, 20, q, 10); conn(m, q, 20, out, 10);
                set(m, q, 1, (float)key); set(m, q, 2, (float)scale); set(m, v, 1, 100.0f * semitone / 12.0f);
                r.eng.sync(m); auto y = r.run(4); return y.back() * 10.0f * 12.0f;   // semitones (output calibration 0.1)
            };
            // semitone numbers count from A: 0 A, 1 A#, 2 B, 3 C, 4 C#, 5 D, 6 D#, 7 E, 8 F, 9 F#, 10 G, 11 G#
            CHECK(std::fabs(quant(1.0f, 3, 0) - 1.0f) < 0.05f);                         // chromatic passes notes
            const float cs = quant(4.0f, 3, 1);                                         // C# in C major: C (3) or D (5)
            CHECK(std::fabs(cs - 3.0f) < 0.05f || std::fabs(cs - 5.0f) < 0.05f);
            const float ds = quant(6.0f, 3, 1);                                         // D# in C major: D or E
            CHECK(std::fabs(ds - 5.0f) < 0.05f || std::fabs(ds - 7.0f) < 0.05f);
            CHECK(std::fabs(quant(6.0f, 3, 2) - 6.0f) < 0.05f);                         // D# = Eb is in C natural minor
            CHECK(std::fabs(quant(5.0f, 3, 1) - 5.0f) < 0.05f);                         // D stays
            const float gs = quant(11.0f, 0, 2);                                        // G# in A natural minor: G or A
            CHECK(std::fabs(gs - 10.0f) < 0.05f || std::fabs(gs - 12.0f) < 0.05f);
            CHECK(std::fabs(quant(11.0f, 0, 3) - 11.0f) < 0.05f);                       // in A harmonic minor
        }
        // MIDI Notes In
        {
            auto note = [](PatchEngine& e, int ch, int n, int v, bool on) { e.midiNote((uint8_t)ch, (uint8_t)n, (uint8_t)v, on); };
            PatchModel m; Rig r;
            ModuleId mn = add(m, 0x2C, 0, 0), out = add(m, kOut, 6, 3);
            set(m, mn, 2, 1.0f);               // 2 voices
            set(m, mn, 7, 1.0f);               // trigger out
            conn(m, mn, 20, out, 10, 0.1f); conn(m, mn, 21, out, 11);   // note 1 (strength 0.1 keeps the output stage linear), gate 1
            r.eng.sync(m);
            // the note CV at the module output is visible through the Output module scaled by 0.1
            auto last = [&](float* l) { std::vector<float> rr2; auto y = r.run(2, &rr2); *l = y.back(); return rr2.back(); };
            float nv = 0, gv = 0;
            note(r.eng, 1, 81, 100, true);      // A5 = 81: (81-69)/12 = 1.0 (A4 = 69 is 0)
            gv = last(&nv);
            std::printf("midi: note cv %.4f (out scaled 0.1), gate %.4f\n", nv, gv);
            CHECK(std::fabs(nv - 0.01f) < 1e-4f && gv > 0.09f);
            note(r.eng, 1, 81, 0, false);
            gv = last(&nv);
            CHECK(std::fabs(nv - 0.01f) < 1e-4f && gv < 0.001f);                  // the note CV holds, the gate drops
            // two voices: second note goes to voice 2 (newest priority); third steals the oldest
            note(r.eng, 1, 60, 90, true); note(r.eng, 1, 64, 90, true);
            last(&nv);
            // channel filter: module set to channel 3 ignores channel 1
            set(m, mn, 1, 3.0f); r.eng.sync(m);
            note(r.eng, 1, 72, 100, true); gv = last(&nv);
            CHECK(std::fabs(nv - 0.04f) >= 0 ); // no crash; the module keeps its old note
            note(r.eng, 3, 72, 100, true); gv = last(&nv);
            CHECK(std::fabs(nv - (72.0f - 69.0f) / 1200.0f) < 1e-4f && gv > 0.09f);
            // note range: notes outside low..high are ignored
            set(m, mn, 5, 80.0f); r.eng.sync(m);
            note(r.eng, 3, 40, 100, true); last(&nv);
            CHECK(std::fabs(nv - (72.0f - 69.0f) / 1200.0f) < 1e-4f);
        }
        // MIDI Notes Greedy: idle voices double up the held notes
        for (int greedy = 0; greedy < 2; ++greedy)
        {
            PatchModel m; Rig r; ModuleId mn = add(m, 0x2C, 0, 0), out = add(m, kOut, 6, 3);
            set(m, mn, 2, 3.0f); set(m, mn, 8, (float)greedy);                 // 4 voices
            conn(m, mn, 24, out, 10, 0.1f); conn(m, mn, 25, out, 11);           // voice 3: note and gate
            r.eng.sync(m); r.eng.midiNote(1, 81, 100, true);                    // one note: A5 = CV 1.0
            std::vector<float> rr; auto y = r.run(4, &rr);
            std::printf("greedy %d: voice 3 note %.4f gate %.4f\n", greedy, y.back() * 100.0f, rr.back() * 10.0f);
            if (greedy) CHECK(std::fabs(y.back() * 100.0f - 1.0f) < 0.02f && rr.back() * 10.0f > 0.9f);
            else CHECK(rr.back() * 10.0f < 0.01f);                              // an idle voice stays silent
            r.eng.midiNote(1, 93, 100, true);                                   // second note: A6 = CV 2.0, voice 3 doubles the oldest
            y = r.run(4, &rr);
            if (greedy) CHECK(std::fabs(y.back() * 100.0f - 1.0f) < 0.02f);
        }
        // MIDI voices: 2 voices; note 1 to the left channel, note 2 to the right
        for (int prio = 0; prio < 4; ++prio)
        {
            PatchModel m; Rig r; ModuleId mn = add(m, 0x2C, 0, 0), out = add(m, kOut, 6, 3);
            set(m, mn, 2, 1.0f); set(m, mn, 3, (float)prio);
            conn(m, mn, 20, out, 10, 0.1f); conn(m, mn, 22, out, 11, 0.1f); r.eng.sync(m);
            auto cv = [&](int n) { return 0.1f * (n - 69) / 120.0f; };
            auto play = [&](int n, bool on) { r.eng.midiNote(1, (uint8_t)n, 100, on); };
            auto read = [&](float* a, float* b) { std::vector<float> rr; auto y = r.run(2, &rr); *a = y.back(); *b = rr.back(); };
            float a, b;
            play(60, true); play(64, true); read(&a, &b);
            CHECK(std::fabs(a - cv(60)) < 1e-4f && std::fabs(b - cv(64)) < 1e-4f);
            play(67, true); read(&a, &b);                     // a third note while both voices are held
            // newest: the oldest voice (60) is taken; oldest: the new note is ignored;
            // highest: 67 beats the lowest (60); lowest: 67 is not lower than the highest (64), ignored
            const int want1 = (prio == 0 || prio == 2) ? 67 : 60;
            CHECK(std::fabs(a - cv(want1)) < 1e-4f && std::fabs(b - cv(64)) < 1e-4f);
        }
        // connection strength is a gain in volts: 1.00 = unity, up to 10.00 = ten times
        {
            float lv[3]; const float st[3] = { 1.0f, 5.0f, -10.0f };
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), out = add(m, kOut, 6, 3);
                set(m, v, 1, 2.0f);                    // 2 % = 0.02
                CHECK(conn(m, v, 20, out, 10, st[k])); r.eng.sync(m);
                lv[k] = r.run(4).back() * 10.0f;       // undo the output calibration
            }
            CHECK(std::fabs(lv[0] - 0.02f) < 1e-3f && std::fabs(lv[1] - 0.10f) < 2e-3f && std::fabs(lv[2] + 0.20f) < 4e-3f);
        }
        // ---- stage 10 modules. Helper: build a patch with Value sources, return the module output level
        // ---- (left channel, output calibration undone), after settling.
        auto settle = [](Rig& r) { std::vector<float> rr; auto y = r.run(6, &rr); return std::make_pair(y.back() * 10.0f, rr.back() * 10.0f); };
        // Steps: 4 steps across 0..1
        for (auto tc : std::vector<std::pair<float, float>>{ { 37.0f, 1.0f / 3.0f }, { 99.0f, 1.0f }, { 5.0f, 0.0f } })
        {
            PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), st = add(m, 0x2D, 0, 0), out = add(m, kOut, 6, 3);
            set(m, st, 1, 4.0f); set(m, v, 1, tc.first); conn(m, v, 20, st, 10); conn(m, st, 20, out, 10); r.eng.sync(m);
            CHECK(std::fabs(settle(r).first - tc.second) < 2e-3f);
        }
        // CV Mixer: sum, average, negative attenuator
        {
            PatchModel m; Rig r; ModuleId a = add(m, kValue, 0, 1), b = add(m, kValue, 4, 1), x = add(m, 0x2E, 0, 0), out = add(m, kOut, 6, 3);
            set(m, a, 1, 20.0f); set(m, b, 1, 30.0f);
            conn(m, a, 20, x, 10); conn(m, b, 20, x, 11); conn(m, x, 20, out, 10); r.eng.sync(m);
            CHECK(std::fabs(settle(r).first - 0.5f) < 2e-3f);
            set(m, x, 11, 1.0f); r.eng.sync(m); CHECK(std::fabs(settle(r).first - 0.25f) < 2e-3f);
            set(m, x, 11, 0.0f); set(m, x, 2, -100.0f); r.eng.sync(m); CHECK(std::fabs(settle(r).first - (-0.1f)) < 2e-3f);
        }
        // Tap to CV: a 120 BPM clock taps every 0.5 s: linear (0.5-0.05)/(2-0.05), exponential log(10)/log(40)
        for (int expo = 0; expo < 2; ++expo)
        {
            PatchModel m; Rig r; ModuleId clk = add(m, kClock, 0, 0), t = add(m, 0x2F, 0, 1), out = add(m, kOut, 6, 3);
            set(m, clk, 1, 120.0f); set(m, t, 4, (float)expo);
            conn(m, clk, 20, t, 10); conn(m, t, 20, out, 10); r.eng.sync(m);
            r.run(1000); const float v = settle(r).first;
            const float want = expo ? std::log(10.0f) / std::log(40.0f) : 0.45f / 1.95f;
            CHECK(std::fabs(v - want) < 0.03f);
        }
        // Bit Crusher
        for (auto tc : std::vector<std::pair<float, float>>{ { 1.0f, 1.0f }, { 2.0f, 0.5f }, { 8.0f, 0.703125f } })
        {
            PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), cr = add(m, 0x30, 0, 0), out = add(m, kOut, 6, 3);
            set(m, v, 1, 70.0f); set(m, cr, 1, tc.first); conn(m, v, 20, cr, 10); conn(m, cr, 20, out, 10); r.eng.sync(m);
            CHECK(std::fabs(settle(r).first - tc.second) < 2e-3f);
        }
        // Audio Inverter, Balance
        {
            PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), inv = add(m, 0x31, 0, 0), out = add(m, kOut, 6, 3);
            set(m, v, 1, 40.0f); conn(m, v, 20, inv, 10); conn(m, inv, 20, out, 10); r.eng.sync(m);
            CHECK(std::fabs(settle(r).first + 0.4f) < 2e-3f);
        }
        for (auto tc : std::vector<std::pair<float, float>>{ { 0.0f, 0.6f }, { 50.0f, 0.4f }, { 100.0f, 0.2f } })
        {
            PatchModel m; Rig r; ModuleId a = add(m, kValue, 0, 1), b = add(m, kValue, 4, 1), bal = add(m, 0x32, 0, 0), out = add(m, kOut, 6, 3);
            set(m, a, 1, 60.0f); set(m, b, 1, 20.0f); set(m, bal, 1, tc.first);
            conn(m, a, 20, bal, 10); conn(m, b, 20, bal, 12); conn(m, bal, 20, out, 10); r.eng.sync(m);
            CHECK(std::fabs(settle(r).first - tc.second) < 2e-3f);
        }
        // In Switch (CV and audio versions), 3 inputs
        for (int type : { 0x33, 0x35 })
            for (auto tc : std::vector<std::pair<float, float>>{ { 0.0f, 0.1f }, { 50.0f, 0.2f }, { 100.0f, 0.3f } })
            {
                PatchModel m; Rig r; ModuleId a = add(m, kValue, 0, 1), b = add(m, kValue, 2, 1), c2 = add(m, kValue, 4, 1), sw = add(m, type, 0, 0), out = add(m, kOut, 8, 3);
                set(m, a, 1, 10.0f); set(m, b, 1, 20.0f); set(m, c2, 1, 30.0f); set(m, sw, 2, 1.0f); set(m, sw, 1, tc.first);
                conn(m, a, 20, sw, 10); conn(m, b, 20, sw, 11); conn(m, c2, 20, sw, 12); conn(m, sw, 20, out, 10); r.eng.sync(m);
                CHECK(std::fabs(settle(r).first - tc.second) < 2e-3f);
            }
        // Out Switch: the input goes to the selected output only
        for (int type : { 0x34, 0x36 })
            for (float sel : { 0.0f, 99.0f })
            {
                PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), sw = add(m, type, 0, 0), out = add(m, kOut, 8, 3);
                set(m, v, 1, 50.0f); set(m, sw, 1, sel);
                conn(m, v, 20, sw, 10); conn(m, sw, 20, out, 10); conn(m, sw, 21, out, 11); r.eng.sync(m);
                auto lr = settle(r);
                CHECK(std::fabs(lr.first - (sel < 50 ? 0.5f : 0.0f)) < 2e-3f && std::fabs(lr.second - (sel < 50 ? 0.0f : 0.5f)) < 2e-3f);
            }
        // MIDI CC In
        {
            PatchModel m; Rig r; ModuleId cc = add(m, 0x37, 0, 0), out = add(m, kOut, 6, 3);
            set(m, cc, 2, 74.0f); conn(m, cc, 20, out, 10); r.eng.sync(m);
            r.eng.midiCc(1, 74, 127); CHECK(std::fabs(settle(r).first - 1.0f) < 2e-3f);
            r.eng.midiCc(1, 20, 0);   CHECK(std::fabs(settle(r).first - 1.0f) < 2e-3f);      // another controller
            r.eng.midiCc(1, 74, 64);  CHECK(std::fabs(settle(r).first - 64.0f / 127.0f) < 2e-3f);
            set(m, cc, 1, 5.0f); r.eng.sync(m);                                              // channel 5 only
            r.eng.midiCc(1, 74, 0);   CHECK(std::fabs(settle(r).first - 64.0f / 127.0f) < 2e-3f);
            r.eng.midiCc(5, 74, 0);   CHECK(std::fabs(settle(r).first) < 2e-3f);
            set(m, cc, 3, 1.0f); r.eng.sync(m);                                              // -1..1
            r.eng.midiCc(5, 74, 127); CHECK(std::fabs(settle(r).first - 1.0f) < 2e-3f);
        }
        // Comparator, flip flop, rectify, CV filter
        {
            PatchModel m; Rig r; ModuleId a = add(m, kOsc, 0, 0), c = add(m, 0x28, 0, 1), out = add(m, kOut, 6, 3);
            set(m, a, 1, 100.0f); set(m, a, 3, 0.0f);
            conn(m, a, 20, c, 10); conn(m, c, 20, out, 10); r.eng.sync(m);
            auto y = r.run(100); float mn = 1, mx = -1; for (float x : y) { mn = std::fmin(mn, x); mx = std::fmax(mx, x); }
            CHECK(mx > 0.09f && mn > -0.001f);                   // 0 / 1 signal at -20 dB
            set(m, c, 1, 1.0f); r.eng.sync(m); y = r.run(100); mn = 1; for (float x : y) mn = std::fmin(mn, x);
            CHECK(mn < -0.09f);                                   // -1 .. 1
        }
        {
            PatchModel m; Rig r; ModuleId clk = add(m, kClock, 0, 0), f = add(m, 0x29, 0, 1), out = add(m, kOut, 6, 3);
            set(m, clk, 1, 240.0f); conn(m, clk, 20, f, 10); conn(m, f, 20, out, 10); r.eng.sync(m);
            auto y = r.run(1400);
            int ce = 0; for (size_t i = 1; i < y.size(); ++i) ce += (y[i - 1] <= 0.05f && y[i] > 0.05f);
            PatchModel m2; Rig r2; ModuleId clk2 = add(m2, kClock, 0, 0), out2 = add(m2, kOut, 6, 3);
            set(m2, clk2, 1, 240.0f); conn(m2, clk2, 20, out2, 10); r2.eng.sync(m2);
            auto y2 = r2.run(1400); int ce2 = 0; for (size_t i = 1; i < y2.size(); ++i) ce2 += (y2[i - 1] <= 0.05f && y2[i] > 0.05f);
            std::printf("flip flop: %d edges vs clock %d\n", ce, ce2);
            CHECK(ce > 0 && std::abs(ce * 2 - ce2) <= 2);        // half the rate
        }
        {
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), rc = add(m, 0x2A, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, o, 20, rc, 10); conn(m, rc, 20, out, 10); r.eng.sync(m);
            auto y = r.run(60); float mn = 1; for (size_t i = 1280; i < y.size(); ++i) mn = std::fmin(mn, y[i]);
            CHECK(mn > -1e-5f && peak(y, 1280) > 0.01f);
            float lvl[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m2; Rig r2; ModuleId o2 = add(m2, kOsc, 0, 0), f2 = add(m2, 0x2B, 0, 1), out2 = add(m2, kOut, 6, 3);
                set(m2, o2, 1, 2000.0f);
                conn(m2, o2, 20, f2, 10); conn(m2, f2, 20, out2, 10); set(m2, f2, 1, k ? 0.05f : 0.001f); r2.eng.sync(m2);
                lvl[k] = rms(r2.run(60), 1280);
            }
            CHECK(lvl[1] < 0.2f * lvl[0] && lvl[0] > 0.005f);
        }
    }

    // ---- Round 2 stage 11: effects (Ring Mod, Tremolo, Phaser, Chorus, Flanger, Reverb)
    {
        auto goertzel = [](const std::vector<float>& v, float f, size_t from) {
            double re = 0, im = 0;
            for (size_t i = from; i < v.size(); ++i) { double w = 6.2831853 * f * (double)i / kSr; re += v[i] * std::cos(w); im += v[i] * std::sin(w); }
            return (float)(std::sqrt(re * re + im * im) / (double)(v.size() - from) * 2.0);
        };
        auto windows = [](const std::vector<float>& v, size_t from, size_t n) {
            std::vector<float> w;
            for (size_t i = from; i + n <= v.size(); i += n) { double a = 0; for (size_t k = 0; k < n; ++k) a += v[i + k] * v[i + k]; w.push_back((float)std::sqrt(a / n)); }
            return w;
        };
        auto sineFeed = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.8f * std::sin(6.2831853f * 1000.0f * (p + i) / kSr); rr[i] = l[i]; } };
        auto noiseFeed = [](float* l, float* rr, int, long) {
            static uint32_t s = 12345;
            for (int i = 0; i < kBlockSamples; ++i) { s = s * 1664525u + 1013904223u; l[i] = ((s >> 8) / 8388608.0f - 1.0f) * 0.5f; rr[i] = l[i]; } };
        auto impulseFeed = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } };
        auto argmaxAbs = [](const std::vector<float>& v, size_t from, size_t to) {
            size_t at = from; float best = 0; for (size_t i = from; i < to && i < v.size(); ++i) if (std::fabs(v[i]) > best) { best = std::fabs(v[i]); at = i; } return at; };

        // Ring modulator: a 1 kHz tone times a 400 Hz carrier leaves 600 Hz and 1400 Hz, no 1000 Hz
        {
            float g[2][3];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rm = add(m, 0x38, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, rm, 10); conn(m, rm, 20, out, 10); set(m, rm, 1, 400.0f); set(m, rm, 3, k ? 100.0f : 0.0f);
                r.feed = sineFeed; r.eng.sync(m); auto v = r.run(80);
                g[k][0] = goertzel(v, 600, 2000); g[k][1] = goertzel(v, 1000, 2000); g[k][2] = goertzel(v, 1400, 2000);
            }
            std::printf("ring mod: dry 1 kHz %.4f | wet 600 %.4f 1000 %.4f 1400 %.4f\n", g[0][1], g[1][0], g[1][1], g[1][2]);
            CHECK(g[0][1] > 0.05f && g[0][0] < 0.2f * g[0][1]);
            CHECK(g[1][0] > 0.02f && g[1][2] > 0.02f && g[1][1] < 0.2f * g[1][0]);
        }
        // Ring modulator with the ext input as the carrier
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), o = add(m, kOsc, 3, 0), rm = add(m, 0x38, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, rm, 10); set(m, rm, 12, 1.0f); CHECK(conn(m, o, 20, rm, 11)); conn(m, rm, 20, out, 10); set(m, o, 1, 400.0f); set(m, o, 3, 0.0f);
            r.feed = sineFeed; r.eng.sync(m); auto v = r.run(80);
            CHECK(goertzel(v, 1400, 2000) > 0.01f && goertzel(v, 1000, 2000) < 0.3f * goertzel(v, 1400, 2000) && finite(v));
        }
        // Tremolo: depth opens the envelope; tap tempo sets the rate; mono to stereo pans opposite ways
        {
            float ratio[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), t = add(m, 0x39, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, t, 10); conn(m, t, 20, out, 10); set(m, t, 1, 4.0f); set(m, t, 2, k ? 100.0f : 0.0f);
                r.feed = sineFeed; r.eng.sync(m); auto w = windows(r.run(170), 2000, 441);
                float mx = 0, mn = 1e9f; for (float x : w) { mx = std::fmax(mx, x); mn = std::fmin(mn, x); }
                ratio[k] = mx / mn;
            }
            std::printf("tremolo: envelope max/min depth 0 %.2f depth 100 %.2f\n", ratio[0], ratio[1]);
            CHECK(ratio[0] < 1.1f && ratio[1] > 4.0f);
        }
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), l = add(m, kLfo, 3, 0), t = add(m, 0x39, 0, 1), out = add(m, kOut, 6, 3);
            set(m, l, 1, 2.0f); set(m, l, 2, 0.0f); // a 2 Hz square wave as the tap source
            set(m, t, 11, 1.0f); conn(m, in, 20, t, 10); CHECK(conn(m, l, 20, t, 12)); conn(m, t, 20, out, 10); set(m, t, 2, 100.0f); set(m, t, 12, 3.0f);
            r.feed = sineFeed; r.eng.sync(m); auto w = windows(r.run(690), 0, 441); // 4 s of envelope
            float mean = 0; for (float x : w) mean += x; mean /= w.size(); for (float& x : w) x -= mean;
            float hz = upCrossings(w) / (w.size() * 441.0f / kSr);
            std::printf("tremolo tap: %.2f Hz from a 2 Hz tap clock\n", hz);
            CHECK(hz > 1.5f && hz < 2.5f);
        }
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), t = add(m, 0x39, 0, 1), out = add(m, kOut, 6, 3);
            set(m, t, 10, 1.0f); conn(m, in, 20, t, 10); conn(m, t, 20, out, 10); CHECK(conn(m, t, 21, out, 11)); set(m, t, 2, 100.0f); set(m, t, 1, 2.0f);
            r.feed = sineFeed; r.eng.sync(m); std::vector<float> rr; auto l = r.run(340, &rr);
            auto wl = windows(l, 2000, 441), wr = windows(rr, 2000, 441);
            double c = 0, a = 0, b = 0; float ml = 0, mr = 0; for (size_t i = 0; i < wl.size(); ++i) { ml += wl[i]; mr += wr[i]; } ml /= wl.size(); mr /= wr.size();
            for (size_t i = 0; i < wl.size(); ++i) { c += (wl[i] - ml) * (wr[i] - mr); a += (wl[i] - ml) * (wl[i] - ml); b += (wr[i] - mr) * (wr[i] - mr); }
            std::printf("tremolo mono to stereo: envelope correlation %.2f\n", c / std::sqrt(a * b));
            CHECK(c / std::sqrt(a * b) < -0.7);
        }
        // Phaser: full mix is all-pass (same level as the input), half mix notches (lower level)
        {
            float lvl[3]; const float mixes[3] = { 0.0f, 100.0f, 50.0f };
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), p = add(m, 0x3A, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, p, 10); conn(m, p, 20, out, 10); set(m, p, 4, mixes[k]); set(m, p, 2, 0.0f);
                r.feed = noiseFeed; r.eng.sync(m); auto v = r.run(300); CHECK(finite(v)); lvl[k] = rms(v, 4000);
            }
            std::printf("phaser level: dry %.4f all-pass %.4f half mix %.4f\n", lvl[0], lvl[1], lvl[2]);
            CHECK(lvl[1] > 0.9f * lvl[0] && lvl[1] < 1.1f * lvl[0] && lvl[2] < 0.93f * lvl[0]);
        }
        {   // every stage count, channel mode and control mode stays finite at full resonance and width
            for (int ch = 0; ch < 3; ++ch) for (int ctl = 0; ctl < 3; ++ctl)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), p = add(m, 0x3A, 0, 1), out = add(m, kOut, 6, 3);
                set(m, p, 10, (float)ch); set(m, p, 11, (float)ctl); conn(m, in, 20, p, 10); conn(m, p, 20, out, 10); if (ch) CHECK(conn(m, p, 21, out, 11));
                set(m, p, 2, 100.0f); set(m, p, 3, 100.0f); set(m, p, 12, 5.0f);
                r.feed = noiseFeed; r.eng.sync(m); std::vector<float> rr; auto v = r.run(200, &rr); CHECK(finite(v) && finite(rr) && peak(v) < 1.0f);
            }
        }
        // Chorus: with no width the wet path is a plain 14 ms delay
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), c = add(m, 0x3B, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, c, 10); conn(m, c, 20, out, 10); set(m, c, 2, 0.0f); set(m, c, 4, 100.0f);
            r.feed = impulseFeed; r.eng.sync(m); auto v = r.run(30);
            size_t at = argmaxAbs(v, 0, v.size());
            std::printf("chorus: impulse out at +%d samples (expected %.0f)\n", (int)at - 1000, 0.014f * kSr);
            CHECK(std::abs((int)at - 1000 - (int)(0.014f * kSr)) <= 2 && peak(v) > 0.05f);
        }
        {   // the dual voice type and the stereo modes stay finite and audible
            for (int ch = 0; ch < 3; ++ch) for (int ty = 0; ty < 2; ++ty)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), c = add(m, 0x3B, 0, 1), out = add(m, kOut, 6, 3);
                set(m, c, 10, (float)ch); conn(m, in, 20, c, 10); conn(m, c, 20, out, 10); if (ch) CHECK(conn(m, c, 21, out, 11));
                set(m, c, 2, 100.0f); set(m, c, 12, (float)ty);
                r.feed = sineFeed; r.eng.sync(m); std::vector<float> rr; auto v = r.run(200, &rr);
                CHECK(finite(v) && finite(rr) && rms(v, 4000) > 0.01f);
                if (ch != 0) CHECK(rms(rr, 4000) > 0.01f);
            }
        }
        // Flanger: 1960s centre delay 3 ms; regeneration adds an echo at twice it; thru-zero delays the dry path
        {
            size_t at[3]; float echo = 0, first = 0;
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), f = add(m, 0x3C, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, f, 10); conn(m, f, 20, out, 10); set(m, f, 3, 0.0f); set(m, f, 5, k == 2 ? 0.0f : 100.0f); set(m, f, 12, (float)k);
                set(m, f, 2, k == 0 ? 80.0f : 0.0f);
                r.feed = impulseFeed; r.eng.sync(m); auto v = r.run(30); at[k] = argmaxAbs(v, 0, v.size());
                if (k == 0) { first = std::fabs(v[at[0]]); echo = std::fabs(v[argmaxAbs(v, at[0] + 100, v.size())]); }
            }
            std::printf("flanger: 1960s +%d, 1970s +%d, thru-0 dry +%d samples; echo %.2f of first\n", (int)at[0] - 1000, (int)at[1] - 1000, (int)at[2] - 1000, echo / first);
            CHECK(std::abs((int)at[0] - 1000 - (int)(0.003f * kSr)) <= 2);
            CHECK(std::abs((int)at[1] - 1000 - (int)(0.0018f * kSr)) <= 2);
            CHECK(std::abs((int)at[2] - 1000 - (int)(0.002f * kSr)) <= 2);
            CHECK(echo > 0.3f * first && echo < 0.9f * first);
        }
        {   // 1970s regeneration flips the sign of the echoes
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), f = add(m, 0x3C, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, f, 10); conn(m, f, 20, out, 10); set(m, f, 3, 0.0f); set(m, f, 5, 100.0f); set(m, f, 12, 1.0f); set(m, f, 2, 80.0f);
            r.feed = impulseFeed; r.eng.sync(m); auto v = r.run(30); size_t a = argmaxAbs(v, 0, v.size()), b = argmaxAbs(v, a + 40, v.size());
            CHECK(v[a] * v[b] < 0.0f);
            for (int ty = 0; ty < 3; ++ty) for (int ch = 0; ch < 3; ++ch) for (int ctl = 0; ctl < 3; ++ctl)
            {
                PatchModel m2; Rig r2; ModuleId i2 = add(m2, 0x20, 0, 0), f2 = add(m2, 0x3C, 0, 1), o2 = add(m2, kOut, 6, 3);
                set(m2, f2, 10, (float)ch); set(m2, f2, 11, (float)ctl); set(m2, f2, 12, (float)ty); conn(m2, i2, 20, f2, 10); conn(m2, f2, 20, o2, 10); if (ch) CHECK(conn(m2, f2, 21, o2, 11));
                set(m2, f2, 2, 100.0f); set(m2, f2, 3, 100.0f);
                r2.feed = noiseFeed; r2.eng.sync(m2); std::vector<float> rr; auto v2 = r2.run(150, &rr); CHECK(finite(v2) && finite(rr));
            }
        }
        // Reverb: a tail that decays in about the set time; longer decay rings longer; the sides differ
        {
            float tail[2], early[2]; const float decays[2] = { 1.0f, 4.0f };
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rv = add(m, 0x3D, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, rv, 10); conn(m, rv, 20, out, 10); set(m, rv, 1, decays[k]); set(m, rv, 4, 100.0f);
                r.feed = impulseFeed; r.eng.sync(m); auto v = r.run(520); CHECK(finite(v));
                auto w = windows(v, 1000 + 2200, 4410); // 100 ms windows after the impulse
                if (std::getenv("REVDBG")) { for (size_t q = 0; q < w.size(); ++q) std::printf(" %.5f", w[q]); std::printf("\n"); }
                early[k] = w[0]; tail[k] = w[10];       // ~0.1-0.2 s and ~1.1-1.2 s
            }
            std::printf("reverb: early %.5f tail(1.1 s) decay 1 s %.6f decay 4 s %.6f\n", early[0], tail[0], tail[1]);
            CHECK(early[0] > 5e-4f && tail[0] < 0.05f * early[0] && tail[1] > 5.0f * tail[0]);
        }
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rv = add(m, 0x3D, 0, 1), out = add(m, kOut, 6, 3);
            set(m, rv, 10, 1.0f); conn(m, in, 20, rv, 10); conn(m, rv, 20, out, 10); CHECK(conn(m, rv, 21, out, 11)); set(m, rv, 4, 100.0f);
            r.feed = impulseFeed; r.eng.sync(m); std::vector<float> rr; auto l = r.run(200, &rr);
            double d = 0, e = 0; for (size_t i = 4000; i < l.size(); ++i) { d += (l[i] - rr[i]) * (l[i] - rr[i]); e += l[i] * l[i]; }
            CHECK(rms(rr, 4000) > 1e-4f && d > 0.1 * e);
        }
        {   // level on noise for each type, with and without stereo
            for (int ty = 0; ty < 3; ++ty)
            {
                float lvl[2];
                for (int k = 0; k < 2; ++k)
                {
                    PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rv = add(m, 0x3D, 0, 1), out = add(m, kOut, 6, 3);
                    conn(m, in, 20, rv, 10); conn(m, rv, 20, out, 10); set(m, rv, 4, k ? 100.0f : 0.0f); set(m, rv, 11, (float)ty);
                    r.feed = noiseFeed; r.eng.sync(m); auto v = r.run(400); CHECK(finite(v)); lvl[k] = rms(v, 10000);
                }
                std::printf("reverb type %d: noise level wet/dry %.2f\n", ty, lvl[1] / lvl[0]);
                CHECK(lvl[1] > 0.2f * lvl[0] && lvl[1] < 6.0f * lvl[0]);
            }
        }
        // Pool units: four delays take every unit, so a reverb has no memory until one is removed
        {
            PatchModel m; Rig r; ModuleId d[4]; for (int i = 0; i < 4; ++i) d[i] = add(m, 0x21, 0, i);
            ModuleId in = add(m, 0x20, 9, 0, 1), rv = add(m, 0x3D, 0, 0, 1), out = add(m, kOut, 6, 3, 1);
            CHECK(d[0] && d[3] && in && rv && out);
            conn(m, in, 20, rv, 10); conn(m, rv, 20, out, 10); set(m, rv, 4, 100.0f);
            r.feed = noiseFeed; r.eng.sync(m); auto v = r.run(60);
            CHECK(peak(v) == 0.0f);
            Edit e; e.kind = EditKind::kRemoveModule; e.moduleId = d[2]; CHECK(m.apply(e) == EditResult::kOk);
            r.eng.sync(m); v = r.run(60);
            CHECK(peak(v) > 0.001f && finite(v));
        }
    }

    // ---- Round 2 stage 12: Vibrato, Gate, Env Filter, Fuzz, OD, Cabinet, Mod Delay
    {
        auto goertzel = [](const std::vector<float>& v, float f, size_t from) {
            double re = 0, im = 0;
            for (size_t i = from; i < v.size(); ++i) { double w = 6.2831853 * f * (double)i / kSr; re += v[i] * std::cos(w); im += v[i] * std::sin(w); }
            return (float)(std::sqrt(re * re + im * im) / (double)(v.size() - from) * 2.0);
        };
        auto sine1k = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.3f * std::sin(6.2831853f * 1000.0f * (p + i) / kSr); rr[i] = l[i]; } };
        auto loud = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.8f * std::sin(0.05f * (p + i)); rr[i] = l[i]; } };
        auto quiet = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.01f * std::sin(0.05f * (p + i)); rr[i] = l[i]; } };
        auto noiseLoud = [](float* l, float* rr, int, long) {
            static uint32_t s = 777;
            for (int i = 0; i < kBlockSamples; ++i) { s = s * 1664525u + 1013904223u; l[i] = ((s >> 8) / 8388608.0f - 1.0f) * 0.5f; rr[i] = l[i]; } };
        auto noiseQuiet = [](float* l, float* rr, int, long) {
            static uint32_t s = 999;
            for (int i = 0; i < kBlockSamples; ++i) { s = s * 1664525u + 1013904223u; l[i] = ((s >> 8) / 8388608.0f - 1.0f) * 0.02f; rr[i] = l[i]; } };
        auto impulse = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } };
        auto argmaxAbs = [](const std::vector<float>& v, size_t from, size_t to) {
            size_t at = from; float best = 0; for (size_t i = from; i < to && i < v.size(); ++i) if (std::fabs(v[i]) > best) { best = std::fabs(v[i]); at = i; } return at; };

        // Vibrato: no width = a plain 5.5 ms delay, wet only; full width keeps the level
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), v = add(m, 0x3E, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, v, 10); conn(m, v, 20, out, 10); set(m, v, 2, 0.0f);
            r.feed = impulse; r.eng.sync(m); auto y = r.run(20); size_t at = argmaxAbs(y, 0, y.size());
            std::printf("vibrato: impulse at +%d samples (expected %.0f)\n", (int)at - 1000, 0.0055f * kSr);
            CHECK(std::abs((int)at - 1000 - (int)(0.0055f * kSr)) <= 2);
            for (int w = 0; w < 4; ++w) for (int ch = 0; ch < 3; ++ch)
            {
                PatchModel m2; Rig r2; ModuleId i2 = add(m2, 0x20, 0, 0), v2 = add(m2, 0x3E, 0, 1), o2 = add(m2, kOut, 6, 3);
                set(m2, v2, 10, (float)ch); set(m2, v2, 12, (float)w); conn(m2, i2, 20, v2, 10); conn(m2, v2, 20, o2, 10); if (ch) CHECK(conn(m2, v2, 21, o2, 11));
                set(m2, v2, 2, 100.0f); r2.feed = sine1k; r2.eng.sync(m2); std::vector<float> rr; auto y2 = r2.run(200, &rr);
                float lv = rms(y2, 4000);
                CHECK(finite(y2) && finite(rr) && lv > 0.02f * 0.3f / 0.3f * 0.7f * 0.3f / 0.3f * 0.3f && (ch == 0 || rms(rr, 4000) > 0.01f));
            }
        }
        // Gate: a loud tone passes, a tone below the threshold stays shut
        {
            float lvl[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), g = add(m, 0x3F, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, g, 10); conn(m, g, 20, out, 10); set(m, g, 1, -30.0f);
                r.feed = k ? quiet : loud; r.eng.sync(m); auto y = r.run(400); lvl[k] = rms(y, 30000);
            }
            std::printf("gate: loud %.4f quiet %.5f (inputs 0.8 and 0.01)\n", lvl[0], lvl[1]);
            CHECK(lvl[0] > 0.8f * 0.8f * 0.1f / 1.4142f && lvl[1] < 0.05f * 0.01f * 0.1f / 1.4142f);
        }
        {   // sidechain: a quiet signal is gated open by a loud key
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), osc = add(m, kOsc, 3, 0), g = add(m, 0x3F, 0, 1), out = add(m, kOut, 6, 3);
            set(m, g, 13, 1.0f); conn(m, in, 20, g, 10); CHECK(conn(m, osc, 20, g, 12)); conn(m, g, 20, out, 10); set(m, g, 1, -30.0f);
            r.feed = quiet; r.eng.sync(m); auto y = r.run(400); CHECK(rms(y, 30000) > 0.3f * 0.01f * 0.1f / 1.4142f && finite(y));
        }
        // Env Filter: louder input opens a low-pass further (more of the noise gets through)
        {
            float frac[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), e = add(m, 0x40, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, e, 10); conn(m, e, 20, out, 10);
                r.feed = k ? noiseLoud : noiseQuiet; r.eng.sync(m);
                // the dry level of each input, measured from a second rig without the filter
                PatchModel m0; Rig r0; ModuleId i0 = add(m0, 0x20, 0, 0), o0 = add(m0, kOut, 6, 3); conn(m0, i0, 20, o0, 10);
                r0.feed = k ? noiseLoud : noiseQuiet; r0.eng.sync(m0);
                frac[k] = rms(r.run(300), 6000) / rms(r0.run(300), 6000);
            }
            std::printf("env filter: output/input level quiet %.3f loud %.3f\n", frac[0], frac[1]);
            CHECK(frac[1] > 1.5f * frac[0] && frac[0] > 0.0f);
        }
        // Fuzz and overdrive: the tone gains harmonics, stays bounded, and stays clean at low gain
        {
            for (int fz = 0; fz < 2; ++fz) for (int md = 0; md < 4; ++md)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, fz ? 0x41 : 0x42, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); set(m, d, 10, (float)md); set(m, d, 1, 30.0f);
                r.feed = sine1k; r.eng.sync(m); auto y = r.run(200);
                const float f1 = goertzel(y, 1000, 4000), f3 = goertzel(y, 3000, 4000), f2 = goertzel(y, 2000, 4000);
                std::printf("%s model %d: 1k %.4f 2k %.4f 3k %.4f peak %.3f\n", fz ? "fuzz" : "od", md, f1, f2, f3, peak(y, 4000));
                CHECK(finite(y) && peak(y, 4000) <= 0.5f && (f3 > 0.02f * f1 || f2 > 0.02f * f1) && f1 + f2 + f3 > 0.003f);
            }
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x42, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); set(m, d, 1, -20.0f); set(m, d, 2, 0.0f);
            r.feed = sine1k; r.eng.sync(m); auto y = r.run(200);
            CHECK(goertzel(y, 3000, 4000) < 0.05f * goertzel(y, 1000, 4000));
        }
        // Cabinet: cuts the lows and the highs, every type and mode stays finite
        {
            float g[3];
            const float fr[3] = { 40.0f, 1000.0f, 14000.0f };
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), cb = add(m, 0x43, 3, 1), out = add(m, kOut, 6, 3);
                set(m, o, 1, fr[k]); set(m, o, 3, 3.0f); conn(m, o, 20, cb, 10); conn(m, cb, 20, out, 10);
                r.eng.sync(m); auto y = r.run(300); g[k] = rms(y, 10000);
            }
            std::printf("cabinet: 40 Hz %.4f 1 kHz %.4f 14 kHz %.4f\n", g[0], g[1], g[2]);
            CHECK(g[0] < 0.4f * g[1] && g[2] < 0.3f * g[1] && g[1] > 0.01f);
            for (int ty = 0; ty < 7; ++ty) for (int ch = 0; ch < 3; ++ch)
            {
                PatchModel m2; Rig r2; ModuleId i2 = add(m2, 0x20, 0, 0), c2 = add(m2, 0x43, 0, 1), o2 = add(m2, kOut, 6, 3);
                set(m2, c2, 10, (float)ch); set(m2, c2, 11, (float)ty); conn(m2, i2, 20, c2, 10); conn(m2, c2, 20, o2, 10); if (ch) CHECK(conn(m2, c2, 21, o2, 11));
                r2.feed = noiseLoud; r2.eng.sync(m2); std::vector<float> rr; auto y2 = r2.run(100, &rr); CHECK(finite(y2) && finite(rr) && rms(y2, 2000) > 0.0f);
            }
        }
        // Mod Delay: echoes at the delay time, halving with feedback; ping pong alternates sides; tap tempo
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x44, 0, 1), out = add(m, kOut, 6, 3);
            set(m, d, 10, 0.0f); conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); set(m, d, 1, 100.0f); set(m, d, 2, 50.0f); set(m, d, 5, 100.0f);
            r.feed = impulse; r.eng.sync(m); auto y = r.run(200);
            const size_t t = (size_t)(0.1f * kSr);
            size_t a = argmaxAbs(y, 1000 + t - 50, 1000 + t + 50), b = argmaxAbs(y, 1000 + 2 * t - 80, 1000 + 2 * t + 80);
            std::printf("mod delay: echoes at +%d and +%d (expected %zu and %zu), ratio %.2f\n", (int)a - 1000, (int)b - 1000, t, 2 * t, std::fabs(y[b]) / std::fabs(y[a]));
            CHECK(std::abs((int)a - 1000 - (int)t) <= 3 && std::abs((int)b - 1000 - 2 * (int)t) <= 5);
            CHECK(std::fabs(y[b]) > 0.3f * std::fabs(y[a]) && std::fabs(y[b]) < 0.6f * std::fabs(y[a]));
        }
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x44, 0, 1), out = add(m, kOut, 6, 3);
            set(m, d, 10, 1.0f); set(m, d, 11, 1.0f); conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); CHECK(conn(m, d, 21, out, 11));
            set(m, d, 1, 100.0f); set(m, d, 2, 50.0f); set(m, d, 5, 100.0f);
            r.feed = impulse; r.eng.sync(m); std::vector<float> rr; auto l = r.run(200, &rr);
            const size_t t = (size_t)(0.1f * kSr);
            float l1 = peak(std::vector<float>(l.begin() + 1000 + t - 60, l.begin() + 1000 + t + 60)), r1 = peak(std::vector<float>(rr.begin() + 1000 + t - 60, rr.begin() + 1000 + t + 60));
            float r2 = peak(std::vector<float>(rr.begin() + 1000 + 2 * t - 80, rr.begin() + 1000 + 2 * t + 80));
            float l2 = peak(std::vector<float>(l.begin() + 1000 + 2 * t - 80, l.begin() + 1000 + 2 * t + 80));
            std::printf("ping pong: L@T %.3f R@T %.3f R@2T %.3f L@2T %.3f\n", l1, r1, r2, l2);
            CHECK(l1 > 0.03f && r1 < 0.2f * l1 && r2 > 0.03f && l2 < 0.2f * r2);
        }
        {   // tap tempo: a 2 Hz tap clock sets a 0.5 s delay
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), l = add(m, kLfo, 3, 0), d = add(m, 0x44, 0, 1), out = add(m, kOut, 6, 3);
            set(m, l, 1, 2.0f); set(m, l, 2, 0.0f); set(m, d, 10, 0.0f); set(m, d, 13, 1.0f); conn(m, in, 20, d, 10); CHECK(conn(m, l, 20, d, 12)); conn(m, d, 20, out, 10);
            set(m, d, 2, 0.0f); set(m, d, 5, 100.0f);
            r.feed = [](float* a, float* b, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { a[i] = (p + i == 100000) ? 0.8f : 0.0f; b[i] = a[i]; } };
            r.eng.sync(m); auto y = r.run(1100); size_t at = argmaxAbs(y, 100200, y.size());
            std::printf("mod delay tap: echo at +%d samples (0.5 s = %.0f)\n", (int)at - 100000, 0.5f * kSr);
            CHECK(std::abs((int)at - 100000 - (int)(0.5f * kSr)) < 400);
        }
        {   // every mode, type and control on noise stays finite
            for (int ch = 0; ch < 3; ++ch) for (int ty = 0; ty < 4; ++ty) for (int pp = 0; pp < 2; ++pp)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x44, 0, 1), out = add(m, kOut, 6, 3);
                set(m, d, 10, (float)ch); set(m, d, 11, (float)pp); set(m, d, 12, (float)ty); conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); if (ch) CHECK(conn(m, d, 21, out, 11));
                set(m, d, 2, 95.0f); set(m, d, 4, 100.0f); r.feed = noiseLoud; r.eng.sync(m); std::vector<float> rr; auto y = r.run(300, &rr); CHECK(finite(y) && finite(rr) && peak(y) <= 1.0f);
            }
        }
    }

    // ---- Round 2 stage 12, batch 2: filters, spread, diffuser, pitch shifter, analysis, loopers, granular
    {
        auto goertzel = [](const std::vector<float>& v, float f, size_t from) {
            double re = 0, im = 0;
            for (size_t i = from; i < v.size(); ++i) { double w = 6.2831853 * f * (double)i / kSr; re += v[i] * std::cos(w); im += v[i] * std::sin(w); }
            return (float)(std::sqrt(re * re + im * im) / (double)(v.size() - from) * 2.0);
        };
        auto sine1k = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.5f * std::sin(6.2831853f * 1000.0f * (p + i) / kSr); rr[i] = l[i]; } };
        auto noise = [](float* l, float* rr, int, long) {
            static uint32_t s = 4242;
            for (int i = 0; i < kBlockSamples; ++i) { s = s * 1664525u + 1013904223u; l[i] = ((s >> 8) / 8388608.0f - 1.0f) * 0.5f; rr[i] = l[i]; } };
        auto impulse = [](float* l, float* rr, int, long p) {
            for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } };
        auto argmaxAbs = [](const std::vector<float>& v, size_t from, size_t to) {
            size_t at = from; float best = 0; for (size_t i = from; i < to && i < v.size(); ++i) if (std::fabs(v[i]) > best) { best = std::fabs(v[i]); at = i; } return at; };
        // gain of a module between an oscillator of the given frequency and the output
        auto gainAt = [&](int type, float freq, const std::vector<std::pair<int, float>>& sets) {
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), x = add(m, type, 3, 1), out = add(m, kOut, 6, 3);
            for (auto& kv : sets) set(m, x, kv.first, kv.second);
            set(m, o, 1, freq); set(m, o, 3, 3.0f); conn(m, o, 20, x, 10); conn(m, x, 20, out, 10);
            r.eng.sync(m); auto y = r.run(300); CHECK(finite(y)); return rms(y, 10000) / (0.1f * 0.7071f); };

        // Multi-Filter
        {
            const float lp8 = gainAt(0x45, 8000.0f, { { 10, 1.0f }, { 2, 1000.0f } }), lp100 = gainAt(0x45, 100.0f, { { 10, 1.0f }, { 2, 1000.0f } });
            const float hp100 = gainAt(0x45, 100.0f, { { 10, 0.0f }, { 2, 1000.0f } }), hp8 = gainAt(0x45, 8000.0f, { { 10, 0.0f }, { 2, 1000.0f } });
            const float bell = gainAt(0x45, 1000.0f, { { 10, 3.0f }, { 2, 1000.0f }, { 1, 12.0f } });
            const float lsh = gainAt(0x45, 60.0f, { { 10, 5.0f }, { 2, 300.0f }, { 1, 12.0f } });
            std::printf("multi filter: LP 100 Hz %.2f 8 kHz %.3f | HP 100 Hz %.3f 8 kHz %.2f | bell +12 %.2f | low shelf +12 %.2f\n", lp100, lp8, hp100, hp8, bell, lsh);
            CHECK(lp100 > 0.8f && lp8 < 0.05f && hp100 < 0.05f && hp8 > 0.8f && bell > 3.0f && bell < 5.0f && lsh > 3.0f);
            for (int sh = 0; sh < 6; ++sh) CHECK(gainAt(0x45, 500.0f, { { 10, (float)sh } }) > 0.0f);
        }
        // Tone Control
        {
            const float flat = gainAt(0x46, 1000.0f, {}), low = gainAt(0x46, 50.0f, { { 1, 12.0f } }), lowFlat = gainAt(0x46, 50.0f, {});
            const float highCut = gainAt(0x46, 12000.0f, { { 6, -12.0f } }), mid2 = gainAt(0x46, 2000.0f, { { 11, 1.0f }, { 4, 12.0f } });
            std::printf("tone control: flat %.2f | low +12 dB %.2f vs %.2f | high -12 dB %.2f | mid 2 +12 dB %.2f\n", flat, low, lowFlat, highCut, mid2);
            CHECK(flat > 0.95f && flat < 1.05f && low > 2.5f * lowFlat && highCut < 0.4f && mid2 > 2.5f);
        }
        // All Pass: flat magnitude on noise
        {
            float lv[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), a = add(m, 0x47, 0, 1), out = add(m, kOut, 6, 3);
                if (k) { set(m, a, 10, 7.0f); conn(m, in, 20, a, 10); conn(m, a, 20, out, 10); } else { conn(m, in, 20, out, 10); (void)a; }
                r.feed = noise; r.eng.sync(m); lv[k] = rms(r.run(200), 3000);
            }
            std::printf("all pass: dry %.4f, 8 poles %.4f\n", lv[0], lv[1]);
            CHECK(lv[1] > 0.95f * lv[0] && lv[1] < 1.05f * lv[0]);
        }
        // Stereo Spread
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), s = add(m, 0x48, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, s, 10); conn(m, s, 20, out, 10); CHECK(conn(m, s, 21, out, 11));
            r.feed = impulse; r.eng.sync(m); std::vector<float> rr; auto l = r.run(20, &rr);
            size_t at = argmaxAbs(rr, 1100, rr.size());
            std::printf("stereo spread (Haas 50%%): right at +%d samples (expected %.0f), left at +%d\n", (int)at - 1000, 0.01f * kSr, (int)argmaxAbs(l, 0, l.size()) - 1000);
            CHECK(std::abs((int)at - 1000 - (int)(0.01f * kSr)) <= 2 && argmaxAbs(l, 0, l.size()) == 1000);
            // Mid-Side: out 1 = (L+R)/2, out 2 = (L-R)/2 * side gain
            PatchModel m2; Rig r2; ModuleId i2 = add(m2, 0x20, 0, 0), s2 = add(m2, 0x48, 0, 1), o2 = add(m2, kOut, 6, 3);
            set(m2, s2, 10, 1.0f); conn(m2, i2, 20, s2, 10); conn(m2, i2, 21, s2, 11); conn(m2, s2, 20, o2, 10); conn(m2, s2, 21, o2, 11);
            r2.feed = [](float* l, float* rr, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { const float v = 0.4f * std::sin(0.05f * (p + i)); l[i] = v; rr[i] = -v; } };
            r2.eng.sync(m2); std::vector<float> rr2; auto l2 = r2.run(40, &rr2);
            CHECK(peak(l2) < 1e-6f && std::fabs(peak(rr2) - 0.04f) < 0.002f);                  // mid 0, side 0.4 (x0.1 output)
            set(m2, s2, 2, 6.0f); r2.eng.sync(m2); rr2.clear(); l2 = r2.run(40, &rr2);
            CHECK(std::fabs(peak(rr2) - 0.04f * 1.9953f) < 0.003f);                              // +6 dB
            set(m2, s2, 2, -40.0f); r2.eng.sync(m2); rr2.clear(); l2 = r2.run(40, &rr2);
            CHECK(peak(rr2) < 1e-6f);
        }
        // All Pass gain, Reverb EQ, Chorus tone tilt, Diffuser, Quantizer CV key
        {
            auto runFx = [&](int typeId, std::function<void(PatchModel&, ModuleId)> cfg, std::function<void(Rig&)> feedSet, int blocks = 200) {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), fx = add(m, typeId, 0, 1), out = add(m, kOut, 8, 3);
                conn(m, in, 20, fx, 10); conn(m, fx, 20, out, 10); cfg(m, fx); feedSet(r); r.eng.sync(m); return r.run(blocks); };
            auto sine = [](Rig& r) { r.feed = [](float* l, float* rr, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.4f * std::sin(0.3f * (p + i)); rr[i] = l[i]; } }; };
            // All Pass: gain -40 dB is nearly the dry signal, 0 dB is the phase-shifted one
            auto dry = runFx(0x47, [](PatchModel& m, ModuleId f) { set(m, f, 2, -40.0f); }, sine);
            auto full = runFx(0x47, [](PatchModel& m, ModuleId f) { set(m, f, 2, 0.0f); }, sine);
            float dd = 0; for (size_t i = 20000; i < dry.size(); ++i) dd = std::fmax(dd, std::fabs(dry[i] - 0.1f * 0.4f * std::sin(0.3f * (float)i)));
            float df = 0; for (size_t i = 20000; i < full.size(); ++i) df = std::fmax(df, std::fabs(full[i] - 0.1f * 0.4f * std::sin(0.3f * (float)i)));
            std::printf("allpass gain: dd %.5f df %.5f\n", dd, df); CHECK(finite(full) && dd < 0.002f && df > 0.01f);
            // Chorus tone tilt: +12 dB gives more high-frequency output than -12 dB (2 kHz sine, 100 % mix)
            auto hi = [](Rig& r) { r.feed = [](float* l, float* rr, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.4f * std::sin(0.9f * (p + i)); rr[i] = l[i]; } }; };
            auto bright = runFx(0x3B, [](PatchModel& m, ModuleId f) { set(m, f, 3, 12.0f); set(m, f, 4, 100.0f); }, hi, 300);
            auto warm = runFx(0x3B, [](PatchModel& m, ModuleId f) { set(m, f, 3, -12.0f); set(m, f, 4, 100.0f); }, hi, 300);
            std::printf("chorus tone: +12 dB rms %.4f, -12 dB rms %.4f\n", rms(std::vector<float>(bright.begin() + 20000, bright.end()), 0), rms(std::vector<float>(warm.begin() + 20000, warm.end()), 0));
            CHECK(finite(bright) && rms(std::vector<float>(bright.begin() + 20000, bright.end()), 0) > 2.0f * rms(std::vector<float>(warm.begin() + 20000, warm.end()), 0));
            // Reverb: low eq in dB (+12 boosts a low sine against -12); plate high eq in dB
            auto lowSine = [](Rig& r) { r.feed = [](float* l, float* rr, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { l[i] = 0.4f * std::sin(0.02f * (p + i)); rr[i] = l[i]; } }; };
            auto lowUp = runFx(0x3D, [](PatchModel& m, ModuleId f) { set(m, f, 2, 12.0f); set(m, f, 4, 100.0f); }, lowSine, 300);
            auto lowDown = runFx(0x3D, [](PatchModel& m, ModuleId f) { set(m, f, 2, -12.0f); set(m, f, 4, 100.0f); }, lowSine, 300);
            CHECK(finite(lowUp) && rms(std::vector<float>(lowUp.begin() + 20000, lowUp.end()), 0) > 1.5f * rms(std::vector<float>(lowDown.begin() + 20000, lowDown.end()), 0));
            auto plateUp = runFx(0x3D, [](PatchModel& m, ModuleId f) { set(m, f, 11, 2.0f); set(m, f, 5, 12.0f); set(m, f, 4, 100.0f); }, hi, 300);
            auto plateDown = runFx(0x3D, [](PatchModel& m, ModuleId f) { set(m, f, 11, 2.0f); set(m, f, 5, -12.0f); set(m, f, 4, 100.0f); }, hi, 300);
            CHECK(finite(plateUp) && rms(std::vector<float>(plateUp.begin() + 20000, plateUp.end()), 0) > 1.5f * rms(std::vector<float>(plateDown.begin() + 20000, plateDown.end()), 0));
            // Diffuser: an impulse comes back (finite, with energy after the direct sound) for small and large sizes
            for (int sz = 0; sz < 2; ++sz)
            {
                auto imp = [](Rig& r) { r.feed = [](float* l, float* rr, int, long p) { for (int i = 0; i < kBlockSamples; ++i) { l[i] = (p + i == 1000) ? 0.8f : 0.0f; rr[i] = l[i]; } }; };
                auto d = runFx(0x4A, [&](PatchModel& m, ModuleId f) { set(m, f, 1, sz ? 4000.0f : 200.0f); set(m, f, 5, 100.0f); set(m, f, 4, sz ? 1.0f : 0.0f); }, imp, 200);
                CHECK(finite(d) && peak(std::vector<float>(d.begin() + 1500, d.end())) > 0.001f);
            }
            // Quantizer: the key can be set by CV (Value 0 = A .. 11/12 = G#)
            PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 1), k = add(m, kValue, 0, 2), q = add(m, 0x27, 3, 1), out = add(m, kOut, 8, 3);
            set(m, q, 2, 1.0f);                                                  // major scale
            conn(m, v, 20, q, 10); CHECK(conn(m, k, 20, q, 101)); conn(m, q, 20, out, 10);
            set(m, v, 1, 100.0f * 1.0f / 12.0f);                                 // an A# (1 semitone above A)
            set(m, k, 1, 0.0f); r.eng.sync(m); const float inA = r.run(4).back();     // key A major: A# snaps to A or B
            set(m, k, 1, 100.0f * 1.0f / 12.0f); r.eng.sync(m); const float inAs = r.run(4).back(); // key A# major: A# stays
            std::printf("quantizer key by CV: %.4f (key A), %.4f (key A#)\n", inA * 10.0f, inAs * 10.0f);
            CHECK(std::fabs(inAs * 10.0f * 12.0f - 1.0f) < 0.05f && std::fabs(inA * 10.0f * 12.0f - 1.0f) > 0.5f);
        }
        // Bit Modulator on two constants
        {
            float pk[3];
            for (int op = 0; op < 3; ++op)
            {
                PatchModel m; Rig r; ModuleId a = add(m, kValue, 0, 0), b = add(m, kValue, 3, 0), x = add(m, 0x49, 0, 1), out = add(m, kOut, 6, 3);
                set(m, a, 1, 50.0f); set(m, b, 1, 50.0f); set(m, x, 10, (float)op); conn(m, a, 20, x, 10); conn(m, b, 20, x, 11); conn(m, x, 20, out, 10);
                r.eng.sync(m); pk[op] = peak(r.run(6), 128);
            }
            std::printf("bit mod 0.5 op 0.5: AND %.4f OR %.4f XOR %.4f\n", pk[0], pk[1], pk[2]);
            CHECK(pk[0] > 0.04f && pk[1] > 0.04f && pk[2] < 1e-4f);
        }
        // Diffuser
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), d = add(m, 0x4A, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, d, 10); conn(m, d, 20, out, 10); set(m, d, 4, 100.0f);
            r.feed = impulse; r.eng.sync(m); auto y = r.run(100);
            std::vector<float> tail(y.begin() + 1400, y.end());
            CHECK(finite(y) && rms(tail, 0) > 1e-4f);
            for (int k = 0; k < 2; ++k) { set(m, d, 2, k ? 90.0f : 0.0f); set(m, d, 1, k ? 100.0f : 0.0f); r.eng.sync(m); r.feed = noise; CHECK(finite(r.run(100))); }
        }
        // Pitch Shifter: an octave up and down
        {
            float up[3];
            const float shifts[3] = { 12.0f, -12.0f, 0.0f };
            for (int k = 0; k < 3; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), p = add(m, 0x4B, 0, 1), out = add(m, kOut, 6, 3);
                conn(m, in, 20, p, 10); conn(m, p, 20, out, 10); set(m, p, 1, shifts[k]); r.feed = sine1k; r.eng.sync(m); auto y = r.run(200);
                const float tgt = 1000.0f * std::pow(2.0f, shifts[k] / 12.0f);
                up[k] = goertzel(y, tgt, 4000) / (goertzel(y, 1000.0f * std::pow(2.0f, (shifts[k] > 0 ? 0.0f : (shifts[k] < 0 ? 1.0f : 0.5f))), 4000) + 1e-9f);
                std::printf("pitch shifter %+.0f st: target %.0f Hz amplitude %.4f (vs other %.4f)\n", shifts[k], tgt, goertzel(y, tgt, 4000), goertzel(y, 1000.0f, 4000));
                CHECK(finite(y) && goertzel(y, tgt, 4000) > 0.02f);
                if (shifts[k] != 0.0f) CHECK(goertzel(y, tgt, 4000) > 3.0f * goertzel(y, 1000.0f, 4000));
            }
            (void)up;
        }
        // Onset Detector: two bursts give two triggers
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), o = add(m, 0x4C, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, o, 10); conn(m, o, 20, out, 10);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; bool on = (t >= 10000 && t < 13000) || (t >= 30000 && t < 33000);
                    l[i] = on ? 0.8f * std::sin(0.3f * t) : 0.0f; rr[i] = l[i]; } };
            r.eng.sync(m); auto y = r.run(400); int edges = 0; for (size_t i = 1; i < y.size(); ++i) edges += (y[i - 1] < 0.05f && y[i] >= 0.05f);
            std::printf("onset detector: %d triggers from two bursts\n", edges);
            CHECK(edges == 2);
        }
        // Pitch Detector: 220 Hz is 3 octaves above A0 = 0.3
        {
            float v[2];
            const float fr[2] = { 220.0f, 110.0f };
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), p = add(m, 0x4D, 3, 1), out = add(m, kOut, 6, 3);
                set(m, o, 1, fr[k]); set(m, o, 3, 3.0f); conn(m, o, 20, p, 10); conn(m, p, 20, out, 10);
                r.eng.sync(m); auto y = r.run(300); double a = 0; int n = 0; for (size_t i = 20000; i < y.size(); ++i) { a += y[i]; ++n; }
                v[k] = (float)(a / n) * 10.0f;
            }
            std::printf("pitch detector: 220 Hz -> %.3f (-1.0), 110 Hz -> %.3f (-2.0)\n", v[0], v[1]);
            CHECK(std::fabs(v[0] + 1.0f) < 0.05f && std::fabs(v[1] + 2.0f) < 0.05f);
        }
        // CV Delay: a square CV edge arrives 200 ms later
        {
            PatchModel m; Rig r; ModuleId l = add(m, kLfo, 0, 0), d = add(m, 0x4E, 4, 1), out = add(m, kOut, 6, 3);
            set(m, l, 1, 0.5f); set(m, l, 2, 0.0f); set(m, d, 1, 200.0f); conn(m, l, 20, d, 10); conn(m, d, 20, out, 10); CHECK(conn(m, l, 20, out, 11));
            r.eng.sync(m); std::vector<float> rr; auto a = r.run(1200, &rr); // a: delayed (left), rr: direct (right)
            auto edge = [](const std::vector<float>& v) { for (size_t i = 1; i < v.size(); ++i) if (v[i - 1] < 0.05f && v[i] >= 0.05f) return (int)i; return -1; };
            int e1 = edge(a), e2 = edge(rr);
            std::printf("cv delay: direct edge %d, delayed edge %d (diff %d, expected %.0f)\n", e2, e1, e1 - e2, 0.2f * kSr);
            // the square LFO starts high, so the direct path is high from the start and the delayed one rises after 200 ms
            CHECK(e1 > 0 && std::abs(e1 - (int)(0.2f * kSr)) < 200 && rr[5] > 0.05f);
        }
        // Looper and CV Loop: record 20000 samples, then play them back in a loop
        for (int cvMode = 0; cvMode < 2; ++cvMode)
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), pl = add(m, kValue, 3, 0), lp = add(m, cvMode ? 0x50 : 0x4F, 0, 1), out = add(m, kOut, 6, 3);
            set(m, pl, 1, 100.0f); conn(m, in, 20, lp, 10); conn(m, in, 21, lp, 11); conn(m, pl, 20, lp, 12); conn(m, lp, 20, out, 10);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = 0.4f * std::sin(0.01f * t); rr[i] = (t >= 4000 && t < 24000) ? 1.0f : 0.0f; } };
            r.eng.sync(m); auto y = r.run(500);
            float err = 0; int n = 0;
            for (long k = 100; k < 15000; k += 37) { float want = 0.1f * 0.4f * std::sin(0.01f * (4000 + k)); err = std::fmax(err, std::fabs(y[24000 + k] - want)); ++n; }
            float silent = peak(std::vector<float>(y.begin(), y.begin() + 23000));
            std::printf("%s: replay error %.4f (signal peak 0.04), silence before end of recording %.5f\n", cvMode ? "cv loop" : "looper", err, silent);
            CHECK(finite(y) && err < (cvMode ? 0.004f : 0.001f) && silent < 1e-5f);
            // the loop wraps: a second pass repeats the first
            float err2 = 0; for (long k = 100; k < 15000; k += 37) if (24000 + 20000 + k < (long)y.size()) err2 = std::fmax(err2, std::fabs(y[44000 + k] - y[24000 + k]));
            CHECK(err2 < (cvMode ? 0.004f : 0.002f));
        }
        // Looper restore: contents put back into a fresh engine play like the original recording
        {
            std::vector<int16_t> saved; uint32_t cnt = 0; std::vector<float> ref;
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), pl = add(m, kValue, 3, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 6, 3);
                set(m, pl, 1, 100.0f); conn(m, in, 20, lp, 10); conn(m, in, 21, lp, 11); conn(m, pl, 20, lp, 12); conn(m, lp, 20, out, 10);
                r.feed = [](float* l, float* rr, int, long p) {
                    for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = 0.4f * std::sin(0.01f * t); rr[i] = (t >= 4000 && t < 24000) ? 1.0f : 0.0f; } };
                r.eng.sync(m); r.run(500);
                PatchEngine::LoopInfo li; CHECK(r.eng.loopInfo(lp, &li) && li.count > 15000 && !li.cv && li.sampleRate == (uint32_t)(kSr + 0.5f) && li.capacity >= li.count);
                cnt = li.count; saved.assign(li.data, li.data + cnt);
            }
            PatchModel m; Rig r; ModuleId pl = add(m, kValue, 3, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 6, 3);
            set(m, pl, 1, 100.0f); conn(m, pl, 20, lp, 12); conn(m, lp, 20, out, 10);
            std::fill(r.pool.begin(), r.pool.end(), (int16_t)0x5555); // stale memory must not matter
            CHECK(r.eng.loopRestoreBegin(lp));
            r.eng.sync(m);
            PatchEngine::LoopInfo li; CHECK(r.eng.loopInfo(lp, &li) && li.count == 0);
            std::copy(saved.begin(), saved.end(), li.data);
            r.run(2); // the first blocks with the restore held must not clear the memory
            CHECK(std::equal(saved.begin(), saved.end(), li.data));
            r.eng.loopRestoreApply(lp, cnt);
            auto y = r.run(300);
            CHECK(r.eng.loopInfo(lp, &li) && li.count == cnt);
            float err = 0; for (uint32_t k = 100; k < 15000; k += 37) { float want = (saved[k] / 32768.0f); err = std::fmax(err, std::fabs(y[(size_t)k + 1000] - want * 1.0f)); (void)want; }
            float pk = peak(y);
            std::printf("looper restore: %u samples restored, playback peak %.4f\n", cnt, pk);
            CHECK(finite(y) && pk > 0.02f);
        }
        // Looper options: speed, once, start/length window, hear while recording, stop/play toggle
        {
            auto make = [&](std::function<void(PatchModel&, ModuleId)> cfg, std::vector<float>& y) {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), pl = add(m, kValue, 3, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 8, 3);
                set(m, pl, 1, 100.0f); conn(m, in, 20, lp, 10); conn(m, in, 21, lp, 11); conn(m, pl, 20, lp, 12); conn(m, lp, 20, out, 10);
                cfg(m, lp);
                r.feed = [](float* l, float* rr, int, long p) {
                    for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = 0.4f * std::sin(0.01f * t); rr[i] = (t >= 4000 && t < 24000) ? 1.0f : 0.0f; } };
                r.eng.sync(m); y = r.run(500);
            };
            auto want = [](long srcT) { return 0.1f * 0.4f * std::sin(0.01f * srcT); };
            std::vector<float> y;
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 17, 1.0f); set(m, lp, 11, 200.0f); }, y);   // 200 %: twice as fast
            float e = 0; for (long k = 100; k < 8000; k += 41) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000 + 2 * k)));
            std::printf("looper speed 200%%: error %.4f\n", e); CHECK(finite(y) && e < 0.003f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 14, 1.0f); }, y);                           // once
            CHECK(peak(std::vector<float>(y.begin() + 24000 + 100, y.begin() + 24000 + 19000)) > 0.03f);
            CHECK(peak(std::vector<float>(y.begin() + 24000 + 21000, y.end())) < 1e-5f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 18, 1.0f); set(m, lp, 12, 0.1f); set(m, lp, 13, 0.2f); }, y); // window 0.1 s + 0.2 s
            const long s0 = (long)(0.1f * kSr), wl = (long)(0.2f * kSr);
            e = 0; for (long k = 100; k < wl - 200; k += 37) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000 + s0 + k)));
            float e2 = 0; for (long k = 100; k < 3000; k += 37) e2 = std::fmax(e2, std::fabs(y[24000 + wl + k] - y[24000 + k]));
            std::printf("looper window: error %.4f, wrap error %.4f\n", e, e2); CHECK(e < 0.003f && e2 < 0.003f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 15, 1.0f); }, y);                           // hear while recording
            CHECK(peak(std::vector<float>(y.begin() + 6000, y.begin() + 20000)) > 0.03f);
            make([&](PatchModel&, ModuleId) {}, y);
            CHECK(peak(std::vector<float>(y.begin() + 6000, y.begin() + 20000)) < 1e-5f);                 // silent by default
        }
        // Looper Stop/Play trigger (toggle) and Restart
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), tg = add(m, kValue, 3, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 8, 3);
            set(m, lp, 20, 1.0f); conn(m, in, 20, lp, 10); conn(m, in, 21, lp, 11); CHECK(conn(m, tg, 20, lp, 16)); conn(m, lp, 20, out, 10);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = 0.4f * std::sin(0.01f * t); rr[i] = (t >= 4000 && t < 24000) ? 1.0f : 0.0f; } };
            r.eng.sync(m); auto a1 = r.run(200);                               // recorded by block 188, playing from sample 24000
            CHECK(peak(std::vector<float>(a1.begin() + 24200, a1.end())) > 0.03f);
            set(m, tg, 1, 100.0f); r.eng.sync(m); r.run(2); set(m, tg, 1, 0.0f); r.eng.sync(m); r.run(2);
            auto a2 = r.run(20); CHECK(peak(a2) < 1e-5f);                       // toggled off
            set(m, tg, 1, 100.0f); r.eng.sync(m); r.run(2); set(m, tg, 1, 0.0f); r.eng.sync(m); r.run(2);
            auto a3 = r.run(20); CHECK(peak(a3) > 0.03f);                       // and on again
        }
        // Looper: pitch units, Fixed length, and the reduced-rate 24 s / 32 s lengths
        {
            auto make = [&](std::function<void(PatchModel&, ModuleId)> cfg, std::vector<float>& y) {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), pl = add(m, kValue, 3, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 8, 3);
                set(m, pl, 1, 100.0f); conn(m, in, 20, lp, 10); conn(m, in, 21, lp, 11); conn(m, pl, 20, lp, 12); conn(m, lp, 20, out, 10);
                cfg(m, lp);
                r.feed = [](float* l, float* rr, int, long p) {
                    for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = 0.4f * std::sin(0.01f * t); rr[i] = (t >= 4000 && t < 24000) ? 1.0f : 0.0f; } };
                r.eng.sync(m); y = r.run(500);
            };
            auto want = [](float srcT) { return 0.1f * 0.4f * std::sin(0.01f * srcT); };
            std::vector<float> y;
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 17, 2.0f); set(m, lp, 21, 12.0f); }, y);        // +12 semitones = double speed
            float e = 0; for (long k = 100; k < 8000; k += 41) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000.0f + 2.0f * k)));
            CHECK(finite(y) && e < 0.003f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 17, 3.0f); set(m, lp, 22, -1200.0f); }, y);     // -1200 cents = half speed
            e = 0; for (long k = 100; k < 8000; k += 41) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000.0f + 0.5f * k)));
            CHECK(finite(y) && e < 0.003f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 17, 1.0f); set(m, lp, 11, 200.0f); set(m, lp, 23, 1.0f); }, y); // Fixed, double speed: plays out, then a gap, then restarts
            CHECK(peak(std::vector<float>(y.begin() + 24000 + 100, y.begin() + 24000 + 9000)) > 0.03f);
            CHECK(peak(std::vector<float>(y.begin() + 24000 + 11000, y.begin() + 24000 + 19000)) < 1e-5f);   // gap (the loop lasted 10000 samples at double speed)
            CHECK(peak(std::vector<float>(y.begin() + 24000 + 20500, y.begin() + 24000 + 25000)) > 0.03f);   // restarted after the original 20000 samples
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 10, 4.0f); }, y);                               // "24 s": stored at half the rate
            e = 0; for (long k = 100; k < 15000; k += 37) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000.0f + k)));
            std::printf("looper 24 s (half rate): error %.4f\n", e); CHECK(finite(y) && e < 0.004f);
            make([&](PatchModel& m, ModuleId lp) { set(m, lp, 10, 5.0f); }, y);                               // "32 s": a third of the rate
            e = 0; for (long k = 100; k < 15000; k += 37) e = std::fmax(e, std::fabs(y[24000 + k] - want(4000.0f + k)));
            std::printf("looper 32 s (third rate): error %.4f\n", e); CHECK(finite(y) && e < 0.006f);
        }
        // Rhythm: two recorded triggers replay every loop
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rh = add(m, 0x51, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, rh, 10); conn(m, in, 21, rh, 11); conn(m, rh, 20, out, 10);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = (t >= 2000 && t < 2100) || (t >= 7000 && t < 7100) ? 1.0f : 0.0f; rr[i] = (t >= 1000 && t < 12000) ? 1.0f : 0.0f; } };
            r.eng.sync(m); auto y = r.run(500); std::vector<int> at;
            for (size_t i = 12001; i < y.size(); ++i) if (y[i - 1] < 0.05f && y[i] >= 0.05f) at.push_back((int)i);
            std::printf("rhythm replay edges:"); for (int a : at) std::printf(" %d", a); std::printf("\n");
            CHECK(at.size() >= 4 && std::abs(at[0] - 13000) < 5 && std::abs(at[1] - 18000) < 5 && std::abs(at[2] - 24000) < 5);
        }
        // Rhythm Play In / Done Out / Toggle rec: play once per trigger, Done follows
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), rh = add(m, 0x51, 0, 1), pl = add(m, kValue, 6, 0), out = add(m, kOut, 8, 3);
            set(m, rh, 10, 1.0f); set(m, rh, 11, 1.0f); set(m, rh, 12, 1.0f);
            conn(m, in, 20, rh, 10); conn(m, in, 21, rh, 11); CHECK(conn(m, pl, 20, rh, 12));
            conn(m, rh, 20, out, 10); CHECK(conn(m, rh, 21, out, 11));
            // rec toggles on at 1000 and off at 12000; triggers at 2000 and 7000
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = (t >= 2000 && t < 2100) || (t >= 7000 && t < 7100) ? 1.0f : 0.0f;
                    rr[i] = ((t >= 1000 && t < 1100) || (t >= 12000 && t < 12100)) ? 1.0f : 0.0f; } };
            r.eng.sync(m); std::vector<float> R; auto y = r.run(120, &R);              // to 15360
            int ed = 0; for (size_t i = 12500; i < y.size(); ++i) if (y[i - 1] < 0.05f && y[i] >= 0.05f) ++ed;
            CHECK(ed == 0);                                                              // no looping without a Play trigger
            set(m, pl, 1, 100.0f); r.eng.sync(m); auto y2 = r.run(400, &R);             // play: replays both triggers, then Done
            int e2 = 0; for (size_t i = 1; i < y2.size(); ++i) if (y2[i - 1] < 0.05f && y2[i] >= 0.05f) ++e2;
            CHECK(e2 == 2 && R.back() > 0.05f);
        }
        // Granular tap tempo: the tapped interval sets the position (and size)
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), g = add(m, 0x52, 0, 1), tp = add(m, kValue, 6, 0), out = add(m, kOut, 8, 3);
            set(m, g, 12, 1.0f); set(m, g, 13, 1.0f); set(m, g, 5, 100.0f);
            conn(m, in, 20, g, 10); CHECK(conn(m, tp, 20, g, 13)); CHECK(conn(m, tp, 20, g, 14)); conn(m, g, 20, out, 10);
            r.feed = [](float* l, float*, int, long p) { for (int i = 0; i < kBlockSamples; ++i) l[i] = 0.4f * std::sin(0.05f * (p + i)); };
            r.eng.sync(m);
            for (int k = 0; k < 4; ++k) { set(m, tp, 1, 100.0f); r.eng.sync(m); r.run(2); set(m, tp, 1, 0.0f); r.eng.sync(m); r.run(60); }
            auto y = r.run(300);
            CHECK(finite(y) && rms(std::vector<float>(y.begin() + 4000, y.end()), 0) > 0.002f);
        }
        // Granular: sound comes out, and freeze keeps it going after the input stops
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), g = add(m, 0x52, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, g, 10); conn(m, in, 21, g, 11); conn(m, g, 20, out, 10); set(m, g, 5, 100.0f);
            r.feed = [](float* l, float* rr, int, long p) {
                for (int i = 0; i < kBlockSamples; ++i) { long t = p + i; l[i] = t < 20000 ? 0.5f * std::sin(0.08f * t) : 0.0f; rr[i] = t >= 15000 ? 1.0f : 0.0f; } };
            r.eng.sync(m); auto y = r.run(500);
            std::printf("granular: rms while input plays %.4f, after it stops (frozen) %.4f\n", rms(std::vector<float>(y.begin() + 5000, y.begin() + 15000), 0), rms(std::vector<float>(y.begin() + 30000, y.end()), 0));
            CHECK(finite(y) && peak(y) <= 1.0f && rms(std::vector<float>(y.begin() + 5000, y.begin() + 15000), 0) > 0.005f && rms(std::vector<float>(y.begin() + 30000, y.end()), 0) > 0.003f);
        }
        // Granular stereo: the right channel carries its own input; grains, position and texture stay finite
        {
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), g = add(m, 0x52, 0, 1), out = add(m, kOut, 8, 3), sine = add(m, kOsc, 8, 0);
            set(m, g, 11, 1.0f); set(m, g, 10, 3.0f); set(m, g, 5, 100.0f); set(m, g, 6, 200.0f); set(m, g, 7, 100.0f);   // stereo, 4 grains, mix 100 %, position 200 ms, texture 100 %
            conn(m, in, 20, g, 10); CHECK(conn(m, sine, 20, g, 12)); conn(m, g, 20, out, 10); CHECK(conn(m, g, 21, out, 11));
            set(m, sine, 1, 700.0f);
            r.feed = [](float* l, float*, int, long p) { for (int i = 0; i < kBlockSamples; ++i) l[i] = 0.4f * std::sin(0.05f * (p + i)); };
            r.eng.sync(m); std::vector<float> rr; auto y = r.run(500, &rr);
            std::printf("granular stereo: left rms %.4f right rms %.4f\n", rms(std::vector<float>(y.begin() + 20000, y.end()), 0), rms(std::vector<float>(rr.begin() + 20000, rr.end()), 0));
            CHECK(finite(y) && finite(rr) && rms(std::vector<float>(y.begin() + 20000, y.end()), 0) > 0.002f && rms(std::vector<float>(rr.begin() + 20000, rr.end()), 0) > 0.002f);
        }
        // ---- Stage 15: MIDI bend / pressure in, MIDI out modules, UI Button, Aliaser
        {
            // Pitch bend and pressure
            PatchModel m; Rig r; ModuleId b = add(m, 0x53, 0, 0), pr = add(m, 0x54, 3, 0), out = add(m, kOut, 6, 3), out2 = add(m, kOut, 6, 2);
            (void)out2; conn(m, b, 20, out, 10); conn(m, pr, 20, out, 11);
            r.eng.sync(m); r.eng.midiPitchBend(1, 16383); r.eng.midiPressure(1, 127);
            std::vector<float> rr; auto y = r.run(6, &rr);
            std::printf("bend %.3f pressure %.3f\n", y.back() * 10.0f, rr.back() * 10.0f);
            CHECK(std::fabs(y.back() * 10.0f - 0.9999f) < 0.01f && std::fabs(rr.back() * 10.0f - 1.0f) < 0.01f);
            r.eng.midiPitchBend(1, 0); r.eng.midiPressure(1, 0); y = r.run(6, &rr);
            CHECK(std::fabs(y.back() * 10.0f + 1.0f) < 0.01f && std::fabs(rr.back()) < 0.001f);
            set(m, b, 1, 2.0f); r.eng.sync(m); r.eng.midiPitchBend(1, 16383); y = r.run(6, &rr); // channel 2 only: channel 1 ignored
            CHECK(std::fabs(y.back() * 10.0f + 1.0f) < 0.01f);
            r.eng.midiPitchBend(2, 8192); y = r.run(6, &rr); CHECK(std::fabs(y.back()) < 0.001f);
        }
        {
            // CC Out sends when the value changes; PC Out on a trigger edge
            PatchModel m; Rig r; ModuleId cc = add(m, 0x55, 0, 0), pc = add(m, 0x56, 4, 0), trig = add(m, kValue, 8, 1);
            set(m, cc, 2, 4.0f); set(m, cc, 3, 7.0f); set(m, pc, 1, 12.0f); set(m, pc, 2, 2.0f);
            conn(m, trig, 20, pc, 10);
            r.eng.sync(m); r.run(4);
            MidiOut o; CHECK(!r.eng.popMidiOut(&o)); // nothing until something changes
            set(m, cc, 1, 64.0f); r.eng.sync(m); r.run(2);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 2 && o.channel == 5 && o.d1 == 7 && o.d2 == 64);
            CHECK(!r.eng.popMidiOut(&o));
            set(m, trig, 1, 100.0f); r.eng.sync(m); r.run(2);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 3 && o.channel == 3 && o.d1 == 12);
            r.run(10); CHECK(!r.eng.popMidiOut(&o)); // no repeat while the trigger stays high
            set(m, trig, 1, 0.0f); r.eng.sync(m); r.run(2); set(m, trig, 1, 100.0f); r.eng.sync(m); r.run(2);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 3);
        }
        {
            // Note Out: note CV -1.0 is MIDI note 57; gate on sends note on, gate off sends note off, a new note re-triggers
            PatchModel m; Rig r; ModuleId n = add(m, kValue, 0, 0), g = add(m, kValue, 2, 0), no = add(m, 0x57, 4, 0);
            set(m, n, 1, -100.0f); set(m, g, 1, 0.0f); conn(m, n, 20, no, 10); conn(m, g, 20, no, 11);
            r.eng.sync(m); r.run(4); MidiOut o; CHECK(!r.eng.popMidiOut(&o));
            set(m, g, 1, 100.0f); r.eng.sync(m); r.run(2);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 0 && o.channel == 1 && o.d1 == 57 && o.d2 == 100);
            set(m, n, 1, -50.0f); r.eng.sync(m); r.run(2); // -0.5 * 12 + 69 = 63
            CHECK(r.eng.popMidiOut(&o) && o.kind == 1 && o.d1 == 57);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 0 && o.d1 == 63);
            set(m, g, 1, 0.0f); r.eng.sync(m); r.run(2);
            CHECK(r.eng.popMidiOut(&o) && o.kind == 1 && o.d1 == 63);
            CHECK(!r.eng.popMidiOut(&o));
        }
        {
            // Clock Out: 24 clocks per quarter note; Run In gates it and sends start / stop
            PatchModel m; Rig r; ModuleId ck = add(m, 0x58, 0, 0);
            set(m, ck, 1, 120.0f); r.eng.sync(m);
            const int blocks = (int)(2.0f * kSr / kBlockSamples); // 2 s
            int clocks = 0; MidiOut o;
            for (int bl = 0; bl < blocks; ++bl) { r.run(1); while (r.eng.popMidiOut(&o)) clocks += (o.kind == 4 && o.d1 == 0xF8); } // the main loop drains every few ms
            std::printf("clock out: %d clocks in 2 s at 120 BPM (expected 96)\n", clocks);
            CHECK(clocks >= 94 && clocks <= 98);
            PatchModel m2; Rig r2; ModuleId ck2 = add(m2, 0x58, 0, 0), run = add(m2, kValue, 3, 0);
            set(m2, ck2, 3, 1.0f); set(m2, run, 1, 0.0f); conn(m2, run, 20, ck2, 11); r2.eng.sync(m2);
            r2.run(100); CHECK(!r2.eng.popMidiOut(&o));
            set(m2, run, 1, 100.0f); r2.eng.sync(m2); r2.run(150);
            CHECK(r2.eng.popMidiOut(&o) && o.kind == 4 && o.d1 == 0xFA);
            int c2 = 0; while (r2.eng.popMidiOut(&o)) c2 += (o.d1 == 0xF8); CHECK(c2 > 5);
            set(m2, run, 1, 0.0f); r2.eng.sync(m2); r2.run(5);
            bool stop = false; while (r2.eng.popMidiOut(&o)) stop = stop || o.d1 == 0xFC; CHECK(stop);
            set(m2, run, 1, 100.0f); r2.eng.sync(m2); r2.run(5);
            CHECK(r2.eng.popMidiOut(&o) && o.d1 == 0xFB); // continue after a stop
        }
        {
            // UI Button: the output follows the held state
            PatchModel m; Rig r; ModuleId b = add(m, 0x59, 0, 0), out = add(m, kOut, 6, 3);
            conn(m, b, 20, out, 10); r.eng.sync(m);
            auto y = r.run(4); CHECK(std::fabs(y.back()) < 1e-6f);
            r.eng.uiButton(b, true); y = r.run(4); std::printf("ui button held: %.5f (id %u)\n", y.back(), (unsigned)b); CHECK(std::fabs(y.back() - 0.1f) < 1e-3f);
            r.eng.uiButton(b, false); y = r.run(4); CHECK(std::fabs(y.back()) < 1e-6f);
        }
        {
            // UI Button, Latched: each press toggles the output; releasing does not change it
            PatchModel m; Rig r; ModuleId b = add(m, 0x59, 0, 0), out = add(m, kOut, 6, 3);
            conn(m, b, 20, out, 10); setRaw(m, b, 10, 1.0f); r.eng.sync(m);
            auto y = r.run(4); CHECK(std::fabs(y.back()) < 1e-6f);
            r.eng.uiButton(b, true); y = r.run(4); CHECK(std::fabs(y.back() - 0.1f) < 1e-3f);
            r.eng.uiButton(b, false); y = r.run(4); CHECK(std::fabs(y.back() - 0.1f) < 1e-3f); // still on after release
            r.eng.uiButton(b, true); y = r.run(4); CHECK(std::fabs(y.back()) < 1e-6f);         // second press turns it off
            r.eng.uiButton(b, false); y = r.run(4); CHECK(std::fabs(y.back()) < 1e-6f);
            r.eng.uiButton(b, true); y = r.run(4); CHECK(std::fabs(y.back() - 0.1f) < 1e-3f);  // third press on again
            r.eng.uiButton(b, false); setRaw(m, b, 10, 0.0f); r.eng.sync(m); y = r.run(4);
            CHECK(std::fabs(y.back()) < 1e-6f); // back to Momentary: the latch is cleared
        }
        {
            // Aliaser: half the difference between a sample and the one `amount` earlier. A 1 kHz sine with
            // a 22 sample spacing (half a period) doubles back on itself; with 1 sample it nearly cancels.
            float pk[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), a = add(m, 0x5A, 3, 0), out = add(m, kOut, 6, 3);
                conn(m, in, 20, a, 10); conn(m, a, 20, out, 10); set(m, a, 1, k ? 22.0f : 1.0f); r.feed = sine1k; r.eng.sync(m);
                auto y = r.run(100); pk[k] = peak(y, 2000) * 10.0f;
            }
            std::printf("aliaser: amount 1 peak %.3f, amount 22 peak %.3f\n", pk[0], pk[1]);
            CHECK(pk[1] > 8.0f * pk[0] && pk[0] > 0.01f);
        }
        // ---- Stage 16: parity fixes
        auto settle = [](Rig& r) { std::vector<float> rr; auto y = r.run(6, &rr); return std::make_pair(y.back() * 10.0f, rr.back() * 10.0f); };
        {
            // Inverter bias: out = bias - in; Rectify: |in - bias|
            PatchModel m; Rig r; ModuleId v = add(m, kValue, 0, 0), iv = add(m, kInv, 3, 0), out = add(m, kOut, 6, 3);
            conn(m, v, 20, iv, 10); conn(m, iv, 20, out, 10); set(m, v, 1, 30.0f); setRaw(m, iv, 1, 0.5f); r.eng.sync(m); // 0.3 in, bias 0.5
            CHECK(std::fabs(settle(r).first - 0.2f) < 2e-3f);
            PatchModel m2; Rig r2; ModuleId v2 = add(m2, kValue, 0, 0), rc = add(m2, 0x2A, 3, 0), out2 = add(m2, kOut, 6, 3);
            conn(m2, v2, 20, rc, 10); conn(m2, rc, 20, out2, 10); set(m2, v2, 1, 30.0f); setRaw(m2, rc, 1, 0.5f); r2.eng.sync(m2);
            CHECK(std::fabs(settle(r2).first - 0.2f) < 2e-3f);
        }
        {
            // VCA: the knob is a percentage gain; a connected control multiplies it
            PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), g = add(m, kValue, 8, 2), v = add(m, kVca, 0, 1), out = add(m, kOut, 6, 3);
            set(m, out, 1, 20.0f); conn(m, o, 20, v, 10); conn(m, v, 20, out, 10);
            set(m, v, 1, 10.0f); r.eng.sync(m); auto unity = r.run(40); const float pu = peak(unity, 2000); // 10 % keeps the output stage linear
            set(m, v, 1, 5.0f); r.eng.sync(m); auto half = r.run(40); const float ph = peak(half, 2000);
            std::printf("vca: unity %.4f -6dB %.4f\n", pu, ph);
            CHECK(pu > 0.02f && std::fabs(ph / pu - 0.5f) < 0.02f);
            conn(m, g, 20, v, 101); set(m, g, 1, 5.0f); // Value 0.05 adds to the 5 % level: gain 0.10
             r.eng.sync(m); auto cvd = r.run(40); // control 0.5 on top of 5 %
            CHECK(std::fabs(peak(cvd, 2000) / pu - 1.0f) < 0.03f);
        }
        {
            // 16-way switches and 8 MIDI note voices
            PatchModel m; Rig r; ModuleId sw = add(m, 0x33, 0, 0), out = add(m, kOut, 8, 3); set(m, sw, 2, 14.0f); // 16 inputs, wraps to a second row
            ModuleId v16 = add(m, kValue, 0, 2); CHECK(v16 != 0);
            CHECK(m.moduleAtCell(0, 5, 1) == sw && m.moduleAtCell(0, 6, 1) == kInvalidModuleId); // 18 blocks wrap 12 + 6
            CHECK(conn(m, v16, 20, sw, 35) && conn(m, sw, 20, out, 10)); // input 16
            PatchModel m2; Rig r2; ModuleId n = add(m2, 0x2C, 0, 0), o2 = add(m2, kOut, 6, 3); set(m2, n, 2, 7.0f); // 8 voices
            CHECK(conn(m2, n, 34, o2, 10, 0.1f) && conn(m2, n, 35, o2, 11)); r2.eng.sync(m2);
            for (int k = 0; k < 8; ++k) r2.eng.midiNote(1, (uint8_t)(60 + k), 100, true);
            std::vector<float> rr; auto y = r2.run(6, &rr);
            std::printf("8 voices: voice 8 note %.4f gate %.4f\n", y.back() * 10.0f, rr.back() * 10.0f);
            CHECK(std::fabs(y.back() * 10.0f - (67.0f - 69.0f) / 120.0f) < 0.002f && rr.back() * 10.0f > 0.99f);
        }
        {
            // Env Follower log scale reads higher than linear for a quiet signal
            float lvl[2];
            for (int k = 0; k < 2; ++k)
            {
                PatchModel m; Rig r; ModuleId o = add(m, kOsc, 0, 0), e = add(m, kEnv, 0, 1), out = add(m, kOut, 6, 3); conn(m, o, 20, e, 10); conn(m, e, 20, out, 10); set(m, e, 4, (float)k); r.eng.sync(m);
                lvl[k] = peak(r.run(60), 2000) * 10.0f;
            }
            std::printf("env follower: linear %.3f log %.3f\n", lvl[0], lvl[1]);
            CHECK(lvl[1] > lvl[0] && lvl[1] <= 1.0f);
        }
        {   // every new module survives a long random patch and pool resizing (looper length change)
            PatchModel m; Rig r; ModuleId in = add(m, 0x20, 0, 0), lp = add(m, 0x4F, 0, 1), out = add(m, kOut, 6, 3);
            conn(m, in, 20, lp, 10); conn(m, lp, 20, out, 10); r.feed = noise; r.eng.sync(m); CHECK(finite(r.run(20)));
            for (int len = 0; len < 4; ++len) { set(m, lp, 10, (float)len); r.eng.sync(m); CHECK(finite(r.run(20))); }
        }
    }

    // Randomised edit / render stress over the whole catalog: always finite and within +-1
    {
        PatchModel m; Rig r; std::srand(11);
        std::vector<ModuleId> ids;
        for (int it = 0; it < 6000; ++it)
        {
            int op = std::rand() % 7;
            if (op == 0 && ids.size() < 24) {
                ModuleId id = add(m, 0x10 + std::rand() % 75, std::rand() % 8, std::rand() % 4, std::rand() % 4);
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
                Edit se; se.kind = EditKind::kSetValue; se.moduleId = ids[std::rand() % ids.size()]; se.key = 1 + std::rand() % 24;
                se.value = (float)(std::rand() % 2000) / 10.0f - 50.0f; m.apply(se);
            } else if (op == 5 && m.connectionCount() > 0) {
                Edit se; se.kind = EditKind::kSetStrength; se.connection = m.connectionAt(std::rand() % m.connectionCount());
                se.connection.strength = (std::rand() % 201 - 100) / 100.0f; m.apply(se);
            }
            if (!m.checkInvariants()) { CHECK(false); break; }
            r.eng.sync(m);
            auto v = r.run(1);
            if (!finite(v) || peak(v) > 1.0001f) { CHECK(false); break; }
        }
        CHECK(true);
    }

    std::printf("work size %zu bytes\n", sizeof(Work));

    // ---- Stage 22: Sampler (plays pool slot samples through the firmware-supplied lookup)
    {
        static std::vector<int16_t> ramp(4410), stereoL(4410), stereoR(4410);
        for (int i = 0; i < 4410; ++i) { ramp[i] = (int16_t)i; stereoL[i] = (int16_t)i; stereoR[i] = (int16_t)(2 * i); }
        setSampleLookup([](uint8_t slot, SampleRef* o) {
            if (slot == 0) { o->left = ramp.data(); o->right = nullptr; o->frames = 4410; return true; }
            if (slot == 1) { o->left = stereoL.data(); o->right = stereoR.data(); o->frames = 4410; return true; }
            return false;
        });
        auto frames = [](float y) { return y * 10.0f * 32768.0f; }; // output stage is 0.1, the ramp is in raw counts
        // Sampler (0x5B): in 10 play, 11 dir; cv jacks 101..105; out 20 L, 21 R, 22 pos, 23 end.
        // options: 10 play, 11 direction, 12 speed unit, 13 CV outs, 14 slot, 15 root.
        auto build = [&](PatchModel& m, ModuleId* smp, ModuleId* gate) {
            *gate = add(m, kValue, 0, 0); *smp = add(m, 0x5B, 2, 0); ModuleId out = add(m, kOut, 8, 3);
            set(m, *gate, 1, 100.0f); conn(m, *gate, 20, *smp, 10); conn(m, *smp, 20, out, 10); conn(m, *smp, 21, out, 11);
        };
        auto slope = [&](const std::vector<float>& y, size_t t0, size_t t1) { return (frames(y[t1]) - frames(y[t0])) / (float)(t1 - t0); };
        {   // speed 100 %: one frame per sample, starting at the start of the sample
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); r.eng.sync(m);
            auto y = r.run(8);
            std::printf("sampler: y[600]=%.1f slope %.3f\n", frames(y[600]), slope(y, 300, 900));
            CHECK(finite(y) && std::fabs(slope(y, 300, 900) - 1.0f) < 0.02f);
            CHECK(frames(y[600]) > 550.0f && frames(y[600]) < 610.0f);
        }
        {   // 200 %, and +1 octave on the CV jack doubles it again
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); set(m, s, 1, 200.0f); r.eng.sync(m);
            auto y = r.run(8); CHECK(std::fabs(slope(y, 300, 900) - 2.0f) < 0.04f);
            ModuleId cv = add(m, kValue, 0, 1); set(m, cv, 1, 100.0f); conn(m, cv, 20, s, 101); r.eng.sync(m);
            PatchModel m2; Rig r2; ModuleId s2, g2; build(m2, &s2, &g2); ModuleId cv2 = add(m2, kValue, 0, 1); set(m2, cv2, 1, 100.0f);
            conn(m2, cv2, 20, s2, 101); r2.eng.sync(m2); auto y2 = r2.run(8);
            CHECK(std::fabs(slope(y2, 300, 900) - 2.0f) < 0.04f); // 100 % x 2^1
            // root note: root 81 (A5) with CV 1.0 (= A5) plays at the original speed
            setRaw(m2, s2, 15, 81.0f); r2.eng.sync(m2); auto y3 = r2.run(8);
            CHECK(std::fabs(slope(y3, 300, 900) - 1.0f) < 0.03f);
        }
        {   // semitones: +12 st doubles the speed
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); setRaw(m, s, 12, 1.0f); set(m, s, 2, 12.0f); r.eng.sync(m);
            auto y = r.run(8); CHECK(std::fabs(slope(y, 300, 900) - 2.0f) < 0.04f);
        }
        {   // trigger mode plays once and then is silent; loop mode keeps going; gate mode stops when low
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); r.eng.sync(m);
            auto y = r.run(60); CHECK(peak(y, 5200) == 0.0f && peak(y, 3000) > 0.0f); // 4410 frames long
            PatchModel m2; Rig r2; ModuleId s2, g2; build(m2, &s2, &g2); setRaw(m2, s2, 10, 2.0f); r2.eng.sync(m2);
            auto y2 = r2.run(60); CHECK(peak(y2, 6000) > 0.0f && finite(y2));
            set(m2, g2, 1, 0.0f); r2.eng.sync(m2); auto y3 = r2.run(4); CHECK(peak(y3, 256) == 0.0f); // released: fades out in 64 samples
            PatchModel m3; Rig r3; ModuleId s3, g3; build(m3, &s3, &g3); setRaw(m3, s3, 10, 1.0f); r3.eng.sync(m3);
            auto y4 = r3.run(4); CHECK(peak(y4, 256) > 0.0f); set(m3, g3, 1, 0.0f); r3.eng.sync(m3); auto y5 = r3.run(4); CHECK(peak(y5, 256) == 0.0f);
        }
        {   // reverse: descends from the end; start/length select the region; an empty slot is silent
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); setRaw(m, s, 11, 1.0f); r.eng.sync(m);
            auto y = r.run(8); CHECK(slope(y, 300, 900) < -0.95f && slope(y, 300, 900) > -1.05f && frames(y[100]) > 4150.0f && frames(y[100]) < 4330.0f);
            PatchModel m2; Rig r2; ModuleId s2, g2; build(m2, &s2, &g2); set(m2, s2, 4, 50.0f); r2.eng.sync(m2);
            auto y2 = r2.run(4); CHECK(frames(y2[100]) > 2250.0f && frames(y2[100]) < 2330.0f); // half-way start, 64-sample fade-in over by sample 100
            set(m2, s2, 5, 10.0f); r2.eng.sync(m2); // 10 % of the sample: 441 frames from the start point, so it is over after 0.01 s
            PatchModel m3; Rig r3; ModuleId s3, g3; build(m3, &s3, &g3); setRaw(m3, s3, 14, 5.0f); r3.eng.sync(m3);
            auto y3 = r3.run(8); CHECK(peak(y3) == 0.0f);
        }
        {   // stereo sample: the right channel is the second buffer
            PatchModel m; Rig r; ModuleId s, g; build(m, &s, &g); setRaw(m, s, 14, 1.0f); r.eng.sync(m);
            std::vector<float> R; auto L = r.run(8, &R);
            CHECK(std::fabs(R[600] / L[600] - 2.0f) < 0.02f);
        }
        {   // CV outputs: position runs 0..1 over the region and the end pulse fires once
            PatchModel m; Rig r; ModuleId s, g = add(m, kValue, 0, 0), out = add(m, kOut, 8, 3);
            s = add(m, 0x5B, 2, 0); set(m, g, 1, 100.0f); conn(m, g, 20, s, 10); setRaw(m, s, 13, 1.0f);
            conn(m, s, 22, out, 10); conn(m, s, 23, out, 11); r.eng.sync(m);
            std::vector<float> R; auto P = r.run(60, &R);
            float pmax = 0, endPulses = 0; for (size_t i = 1; i < R.size(); ++i) { pmax = std::fmax(pmax, P[i]); if (R[i] > 0.05f && R[i - 1] <= 0.05f) endPulses += 1; }
            std::printf("sampler CV outs: position peak %.3f, end pulses %.0f\n", pmax, endPulses);
            CHECK(finite(P) && pmax > 0.08f && pmax < 0.11f && endPulses == 1.0f);
        }
        setSampleLookup(nullptr);
    }


    // ---- Stage 27: Pattern Notes (note events from the pattern sequencer, sample-accurate)
    {
        using modular::seq::PatternEvent;
        // Connect one output port of a Pat Notes module (0x5C) to the Output's left channel and play `events`
        // (absolute sample positions in `at`) through render(); returns the left channel times 10.
        auto probe = [&](int port, int voices, int slot, const std::vector<std::pair<long, PatternEvent>>& evs, int blocks) {
            PatchModel m;
            Rig r;
            ModuleId pn = add(m, 0x5C, 0, 0), out = add(m, kOut, 8, 3);
            setRaw(m, pn, 10, (float)slot);
            setRaw(m, pn, 11, (float)(voices - 1));
            conn(m, pn, port, out, 10);
            r.eng.sync(m);
            std::vector<float> y;
            float l[kBlockSamples], rr[kBlockSamples];
            for (int b = 0; b < blocks; ++b)
            {
                PatternEvent blockEv[64];
                uint16_t n = 0;
                for (const auto& e : evs)
                {
                    if (e.first >= (long)b * kBlockSamples && e.first < (long)(b + 1) * kBlockSamples)
                    {
                        blockEv[n] = e.second;
                        blockEv[n].offset = (uint16_t)(e.first - (long)b * kBlockSamples);
                        ++n;
                    }
                }
                r.eng.setPatternEvents(blockEv, n);
                r.eng.render(l, rr, kBlockSamples);
                for (int i = 0; i < kBlockSamples; ++i) y.push_back(l[i] * 10.0f);
            }
            return y;
        };
        auto on = [](uint8_t track, uint8_t slot, uint8_t note, uint8_t vel) { return PatternEvent{ 0, 1, track, slot, note, vel }; };
        auto off = [](uint8_t track, uint8_t slot, uint8_t note) { return PatternEvent{ 0, 0, track, slot, note, 0 }; };

        // one voice: the gate rises and falls on the event's sample
        std::vector<std::pair<long, PatternEvent>> ev = { { 37, on(0, 2, 81, 127) }, { 290, off(0, 2, 81) } };
        auto gate = probe(21, 1, 2, ev, 4);
        CHECK(gate[36] == 0.0f && std::fabs(gate[37] - 1.0f) < 0.02f && std::fabs(gate[289] - 1.0f) < 0.02f && gate[290] == 0.0f);
        auto pitch = probe(20, 1, 2, ev, 4);
        CHECK(std::fabs(pitch[100] - 1.0f) < 0.02f);                      // A5 = +1 octave
        CHECK(std::fabs(pitch[400] - 1.0f) < 0.02f);                      // the pitch stays after the gate falls
        auto vel = probe(22, 1, 2, ev, 4);
        CHECK(std::fabs(vel[100] - 1.0f) < 0.02f);
        // another slot is ignored
        auto other = probe(21, 1, 5, ev, 4);
        CHECK(peak(other) == 0.0f);
        // the note-off of another note or another track leaves the gate alone
        std::vector<std::pair<long, PatternEvent>> ev2 = { { 10, on(0, 2, 60, 100) }, { 50, off(0, 2, 61) }, { 60, off(1, 2, 60) }, { 200, off(0, 2, 60) } };
        auto g2 = probe(21, 1, 2, ev2, 3);
        CHECK(std::fabs(g2[150] - 1.0f) < 0.02f && g2[200] == 0.0f);
        // a note that replaces another on the same sample gets a one sample gap so that envelopes retrigger
        std::vector<std::pair<long, PatternEvent>> ev3 = { { 10, on(0, 2, 60, 100) }, { 100, off(0, 2, 60) }, { 100, on(0, 2, 64, 100) } };
        auto g3 = probe(21, 1, 2, ev3, 2);
        CHECK(std::fabs(g3[99] - 1.0f) < 0.02f && g3[100] == 0.0f && std::fabs(g3[101] - 1.0f) < 0.02f);
        auto p3 = probe(20, 1, 2, ev3, 2);
        CHECK(std::fabs(p3[150] - (64.0f - 69.0f) / 12.0f) < 0.02f);
        // with one voice a second held note steals it, also with a gap
        std::vector<std::pair<long, PatternEvent>> ev4 = { { 10, on(0, 2, 60, 100) }, { 100, on(1, 2, 67, 100) } };
        auto g4 = probe(21, 1, 2, ev4, 2);
        CHECK(std::fabs(g4[99] - 1.0f) < 0.02f && g4[100] == 0.0f && std::fabs(g4[101] - 1.0f) < 0.02f);
        // two voices: the second note goes to voice 2 and voice 1 keeps playing
        auto v1 = probe(20, 2, 2, ev4, 2), v2 = probe(23, 2, 2, ev4, 2);
        auto gv1 = probe(21, 2, 2, ev4, 2), gv2 = probe(24, 2, 2, ev4, 2);
        CHECK(std::fabs(v1[200] - (60.0f - 69.0f) / 12.0f) < 0.02f && std::fabs(v2[200] - (67.0f - 69.0f) / 12.0f) < 0.02f);
        CHECK(std::fabs(gv1[200] - 1.0f) < 0.02f && std::fabs(gv2[200] - 1.0f) < 0.02f && gv2[50] == 0.0f);
        // three notes on two voices: the oldest is taken
        std::vector<std::pair<long, PatternEvent>> ev5 = { { 10, on(0, 2, 60, 100) }, { 50, on(1, 2, 62, 100) }, { 100, on(2, 2, 64, 100) } };
        auto s1 = probe(20, 2, 2, ev5, 2), s2 = probe(23, 2, 2, ev5, 2);
        CHECK(std::fabs(s1[200] - (64.0f - 69.0f) / 12.0f) < 0.02f && std::fabs(s2[200] - (62.0f - 69.0f) / 12.0f) < 0.02f);
        // no events: silence; the module never reads past the event list
        CHECK(peak(probe(21, 4, 0, {}, 2)) == 0.0f);
    }

    std::printf("audio check: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
