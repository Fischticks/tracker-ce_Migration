#ifdef MODULAR_INSTRUMENT

#include "TrackerPatternAdapter.h"

#include <stddef.h>

#include <algorithm>

namespace modular::seq
{
namespace
{


// Tracker FX -> pattern layer FX. Only what the layer implements is mapped with its values; the rest of the
// Tracker FX (sample, filter, send, LFO ...) belong to the Tracker's sample voices and are dropped here.
Fx convertFx(uint8_t type, uint8_t value)
{
    Fx out;
    switch (type)
    {
        case ::Sequencer::strFxConsts::FX_TYPE_OFF:
            out.type = static_cast<uint8_t>(FxType::kOff);
            break;
        case ::Sequencer::strFxConsts::FX_TYPE_CHANCE:
            out.type = static_cast<uint8_t>(FxType::kChance);
            out.value = value; // same encoding, see ::Sequencer::fx.enChanceConsts
            break;
        case ::Sequencer::strFxConsts::FX_TYPE_SWING:
            // Tracker: 50 = straight, 75 = longest delay. Layer: percent of the row the odd rows are delayed by.
            out.type = static_cast<uint8_t>(FxType::kSwing);
            out.value = static_cast<uint8_t>(std::min(100, std::max(0, (static_cast<int>(value) - 50) * 2)));
            break;
        case ::Sequencer::strFxConsts::FX_TYPE_GATE_LENGTH:
            // Tracker: 0..100 of the row; layer: 1/64 of the row (0 = until replaced, so never produced here).
            out.type = static_cast<uint8_t>(FxType::kGate);
            out.value = static_cast<uint8_t>(std::max(1, std::min(64, (static_cast<int>(value) * 64 + 50) / 100)));
            break;
        case ::Sequencer::strFxConsts::FX_TYPE_SPEED:
            out.type = static_cast<uint8_t>(FxType::kSpeed);
            out.value = value; // micro-steps per row, 0 = default (48)
            break;
        default:
            break; // not carried over
    }
    return out;
}
} // namespace

static_assert(offsetof(::Sequencer::strPattern, rezerwa4) + 1 - offsetof(::Sequencer::strPattern, tempoRezerwa) ==
                kSettingsBytes,
              "the unused pattern header bytes must be contiguous");

void readPatternSettings(const ::Sequencer::strPattern& source, PatternSettings& out)
{
    unpackSettings(reinterpret_cast<const uint8_t*>(&source.tempoRezerwa), out);
}

void writePatternSettings(::Sequencer::strPattern& target, const PatternSettings& settings)
{
    packSettings(settings, reinterpret_cast<uint8_t*>(&target.tempoRezerwa));
}

void convertTrackerPattern(const ::Sequencer::strPattern& source, PatternData& out, bool songMode)
{
    out = PatternData();
    out.cfg.tracks = kAllTracks;
    PatternSettings settings;
    readPatternSettings(source, settings);
    out.bpm = settings.bpm;
    out.cfg.masterLength = settings.masterLength; // 0: the tracks run free, each over its own length (polymetry)
    out.cfg.masterScale = settings.masterScale;
    for (int t = 0; t < kAllTracks; ++t)
    {
        const ::Sequencer::strPattern::strTrack& src = source.track[t];
        const uint16_t rows = static_cast<uint16_t>(std::min<int>(src.length + 1, ::Sequencer::MAXSTEP + 1));
        out.cfg.track[t].length = rows;
        if (t < kSettingsTracks)
        {
            out.cfg.track[t].scale = settings.trackScale[t];
            out.cfg.track[t].direction = settings.trackDirection[t];
        }
        for (uint16_t r = 0; r < rows; ++r)
        {
            const ::Sequencer::strPattern::strTrack::strStep& s = src.step[r];
            Step& d = out.step[t][r];
            if (s.note >= ::Sequencer::STEP_NOTE_MIN && s.instrument < kSlots)
            {
                d.note = static_cast<uint8_t>(s.note);
                d.slot = s.instrument;
            }
            else if (s.note < 0 && s.note >= ::Sequencer::STEP_NOTE_OFF_DEFAULT && s.note != ::Sequencer::STEP_NOTE_EMPTY)
            {
                d.note = kNoteOff;
                d.slot = s.instrument < kSlots ? s.instrument : kSlotNone;
            }
            if (s.volume >= 0)
            {
                d.velocity = static_cast<uint8_t>(s.volume);
            }
            if (s.micromove > 0)
            {
                d.micro = static_cast<uint8_t>(std::min(127, (static_cast<int>(s.micromove) * 128) / 100));
            }
            for (int f = 0; f < kFxSlots; ++f)
            {
                d.fx[f] = convertFx(s.fx[f].type, s.fx[f].value);
            }
        }
    }
    if (songMode && out.cfg.masterLength == 0)
    {
        out.cfg.masterLength = out.cfg.track[0].length;
    }
}
} // namespace modular::seq

#endif
