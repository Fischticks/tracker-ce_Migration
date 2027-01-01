#ifndef MODULAR_UI_PATCHERGRIDVIEW_H_
#define MODULAR_UI_PATCHERGRIDVIEW_H_

// Draws the 4x12 block grid of the current page. Pure drawing through Canvas (host-testable);
// colours come from the Tracker theme in firmware.
#ifdef MODULAR_INSTRUMENT

#include "Canvas.h"
#include "PatcherSession.h"

namespace modular::ui
{
namespace gridlayout
{
inline constexpr int kOriginX = 16;
inline constexpr int kOriginY = 34;
inline constexpr int kCellW = 64;
inline constexpr int kCellH = 46;
inline constexpr int kWidth = kCellW * 12;
inline constexpr int kHeight = kCellH * 4;
} // namespace gridlayout

struct GridColors
{
    uint32_t gridLine, blockFill, blockSelected, moduleFrame, moduleFrameSelected, focus, text,
      textDim, input, output, link, linkActive, target;
};

// Defaults used by host tests (same values as the firmware's default theme accents).
GridColors defaultGridColors();

void drawGrid(const PatcherSession& session, Canvas& canvas, const GridColors& colors);

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_PATCHERGRIDVIEW_H_ */
