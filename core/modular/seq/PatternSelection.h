#ifndef MODULAR_SEQ_PATTERNSELECTION_H_
#define MODULAR_SEQ_PATTERNSELECTION_H_

// Play / loop selection: the rows `firstStep..lastStep` of the tracks `firstTrack..lastTrack` become a short pattern
// of their own (rows 0..n-1); the other tracks are silent. The master length is the selection's length, so it loops
// (or, played once, stops at the first boundary). Pure logic, host-tested.
#ifdef MODULAR_INSTRUMENT

#include "PatternSequencer.h"

namespace modular::seq
{
void applySelection(PatternData& pattern, uint8_t firstTrack, uint8_t lastTrack, uint8_t firstStep, uint8_t lastStep);
} // namespace modular::seq

#endif
#endif
