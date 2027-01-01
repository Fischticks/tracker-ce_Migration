// Host micro-benchmark: relative render cost of each module per 128-sample block, normalised to
// the oscillator. Host x86 timing only: it says nothing about Cortex-M7 cycles or real CPU load.
#include "PatchEngine.h"
#include "ModuleRegistry.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
using namespace modular::model;
using namespace modular::audio;
static ModuleId add(PatchModel& m, int type, int col, int row)
{
    Edit e; e.kind = EditKind::kAddModule; e.type = ModuleTypeRef{ (uint16_t)type, 1 };
    e.page = 0; e.column = col; e.row = row;
    return m.apply(e) == EditResult::kOk ? m.lastAddedModuleId() : kInvalidModuleId;
}
static bool conn(PatchModel& m, ModuleId s, int sp, ModuleId d, int dp)
{
    Edit e; e.kind = EditKind::kConnect; e.connection.srcModule = s; e.connection.srcPort = sp;
    e.connection.dstModule = d; e.connection.dstPort = dp; e.connection.strength = 1.0f; return m.apply(e) == EditResult::kOk;
}
static double timeIt(int type, int outPort, bool withOsc, int extraIn)
{
    PatchModel m; std::unique_ptr<Work> w(new Work); std::vector<int16_t> pool(kDelayPoolSamples);
    PatchEngine eng; eng.begin(w.get(), 44117.647f, pool.data());
    ModuleId out = add(m, 0x10, 6, 3);
    if (type == 0x10) { /* output alone */ }
    else if (type == 0x11) { ModuleId o = add(m, 0x11, 0, 0); conn(m, o, 20, out, 10); }
    else
    {
        ModuleId o = withOsc ? add(m, 0x11, 0, 0) : kInvalidModuleId;
        ModuleId x = add(m, type, 0, 1);
        if (x == kInvalidModuleId) return -1;
        if (withOsc) { if (!conn(m, o, 20, x, 10)) { Edit d; d.kind = EditKind::kRemoveModule; d.moduleId = o; m.apply(d); } else if (extraIn) conn(m, o, 20, x, extraIn); }
        conn(m, x, outPort, out, 10);
    }
    eng.sync(m); eng.setTransport(120, true);
    float l[kBlockSamples], r[kBlockSamples];
    for (int i = 0; i < 200; ++i) eng.render(l, r, kBlockSamples);
    double best = 1e9;
    for (int rep = 0; rep < 7; ++rep)
    {
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 3000; ++i) eng.render(l, r, kBlockSamples);
        double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (dt < best) best = dt;
    }
    return best / 3000.0 * 1e6; // microseconds per block
}
int main()
{
    struct T { int type; const char* name; int outPort; int extra; double empress; } t[] = {
        { 0x11, "Oscillator", 20, 0, 10 }, { 0x12, "LFO", 20, 0, 0.3 }, { 0x13, "SV Filter", 20, 0, 3 },
        { 0x14, "VCA", 20, 0, 0.7 }, { 0x15, "ADSR", 20, 0, 0.07 }, { 0x16, "Noise", 20, 0, 0.4 },
        { 0x17, "Env Follower", 20, 0, 5 }, { 0x18, "Value", 20, 0, 0.15 }, { 0x19, "CV Invert", 20, 0, 0.02 },
        { 0x1A, "Clock Divider", 20, 0, 0.14 }, { 0x1B, "Sequencer", 20, 0, 2 }, { 0x1C, "Trigger", 20, 0, 0.10 },
        { 0x1D, "Sample and Hold", 20, 0, 0.1 }, { 0x1E, "Random", 20, 0, 0.1 },
        { 0x1F, "Tracker Clock", 20, 0, 0.1 }, { 0x20, "Audio In", 20, 0, 0.4 }, { 0x21, "Delay", 20, 0, 3 },
        { 0x22, "Mixer (2ch)", 20, 0, 3 }, { 0x23, "Panner", 20, 0, 1 }, { 0x24, "Slew", 20, 0, 0.2 },
        { 0x25, "Multiplier", 20, 11, 0.2 }, { 0x26, "Compressor", 20, 0, 3 },
        { 0x38, "Ring Mod", 20, 0, 14 }, { 0x39, "Tremolo", 20, 0, 2 }, { 0x3A, "Phaser", 20, 0, 15 },
        { 0x3B, "Chorus", 20, 0, 13 }, { 0x3C, "Flanger", 20, 0, 11 }, { 0x3D, "Reverb", 20, 0, 22 } };
    double base = timeIt(0x10, 20, false, 0);
    double oscCost = timeIt(0x11, 20, false, 0) - base;
    std::printf("output alone %.3f us/block; oscillator %.3f us/block (=100%% of the Osc reference)\n", base, oscCost);
    std::printf("%-16s %10s %12s %12s\n", "module", "us/block", "% of Osc", "Empress %/Osc");
    double ref = timeIt(0x11, 20, false, 0);
    (void)ref;
    for (auto& x : t)
    {
        double c;
        if (x.type == 0x11) c = oscCost;
        else
        {
            double a = timeIt(x.type, x.outPort, true, x.extra);
            // modules with no audio input run alone; those fed by an oscillator are compared with Osc -> Output
            PatchModel probe; ModuleId o = add(probe, 0x11, 0, 0), xx = add(probe, x.type, 0, 1);
            bool fed = conn(probe, o, 20, xx, 10);
            c = a - (fed ? timeIt(0x11, 20, false, 0) : base);
            if (c < 0) c = 0;
        }
        std::printf("%-16s %10.3f %11.1f%% %11.1f%%\n", x.name, c, 100.0 * c / oscCost, 100.0 * x.empress / 10.0);
    }
    return 0;
}
