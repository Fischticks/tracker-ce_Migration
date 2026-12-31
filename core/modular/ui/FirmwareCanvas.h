#ifndef MODULAR_UI_FIRMWARECANVAS_H_
#define MODULAR_UI_FIRMWARECANVAS_H_

// Canvas implemented on the firmware's existing display stack: a frame is drawn with the display
// stack's own API_* calls between cDisplay::beginScreen() and showScreen() (the same route the
// test screens use) and is displayed before end() returns. The same class runs unchanged in the
// host display harness, where the display driver is a recording one.
#ifdef MODULAR_INSTRUMENT

#include "Canvas.h"

namespace modular::ui
{
class FirmwareCanvas : public Canvas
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
#endif /* MODULAR_UI_FIRMWARECANVAS_H_ */
