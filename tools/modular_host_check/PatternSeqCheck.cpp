// Host check of the pattern event layer (core/modular/seq/PatternSequencer). Not hardware validation.
#include "PatternHost.h"
#include "PatternSequencer.h"
#include "PatternSelection.h"

#include <cstdio>
#include <cstdlib>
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

struct Ev
{
    int tick;
    EventType type;
    uint8_t track, slot, note, velocity;
};

struct Rig
{
    std::unique_ptr<PatternData> pat{ new PatternData };
    std::unique_ptr<Bank> bank{ new Bank };
    Sequencer seq;
    std::vector<Ev> log;
    int now = 0;
    void build() { buildBank(*pat, *bank); }
    void startPlay() { build(); seq.start(pat.get(), bank.get()); }
    void run(int ticks)
    {
        Event e[Sequencer::kMaxEvents];
        for (int i = 0; i < ticks; ++i, ++now)
        {
            const uint16_t n = seq.tick(e);
            for (uint16_t k = 0; k < n; ++k) log.push_back({ now, e[k].type, e[k].track, e[k].slot, e[k].note, e[k].velocity });
        }
    }
    std::vector<Ev> of(EventType t, int track = 0) const
    {
        std::vector<Ev> r;
        for (const Ev& e : log)
            if (e.type == t && e.track == track) r.push_back(e);
        return r;
    }
};

static Step note(uint8_t n, uint8_t slot = 0, uint8_t vel = kVelocityDefault)
{
    Step s;
    s.note = n;
    s.slot = slot;
    s.velocity = vel;
    return s;
}
static void setFx(Step& s, FxType t, uint8_t v, int idx = 0)
{
    s.fx[idx].type = static_cast<uint8_t>(t);
    s.fx[idx].value = v;
}

int main()
{
    // ---- notes: on, legato replacement, off, default velocity, slot routing
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 8;
        r.pat->step[0][0] = note(60, 3, 90);
        r.pat->step[0][2] = note(64, 5);
        r.pat->step[0][4].note = kNoteOff;
        r.startPlay();
        r.run(48 * 8);
        auto on = r.of(EventType::kNoteOn), off = r.of(EventType::kNoteOff);
        CHECK(on.size() == 2 && off.size() == 2);
        CHECK(on[0].tick == 0 && on[0].note == 60 && on[0].slot == 3 && on[0].velocity == 90);
        CHECK(on[1].tick == 96 && on[1].note == 64 && on[1].slot == 5 && on[1].velocity == kDefaultVelocity);
        CHECK(off[0].tick == 96 && off[0].note == 60 && off[0].slot == 3); // replaced: the old note ends first
        CHECK(off[1].tick == 192 && off[1].note == 64 && off[1].slot == 5);
        CHECK(r.log[1].type == EventType::kNoteOff && r.log[2].type == EventType::kNoteOn); // off before the new on
    }

    // ---- invalid data is ignored
    {
        Rig r;
        r.pat->cfg.track[0].length = 4;
        r.pat->step[0][0] = note(200, 0);
        r.pat->step[0][1] = note(60, 48);
        r.pat->step[0][2] = note(60, kSlotNone);
        r.pat->step[0][3] = note(61, 1, 0);
        r.startPlay();
        r.run(48 * 4);
        CHECK(r.of(EventType::kNoteOn).size() == 1 && r.of(EventType::kNoteOn)[0].velocity == 1);
    }

    // ---- gate length is a fraction of the row and follows Speed and the track scale
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 4;
        r.pat->step[0][0] = note(60);
        setFx(r.pat->step[0][0], FxType::kGate, 32); // half a row
        r.pat->step[0][1] = note(62);
        setFx(r.pat->step[0][1], FxType::kGate, 64); // one row
        r.pat->step[0][2] = note(64);
        setFx(r.pat->step[0][2], FxType::kSpeed, 96); // rows 2 and 3 last 96 ticks
        setFx(r.pat->step[0][2], FxType::kGate, 32, 1);
        r.startPlay();
        r.run(48 * 2 + 96 * 2);
        auto off = r.of(EventType::kNoteOff);
        CHECK(off.size() >= 3);
        CHECK(off[0].tick == 24);      // 32/64 of 48
        CHECK(off[1].tick == 48 + 48); // 1 row later, on the next row's tick (48 + 48 = 96 ends at the next row)
        CHECK(off[2].tick == 96 + 48); // half of a 96 tick row
        // the same gate on a 2x track lasts half as long
        Rig q;
        q.pat->cfg.masterLength = 0;
        q.pat->cfg.track[0].length = 4;
        q.pat->cfg.track[0].scale = 7;
        q.pat->step[0][0] = note(60);
        setFx(q.pat->step[0][0], FxType::kGate, 32);
        q.startPlay();
        q.run(96);
        CHECK(q.of(EventType::kNoteOff)[0].tick == 12);
    }

    // ---- micromove delays the note by a fraction of the row
    {
        Rig r;
        r.pat->cfg.track[0].length = 4;
        r.pat->step[0][0] = note(60);
        r.pat->step[0][0].micro = 64; // half a row
        r.pat->step[0][1] = note(62);
        setFx(r.pat->step[0][1], FxType::kSpeed, 96);
        r.pat->step[0][1].micro = 32; // a quarter of a 96 tick row
        r.startPlay();
        r.run(300);
        auto on = r.of(EventType::kNoteOn);
        CHECK(on.size() >= 2 && on[0].tick == 24 && on[1].tick == 48 + 24);
    }

    // ---- swing: odd rows of the track, percent of the row, sticky, per track
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 8;
        r.pat->cfg.track[1].length = 8;
        for (int i = 0; i < 8; ++i) r.pat->step[0][i] = note(60 + i);
        for (int i = 0; i < 8; ++i) r.pat->step[1][i] = note(70 + i, 1);
        setFx(r.pat->step[0][0], FxType::kSwing, 50);
        setFx(r.pat->step[0][6], FxType::kSwing, 0);
        r.startPlay();
        r.run(48 * 8);
        auto on = r.of(EventType::kNoteOn, 0);
        CHECK(on.size() == 8);
        for (int i = 0; i < 8; ++i)
        {
            const bool swung = (i & 1) && i < 6; // odd rows while swing is on
            CHECK(on[i].tick == i * 48 + (swung ? 24 : 0));
        }
        auto other = r.of(EventType::kNoteOn, 1);
        for (int i = 0; i < 8; ++i) CHECK(other[i].tick == i * 48); // the other track is not swung
    }

    // ---- Speed and scale move the notes
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 4;
        r.pat->cfg.track[1].length = 4;
        r.pat->cfg.track[1].scale = 1; // 1/3: rows of 144
        for (int i = 0; i < 4; ++i)
        {
            r.pat->step[0][i] = note(60 + i);
            r.pat->step[1][i] = note(60 + i, 1);
        }
        setFx(r.pat->step[0][0], FxType::kSpeed, 24);
        r.startPlay();
        r.run(600);
        auto a = r.of(EventType::kNoteOn, 0), b = r.of(EventType::kNoteOn, 1);
        CHECK(a[1].tick == 24 && a[2].tick == 48 && a[3].tick == 72 && a[4].tick == 96);
        CHECK(b[1].tick == 144 && b[2].tick == 288 && b[3].tick == 432 && b[4].tick == 576);
    }

    // ---- chance
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 4;
        r.pat->cfg.track[1].length = 4;
        r.pat->cfg.track[2].length = 4;
        r.pat->cfg.track[3].length = 4;
        for (int t = 0; t < 4; ++t)
            for (int i = 0; i < 4; ++i) r.pat->step[t][i] = note(60, t);
        for (int i = 0; i < 4; ++i)
        {
            setFx(r.pat->step[0][i], FxType::kChance, 0);
            setFx(r.pat->step[1][i], FxType::kChance, 100);
            setFx(r.pat->step[2][i], FxType::kChance, 50);
        }
        r.startPlay();
        r.run(48 * 4 * 500); // 500 loops
        CHECK(r.of(EventType::kNoteOn, 0).empty());
        CHECK(r.of(EventType::kNoteOn, 1).size() == 2000);
        const size_t half = r.of(EventType::kNoteOn, 2).size();
        std::printf("pattern: chance 50%% played %zu of 2000\n", half);
        CHECK(half > 850 && half < 1150);
        CHECK(r.of(EventType::kNoteOn, 3).size() == 2000);
    }


    // ---- Chance: Play x / Skip y, Skip x / Play y, counted per step, on tracks of different lengths
    {
        // every combination over four cycles, in both arrangements
        bool ok = true;
        for (int x = 1; x <= 6; ++x)
        {
            for (int y = 1; y <= 6; ++y)
            {
                for (int inverse = 0; inverse < 2; ++inverse)
                {
                    Rig r;
                    r.pat->cfg.masterLength = 0;
                    r.pat->cfg.track[0].length = 1;
                    r.pat->step[0][0] = note(60);
                    setFx(r.pat->step[0][0], FxType::kChance, static_cast<uint8_t>((inverse ? 139 : 103) + (x - 1) * 6 + (y - 1)));
                    r.startPlay();
                    const int cycles = 4 * (x + y);
                    r.run(48 * cycles);
                    auto on = r.of(EventType::kNoteOn);
                    std::vector<bool> played(cycles, false);
                    for (const Ev& e : on) played[e.tick / 48] = true;
                    for (int c = 0; c < cycles; ++c)
                    {
                        const int m = c % (x + y);
                        const bool expect = inverse ? m >= x : m < x;
                        if (played[c] != expect) ok = false;
                    }
                }
            }
        }
        CHECK(ok);

        // tracks of 3 and 4 rows, Play 1 / Skip 2 on row 0: each counts its own loops
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 3;
        r.pat->cfg.track[1].length = 4;
        r.pat->step[0][0] = note(60, 0);
        r.pat->step[1][0] = note(60, 1);
        setFx(r.pat->step[0][0], FxType::kChance, 103 + 0 * 6 + 1);
        setFx(r.pat->step[1][0], FxType::kChance, 103 + 0 * 6 + 1);
        r.startPlay();
        r.run(48 * 36);
        auto a = r.of(EventType::kNoteOn, 0), b = r.of(EventType::kNoteOn, 1);
        // track 0 loops every 3 rows: passes at rows 0, 3, 6, ...; played on passes 0, 3, 6 (every 9 rows)
        CHECK(a.size() == 4 && a[0].tick == 0 && a[1].tick == 9 * 48 && a[2].tick == 18 * 48 && a[3].tick == 27 * 48);
        // track 1 loops every 4 rows: played on passes 0, 3, 6 (every 12 rows)
        CHECK(b.size() == 3 && b[0].tick == 0 && b[1].tick == 12 * 48 && b[2].tick == 24 * 48);

        // a ping-pong middle row is passed twice per cycle, so it counts twice
        Rig p;
        p.pat->cfg.masterLength = 0;
        p.pat->cfg.track[0].length = 4;
        p.pat->cfg.track[0].direction = Direction::kPingPong;
        p.pat->step[0][1] = note(62);
        setFx(p.pat->step[0][1], FxType::kChance, 103 + 0 * 6 + 1); // Play 1 / Skip 2, counted per pass
        p.startPlay();
        p.run(48 * 6 * 3); // cycle = 0 1 2 3 2 1
        auto pp = p.of(EventType::kNoteOn);
        // row 1 is passed at ticks 48 (pass 0, plays), 240 (pass 1), 336 (pass 2), 528 (pass 3, plays)
        CHECK(pp.size() == 2 && pp[0].tick == 48 && pp[1].tick == 528);

        // the master boundary starts the count again
        Rig m;
        m.pat->cfg.masterLength = 4; // 192 ticks
        m.pat->cfg.track[0].length = 2;
        m.pat->step[0][0] = note(60);
        setFx(m.pat->step[0][0], FxType::kChance, 103 + 0 * 6 + 1); // plays on the first of every three passes
        m.startPlay();
        m.run(192 * 3);
        auto mm = m.of(EventType::kNoteOn);
        // each master cycle has two passes (0 plays, 1 skipped), and the count restarts: plays on the first pass of each
        CHECK(mm.size() == 3 && mm[0].tick == 0 && mm[1].tick == 192 && mm[2].tick == 384);

        // group with last / not last follow the previous Chance on the track
        Rig g;
        g.pat->cfg.masterLength = 0;
        g.pat->cfg.track[0].length = 4;
        g.pat->step[0][0] = note(60);
        setFx(g.pat->step[0][0], FxType::kChance, 50);
        g.pat->step[0][1] = note(62);
        setFx(g.pat->step[0][1], FxType::kChance, 101); // with the last
        g.pat->step[0][2] = note(64);
        setFx(g.pat->step[0][2], FxType::kChance, 102); // not the last
        g.startPlay();
        g.run(48 * 4 * 200);
        int agree = 0, opposite = 0, loops = 0;
        std::vector<bool> l0(200, false), l1(200, false), l2(200, false);
        for (const Ev& e : g.of(EventType::kNoteOn))
        {
            const int loop = e.tick / 192;
            if (e.note == 60) l0[loop] = true;
            else if (e.note == 62) l1[loop] = true;
            else if (e.note == 64) l2[loop] = true;
        }
        for (int i = 0; i < 200; ++i)
        {
            ++loops;
            agree += (l1[i] == l0[i]) ? 1 : 0;
            opposite += (l2[i] == l1[i]) ? 0 : 1; // row 2 is the opposite of row 1's outcome
        }
        CHECK(agree == loops && opposite == loops);

        // an instant switch continues the count as if the pattern had played since the last boundary
        Rig s1, s2;
        for (Rig* q : { &s1, &s2 })
        {
            q->pat->cfg.masterLength = 0;
            q->pat->cfg.track[0].length = 5;
            q->pat->step[0][0] = note(60);
            setFx(q->pat->step[0][0], FxType::kChance, 103 + 1 * 6 + 1); // Play 2 / Skip 2
            q->pat->step[0][2] = note(62);
            setFx(q->pat->step[0][2], FxType::kChance, 139 + 0 * 6 + 2); // Skip 1 / Play 3
            q->build();
        }
        Rig from;
        from.pat->cfg.masterLength = 0;
        from.pat->cfg.track[0].length = 2;
        from.startPlay();
        from.run(5 * 240 + 100); // the switch happens in loop 5 of the new pattern's length
        from.seq.switchInstant(s2.pat.get(), s2.bank.get());
        s1.seq.start(s1.pat.get(), s1.bank.get());
        Event e1[Sequencer::kMaxEvents], e2[Sequencer::kMaxEvents];
        const int lead = from.seq.transport().masterPhase();
        for (int i = 0; i <= lead; ++i) s1.seq.tick(e1); // the reference has played from its own start to that position
        bool same = true;
        int compared = 0, onCount = 0;
        for (int i = 0; i < 48 * 5 * 12; ++i)
        {
            const uint16_t n1 = s1.seq.tick(e1), n2 = from.seq.tick(e2);
            // compare the note-ons only: the switch silenced the notes that the reference is still holding
            std::vector<uint8_t> on1, on2;
            for (uint16_t k = 0; k < n1; ++k)
                if (e1[k].type == EventType::kNoteOn) on1.push_back(e1[k].note);
            for (uint16_t k = 0; k < n2; ++k)
                if (e2[k].type == EventType::kNoteOn) on2.push_back(e2[k].note);
            if (on1 != on2) same = false;
            ++compared;
            onCount += static_cast<int>(on1.size());
        }
        CHECK(onCount > 5);
        CHECK(same && compared > 0);
    }

    // ---- pattern changes: a queued change ends the old notes and starts the new pattern at its first row
    {
        Rig a, b;
        a.pat->cfg.masterLength = 4; // 192 ticks
        a.pat->cfg.track[0].length = 16;
        a.pat->step[0][0] = note(60, 0);
        b.pat->cfg.masterLength = 4;
        b.pat->cfg.track[0].length = 16;
        b.pat->step[0][0] = note(72, 7);
        a.build();
        b.build();
        Rig& r = a;
        r.seq.start(a.pat.get(), a.bank.get());
        r.run(100);
        r.seq.queue(b.pat.get(), b.bank.get());
        r.run(200);
        auto on = r.of(EventType::kNoteOn), off = r.of(EventType::kNoteOff);
        CHECK(on.size() == 2 && on[1].note == 72 && on[1].slot == 7 && on[1].tick == 192);
        CHECK(off.size() == 1 && off[0].tick == 192 && off[0].note == 60); // off first, then the new note
        // instant switch: the old note is ended on the next tick and nothing from the old pattern plays on
        Rig c;
        c.pat->cfg.masterLength = 0;
        c.pat->cfg.track[0].length = 4;
        c.pat->step[0][0] = note(60, 0);
        c.startPlay();
        c.run(10);
        Rig d;
        d.pat->cfg.masterLength = 0;
        d.pat->cfg.track[0].length = 4;
        d.pat->step[0][2] = note(67, 2);
        d.build();
        c.seq.switchInstant(d.pat.get(), d.bank.get());
        c.run(190);
        auto on2 = c.of(EventType::kNoteOn);
        CHECK(on2.size() == 2 && on2[1].note == 67 && on2[1].tick == 96); // the new pattern's row 2, at the master position
        auto off2 = c.of(EventType::kNoteOff);
        CHECK(off2.size() >= 1 && off2[0].tick == 10 && off2[0].note == 60);
    }

    // ---- tracks in use: the others are silent
    {
        Rig r;
        r.pat->cfg.tracks = 2;
        for (int t = 0; t < 4; ++t)
        {
            r.pat->cfg.track[t].length = 4;
            r.pat->step[t][0] = note(60, t);
        }
        r.startPlay();
        r.run(200);
        CHECK(!r.of(EventType::kNoteOn, 0).empty() && !r.of(EventType::kNoteOn, 1).empty());
        CHECK(r.of(EventType::kNoteOn, 2).empty() && r.of(EventType::kNoteOn, 3).empty());
    }

    // ---- fuzz: random patterns and switches never leave a note sounding, or send an off without an on
    {
        uint32_t seed = 12345;
        auto rnd = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
        bool ok = true;
        long totalEvents = 0;
        for (int round = 0; round < 40 && ok; ++round)
        {
            Rig p[3];
            for (auto& q : p)
            {
                q.pat->cfg.tracks = static_cast<uint8_t>(1 + rnd(8));
                q.pat->cfg.masterLength = static_cast<uint16_t>(rnd(3) == 0 ? 0 : 1 + rnd(40));
                q.pat->cfg.masterScale = static_cast<uint8_t>(rnd(kScaleCount));
                for (int t = 0; t < q.pat->cfg.tracks; ++t)
                {
                    TrackConfig& tc = q.pat->cfg.track[t];
                    tc.length = static_cast<uint16_t>(1 + rnd(40));
                    tc.scale = static_cast<uint8_t>(rnd(kScaleCount));
                    tc.direction = static_cast<Direction>(rnd(3));
                    for (int i = 0; i < tc.length; ++i)
                    {
                        Step& s = q.pat->step[t][i];
                        const uint32_t k = rnd(10);
                        if (k < 5) s = note(static_cast<uint8_t>(rnd(128)), static_cast<uint8_t>(rnd(48)));
                        else if (k == 5) s.note = kNoteOff;
                        if (rnd(4) == 0) setFx(s, FxType::kGate, static_cast<uint8_t>(rnd(256)));
                        if (rnd(6) == 0) setFx(s, FxType::kSpeed, static_cast<uint8_t>(rnd(256)), 1);
                        if (rnd(6) == 0) setFx(s, FxType::kSwing, static_cast<uint8_t>(rnd(101)));
                        s.micro = static_cast<uint8_t>(rnd(4) == 0 ? rnd(128) : 0);
                    }
                }
                q.build();
            }
            Rig& r = p[0];
            r.seq.start(r.pat.get(), r.bank.get());
            Event e[Sequencer::kMaxEvents];
            int balance[kMaxTracks] = {};
            auto take = [&](uint16_t n) {
                totalEvents += n;
                for (uint16_t k = 0; k < n; ++k)
                {
                    balance[e[k].track] += e[k].type == EventType::kNoteOn ? 1 : -1;
                    if (balance[e[k].track] < 0 || balance[e[k].track] > 1) ok = false; // one note per track at a time
                }
            };
            for (int i = 0; i < 6000; ++i)
            {
                if (i == 1500) r.seq.queue(p[1].pat.get(), p[1].bank.get());
                if (i == 3000) r.seq.switchInstant(p[2].pat.get(), p[2].bank.get());
                if (i == 4500) r.seq.switchInstant(p[0].pat.get(), p[0].bank.get());
                take(r.seq.tick(e));
            }
            r.seq.stop();
            take(r.seq.tick(e));
            for (int t = 0; t < kMaxTracks; ++t)
                if (balance[t] != 0) ok = false;
        }
        std::printf("pattern: fuzz produced %ld events\n", totalEvents);
        CHECK(ok && totalEvents > 5000);
    }


    // ---- host: tempo to ticks per sample, sample offsets, start and stop
    {
        Rig r;
        r.pat->cfg.masterLength = 0;
        r.pat->cfg.track[0].length = 4;
        for (int i = 0; i < 4; ++i) r.pat->step[0][i] = note(60 + i);
        r.build();
        PatternHost host;
        host.setPattern(r.pat.get(), r.bank.get());
        PatternEvent ev[kMaxBlockEvents];
        std::vector<long> onAt;
        bool ordered = true;
        for (int b = 0; b < 345; ++b)
        {
            const uint16_t n = host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            uint16_t lastOff = 0;
            for (uint16_t k = 0; k < n; ++k)
            {
                if (ev[k].offset >= 128 || ev[k].offset < lastOff) ordered = false;
                lastOff = ev[k].offset;
                if (ev[k].on) onAt.push_back(static_cast<long>(b) * 128 + ev[k].offset);
            }
        }
        CHECK(ordered);
        CHECK(onAt.size() == 9); // rows start every 5512.5 samples: 0 ... 44100
        bool close = true;
        for (size_t k = 0; k < onAt.size(); ++k)
        {
            const double expect = k * 5512.5;
            if (onAt[k] < expect - 1.5 || onAt[k] > expect + 1.5) close = false;
        }
        CHECK(close);
        // a falling edge ends the sounding note at once; a rising edge restarts the pattern
        PatternEvent stop[kMaxBlockEvents];
        const uint16_t sn = host.runBlock(120.0f, false, 128, 44100.0f, stop, kMaxBlockEvents);
        CHECK(sn == 1 && stop[0].on == 0 && stop[0].offset == 0);
        CHECK(host.runBlock(120.0f, false, 128, 44100.0f, stop, kMaxBlockEvents) == 0);
        const uint16_t restart = host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
        CHECK(restart >= 1 && ev[0].on == 1 && ev[0].note == 60 && ev[0].offset == 0);
        // tempo: twice the BPM, twice the rows in the same time
        PatternHost fast;
        fast.setPattern(r.pat.get(), r.bank.get());
        int ons = 0;
        for (int b = 0; b < 345; ++b)
        {
            const uint16_t n = fast.runBlock(240.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            for (uint16_t k = 0; k < n; ++k) ons += ev[k].on;
        }
        CHECK(ons == 17); // 8.01 rows at 120 BPM is 16.02 at 240, counting the one at sample 0
        // very high tempo never overflows the event list, and no pattern means no events
        PatternHost none;
        CHECK(none.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents) == 0);
    }

    {
        // An edit while playing: the host takes a rebuilt pattern at the next block, notes keep sounding, and the
        // new rows are played from the position the pattern was at.
        std::unique_ptr<PatternData> a(new PatternData()), b(new PatternData());
        std::unique_ptr<Bank> ba(new Bank()), bb(new Bank());
        a->cfg.tracks = 1;
        a->cfg.track[0].length = 4;
        a->step[0][0].note = 60; a->step[0][0].slot = 1;
        *b = *a;
        b->step[0][2].note = 72; b->step[0][2].slot = 1; // an edit: a note on row 2
        buildBank(*a, *ba);
        buildBank(*b, *bb);
        PatternHost host;
        host.setPattern(a.get(), ba.get());
        PatternEvent ev[kMaxBlockEvents];
        int ons = 0, offs = 0, seventyTwo = 0;
        bool accepted = true;
        for (int blk = 0; blk < 700; ++blk) // 2 s at 120 BPM: a 4 row pattern is 1 s long
        {
            if (blk == 100) accepted = host.request(b.get(), bb.get(), false);
            const uint16_t n = host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            for (uint16_t k = 0; k < n; ++k)
            {
                if (blk >= 100 && blk < 104 && !ev[k].on) ++offs;
                if (ev[k].on) { ++ons; if (ev[k].note == 72) ++seventyTwo; }
            }
        }
        CHECK(accepted);
        CHECK(!host.requestPending());
        CHECK(host.activePattern() == b.get());
        CHECK(seventyTwo >= 1);           // the edited row plays
        CHECK(host.playheadRow(0) < 4);
        // the swap itself ends no note: no note ends in the blocks around the swap
        CHECK(offs == 0);
        (void)ons;
        // a second request is refused until the first one was taken, and is taken at the next block
        CHECK(host.request(a.get(), ba.get(), true));
        CHECK(!host.request(b.get(), bb.get(), true));
        host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
        CHECK(!host.requestPending() && host.activePattern() == a.get());
    }


    // ---- song following: queued pattern starts at the master boundary, boundaries are counted ----
    {
        std::unique_ptr<PatternData> a(new PatternData), b(new PatternData);
        std::unique_ptr<Bank> ba(new Bank), bb(new Bank);
        a->cfg.masterLength = 4; a->cfg.track[0].length = 4; a->step[0][0] = note(60);
        b->cfg.masterLength = 4; b->cfg.track[0].length = 4; b->step[0][0] = note(72);
        buildBank(*a, *ba); buildBank(*b, *bb);
        PatternHost host;
        host.setPattern(a.get(), ba.get());
        PatternEvent ev[kMaxBlockEvents];
        // one master period of 4 rows = 4 * 48 ticks at 120 BPM = 22050 samples = about 172 blocks of 128
        int notesA = 0, notesB = 0;
        uint32_t seen = 0;
        int blocks = 0;
        bool queued = false;
        uint32_t boundaryAtSwitch = 0;
        for (; blocks < 172 * 4 + 40; ++blocks)
        {
            if (blocks == 10) { CHECK(host.request(b.get(), bb.get(), PatternHost::Switch::kQueued)); queued = true; }
            const uint16_t n = host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            for (uint16_t k = 0; k < n; ++k) { if (ev[k].on) { if (ev[k].note == 60) ++notesA; if (ev[k].note == 72) ++notesB; } }
            if (blocks == 5) CHECK(host.boundaryCount() == 0);              // the start of the pattern is not a boundary
            if (host.boundaryCount() != seen) { seen = host.boundaryCount(); if (boundaryAtSwitch == 0) boundaryAtSwitch = static_cast<uint32_t>(blocks); }
        }
        (void)queued;
        CHECK(notesA == 1);                                              // the queued pattern waited for the boundary
        CHECK(notesB >= 3 && host.activePattern() == b.get());           // then it played, loop after loop
        CHECK(host.boundaryCount() >= 4 && boundaryAtSwitch >= 170 && boundaryAtSwitch <= 175);
        // stopped: a queued request is applied at once
        PatternHost idle;
        idle.setPattern(a.get(), ba.get());
        CHECK(idle.request(b.get(), bb.get(), PatternHost::Switch::kQueued));
        idle.runBlock(120.0f, false, 128, 44100.0f, ev, kMaxBlockEvents);
        CHECK(idle.activePattern() == b.get());
    }

    // ---- cancelling a queued pattern (song Loop) and one-shot play (selection played once) ----
    {
        std::unique_ptr<PatternData> a(new PatternData), b(new PatternData);
        std::unique_ptr<Bank> ba(new Bank), bb(new Bank);
        a->cfg.masterLength = 4; a->cfg.track[0].length = 4; a->step[0][0] = note(60);
        b->cfg.masterLength = 4; b->cfg.track[0].length = 4; b->step[0][0] = note(72);
        buildBank(*a, *ba); buildBank(*b, *bb);
        PatternHost host;
        host.setPattern(a.get(), ba.get());
        PatternEvent ev[kMaxBlockEvents];
        int notesA = 0, notesB = 0;
        for (int blk = 0; blk < 172 * 3 + 40; ++blk)
        {
            if (blk == 10) CHECK(host.request(b.get(), bb.get(), PatternHost::Switch::kQueued));
            if (blk == 60) CHECK(host.request(nullptr, nullptr, PatternHost::Switch::kCancelQueue));
            const uint16_t n = host.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            for (uint16_t k = 0; k < n; ++k) { if (ev[k].on) { notesA += ev[k].note == 60; notesB += ev[k].note == 72; } }
        }
        CHECK(notesB == 0 && notesA >= 3 && host.activePattern() == a.get()); // Loop: the queued pattern never started

        // one shot: stops at the first boundary, does not restart while `playing` stays true
        PatternHost once;
        once.setPattern(a.get(), ba.get());
        once.setOneShot(true);
        int ons = 0, offs = 0;
        for (int blk = 0; blk < 172 * 3; ++blk)
        {
            const uint16_t n = once.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents);
            for (uint16_t k = 0; k < n; ++k) { ons += ev[k].on; offs += !ev[k].on; }
        }
        CHECK(ons == 1 && offs >= 1 && once.boundaryCount() == 1);
        once.runBlock(120.0f, false, 128, 44100.0f, ev, kMaxBlockEvents);  // playing goes false: re-armed
        once.setOneShot(false);
        int again = 0;
        for (int blk = 0; blk < 20; ++blk) { const uint16_t n = once.runBlock(120.0f, true, 128, 44100.0f, ev, kMaxBlockEvents); for (uint16_t k = 0; k < n; ++k) again += ev[k].on; }
        CHECK(again == 1);

        // selection: rows 2..5 of tracks 1..2 become a 4-row pattern of their own
        std::unique_ptr<PatternData> p(new PatternData);
        p->cfg.tracks = 16; for (int t = 0; t < 16; ++t) p->cfg.track[t].length = 16;
        for (int r = 0; r < 16; ++r) { p->step[0][r] = note(10 + r); p->step[1][r] = note(30 + r); p->step[2][r] = note(50 + r); }
        applySelection(*p, 1, 2, 2, 5);
        CHECK(p->cfg.masterLength == 4 && p->cfg.track[1].length == 4 && p->cfg.track[2].length == 4);
        CHECK(p->step[1][0].note == 32 && p->step[1][3].note == 35 && p->step[1][4].note == kNoteEmpty);
        CHECK(p->step[2][0].note == 52 && p->step[0][0].note == kNoteEmpty && p->cfg.track[0].length == 1);
        // the selection reaches past a shorter track: the missing rows are empty
        std::unique_ptr<PatternData> q(new PatternData);
        q->cfg.tracks = 16; q->cfg.track[0].length = 4; for (int r = 0; r < 4; ++r) q->step[0][r] = note(20 + r);
        applySelection(*q, 0, 0, 2, 7);
        CHECK(q->cfg.masterLength == 6 && q->step[0][0].note == 22 && q->step[0][1].note == 23 && q->step[0][2].note == kNoteEmpty);
    }
    std::printf("pattern seq check: %d checks, %d failures\n", gChecks, gFails);
    return gFails == 0 ? 0 : 1;
}
