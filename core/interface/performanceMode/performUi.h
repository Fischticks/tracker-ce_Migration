#ifndef INTERFACE_PERFORMUI_H_
#define INTERFACE_PERFORMUI_H_

// Functionally neutral presentation helpers shared by every screen that uses the Tracker Perform
// look: twelve 62 px columns at a 65 px pitch, a selection frame around one column, and the eight
// function-key labels at the bottom of the screen. Nothing here knows about Performance FX, tracks
// or any other screen state; callers own their controls and behaviour.

#include "core/modulesBase.h"
#include "display.h"

#include <stdint.h>

namespace performUi
{
constexpr uint8_t kColumns = 12;
constexpr uint8_t kFunctionButtons = 8;
constexpr uint16_t kColumnX0 = 11;     // frame x of column 0
constexpr uint16_t kColumnPitch = 65;  // distance between columns
constexpr uint16_t kColumnWidth = 62;  // frame/column width
constexpr uint16_t kFrameY = 31;
constexpr uint16_t kPerformFrameHeight = 391;

// Frame rectangles {x, y, w, h} for the twelve columns, constexpr so the table stays in flash.
struct ColumnPlaces
{
    uint16_t p[kColumns][4];
    constexpr explicit ColumnPlaces(uint16_t height) : p()
    {
        for (uint8_t i = 0; i < kColumns; ++i)
        {
            p[i][0] = static_cast<uint16_t>(kColumnX0 + kColumnPitch * i);
            p[i][1] = kFrameY;
            p[i][2] = kColumnWidth;
            p[i][3] = height;
        }
    }
};

// Creates the selection frame control over the supplied column rectangles (placesCount = 12).
void initColumnFrame(strFrameData& frameData, hControl& frameControl, const ColumnPlaces& places);

// Creates the eight function-key labels and the label background strip.
void initFunctionLabels(hControl label[kFunctionButtons], hControl& bgLabel);

// Creates one Perform-style multi-line column (background, shadow, font and colours as Perform's
// value columns). x is the column centre, as in Perform.
hControl createColumnLabel(uint8_t column, uint16_t y, uint16_t height, strMultiLabelData* data);
} // namespace performUi

#endif /* INTERFACE_PERFORMUI_H_ */
