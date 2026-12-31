#ifndef MODULAR_UI_CANVAS_H_
#define MODULAR_UI_CANVAS_H_

// Minimal drawing surface used by the modular UI. The firmware implements it on the existing
// display stack (FirmwareCanvas); host tests implement it to record what was drawn. Screens
// describe their picture through this interface and never touch display-list calls directly.
#include <stdint.h>

namespace modular::ui
{
// Text options (bit flags), same meaning as the display stack's text options.
constexpr uint16_t kTextLeft = 0;
constexpr uint16_t kTextCenterX = 1;
constexpr uint16_t kTextCenterY = 2;
constexpr uint16_t kTextRight = 4;

// Font table indices of the display stack: 0 Light 14, 1 Light 17, 2 Regular 14, 3 Bold 17,
// 4 Regular 12.
constexpr uint8_t kFontBody = 2;
constexpr uint8_t kFontTitle = 3;
constexpr uint8_t kFontSmall = 4;

class Canvas
{
  public:
    virtual ~Canvas() {}
    // Whole-frame bracket. begin() starts a frame (background clear is the caller's first fill).
    virtual void begin() = 0;
    virtual void end() = 0;
    // Filled rectangle covering pixels x0..x1-1, y0..y1-1.
    virtual void fillRect(int x0, int y0, int x1, int y1, uint32_t rgb) = 0;
    // Straight line of the given width in pixels.
    virtual void line(int x0, int y0, int x1, int y1, int widthPx, uint32_t rgb) = 0;
    // `font` indexes the display stack's font table (see fontsData1 in display.cpp).
    virtual void text(int x, int y, uint8_t font, uint16_t options, const char* s, uint32_t rgb) = 0;
};
} // namespace modular::ui

#endif /* MODULAR_UI_CANVAS_H_ */
