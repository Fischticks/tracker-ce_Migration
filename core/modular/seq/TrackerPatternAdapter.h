#ifndef MODULAR_SEQ_TRACKERPATTERNADAPTER_H_
#define MODULAR_SEQ_TRACKERPATTERNADAPTER_H_

// Converts a pattern edited in the Tracker CE pattern editor (::Sequencer::strPattern) into the modular
// sequencer's PatternData. The editor, its storage and the project files stay the Tracker CE ones; only what the
// pattern layer understands is carried over (see the mapping in the .cpp).
#ifdef MODULAR_INSTRUMENT

#include "PatternSequencer.h"
#include "PatternSettings.h"
#include "mtSequencer.h"

namespace modular::seq
{
// The settings stored in the pattern's unused header bytes (see PatternSettings.h).
void readPatternSettings(const ::Sequencer::strPattern& source, PatternSettings& out);
void writePatternSettings(::Sequencer::strPattern& target, const PatternSettings& settings);
// songMode: a pattern played by the song has to end, so a pattern whose master length is infinite gets the length of
// its first track as its master length (one pass, as in the Tracker). Patterns with a master length keep it.
void convertTrackerPattern(const ::Sequencer::strPattern& source, PatternData& out, bool songMode = false);
} // namespace modular::seq

#endif
#endif
