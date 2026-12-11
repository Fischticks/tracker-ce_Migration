#pragma once
// Sample Playback Boundary Capture hook surface.
// All calls are no-ops when MOD_SAMPLE_BOUNDARY_CAPTURE is disabled.
// Lazy Chop is intentionally not included in this migration stage.

#include <stdint.h>

#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
#include "samplePlayback/boundaryCapture.h"
#endif

namespace sampleMarkers
{
inline void onNoteOn([[maybe_unused]] int16_t source)
{
#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
    boundaryCapture::onNoteOn(source);
#endif
}

inline void onNoteOff([[maybe_unused]] int16_t source)
{
#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
    boundaryCapture::onNoteOff(source);
#endif
}

inline void update()
{
#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
    boundaryCapture::update();
#endif
}

inline void finalizeAll([[maybe_unused]] bool refreshUi = true)
{
#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
    boundaryCapture::finalize(refreshUi);
#endif
}

inline void captureBoundary([[maybe_unused]] uint8_t kind)
{
#ifdef MOD_SAMPLE_BOUNDARY_CAPTURE
    boundaryCapture::capture(kind);
#endif
}
} // namespace sampleMarkers
