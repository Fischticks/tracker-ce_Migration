#ifndef MODULAR_UI_PATCHERSESSION_H_
#define MODULAR_UI_PATCHERSESSION_H_

// Interaction state of the block patcher. Pure logic: no display, no platform. The Tracker page
// (PatcherPage) feeds it pad / soft-key / arrow / encoder events and draws from its accessors;
// every change to the patch goes through PatchModel::apply.
//
// Model (D-020): a module is a row of independently selectable blocks on the 4x12 pad grid. Pad
// index n is column n % 12, row n / 12 (row 0 is the top row, as in the Tracker pad map).
#ifdef MODULAR_INSTRUMENT

#include "../model/ModuleRegistry.h"
#include "../model/PatchModel.h"

#include <cstddef>
#include <cstdint>

namespace modular::ui
{

inline constexpr uint8_t kPadCount = 48;
inline constexpr uint8_t kSoftKeyCount = 8;
// Rows of the parameter list: blocks, then options, then the selected module's connections.
inline constexpr uint8_t kMaxPaneRows = 96;

enum class Arrow : uint8_t
{
    kUp,
    kDown,
    kLeft,
    kRight
};

enum class Mode : uint8_t
{
    kBrowse,     // pads select blocks / empty cells
    kChoose,     // choosing a module type to place at the selected empty cell
    kMove,       // latch: pads choose the new place of the module, Place confirms
    kConnect,    // next block pad press completes a connection
    kDisconnect, // next block pad press removes the connection to it
    kConfirmClear // Page held + Delete asked to clear the page: Clear confirms, Cancel abandons
};

struct BlockInfo
{
    bool occupied = false;
    model::ModuleId module = model::kInvalidModuleId;
    uint8_t blockIndex = 0; // index in the type's descriptor (stable identity of the block)
    uint8_t ordinal = 0;    // position among the module's present blocks (grid column offset)
    uint8_t width = 0;      // number of blocks the module currently shows
    uint8_t rowWidth = 0;   // blocks per grid row (less than width when the module wraps)
    const model::ModuleTypeDescriptor* type = nullptr;
    const model::BlockDescriptor* desc = nullptr;
};

// A connection drawn on the current page (both ends on it), in grid cells.
struct Link
{
    uint8_t fromColumn, fromRow, toColumn, toRow;
    bool touchesSelection; // one end belongs to the selected module
    bool focused;          // the connection whose strength the knob edits
};

// What Copy took: one module, or a whole page (its modules, where they sit, and the connections between
// them). Plain data with no constructor, so the owner can place it in external RAM (about 8 KB).
struct PatcherClipboard
{
    enum Kind : uint8_t { kEmpty = 0, kModule, kPage };
    // Every member is plain data WITHOUT default member initialisers: the clipboard lives in the external-RAM
    // noinit section, and an initialiser would make the compiler emit a static constructor that writes to
    // external RAM at start-up (which stopped the firmware booting). See the static_assert in PatcherPage.cpp.
    struct Slot
    {
        model::ValueKey key;
        uint8_t kind; // model::ValueKind
        float value;
    };
    struct Mod
    {
        uint16_t typeId, typeVersion;
        uint8_t slotCount;
        uint8_t column, row;
        Slot slots[model::kMaxValueSlots];
    };
    struct Con
    {
        uint8_t src, dst; // indexes into mods
        model::PortKey srcPort, dstPort;
        float strength;
        uint8_t flags;
    };
    Kind kind;
    uint8_t moduleCount;
    uint16_t connectionCount;
    char pageName[model::kPageNameCapacity];
    Mod mods[model::kMaxModules];
    Con cons[model::kMaxConnections];
};

class PatcherSession
{
  public:
    explicit PatcherSession(model::PatchModel& patch);

    // ---- input (each returns true when anything visible may have changed) ----
    bool padPressed(uint8_t pad);
    // Releasing a pad ends a hold. While a block's pad is held, pressing another block's pad
    // connects the two (output to input or parameter) - the ZOIA gesture.
    bool padReleased(uint8_t pad);
    bool softKey(uint8_t index);
    // The page button (soft key 7): while it is held the pads pick the page (pad n = page n + 1).
    bool softKeyReleased(uint8_t index);
    bool arrow(Arrow direction);
    bool encoder(int delta);
    bool insertKey(); // Shift + Insert = Home, in the module chooser
    // Delete key (as in Tracker CE): restores the focused parameter, option or connection strength to its default.
    bool resetToDefault();
    // Clipboard keys. Copy / Shift + Copy (paste) act on the selected module. Delete with a module's pad held
    // deletes the module (allowModuleDelete false: never); otherwise Delete restores defaults. With the page button
    // held the keys do nothing: soft keys 1-3 are Copy / Paste / Delete of the whole page (Delete asks Clear / Cancel).
    // The clipboard is owned by the caller (nullptr: the keys report "No clipboard").
    void setClipboard(PatcherClipboard* clipboard) { clip_ = clipboard; }
    bool copyKey();
    bool pasteKey();
    bool deleteKey(bool allowModuleDelete);
    // Page export / import (files): fill `out` from the current page (false when it is empty), or build the
    // content of `in` on the current page, which must be empty. Both set a status message.
    bool exportPage(PatcherClipboard* out);
    bool importPage(const PatcherClipboard& in);

    // ---- state ----
    Mode mode() const { return mode_; }
    uint8_t page() const { return page_; }
    model::ModuleId selectedModule() const { return selected_; }
    uint8_t focusedBlock() const { return focus_; }
    // Index into the patch's connection table of the connection row that has focus, or -1.
    int focusedConnection() const;
    bool holding() const { return heldPad_ != 0xFF; }
    bool pageSelecting() const { return pageSelect_; }
    // The fine key (Shift) is held: knob steps become a tenth of their size on large ranges.
    void setFine(bool fine) { fine_ = fine; }
    bool fine() const { return fine_; }
    bool pageHasModules(uint8_t page) const;
    bool hasCursor() const { return cursorValid_; }
    uint8_t cursorColumn() const { return cursorColumn_; }
    uint8_t cursorRow() const { return cursorRow_; }
    // Incremented on every change that may alter what is drawn.
    uint32_t revision() const { return revision_; }
    // Forgets selection, cursor and modes after the patch was replaced wholesale (project load / new).
    void resetForNewPatch();

    // ---- grid ----
    BlockInfo blockAt(uint8_t column, uint8_t row) const;
    // 0 empty cell, 1 block, 2 block of the selected module / valid target, 3 focused / source.
    uint8_t padLevel(uint8_t pad) const;
    // Short value text for a parameter block ("" for connection blocks).
    bool blockValueText(const BlockInfo& block, char* out, size_t size) const;
    // True when the block has at least one connection (output, input, or a CV-driven parameter).
    bool blockConnected(const BlockInfo& block) const;
    // The i-th connection of the patch, if both ends are on the current page.
    bool link(uint16_t connectionIndex, Link* out) const;

    // ---- soft keys ----
    const char* softKeyLabel(uint8_t index) const;

    // ---- pane (list under the grid) ----
    const char* paneTitle() const;
    uint8_t paneRowCount() const;
    void paneRow(uint8_t row, char* name, size_t nameSize, char* value, size_t valueSize) const;
    int8_t paneCursor() const; // row to highlight, -1 none
    const char* statusLine() const;

    uint8_t chooserIndex() const { return chooser_; }

    // What the selected module can export through soft key 6 (Browse mode): 0 nothing, 1 a recorded loop (Looper,
    // CV Loop), 2 a sample pool slot (Sampler).
    enum ExportKind : uint8_t { kExportNone = 0, kExportLoop = 1, kExportSample = 2 };
    uint8_t exportKind() const;

  private:
    const model::ModuleTypeDescriptor* typeOf(model::ModuleId id) const;
    bool endpointCell(model::ModuleId module, model::PortKey port, uint8_t* page, uint8_t* column,
                      uint8_t* row) const;
    void setMessage(const char* text);
    void setResult(const char* okText, model::EditResult result);
    void touch() { ++revision_; }
    void clearSelection();
    void peerText(model::ModuleId module, const model::BlockDescriptor& block, char* out,
                  size_t size) const;
    void describeBlock(model::ModuleId module, uint8_t block, char* out, size_t size) const;

    // Parameter-list rows.
    struct RowRef
    {
        enum Kind : uint8_t { kNone, kBlock, kOption, kConnection } kind = kNone;
        uint8_t index = 0;      // block index, option ordinal, or connection-table index
    };
    RowRef rowRef(uint8_t row) const;
    int rowOfConnection(int connectionIndex) const;
    bool holdConnect(const BlockInfo& target);
    bool setStrength(int connectionIndex, float strength);
    bool deleteConnectionRow();

    bool placeChosenModule();
    bool beginLink(Mode mode);
    bool finishLink(const BlockInfo& target);
    bool moveTarget(uint8_t column, uint8_t row);
    bool confirmMove();
    uint8_t widthOf(model::ModuleId id) const;
    uint8_t rowOfBlock(model::ModuleId id, uint8_t block) const;
    // Origin cell of the selected module if the focused block lands on (column, row).
    bool moveOrigin(uint8_t column, uint8_t row, uint8_t* originColumn, uint8_t* originRow) const;
    void repairSelection();
    bool deleteSelected();
    bool setPage(uint8_t page);
    bool copyModule();
    bool copyPage();
    bool fillFromPage(PatcherClipboard& c);
    bool pasteModule();
    bool pastePage();
    bool buildPage(const PatcherClipboard& c);
    bool askClearPage();
    bool clearPage();
    void rollback(const model::ModuleId* added, uint8_t count);

    model::PatchModel& patch_;
    Mode mode_ = Mode::kBrowse;
    uint8_t page_ = 0;
    model::ModuleId selected_ = model::kInvalidModuleId;
    uint8_t focus_ = 0; // focused block (pad highlight); follows row_ while row_ is a block row
    uint8_t row_ = 0;   // parameter-list row
    uint8_t heldPad_ = 0xFF;
    model::ModuleId heldModule_ = model::kInvalidModuleId;
    uint8_t heldBlock_ = 0;
    bool cursorValid_ = false;
    uint8_t cursorColumn_ = 0;
    uint8_t cursorRow_ = 0;
    bool fine_ = false;
    bool pageSelect_ = false; // the page button is held: pads pick the page
    uint8_t chooser_ = 0;
    PatcherClipboard* clip_ = nullptr;
    bool moveValid_ = false; // a target pad has been chosen in Move mode
    uint8_t moveColumn_ = 0; // the pad pressed: where the focused block goes
    uint8_t moveRow_ = 0;
    model::ModuleId linkModule_ = model::kInvalidModuleId;
    uint8_t linkBlock_ = 0;
    uint32_t revision_ = 1;
    char message_[56] = {};
    mutable char pageLabel_[12] = {};
};

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_UI_PATCHERSESSION_H_ */
