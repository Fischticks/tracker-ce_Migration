#ifndef MODULAR_UI_PATCHERGRIDCONTROL_H_
#define MODULAR_UI_PATCHERGRIDCONTROL_H_

// Display control (Tracker control framework) that draws the patcher's block grid from a
// PatcherSession. Created with display.createControl<cPatcherGrid>; data = PatcherSession*.
#ifdef MODULAR_INSTRUMENT

#include "displayControls.h"

namespace modular::ui
{
class PatcherSession;
}

class cPatcherGrid : public cDisplayControl
{
  public:
    cPatcherGrid(strControlProperties* properties = nullptr);
    virtual ~cPatcherGrid() {}

    void update() override;
    void setStyle(uint32_t style) override { this->style = style; }
    void setText(const char* text) override { this->text = text; }
    void setValue(int value) override { this->value = value; }
    void setColors(const uint32_t* colors) override { this->colors = colors; }
    void setData(void* data) override { session = static_cast<modular::ui::PatcherSession*>(data); }

  private:
    modular::ui::PatcherSession* session = nullptr;
};

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_PATCHERGRIDCONTROL_H_ */
