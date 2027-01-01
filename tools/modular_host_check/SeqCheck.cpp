// Host check of the pattern timing core (core/modular/seq/PatternTiming). Not hardware validation.
#include "PatternTiming.h"
#include "PatternSettings.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

using namespace modular::seq;

static int gChecks = 0;
static int gFails = 0;
#define CHECK(c)                                                                  \
    do                                                                            \
    {                                                                             \
        ++gChecks;                                                                \
        if (!(c))                                                                 \
        {                                                                         \
            ++gFails;                                                             \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);                      \
        }                                                                         \
    } while (0)

static PatternConfig basic(uint16_t masterLen = 0, uint8_t masterScale = kScaleUnity)
{
    PatternConfig c;
    c.masterLength = masterLen;
    c.masterScale = masterScale;
    return c;
}

int main()
{
    std::unique_ptr<Bank> a(new Bank), b(new Bank), ref(new Bank);

    // ---- scales: master step ticks and the row durations they give
    {
        const uint32_t expect[kScaleCount] = { 192, 144, 96, 72, 64, 48, 32, 24, 16 };
        for (uint8_t s = 0; s < kScaleCount; ++s)
        {
            CHECK(masterStepTicks(s) == expect[s]);
            TrackConfig tc;
            tc.length = 8;
            tc.scale = s;
            TrackTable tb;
            buildTrackTable(tb, tc, nullptr);
            CHECK(tb.cycle == 8 * expect[s]);
            for (int r = 0; r < 8; ++r) CHECK(tb.duration(r) == expect[s]);
        }
        PatternConfig c = basic(16, 5);
        CHECK(masterPeriod(c) == 16 * 48);
        c.masterScale = 7; // 2x
        CHECK(masterPeriod(c) == 16 * 24);
        CHECK(masterPeriod(basic(0)) == 0); // infinite
        CHECK(masterPeriod(basic(1024, 0)) == 1024 * 192);
    }

    // ---- Speed FX: sticky, reset at loop start, 0 = default, applies to its own row
    {
        TrackConfig tc;
        tc.length = 8;
        int16_t fx[8];
        for (auto& v : fx) v = -1;
        fx[2] = 24; // rows 2.. are 32nd notes
        fx[5] = 0;  // back to the default from row 5
        TrackTable tb;
        buildTrackTable(tb, tc, fx);
        CHECK(tb.duration(0) == 48 && tb.duration(1) == 48);
        CHECK(tb.duration(2) == 24 && tb.duration(3) == 24 && tb.duration(4) == 24);
        CHECK(tb.duration(5) == 48 && tb.duration(7) == 48);
        CHECK(tb.cycle == 48 * 2 + 24 * 3 + 48 * 3);
        // a Speed FX on row 0 applies to row 0
        fx[0] = 16;
        buildTrackTable(tb, tc, fx);
        CHECK(tb.duration(0) == 16 && tb.duration(1) == 16 && tb.duration(2) == 24);
        // the other developer's tick stops (v x 1/24 beat) are multiples of 8 micro-steps
        fx[0] = 8 * 3;
        buildTrackTable(tb, tc, fx);
        CHECK(tb.duration(0) == 24);
        // scale multiplies the result: 3/4 scale, 48 micro-steps -> 64 ticks, 24 -> 32
        tc.scale = 4;
        buildTrackTable(tb, tc, nullptr);
        CHECK(tb.duration(0) == 64);
        fx[0] = 24;
        buildTrackTable(tb, tc, fx);
        CHECK(tb.duration(0) == 32);
        // very fast rows last at least one tick
        tc.scale = 8; // 3x
        tc.length = 6;
        int16_t tiny[6] = { 1, -1, -1, -1, -1, -1 };
        buildTrackTable(tb, tc, tiny);
        for (int r = 0; r < 6; ++r) CHECK(tb.duration(r) >= 1);
    }

    // ---- stepping equals the phase function, for every direction and scale, with Speed FX
    {
        int16_t fx[12];
        for (auto& v : fx) v = -1;
        fx[3] = 17;
        fx[7] = 90;
        for (uint8_t dir = 0; dir < 3; ++dir)
        {
            for (uint8_t sc = 0; sc < kScaleCount; ++sc)
            {
                for (uint16_t len : { 1, 2, 3, 5, 12 })
                {
                    TrackConfig tc;
                    tc.length = len;
                    tc.scale = sc;
                    tc.direction = static_cast<Direction>(dir);
                    TrackTable tb;
                    buildTrackTable(tb, tc, fx);
                    TrackPlayer step, phase;
                    step.startOfCycle(tb);
                    bool ok = true;
                    for (uint32_t t = 0; t < 2 * tb.cycle + 5; ++t)
                    {
                        phase.setPhase(tb, t % tb.cycle);
                        if (phase.row != step.row || phase.tickInRow != step.tickInRow || phase.dir != step.dir) ok = false;
                        step.advance(tb);
                    }
                    CHECK(ok);
                }
            }
        }
    }

    // ---- directions: the order rows are played in
    {
        PatternConfig c = basic(0);
        c.track[0].length = 4;
        c.track[1].length = 4;
        c.track[1].direction = Direction::kReverse;
        c.track[2].length = 4;
        c.track[2].direction = Direction::kPingPong;
        a->build(c, nullptr);
        Transport tr;
        tr.start(a.get());
        std::vector<int> f, r, p;
        for (int i = 0; i < 48 * 10; ++i)
        {
            const uint16_t m = tr.tick();
            if (m & 1) f.push_back(tr.player(0).row);
            if (m & 2) r.push_back(tr.player(1).row);
            if (m & 4) p.push_back(tr.player(2).row);
        }
        const int ef[] = { 0, 1, 2, 3, 0, 1, 2, 3, 0, 1 };
        const int er[] = { 3, 2, 1, 0, 3, 2, 1, 0, 3, 2 };
        const int ep[] = { 0, 1, 2, 3, 2, 1, 0, 1, 2, 3 }; // 0 1 2 3 2 1 | 0 1 2 3 2 1
        for (int i = 0; i < 10; ++i)
        {
            CHECK(f[i] == ef[i]);
            CHECK(r[i] == er[i]);
            CHECK(p[i] == ep[i]);
        }
        CHECK(a->table[2].cycle == 6 * 48); // 4 rows + the way back over 2 rows
    }

    // ---- polymeter: tracks of 3, 4 and 5 rows realign after their common multiple
    {
        PatternConfig c = basic(0);
        c.track[0].length = 3;
        c.track[1].length = 4;
        c.track[2].length = 5;
        a->build(c, nullptr);
        Transport tr;
        tr.start(a.get());
        int together = 0;
        for (int i = 0; i < 48 * 125; ++i)
        {
            const uint16_t m = tr.tick();
            if ((m & 7) == 7 && tr.player(0).row == 0 && tr.player(1).row == 0 && tr.player(2).row == 0) ++together; // all three at row 0 together
        }
        // tick 0 (fresh) and every 60 rows: 0, 60 (tick 2880), 120 (tick 5760)
        CHECK(together == 3);
        std::printf("seq: together %d, loops %u %u %u\n", together, tr.loopCount(0), tr.loopCount(1), tr.loopCount(2));
        CHECK(tr.loopCount(0) == 41 && tr.loopCount(1) == 31 && tr.loopCount(2) == 24); // phase 5999: floor(5999 / cycle)
    }

    // ---- master boundary: restarts everything; longer tracks are cut, shorter ones loop
    {
        PatternConfig c = basic(8, kScaleUnity); // 8 steps = 384 ticks
        c.track[0].length = 16;                  // cut at the boundary
        c.track[1].length = 3;
        a->build(c, nullptr);
        Transport tr;
        tr.start(a.get());
        std::vector<int> t0, t1;
        int boundaries = 0;
        for (int i = 0; i < 384 * 2 + 1; ++i)
        {
            const uint16_t m = tr.tick();
            if (tr.boundary()) ++boundaries;
            if (m & 1) t0.push_back(tr.player(0).row);
            if (m & 2) t1.push_back(tr.player(1).row);
        }
        CHECK(boundaries == 3); // the start, 384 and 768
        CHECK(t0.size() == 8 * 2 + 1 && t0[8] == 0);
        const int e1[] = { 0, 1, 2, 0, 1, 2, 0, 1, 0, 1, 2, 0, 1, 2, 0, 1, 0 }; // restarts at row 0 on each boundary
        CHECK(t1.size() == 17);
        for (size_t i = 0; i < t1.size() && i < 17; ++i) CHECK(t1[i] == e1[i]);
        // master scale changes the period: 1/2 scale doubles it, 2x halves it
        CHECK(masterPeriod(basic(8, 2)) == 2 * 384 && masterPeriod(basic(8, 7)) == 192);
        // infinite: no boundary ever
        PatternConfig inf = basic(0);
        a->build(inf, nullptr);
        tr.start(a.get());
        int bi = 0;
        for (int i = 0; i < 20000; ++i)
        {
            tr.tick();
            bi += tr.boundary() ? 1 : 0;
        }
        CHECK(bi == 1); // only the start
    }

    // ---- queued change waits for the boundary and starts every track at row 0
    {
        PatternConfig c1 = basic(4);
        c1.track[0].length = 16;
        PatternConfig c2 = basic(2);
        c2.track[0].length = 16;
        c2.track[0].scale = 7; // 2x
        a->build(c1, nullptr);
        b->build(c2, nullptr);
        Transport tr;
        tr.start(a.get());
        for (int i = 0; i < 100; ++i) tr.tick();
        tr.queue(b.get());
        CHECK(tr.active() == a.get());
        bool changed = false;
        int at = -1;
        for (int i = 100; i < 400; ++i)
        {
            const uint16_t m = tr.tick();
            if (tr.boundary() && tr.active() == b.get() && !changed)
            {
                changed = true;
                at = i;
                CHECK((m & 1) && tr.player(0).row == 0 && tr.masterPhase() == 0);
            }
        }
        CHECK(changed && at == 4 * 48); // the period of the first pattern (the first call of tick() is phase 0)
        // the new pattern then has its own period (2 steps x 48 = 96 ticks)
        int nextBoundary = -1;
        Transport t2;
        t2.start(a.get());
        t2.queue(b.get());
        int n = 0;
        int seen = 0;
        while (seen < 3 && n < 2000)
        {
            t2.tick();
            ++n;
            if (t2.boundary())
            {
                ++seen;
                if (seen == 3) nextBoundary = n;
            }
        }
        // boundary 1 = start (tick 1), 2 = end of the first period (tick 193), 3 = 96 ticks later (tick 289)
        CHECK(nextBoundary == 289);
    }

    // ---- instant switch keeps the master position: same as if the new pattern had played from its start
    {
        int16_t fxs[16];
        for (auto& v : fxs) v = -1;
        fxs[1] = 32;
        fxs[6] = 0;
        PatternConfig c1 = basic(64);
        c1.track[0].length = 7;
        PatternConfig c2 = basic(24, 6); // 24 steps at 3/2 = 768 ticks
        c2.track[0].length = 9;
        c2.track[0].scale = 3;
        c2.track[0].direction = Direction::kPingPong;
        c2.track[1].length = 5;
        c2.track[1].direction = Direction::kReverse;
        c2.track[2].length = 11;
        c2.track[2].scale = 4;
        const int16_t* const sp[kMaxTracks] = { fxs, fxs, nullptr };
        a->build(c1, nullptr);
        b->build(c2, sp);
        ref->build(c2, sp);
        for (uint32_t at : { 1u, 47u, 48u, 500u, 1000u, 3071u })
        {
            Transport tr, rt;
            tr.start(a.get());
            for (uint32_t i = 0; i < at; ++i) tr.tick();
            const uint32_t pos = tr.masterPhase();
            tr.switchInstant(b.get());
            // the reference plays the new pattern from its start to the same master position
            rt.start(ref.get());
            for (uint32_t i = 0; i <= pos % masterPeriod(c2); ++i) rt.tick();
            CHECK(tr.masterPhase() == rt.masterPhase());
            bool same = true;
            for (int i = 0; i < 3000; ++i)
            {
                const uint16_t ma = tr.tick(), mb = rt.tick();
                if (ma != mb || tr.masterPhase() != rt.masterPhase()) same = false;
                for (int t = 0; t < 3; ++t)
                    if (tr.player(t).row != rt.player(t).row || tr.player(t).tickInRow != rt.player(t).tickInRow) same = false;
            }
            CHECK(same);
        }
        // the switch itself starts no row
        Transport tr;
        tr.start(a.get());
        for (int i = 0; i < 100; ++i) tr.tick();
        tr.switchInstant(b.get());
        CHECK(tr.masterPhase() == 99 % masterPeriod(c2));
    }

    // ---- cost: ticks per second on the host for 8 and 16 tracks (a host figure, not the Cortex-M7)
    {
        PatternConfig c = basic(0);
        c.tracks = kMaxTracks;
        for (uint8_t t = 0; t < kMaxTracks; ++t)
        {
            c.track[t].length = 16 + t;
            c.track[t].scale = static_cast<uint8_t>(t % kScaleCount);
        }
        a->build(c, nullptr);
        Transport tr;
        tr.start(a.get());
        volatile uint32_t sink = 0;
        const int n = 5000000;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) sink = sink + tr.tick();
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
        std::printf("seq: %.1f ns per tick for 16 tracks on the host (unoptimised ASan build, indicative only)\n", ns);
        std::printf("seq: one Bank is %zu bytes (16 tracks), %zu for 8\n", sizeof(Bank), sizeof(PatternConfig) + 8 * sizeof(TrackTable));
    }


    {
        // Pattern settings packed into the 12 unused pattern header bytes.
        uint8_t zero[kSettingsBytes] = {};
        PatternSettings d;
        unpackSettings(zero, d);
        CHECK(d.bpm == 0 && d.masterLength == 0 && d.masterScale == kScaleUnity);
        CHECK(d.trackScale[0] == kScaleUnity && d.trackDirection[7] == Direction::kForward);
        uint8_t garbage[kSettingsBytes] = { 0xFF, 0x12, 0x55, 0xAA, 0x03, 0xC0, 0x7F, 0x80, 1, 2, 3, 4 };
        garbage[0] = 0xA0; // marker nibble is not 0xB
        unpackSettings(garbage, d);
        CHECK(d.bpm == 0 && d.masterLength == 0); // stale bytes read as defaults
        PatternSettings s;
        s.bpm = 173; s.masterLength = 1024; s.masterScale = 0;
        for (int t = 0; t < kSettingsTracks; ++t)
        {
            s.trackScale[t] = static_cast<uint8_t>((t * 2 + 1) % kScaleCount);
            s.trackDirection[t] = static_cast<Direction>(t % 3);
        }
        uint8_t packed[kSettingsBytes];
        packSettings(s, packed);
        PatternSettings r;
        unpackSettings(packed, r);
        bool same = r.bpm == 173 && r.masterLength == 1024 && r.masterScale == 0;
        for (int t = 0; t < kSettingsTracks; ++t)
            same = same && r.trackScale[t] == s.trackScale[t] && r.trackDirection[t] == s.trackDirection[t];
        CHECK(same);
        // every extreme round-trips
        for (uint16_t bpm : { 0, 10, 400 })
            for (uint16_t ml : { 0, 1, 1024 })
            {
                s.bpm = bpm; s.masterLength = ml;
                packSettings(s, packed);
                unpackSettings(packed, r);
                CHECK(r.bpm == bpm && r.masterLength == ml);
            }
        s.bpm = 5; s.masterLength = 5000; s.masterScale = 99;
        packSettings(s, packed);
        unpackSettings(packed, r);
        CHECK(r.bpm == 10 && r.masterLength == 1024 && r.masterScale == kScaleUnity); // clamped
        // packing defaults leaves only the marker bits set
        PatternSettings def;
        packSettings(def, packed);
        unpackSettings(packed, r);
        CHECK(r.bpm == 0 && r.masterScale == kScaleUnity && r.trackScale[3] == kScaleUnity);
    }

    std::printf("seq check: %d checks, %d failures\n", gChecks, gFails);
    return gFails == 0 ? 0 : 1;
}
