#include "PatternSequencer.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::seq
{
void buildBank(const PatternData& pattern, Bank& bank)
{
    bank.cfg = pattern.cfg;
    if (bank.cfg.tracks < 1) bank.cfg.tracks = 1;
    if (bank.cfg.tracks > kMaxTracks) bank.cfg.tracks = kMaxTracks;
    // Sticky FX rows, one track at a time (1 KB of stack).
    int16_t speed[kMaxRows];
    int16_t swing[kMaxRows];
    for (uint8_t t = 0; t < bank.cfg.tracks; ++t)
    {
        const uint16_t len = pattern.cfg.track[t].length < kMaxRows ? pattern.cfg.track[t].length : kMaxRows;
        for (uint16_t r = 0; r < kMaxRows; ++r)
        {
            speed[r] = -1;
            swing[r] = -1;
        }
        for (uint16_t r = 0; r < len; ++r)
        {
            for (const Fx& f : pattern.step[t][r].fx)
            {
                if (f.type == static_cast<uint8_t>(FxType::kSpeed)) speed[r] = f.value;
                else if (f.type == static_cast<uint8_t>(FxType::kSwing)) swing[r] = f.value;
            }
        }
        buildTrackTable(bank.table[t], bank.cfg.track[t], speed, swing);
    }
}

bool Sequencer::chancePasses(uint8_t track, uint8_t value, uint32_t encounter)
{
    bool fired;
    if (value <= 100)
    {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        fired = static_cast<uint8_t>((rng_ >> 8) % 100u) < value; // 0 never, 100 always
    }
    else if (value == 101) return lastChance_[track];
    else if (value == 102) return !lastChance_[track];
    else if (value <= 138)
    {
        const uint8_t idx = static_cast<uint8_t>(value - 103);
        const uint32_t x = 1u + idx / 6u, y = 1u + idx % 6u;
        fired = (encounter % (x + y)) < x;
    }
    else if (value <= 174)
    {
        const uint8_t idx = static_cast<uint8_t>(value - 139);
        const uint32_t x = 1u + idx / 6u, y = 1u + idx % 6u;
        fired = (encounter % (x + y)) >= x;
    }
    else
    {
        return true; // values above 174 are not used
    }
    lastChance_[track] = fired;
    return fired;
}

void Sequencer::start(const PatternData* pattern, const Bank* bank)
{
    pattern_ = pattern;
    bank_ = seenBank_ = bank;
    queuedPattern_ = nullptr;
    queuedBank_ = nullptr;
    for (Voice& v : voice_) v = Voice();
    for (bool& l : lastChance_) l = true;
    transport_.start(bank);
}

void Sequencer::stop()
{
    clearRequested_ = true;
    transport_.stop();
}

void Sequencer::queue(const PatternData* pattern, const Bank* bank)
{
    queuedPattern_ = pattern;
    queuedBank_ = bank;
    transport_.queue(bank);
}

void Sequencer::cancelQueue()
{
    queuedPattern_ = nullptr;
    queuedBank_ = nullptr;
    transport_.queue(nullptr);
}

void Sequencer::switchInstant(const PatternData* pattern, const Bank* bank)
{
    pattern_ = pattern;
    bank_ = bank;
    queuedPattern_ = nullptr;
    queuedBank_ = nullptr;
    transport_.switchInstant(bank);
}

void Sequencer::hotSwap(const PatternData* pattern, const Bank* bank)
{
    pattern_ = pattern;
    bank_ = bank;
    seenBank_ = bank; // not a pattern change: the sounding notes stay
    queuedPattern_ = nullptr;
    queuedBank_ = nullptr;
    transport_.switchInstant(bank);
}

uint16_t Sequencer::allOff(Event* out, uint16_t n)
{
    for (uint8_t t = 0; t < kMaxTracks; ++t)
    {
        Voice& v = voice_[t];
        if (v.sounding && n < kMaxEvents) out[n++] = Event{ EventType::kNoteOff, t, v.slot, v.note, 0 };
        v = Voice();
    }
    return n;
}

uint16_t Sequencer::startNote(Voice& v, uint8_t track, Event* out, uint16_t n)
{
    if (v.sounding && n < kMaxEvents) out[n++] = Event{ EventType::kNoteOff, track, v.slot, v.note, 0 };
    v.sounding = true;
    v.slot = v.pSlot;
    v.note = v.pNote;
    v.gate = v.pGate;
    v.pending = false;
    if (n < kMaxEvents) out[n++] = Event{ EventType::kNoteOn, track, v.slot, v.note, v.pVelocity };
    return n;
}

uint16_t Sequencer::tick(Event* out)
{
    uint16_t n = 0;
    if (clearRequested_)
    {
        clearRequested_ = false;
        n = allOff(out, n);
    }
    if (!transport_.running()) return n;

    const uint16_t started = transport_.tick();

    // A different pattern became active (queued change at the boundary, or an instant switch): silence the old one.
    if (transport_.active() != seenBank_)
    {
        seenBank_ = transport_.active();
        if (queuedBank_ == seenBank_) pattern_ = queuedPattern_;
        bank_ = seenBank_;
        queuedPattern_ = nullptr;
        queuedBank_ = nullptr;
        n = allOff(out, n);
        for (bool& l : lastChance_) l = true;
    }
    const uint8_t tracks = bank_->cfg.tracks;

    for (uint8_t t = 0; t < tracks; ++t)
    {
        Voice& v = voice_[t];
        if (v.sounding && v.gate > 0 && --v.gate == 0)
        {
            if (n < kMaxEvents) out[n++] = Event{ EventType::kNoteOff, t, v.slot, v.note, 0 };
            v.sounding = false;
            v.gate = -1;
        }
        if (v.pending)
        {
            if (v.delay > 0) --v.delay;
            if (v.delay == 0) n = startNote(v, t, out, n);
        }
        if ((started & (1u << t)) == 0) continue;

        const TrackPlayer& p = transport_.player(t);
        const Step& s = pattern_->step[t][p.row];
        if (s.note == kNoteOff)
        {
            if (v.sounding && n < kMaxEvents) out[n++] = Event{ EventType::kNoteOff, t, v.slot, v.note, 0 };
            v.sounding = false;
            v.pending = false;
            continue;
        }
        if (s.note == kNoteEmpty || s.note > 127 || s.slot >= kSlots) continue;

        uint8_t gateFx = 0;
        bool play = true;
        // which pass over this step this is (see the note on Chance counting in the header)
        uint32_t encounter = transport_.loopCount(t);
        if (bank_->table[t].direction == Direction::kPingPong && bank_->table[t].length >= 3)
        {
            const bool end = p.row == 0 || p.row == bank_->table[t].length - 1;
            if (!end) encounter = encounter * 2u + (p.dir < 0 ? 1u : 0u);
        }
        for (const Fx& f : s.fx)
        {
            if (f.type == static_cast<uint8_t>(FxType::kChance) && !chancePasses(t, f.value, encounter)) play = false;
            else if (f.type == static_cast<uint8_t>(FxType::kGate)) gateFx = f.value;
        }
        if (!play) continue;

        const TrackTable& tb = bank_->table[t];
        const uint32_t row = tb.duration(p.row);
        uint32_t delay = (s.micro > 127 ? 127u : s.micro) * row / 128u;
        if ((p.row & 1u) != 0) delay += tb.swing[p.row] * row / 100u;
        v.pSlot = s.slot;
        v.pNote = s.note;
        v.pVelocity = s.velocity == kVelocityDefault ? kDefaultVelocity : (s.velocity > 127 ? 127 : (s.velocity == 0 ? 1 : s.velocity));
        const uint32_t gate = (gateFx * row + 32u) / 64u;
        v.pGate = gateFx == 0 ? -1 : static_cast<int32_t>(gate > 0 ? gate : 1u);
        v.delay = delay;
        v.pending = true;
        if (v.delay == 0) n = startNote(v, t, out, n);
    }
    return n;
}
} // namespace modular::seq

#endif
