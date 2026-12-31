#ifndef MODULAR_UI_PATCHERCONTROLLER_H_
#define MODULAR_UI_PATCHERCONTROLLER_H_

// Patcher interaction state and input mapping (no drawing, no platform dependencies).
//
// Edits the authored patch model only through PatchModel::apply(); it keeps no second copy of
// the patch. Button assignments live in one place (PatcherController::handleButton) and are
// PROVISIONAL: they follow the physical key layout (arrows, Insert, Delete, Copy, Rec, Shift)
// and are expected to change with the product's interaction design.
#ifdef MODULAR_INSTRUMENT

#include "../InputEvent.h"
#include "../model/PatchModel.h"

namespace modular::ui
{
enum class PatcherMode : uint8_t
{
    kNavigate,      // arrows move the cursor, Shift+Left/Right change page
    kChooseModule,  // choosing the type to place at the cursor
    kMoveModule,    // carrying a module to a new cell (possibly on another page)
    kConnect        // choosing the endpoints of a connection
};

class PatcherController
{
  public:
    explicit PatcherController(model::PatchModel& patch);

    // Returns true when anything the screen shows has changed.
    bool handle(const input::Event& event);

    PatcherMode mode() const { return mode_; }
    uint8_t page() const { return page_; }
    uint8_t column() const { return column_; }
    uint8_t row() const { return row_; }
    uint8_t chooserIndex() const { return chooserIndex_; }
    model::ModuleId heldModule() const { return held_; }
    model::ModuleId connectSource() const { return connectSrc_; }
    // Ports selected while connecting: index among the source's outputs, and among the inputs of
    // the module under the cursor.
    uint8_t sourcePortIndex() const { return srcOutIndex_; }
    uint8_t targetPortIndex() const { return dstInIndex_; }
    bool shiftHeld() const { return shift_; }
    // Result of the most recent action, for the status line. Empty string if none.
    const char* message() const { return message_; }

    model::PatchModel& patch() { return patch_; }
    const model::PatchModel& patch() const { return patch_; }

  private:
    bool handleButton(uint8_t button, bool isRepeat);
    bool handlePot(int16_t delta);
    bool moveCursor(int dColumn, int dRow);
    bool changePage(int delta);
    void setMessage(const char* text) { message_ = text; }
    void setResult(const char* okText, model::EditResult result);
    unsigned heldBlocks() const;

    model::PatchModel& patch_;
    PatcherMode mode_ = PatcherMode::kNavigate;
    uint8_t page_ = 0;
    uint8_t column_ = 0;
    uint8_t row_ = 0;
    uint8_t chooserIndex_ = 0;
    model::ModuleId held_ = model::kInvalidModuleId;
    model::ModuleId connectSrc_ = model::kInvalidModuleId;
    uint8_t srcOutIndex_ = 0;
    uint8_t dstInIndex_ = 0;
    bool shift_ = false;
    const char* message_ = "";
};

// Number of ports of the given direction a module type has, and the n-th such port.
uint8_t countPorts(const model::ModuleTypeDescriptor& type, model::PortDirection dir);
const model::PortDescriptor* nthPort(const model::ModuleTypeDescriptor& type,
                                     model::PortDirection dir,
                                     uint8_t n);
const char* editResultText(model::EditResult result);

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_PATCHERCONTROLLER_H_ */
