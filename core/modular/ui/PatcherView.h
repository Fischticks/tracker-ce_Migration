#ifndef MODULAR_UI_PATCHERVIEW_H_
#define MODULAR_UI_PATCHERVIEW_H_

// Draws the patcher screen from the authored patch model and the controller state onto a Canvas.
// Pure layout and drawing description: no state of its own, no platform dependencies.
//
// Screen (800x480): title bar, a 12x4 cell grid for the current page, a status line.
// Modules are blocks spanning their blockCount cells; inputs sit on the left edge, outputs on the
// right edge. Connections on the current page are lines between ports. A connection whose two
// ends are on different pages is only marked next to its port (cross-page behaviour is an open
// design question).
#ifdef MODULAR_INSTRUMENT

#include "Canvas.h"
#include "PatcherController.h"

namespace modular::ui
{
namespace layout
{
constexpr int kScreenW = 800;
constexpr int kScreenH = 480;
constexpr int kGridX = 16;
constexpr int kGridY = 56;
constexpr int kCellW = 64;
constexpr int kCellH = 88;
constexpr int kPortSize = 8;
inline int cellX(int column) { return kGridX + column * kCellW; }
inline int cellY(int row) { return kGridY + row * kCellH; }
} // namespace layout

namespace colors
{
constexpr uint32_t kBackground = 0x101214;
constexpr uint32_t kGridLine = 0x2A2E33;
constexpr uint32_t kText = 0xE6E6E6;
constexpr uint32_t kTextDim = 0x8A9099;
constexpr uint32_t kModule = 0x24506F;
constexpr uint32_t kModuleEdge = 0x5FA8D9;
constexpr uint32_t kModuleSelected = 0x3B7FB0;
constexpr uint32_t kInputPort = 0x3FCB4F;
constexpr uint32_t kOutputPort = 0xE8892B;
constexpr uint32_t kConnection = 0xD9D9D9;
constexpr uint32_t kCursor = 0xFFD400;
constexpr uint32_t kGhost = 0x6FD36F;
constexpr uint32_t kPending = 0xFFFFFF;
constexpr uint32_t kChooserPanel = 0x1B2026;
} // namespace colors

// Pixel position of a port on the current page; false if the module is not on `page` or the port
// does not exist.
bool portPosition(const model::PatchModel& patch,
                  model::ModuleId id,
                  model::PortKey key,
                  uint8_t page,
                  int* x,
                  int* y);

void drawPatcher(const PatcherController& controller, Canvas& canvas);

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_PATCHERVIEW_H_ */
