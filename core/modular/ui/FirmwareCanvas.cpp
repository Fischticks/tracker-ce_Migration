#include "FirmwareCanvas.h"

#ifdef MODULAR_INSTRUMENT

#include "FT812.h"
#include "display.h"

namespace modular::ui
{
void FirmwareCanvas::begin()
{
    display.beginScreen();
    primitive_ = 0;
    lineWidth_ = -1;
    color_ = 0xFFFFFFFFu;
    API_VERTEX_FORMAT(0); // whole-pixel vertex coordinates
    API_CLEAR_COLOR(0x000000);
    API_CLEAR(1, 1, 1);
}

void FirmwareCanvas::end()
{
    usePrimitive(0);
    display.showScreen();
}

void FirmwareCanvas::usePrimitive(uint8_t primitive)
{
    if (primitive == primitive_)
        return;
    if (primitive_ != 0)
        API_END();
    if (primitive != 0)
        API_BEGIN(primitive);
    primitive_ = primitive;
}

void FirmwareCanvas::useColor(uint32_t rgb)
{
    if (rgb != color_)
    {
        API_COLOR(rgb);
        color_ = rgb;
    }
}

void FirmwareCanvas::setLineWidth(int units)
{
    if (lineWidth_ != units)
    {
        // The line width is part of the graphics context; set it outside any open primitive.
        usePrimitive(0);
        API_LINE_WIDTH(static_cast<uint16_t>(units));
        lineWidth_ = units;
    }
}

void FirmwareCanvas::fillRect(int x0, int y0, int x1, int y1, uint32_t rgb)
{
    if (x1 <= x0 || y1 <= y0)
        return;
    useColor(rgb);
    // RECTS grow by the line width (the corner radius). With a radius of 1 px the vertices sit
    // one pixel inside the rectangle, which then covers exactly x0..x1-1, y0..y1-1.
    setLineWidth(16);
    usePrimitive(RECTS);
    API_VERTEX2F(x0 + 1, y0 + 1);
    API_VERTEX2F(x1 - 1, y1 - 1);
}

void FirmwareCanvas::line(int x0, int y0, int x1, int y1, int widthPx, uint32_t rgb)
{
    useColor(rgb);
    setLineWidth(widthPx * 8); // the register holds the half-width in 1/16 px
    usePrimitive(LINES);
    API_VERTEX2F(x0, y0);
    API_VERTEX2F(x1, y1);
}

void FirmwareCanvas::text(int x, int y, uint8_t font, uint16_t options, const char* s, uint32_t rgb)
{
    usePrimitive(0);
    useColor(rgb);
    uint16_t opt = 0;
    if (options & kTextCenterX)
        opt |= OPT_CENTERX;
    if (options & kTextCenterY)
        opt |= OPT_CENTERY;
    if (options & kTextRight)
        opt |= OPT_RIGHTX;
    if (font >= displayFontCount)
        font = 0;
    API_CMD_TEXT(static_cast<int16_t>(x), static_cast<int16_t>(y), fonts[font].handle, opt, s);
}
} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
