#include "ScopeView.h"

#ifdef MODULAR_INSTRUMENT

#include "FT812.h"
#include "display.h"

namespace
{
// Value of the monotone cubic (Fritsch-Butland slopes) through equally spaced points at position t (in points).
float curveAt(const int8_t* y, int count, float t)
{
    int i = static_cast<int>(t);
    if (i >= count - 1)
    {
        return static_cast<float>(y[count - 1]);
    }
    const float f = t - static_cast<float>(i);
    const float y0 = y[i], y1 = y[i + 1];
    auto slope = [&](int k) -> float {
        if (k <= 0 || k >= count - 1)
        {
            return 0.0f;
        }
        const float a = static_cast<float>(y[k]) - static_cast<float>(y[k - 1]);
        const float b = static_cast<float>(y[k + 1]) - static_cast<float>(y[k]);
        return (a * b <= 0.0f) ? 0.0f : 2.0f * a * b / (a + b);
    };
    const float m0 = slope(i), m1 = slope(i + 1);
    const float f2 = f * f, f3 = f2 * f;
    return (2.0f * f3 - 3.0f * f2 + 1.0f) * y0 + (f3 - 2.0f * f2 + f) * m0 + (-2.0f * f3 + 3.0f * f2) * y1 +
           (f3 - f2) * m1;
}
} // namespace

cScopeView::cScopeView(strControlProperties* properties)
  : cDisplayControl(controlIdSpectrum, 1)
{
    colorsCount = 2;
    colors = display.getTheme().waveformColors;
    if (properties == nullptr)
    {
        return;
    }
    colors = (properties->colors == nullptr) ? colors : properties->colors;
    image = static_cast<modular::master::ScopeImage*>(properties->data);
    posX = properties->x;
    posY = properties->y;
    width = properties->w;
    height = properties->h;
    setStyle(properties->style);
}

void cScopeView::update()
{
    const int center = posY + height / 2;
    const float scale = static_cast<float>(height / 2 - 2) / 127.0f;

    API_SAVE_CONTEXT();
    // graticule: the centre and the full-scale lines
    API_COLOR(colors[1]);
    API_LINE_WIDTH(8);
    API_BEGIN(LINES);
    API_VERTEX2F(posX, center);
    API_VERTEX2F(posX + width - 1, center);
    const int top = center - static_cast<int>(127.0f * scale);
    const int bottom = center + static_cast<int>(127.0f * scale);
    API_VERTEX2F(posX, top);
    API_VERTEX2F(posX + width - 1, top);
    API_VERTEX2F(posX, bottom);
    API_VERTEX2F(posX + width - 1, bottom);
    API_END();

    if (image != nullptr && image->count >= 2)
    {
        const int count = image->count;
        const float perPixel = static_cast<float>(count - 1) / static_cast<float>(width - 1);
        API_COLOR(colors[0]);
        API_LINE_WIDTH(10);
        API_BEGIN(LINE_STRIP);
        int lastY = 0;
        int pendingX = -1, pendingY = 0; // a flat run's last point, kept so its edge stays sharp
        for (int x = 0; x < width; ++x)
        {
            const float v = curveAt(image->samples, count, static_cast<float>(x) * perPixel);
            int y = center - static_cast<int>(v * scale + (v >= 0 ? 0.5f : -0.5f));
            if (y < static_cast<int>(posY)) y = posY;
            if (y > static_cast<int>(posY + height - 1)) y = posY + height - 1;
            if (x == 0)
            {
                API_VERTEX2F(posX, y);
                lastY = y;
                continue;
            }
            if (y == lastY)
            {
                pendingX = x;
                pendingY = y;
                continue;
            }
            if (pendingX >= 0)
            {
                API_VERTEX2F(posX + pendingX, pendingY);
                pendingX = -1;
            }
            API_VERTEX2F(posX + x, y);
            lastY = y;
        }
        if (pendingX >= 0)
        {
            API_VERTEX2F(posX + pendingX, pendingY);
        }
        API_END();
    }
    API_RESTORE_CONTEXT();
}

#endif
