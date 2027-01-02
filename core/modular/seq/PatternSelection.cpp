#include "PatternSelection.h"

#ifdef MODULAR_INSTRUMENT

#include <algorithm>

namespace modular::seq
{
void applySelection(PatternData& p, uint8_t firstTrack, uint8_t lastTrack, uint8_t firstStep, uint8_t lastStep)
{
    if (lastStep < firstStep)
    {
        lastStep = firstStep;
    }
    const uint16_t n = static_cast<uint16_t>(std::min<int>(lastStep - firstStep + 1, kMaxRows));
    for (uint8_t t = 0; t < kMaxTracks; ++t)
    {
        if (t < firstTrack || t > lastTrack)
        {
            for (uint16_t r = 0; r < kMaxRows; ++r) p.step[t][r] = Step();
            p.cfg.track[t].length = 1;
            continue;
        }
        const uint16_t have = p.cfg.track[t].length;
        // the rows move towards the start, so an ascending in-place copy never overwrites a row still to be read
        for (uint16_t r = 0; r < kMaxRows; ++r)
        {
            const uint16_t from = static_cast<uint16_t>(firstStep + r);
            p.step[t][r] = r < n && from < have && from < kMaxRows ? p.step[t][from] : Step();
        }
        p.cfg.track[t].length = n;
    }
    p.cfg.masterLength = n;
    p.cfg.masterScale = kScaleUnity;
}
} // namespace modular::seq

#endif
