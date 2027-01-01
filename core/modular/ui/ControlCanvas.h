#ifndef MODULAR_UI_CONTROLCANVAS_H_
#define MODULAR_UI_CONTROLCANVAS_H_

// Canvas on the display stack's control framework: draws into the display list of the control
// currently being built (cDisplayControl::update). Saves and restores the graphics context so the
// control cannot disturb the controls drawn after it.
#ifdef MODULAR_INSTRUMENT

#include "Canvas.h"

namespace modular::ui
{
class ControlCanvas : public Canvas
{
  public:
    void begin() override;
    void end() override;
    void fillRect(int x0, int y0, int x1, int y1, uint32_t rgb) override;
    void line(int x0, int y0, int x1, int y1, int widthPx, uint32_t rgb) override;
    void text(int x, int y, uint8_t font, uint16_t options, const char* s, uint32_t rgb) override;

  private:
    void usePrimitive(uint8_t primitive);
    void useColor(uint32_t rgb);
    void setLineWidth(int units);

    uint8_t primitive_ = 0;
    int lineWidth_ = -1;
    uint32_t color_ = 0xFFFFFFFFu;
};
} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_CONTROLCANVAS_H_ */
