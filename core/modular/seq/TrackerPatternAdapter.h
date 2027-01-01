#ifndef MODULAR_SEQ_TRACKERPATTERNADAPTER_H_
#define MODULAR_SEQ_TRACKERPATTERNADAPTER_H_

// Converts a pattern edited in the Tracker CE pattern editor (::Sequencer::strPattern) into the modular
// sequencer's PatternData. The editor, its storage and the project files stay the Tracker CE ones; only what the
// pattern layer understands is carried over (see the mapping in the .cpp).
#ifdef MODULAR_INSTRUMENT

#include "PatternSequencer.h"
#include "mtSequencer.h"

namespace modular::seq
{
void convertTrackerPattern(const ::Sequencer::strPattern& source, PatternData& out);
} // namespace modular::seq

#endif
#endif
