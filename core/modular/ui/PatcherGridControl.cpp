#include "PatcherGridControl.h"

#ifdef MODULAR_INSTRUMENT

#include "ControlCanvas.h"
#include "PatcherGridView.h"
#include "PatcherSession.h"
#include "display.h"

using namespace modular::ui;

cPatcherGrid::cPatcherGrid(strControlProperties* properties)
  : cDisplayControl(controlIdPatcherGrid, 1)
{
    if (properties == nullptr)
    {
        return;
    }
    style = properties->style;
    setData(properties->data);
}

// Colours come from the active Tracker theme, so the grid follows theme changes.
static GridColors themeColors()
{
    const Theme& t = display.getTheme();
    GridColors k = defaultGridColors();
    k.gridLine = t.frameColors[1];
    k.blockFill = t.editBoxColors[3];
    k.blockSelected = t.activeListColors[2];
    k.moduleFrame = t.activeListColors[2];
    k.moduleFrameSelected = t.activeListColors[0];
    k.focus = t.frameColors[0];
    k.text = t.activeListColors[4];
    k.textDim = t.activeListColors[4];
    k.linkActive = t.greenFrameColors[0];
    k.target = t.greenFrameColors[0];
    k.input = t.greenFrameColors[0];
    return k;
}

void cPatcherGrid::update()
{
    if (session == nullptr)
    {
        return;
    }
    ControlCanvas canvas;
    drawGrid(*session, canvas, themeColors());
}

#endif // MODULAR_INSTRUMENT
