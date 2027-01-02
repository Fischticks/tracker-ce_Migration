#ifndef MODULAR_PAGES_PATCHERPAGE_H_
#define MODULAR_PAGES_PATCHERPAGE_H_

// The Patcher: the Params-page slot of the Tracker shell in a MODULAR_INSTRUMENT build.
//   Pads        select blocks / empty cells (pad n = column n % 12, row n / 12)
//   Screen      4x12 block grid, selected module's parameter list, status line
//   Soft keys   Add / Move / Delete / Connect / Discon. / Page -, Page +
//   Arrows      previous / next block (parameter) of the selected module
//   Encoder     edits the focused parameter
// All interaction state lives in ui::PatcherSession (host-tested); this class only wires it to the
// Tracker controls, input and pad LEDs.
#ifdef MODULAR_INSTRUMENT

#include "../ui/PatcherSession.h"
#include "core/modulesBase.h"
#include "paramValueList.h"

namespace modular::pages
{

class PatcherPage : public ModuleBase
{
  public:
    PatcherPage();

    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override;

    // Input entry points (static handlers forward here).
    void onPad(uint8_t pad);
    void onPadRelease(uint8_t pad);
    void onSoftKey(uint8_t index);
    void onFine(bool fine);
    void onSoftKeyRelease(uint8_t index);
    void onArrow(ui::Arrow direction);
    void onEncoder(int16_t delta);
    void onDelete();
    void onCopy();
    void onInsert();
    void onToggleInteraction();
    // Soft keys 6 / 7 (Browse mode): export the current page to a file, import a page file onto the current page.
    void exportPageFile();
    void importPageFile();
    void applyImportedPage(); // builds the page just read from a file on the current page
    // The patch was replaced (File page: Open or New); selection and cursor refer to old modules.
    void notifyPatchReplaced() { resetPending = true; }

  private:
    static constexpr uint8_t kMaxRows = ui::kMaxPaneRows;
    static constexpr uint8_t kVisibleRows = 6;

    void refresh();
    void applyPadLeds();
    void showMode();
    void releaseUiButton();

    ui::PatcherSession session;
    uint32_t shownRevision = 0;
    bool resetPending = false;
    bool interaction = false; // Interaction mode (Record key); Edit mode otherwise

    hControl bgLabel = -1;
    hControl softLabel[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl grid = -1;
    hControl pane = -1;
    hControl paneTitle = -1;
    hControl statusBox = -1;

    strParamValueList list{};
    // The row texts live in external RAM (see PatcherPage.cpp), not in this object.
    char pageText[16] = {};
    char labelShown[8][12] = {};
};

// The one Patcher page (Interface::modules[] slot for the Params button).
extern PatcherPage patcher;

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_PAGES_PATCHERPAGE_H_ */
