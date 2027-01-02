#ifndef MODULAR_UI_SCOPEVIEW_H_
#define MODULAR_UI_SCOPEVIEW_H_

// The oscilloscope picture of the Master page: a display control that joins the captured points with a smooth,
// monotone curve (no overshoot, flat parts stay flat) and draws a graticule whose outer lines are full scale.
// (The waveform control of the sample pages drops the points of flat runs, which turns a square wave into a
// triangle, and is limited to one point per pixel.)
#ifdef MODULAR_INSTRUMENT

#include "displayControls.h"
#include "../master/MasterChain.h"

class cScopeView : public cDisplayControl
{
  public:
    cScopeView(strControlProperties* properties);
    ~cScopeView() override {}

    void update() override;
    void setStyle(uint32_t style) override { this->style = style; }
    void setText(const char*) override {}
    void setValue(int v) override { value = v; }
    void setColors(const uint32_t* c) override { colors = c; }
    void setData(void* data) override { image = static_cast<modular::master::ScopeImage*>(data); }

  private:
    const modular::master::ScopeImage* image = nullptr;
};

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_SCOPEVIEW_H_ */
