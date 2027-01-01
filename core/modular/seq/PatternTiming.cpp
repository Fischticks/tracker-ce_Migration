#include "PatternTiming.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::seq
{
const Ratio kScales[kScaleCount] = { { 1, 4 }, { 1, 3 }, { 1, 2 }, { 2, 3 }, { 3, 4 }, { 1, 1 }, { 3, 2 }, { 2, 1 }, { 3, 1 } };

namespace
{
const Ratio& scaleOf(uint8_t index) { return kScales[index < kScaleCount ? index : kScaleUnity]; }

// Row whose forward interval [start[r], start[r+1]) contains t, for 0 <= t < start[length].
uint16_t rowAt(const TrackTable& tb, uint32_t t)
{
    uint16_t lo = 0, hi = static_cast<uint16_t>(tb.length - 1);
    while (lo < hi)
    {
        const uint16_t mid = static_cast<uint16_t>((lo + hi + 1) / 2);
        if (tb.start[mid] <= t) lo = mid;
        else hi = static_cast<uint16_t>(mid - 1);
    }
    return lo;
}

bool pingPong(const TrackTable& tb) { return tb.direction == Direction::kPingPong && tb.length >= 3; }
} // namespace

void buildTrackTable(TrackTable& out, const TrackConfig& cfg, const int16_t* speedFx, const int16_t* swingFx)
{
    const uint16_t length = cfg.length < 1 ? 1 : (cfg.length > kMaxRows ? kMaxRows : cfg.length);
    const Ratio& r = scaleOf(cfg.scale);
    out.length = length;
    out.scale = cfg.scale < kScaleCount ? cfg.scale : kScaleUnity;
    out.direction = cfg.direction;
    uint32_t sum = 0; // micro-steps at scale 1
    uint32_t speed = kTicksPerRow;
    uint8_t swing = 0;
    out.start[0] = 0;
    for (uint16_t row = 0; row < length; ++row)
    {
        if (speedFx != nullptr && speedFx[row] >= 0)
        {
            speed = speedFx[row] == 0 ? kTicksPerRow : static_cast<uint32_t>(speedFx[row] > 255 ? 255 : speedFx[row]);
        }
        if (swingFx != nullptr && swingFx[row] >= 0)
        {
            swing = static_cast<uint8_t>(swingFx[row] > 100 ? 100 : swingFx[row]);
        }
        out.swing[row] = swing;
        sum += speed;
        uint32_t end = (sum * r.den) / r.num; // cumulative, so rounding never drifts
        if (end <= out.start[row]) end = out.start[row] + 1; // a row lasts at least one tick
        out.start[row + 1] = end;
    }
    out.cycle = out.start[length];
    if (pingPong(out))
    {
        out.cycle += out.start[length - 1] - out.start[1]; // the way back over rows n-2..1
    }
}

uint32_t masterStepTicks(uint8_t scale)
{
    const Ratio& r = scaleOf(scale);
    return kTicksPerRow * r.den / r.num;
}

uint32_t masterPeriod(const PatternConfig& cfg)
{
    if (cfg.masterLength == 0) return 0;
    const uint32_t len = cfg.masterLength > kMaxMasterLength ? kMaxMasterLength : cfg.masterLength;
    return len * masterStepTicks(cfg.masterScale);
}

void Bank::build(const PatternConfig& config, const int16_t* const* speedFx, const int16_t* const* swingFx)
{
    cfg = config;
    if (cfg.tracks < 1) cfg.tracks = 1;
    if (cfg.tracks > kMaxTracks) cfg.tracks = kMaxTracks;
    for (uint8_t t = 0; t < cfg.tracks; ++t)
    {
        buildTrackTable(table[t], cfg.track[t], speedFx != nullptr ? speedFx[t] : nullptr,
                        swingFx != nullptr ? swingFx[t] : nullptr);
    }
}

void TrackPlayer::startOfCycle(const TrackTable& t)
{
    dir = 1;
    tickInRow = 0;
    row = t.direction == Direction::kReverse ? static_cast<uint16_t>(t.length - 1) : 0;
    rowLength = t.duration(row);
}

void TrackPlayer::setPhase(const TrackTable& t, uint32_t phase)
{
    dir = 1;
    const uint32_t total = t.start[t.length];
    if (t.direction == Direction::kReverse)
    {
        row = rowAt(t, total - 1 - phase);
        tickInRow = phase - (total - t.start[row + 1]);
    }
    else if (pingPong(t) && phase >= total)
    {
        const uint32_t q = phase - total; // on the way back over rows n-2..1
        row = rowAt(t, t.start[t.length - 1] - 1 - q);
        tickInRow = q - (t.start[t.length - 1] - t.start[row + 1]);
        dir = -1;
    }
    else
    {
        row = rowAt(t, phase);
        tickInRow = phase - t.start[row];
    }
    rowLength = t.duration(row);
}

bool TrackPlayer::advance(const TrackTable& t)
{
    if (++tickInRow < rowLength) return false;
    tickInRow = 0;
    const uint16_t n = t.length;
    if (t.direction == Direction::kReverse)
    {
        row = row == 0 ? static_cast<uint16_t>(n - 1) : static_cast<uint16_t>(row - 1);
    }
    else if (pingPong(t))
    {
        if (dir > 0)
        {
            if (row == n - 1) { dir = -1; row = static_cast<uint16_t>(n - 2); }
            else ++row;
        }
        else if (row == 1) { dir = 1; row = 0; }
        else --row;
    }
    else
    {
        row = static_cast<uint16_t>(row + 1 >= n ? 0 : row + 1);
    }
    rowLength = t.duration(row);
    return true;
}

uint16_t Transport::beginPattern(const Bank* bank)
{
    active_ = bank;
    period_ = masterPeriod(bank->cfg);
    phase_ = 0;
    uint16_t mask = 0;
    for (uint8_t t = 0; t < bank->cfg.tracks; ++t)
    {
        player_[t].startOfCycle(bank->table[t]);
        loops_[t] = 0;
        mask = static_cast<uint16_t>(mask | (1u << t));
    }
    return mask;
}

void Transport::start(const Bank* bank)
{
    queued_ = nullptr;
    beginPattern(bank);
    fresh_ = true;
    boundary_ = false;
}

void Transport::switchInstant(const Bank* bank)
{
    if (active_ == nullptr)
    {
        start(bank);
        return;
    }
    const uint32_t period = masterPeriod(bank->cfg);
    const uint32_t position = period != 0 ? phase_ % period : phase_;
    active_ = bank;
    queued_ = nullptr;
    period_ = period;
    phase_ = position;
    for (uint8_t t = 0; t < bank->cfg.tracks; ++t)
    {
        const TrackTable& tb = bank->table[t];
        player_[t].setPhase(tb, position % tb.cycle);
        loops_[t] = position / tb.cycle;
    }
    fresh_ = false;
}

uint16_t Transport::tick()
{
    boundary_ = false;
    if (active_ == nullptr) return 0;
    if (fresh_)
    {
        fresh_ = false;
        boundary_ = true;
        return static_cast<uint16_t>((1u << active_->cfg.tracks) - 1u);
    }
    ++phase_;
    if (period_ != 0 && phase_ >= period_)
    {
        const Bank* next = queued_ != nullptr ? queued_ : active_;
        queued_ = nullptr;
        boundary_ = true;
        return beginPattern(next);
    }
    uint16_t mask = 0;
    const Bank* b = active_;
    for (uint8_t t = 0; t < b->cfg.tracks; ++t)
    {
        const uint16_t before = player_[t].row;
        if (player_[t].advance(b->table[t]))
        {
            mask = static_cast<uint16_t>(mask | (1u << t));
            // a cycle completes when play returns to the first row of the cycle
            (void)before;
            const TrackPlayer& p = player_[t];
            const bool restart = b->table[t].direction == Direction::kReverse ? p.row == b->table[t].length - 1
                                                                                : p.row == 0;
            if (restart) ++loops_[t];
        }
    }
    return mask;
}
} // namespace modular::seq

#endif
