#include "performUi.h"

namespace performUi
{
void initColumnFrame(strFrameData& frameData, hControl& frameControl, const ColumnPlaces& places)
{
    strControlProperties prop;
    frameData.placesCount = kColumns;
    frameData.startPlace = 0;
    for (uint8_t i = 0; i < kColumns; ++i)
    {
        frameData.places[i] = &places.p[i][0];
    }
    prop.style = 0;
    prop.value = 0;
    prop.colors = nullptr;
    prop.data = &frameData;
    frameControl = display.createControl<cFrame>(&prop);
}

void initFunctionLabels(hControl label[kFunctionButtons], hControl& bgLabel)
{
    strControlProperties prop2;
    for (uint8_t i = 0; i < kFunctionButtons; i++)
    {
        prop2.text = (char*)"";
        prop2.colors = display.getTheme().activeLabelsColors;
        prop2.style = (controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        prop2.x = (800 / 8) * i + (800 / 16);
        prop2.w = 800 / 8 - 6;
        prop2.y = 424;
        prop2.h = 55;
        prop2.value = 1;

        label[i] = display.createControl<cLabel>(&prop2);
    }

    prop2.text = nullptr;
    prop2.colors = nullptr;
    prop2.value = 255;
    prop2.style = controlStyleNoTransparency;
    prop2.x = 0;
    prop2.w = 800;
    prop2.y = 425;
    prop2.h = 54;
    bgLabel = display.createControl<cBgLabel>(&prop2);
}

hControl createColumnLabel(uint8_t column, uint16_t y, uint16_t height, strMultiLabelData* data)
{
    strControlProperties prop;
    prop.style = (controlStyleCenterX | controlStyleFont2 | controlStyleBackground |
                  (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0));
    prop.x = 42 + kColumnPitch * column;
    prop.y = y;
    prop.colors = display.getTheme().perfValueNormalMLabelColors;
    prop.w = kColumnWidth;
    prop.h = height;
    prop.data = data;
    return display.createControl<cMultiLabel>(&prop);
}
} // namespace performUi
