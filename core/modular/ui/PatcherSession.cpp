#include "PatcherSession.h"

#ifdef MODULAR_INSTRUMENT

#include <cmath>
#include <cstdio>
#include <cstring>

namespace modular::ui
{

using namespace model;

namespace
{

const char* resultText(EditResult r)
{
    switch (r)
    {
        case EditResult::kPlacementOutOfGrid: return "Does not fit: past the end of the row";
        case EditResult::kPlacementOverlap: return "Does not fit: cells in use";
        case EditResult::kModelFull: return "Patch is full";
        case EditResult::kWrongDirection: return "Connect an output to an input";
        case EditResult::kDuplicateConnection: return "Already connected";
        case EditResult::kNoSuchConnection: return "Not connected";
        case EditResult::kNoSuchPage: return "No such page";
        default: return "Edit rejected";
    }
}

int decimalsFor(float step)
{
    return step >= 1.0f ? 0 : (step >= 0.1f ? 1 : 2);
}

// MIDI note number as a name, C4 = 60 (for example "C4", "F#2").
void writeNoteName(char* out, size_t size, int note)
{
    static const char* const kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    note = note < 0 ? 0 : (note > 127 ? 127 : note);
    snprintf(out, size, "%s%d", kNames[note % 12], note / 12 - 1);
}

// Decimals to show for a value: the step's own, plus as many more (up to 3) as fine edits need.
int decimalsForValue(float step, float v)
{
    int d = decimalsFor(step);
    while (d < 3)
    {
        const float scale = std::pow(10.0f, static_cast<float>(d));
        if (std::fabs(v * scale - std::round(v * scale)) < 0.02f)
        {
            break;
        }
        ++d;
    }
    return d;
}

} // namespace

PatcherSession::PatcherSession(PatchModel& patch)
  : patch_(patch)
{
}

void PatcherSession::resetForNewPatch()
{
    mode_ = Mode::kBrowse;
    page_ = 0;
    selected_ = kInvalidModuleId;
    focus_ = 0;
    row_ = 0;
    cursorValid_ = false;
    moveValid_ = false;
    pageSelect_ = false;
    touch();
}

const ModuleTypeDescriptor* PatcherSession::typeOf(ModuleId id) const
{
    const ModuleRecord* m = patch_.findModule(id);
    return (m != nullptr) ? findModuleType(m->type) : nullptr;
}

void PatcherSession::setMessage(const char* text)
{
    snprintf(message_, sizeof(message_), "%s", text);
    touch();
}

void PatcherSession::setResult(const char* okText, EditResult result)
{
    setMessage(result == EditResult::kOk ? okText : resultText(result));
}

void PatcherSession::clearSelection()
{
    selected_ = kInvalidModuleId;
    focus_ = 0;
    row_ = 0;
    cursorValid_ = false;
}

// ------------------------------------------------------------------------------------ grid

BlockInfo PatcherSession::blockAt(uint8_t column, uint8_t row) const
{
    BlockInfo info;
    ModuleId id = patch_.moduleAtCell(page_, column, row);
    if (id == kInvalidModuleId)
    {
        return info;
    }
    LayoutEntry le;
    const ModuleTypeDescriptor* t = typeOf(id);
    if (t == nullptr || t->blocks == nullptr || !patch_.getLayout(id, &le))
    {
        return info;
    }
    const int ord = wrapOrdinalAt(le.column, le.row, widthOf(id), column, row);
    const int bi = ord < 0 ? -1 : blockAtOrdinal(patch_.findModule(id), *t, static_cast<uint8_t>(ord));
    if (bi < 0)
    {
        return info;
    }
    info.occupied = true;
    info.module = id;
    info.ordinal = static_cast<uint8_t>(ord);
    info.width = widthOf(id);
    info.rowWidth = static_cast<uint8_t>(wrapRowWidth(le.column, info.width));
    info.blockIndex = static_cast<uint8_t>(bi);
    info.type = t;
    info.desc = &t->blocks[info.blockIndex];
    return info;
}

uint8_t PatcherSession::widthOf(ModuleId id) const
{
    const ModuleTypeDescriptor* t = typeOf(id);
    return t != nullptr ? presentBlockCount(patch_.findModule(id), *t) : 0;
}

uint8_t PatcherSession::rowOfBlock(ModuleId id, uint8_t block) const
{
    const ModuleTypeDescriptor* t = typeOf(id);
    const int o = t != nullptr ? blockOrdinal(patch_.findModule(id), *t, block) : -1;
    return o < 0 ? 0 : static_cast<uint8_t>(o);
}

// After an option change the layout may differ: keep the focus on a block that exists and the
// list row inside the list.
void PatcherSession::repairSelection()
{
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return;
    }
    if (!blockPresent(patch_.findModule(selected_), *t, focus_))
    {
        const int b = blockAtOrdinal(patch_.findModule(selected_), *t, 0);
        focus_ = b < 0 ? 0 : static_cast<uint8_t>(b);
    }
    const uint8_t n = paneRowCount();
    if (n > 0 && row_ >= n)
    {
        row_ = static_cast<uint8_t>(n - 1);
    }
}

bool PatcherSession::blockValueText(const BlockInfo& block, char* out, size_t size) const
{
    out[0] = '\0';
    if (!block.occupied || block.desc->role != BlockRole::kParameter)
    {
        return false;
    }
    const ValueDescriptor* vd = findValue(*block.type, block.desc->key);
    float v = 0.0f;
    if (vd == nullptr || !patch_.getValue(block.module, block.desc->key, &v))
    {
        return false;
    }
    if (vd->choices != nullptr)
    {
        int idx = static_cast<int>(v + 0.5f);
        idx = idx < 0 ? 0 : (idx >= vd->choiceCount ? vd->choiceCount - 1 : idx);
        snprintf(out, size, "%s", vd->choices[idx]);
    }
    else
    {
        snprintf(out, size, "%.*f%s", decimalsForValue(vd->step, v), static_cast<double>(v), vd->unit);
    }
    return true;
}

bool PatcherSession::blockConnected(const BlockInfo& block) const
{
    if (!block.occupied)
    {
        return false;
    }
    const uint16_t port = blockPort(*block.desc);
    if (port == 0)
    {
        return false;
    }
    for (uint16_t i = 0; i < patch_.connectionCount(); ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        if ((c.srcModule == block.module && c.srcPort == port && blockIsSource(*block.desc)) ||
            (c.dstModule == block.module && c.dstPort == port && blockIsDestination(*block.desc)))
        {
            return true;
        }
    }
    return false;
}

bool PatcherSession::endpointCell(ModuleId module, PortKey port, uint8_t* page, uint8_t* column,
                                  uint8_t* row) const
{
    const ModuleTypeDescriptor* t = typeOf(module);
    LayoutEntry le;
    if (t == nullptr || !patch_.getLayout(module, &le))
    {
        return false;
    }
    int b = findBlockForPort(*t, port);
    const int o = b < 0 ? -1 : blockOrdinal(patch_.findModule(module), *t, static_cast<uint8_t>(b));
    if (o < 0)
    {
        return false;
    }
    *page = le.page;
    return wrapCellOf(le.column, le.row, widthOf(module), static_cast<unsigned>(o), column, row);
}

bool PatcherSession::link(uint16_t index, Link* out) const
{
    if (index >= patch_.connectionCount())
    {
        return false;
    }
    const ConnectionRecord& c = patch_.connectionAt(index);
    uint8_t p1, c1, r1, p2, c2, r2;
    if (!endpointCell(c.srcModule, c.srcPort, &p1, &c1, &r1) ||
        !endpointCell(c.dstModule, c.dstPort, &p2, &c2, &r2) || p1 != page_ || p2 != page_)
    {
        return false;
    }
    *out = Link{ c1, r1, c2, r2,
                 selected_ != kInvalidModuleId &&
                   (c.srcModule == selected_ || c.dstModule == selected_),
                 static_cast<int>(index) == focusedConnection() };
    return true;
}

uint8_t PatcherSession::padLevel(uint8_t pad) const
{
    if (pad >= kPadCount)
    {
        return 0;
    }
    if (pageSelect_)
    {
        return pad == page_ ? 3 : (pageHasModules(pad) ? 2 : 0);
    }
    const uint8_t column = pad % kGridColumns, row = pad / kGridColumns;
    BlockInfo b = blockAt(column, row);

    switch (mode_)
    {
        case Mode::kChoose:
        {
            if (cursorValid_ && column == cursorColumn_ && row == cursorRow_)
            {
                return 3;
            }
            const ModuleTypeDescriptor* t = catalogDisplayAt(chooser_);
            if (cursorValid_ && t != nullptr && !b.occupied &&
                ((wrapCellMask(cursorColumn_, cursorRow_, presentBlockCount(nullptr, *t)) >> pad) & 1u) != 0)
            {
                return 2;
            }
            return b.occupied ? 1 : 0;
        }
        case Mode::kConnect:
        case Mode::kDisconnect:
        {
            if (!b.occupied)
            {
                return 0;
            }
            if (b.module == linkModule_ && b.blockIndex == linkBlock_)
            {
                return 3;
            }
            const ModuleTypeDescriptor* st = typeOf(linkModule_);
            if (st != nullptr && st->blocks != nullptr)
            {
                const BlockDescriptor& lb = st->blocks[linkBlock_];
                if (blockIsSource(lb) ? blockIsDestination(*b.desc) : blockIsSource(*b.desc))
                {
                    return 2;
                }
            }
            return 1;
        }
        case Mode::kMove:
        {
            if (moveValid_)
            {
                if (row == moveRow_ && column == moveColumn_)
                {
                    return 3;
                }
                uint8_t oc, orow;
                if (moveOrigin(moveColumn_, moveRow_, &oc, &orow) &&
                    ((wrapCellMask(oc, orow, widthOf(selected_)) >> pad) & 1u) != 0 &&
                    !(b.occupied && b.module != selected_))
                {
                    return 2;
                }
            }
            return b.occupied ? 1 : 0;
        }
        case Mode::kBrowse:
        default:
            break;
    }
    if (!b.occupied)
    {
        return (cursorValid_ && column == cursorColumn_ && row == cursorRow_) ? 2 : 0;
    }
    if (b.module == selected_)
    {
        return b.blockIndex == focus_ ? 3 : 2;
    }
    return 1;
}

// ---------------------------------------------------------------------------------- input

bool PatcherSession::padPressed(uint8_t pad)
{
    if (pad >= kPadCount)
    {
        return false;
    }
    if (mode_ == Mode::kConfirmClear)
    {
        return false; // answer with the soft keys
    }
    if (pageSelect_)
    {
        return setPage(pad);
    }
    const uint8_t column = pad % kGridColumns, row = pad / kGridColumns;
    const BlockInfo b = blockAt(column, row);

    if (mode_ != Mode::kBrowse)
    {
        heldPad_ = 0xFF;
    }

    switch (mode_)
    {
        case Mode::kBrowse:
            message_[0] = '\0';
            if (b.occupied)
            {
                // Holding one block and pressing another connects them.
                if (heldPad_ != 0xFF && heldPad_ != pad && heldModule_ != kInvalidModuleId)
                {
                    return holdConnect(b);
                }
                selected_ = b.module;
                focus_ = b.blockIndex;
                row_ = b.ordinal;
                cursorValid_ = false;
                heldPad_ = pad;
                heldModule_ = b.module;
                heldBlock_ = b.blockIndex;
            }
            else
            {
                heldPad_ = 0xFF;
                selected_ = kInvalidModuleId;
                focus_ = 0;
                row_ = 0;
                cursorValid_ = true;
                cursorColumn_ = column;
                cursorRow_ = row;
            }
            touch();
            return true;
        case Mode::kChoose:
            if (b.occupied)
            {
                setMessage("Cell in use: choose an empty pad");
            }
            else
            {
                cursorColumn_ = column;
                cursorRow_ = row;
                message_[0] = '\0';
                touch();
            }
            return true;
        case Mode::kMove: return moveTarget(column, row);
        case Mode::kConnect:
        case Mode::kDisconnect:
            if (!b.occupied || (!blockIsSource(*b.desc) && !blockIsDestination(*b.desc)))
            {
                setMessage("Press an input, output or CV-capable parameter block");
                return true;
            }
            return finishLink(b);
        case Mode::kConfirmClear: return false;
    }
    return false;
}

bool PatcherSession::padReleased(uint8_t pad)
{
    if (pageSelect_)
    {
        return false;
    }
    if (pad == heldPad_)
    {
        heldPad_ = 0xFF;
        return false;
    }
    return false;
}

int PatcherSession::focusedConnection() const
{
    if (mode_ != Mode::kBrowse || selected_ == kInvalidModuleId)
    {
        return -1;
    }
    RowRef r = rowRef(row_);
    return r.kind == RowRef::kConnection ? r.index : -1;
}

// Rows of the parameter list for the selected module: its blocks, its options, then every
// connection that touches it (up to kMaxPaneRows in total).
PatcherSession::RowRef PatcherSession::rowRef(uint8_t row) const
{
    RowRef ref;
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return ref;
    }
    const uint8_t width = widthOf(selected_);
    if (row < width)
    {
        ref.kind = RowRef::kBlock;
        ref.index = static_cast<uint8_t>(blockAtOrdinal(patch_.findModule(selected_), *t, row));
        return ref;
    }
    uint8_t next = width;
    for (uint8_t v = 0; v < t->valueCount && next < kMaxPaneRows; ++v)
    {
        if (t->values[v].kind == ValueKind::kOption)
        {
            if (row == next)
            {
                ref.kind = RowRef::kOption;
                ref.index = v;
                return ref;
            }
            ++next;
        }
    }
    for (uint16_t i = 0; i < patch_.connectionCount() && next < kMaxPaneRows; ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        if (c.srcModule == selected_ || c.dstModule == selected_)
        {
            if (row == next)
            {
                ref.kind = RowRef::kConnection;
                ref.index = static_cast<uint8_t>(i);
                return ref;
            }
            ++next;
        }
    }
    return ref;
}

int PatcherSession::rowOfConnection(int connectionIndex) const
{
    for (uint8_t r = 0; r < paneRowCount(); ++r)
    {
        RowRef ref = rowRef(r);
        if (ref.kind == RowRef::kConnection && ref.index == connectionIndex)
        {
            return r;
        }
    }
    return -1;
}

bool PatcherSession::holdConnect(const BlockInfo& target)
{
    const ModuleTypeDescriptor* ht = typeOf(heldModule_);
    if (ht == nullptr || heldBlock_ >= ht->blockCount)
    {
        return false;
    }
    const BlockDescriptor& hb = ht->blocks[heldBlock_];
    const BlockDescriptor& tb = *target.desc;
    const bool heldIsSource = blockIsSource(hb);
    if (!(heldIsSource ? blockIsDestination(tb) : (blockIsSource(tb) && blockIsDestination(hb))))
    {
        setMessage(heldIsSource ? "Connect an output to an input or CV parameter"
                                : "Hold an output, press an input (or the reverse)");
        return true;
    }
    ConnectionRecord c;
    c.srcModule = heldIsSource ? heldModule_ : target.module;
    c.srcPort = heldIsSource ? blockPort(hb) : blockPort(tb);
    c.dstModule = heldIsSource ? target.module : heldModule_;
    c.dstPort = heldIsSource ? blockPort(tb) : blockPort(hb);
    c.strength = 1.0f;
    Edit edit;
    edit.kind = EditKind::kConnect;
    edit.connection = c;
    EditResult r = patch_.apply(edit);
    selected_ = heldModule_;
    focus_ = heldBlock_;
    row_ = rowOfBlock(heldModule_, heldBlock_);
    cursorValid_ = false;
    if (r == EditResult::kOk || r == EditResult::kDuplicateConnection)
    {
        // Focus the connection so the knob sets its strength.
        for (uint16_t i = patch_.connectionCount(); i-- > 0;)
        {
            const ConnectionRecord& e = patch_.connectionAt(i);
            if (e.srcModule == c.srcModule && e.srcPort == c.srcPort &&
                e.dstModule == c.dstModule && e.dstPort == c.dstPort)
            {
                int rr = rowOfConnection(i);
                if (rr >= 0)
                {
                    row_ = static_cast<uint8_t>(rr);
                }
                break;
            }
        }
        char text[56];
        if (r == EditResult::kOk)
        {
            snprintf(text, sizeof(text), "Connected. Knob: strength");
        }
        else
        {
            snprintf(text, sizeof(text), "Already connected. Knob: strength");
        }
        setMessage(text);
    }
    else
    {
        setMessage(resultText(r));
    }
    return true;
}

bool PatcherSession::setStrength(int connectionIndex, float strength)
{
    if (connectionIndex < 0 || connectionIndex >= patch_.connectionCount())
    {
        return false;
    }
    Edit edit;
    edit.kind = EditKind::kSetStrength;
    edit.connection = patch_.connectionAt(static_cast<uint16_t>(connectionIndex));
    edit.connection.strength = strength;
    if (patch_.apply(edit) != EditResult::kOk)
    {
        return false;
    }
    touch();
    return true;
}

bool PatcherSession::deleteConnectionRow()
{
    const int ci = focusedConnection();
    if (ci < 0)
    {
        return false;
    }
    Edit edit;
    edit.kind = EditKind::kDisconnect;
    edit.connection = patch_.connectionAt(static_cast<uint16_t>(ci));
    if (patch_.apply(edit) == EditResult::kOk)
    {
        const uint8_t n = paneRowCount();
        if (row_ >= n && n > 0)
        {
            row_ = static_cast<uint8_t>(n - 1);
        }
        setMessage("Connection removed");
    }
    return true;
}

bool PatcherSession::pageHasModules(uint8_t page) const
{
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch_.moduleIdAtSlot(slot);
        LayoutEntry le;
        if (id != kInvalidModuleId && patch_.getLayout(id, &le) && le.page == page)
        {
            return true;
        }
    }
    return false;
}

bool PatcherSession::softKeyReleased(uint8_t index)
{
    if (index == 7 && pageSelect_)
    {
        pageSelect_ = false;
        message_[0] = '\0';
        touch();
        return true;
    }
    return false;
}

bool PatcherSession::softKey(uint8_t index)
{
    if (index == 7 && mode_ != Mode::kConfirmClear)
    {
        pageSelect_ = true;
        heldPad_ = 0xFF;
        message_[0] = '\0';
        touch();
        return true;
    }
    if (pageSelect_ && mode_ == Mode::kBrowse)
    {
        // Page actions: while the page button is held soft keys 1-3 are Copy, Paste and Delete.
        if (clip_ == nullptr && index <= 1)
        {
            setMessage("No clipboard");
            return true;
        }
        switch (index)
        {
            case 0: return copyPage();
            case 1:
                if (clip_->kind == PatcherClipboard::kEmpty)
                {
                    setMessage("Nothing copied yet");
                    return true;
                }
                return pastePage();
            case 2: return askClearPage();
            default: return false;
        }
    }
    if (index == 6)
    {
        return false;
    }
    if (mode_ != Mode::kBrowse)
    {
        if (index == 2)
        {
            mode_ = Mode::kBrowse;
            moveValid_ = false;
            setMessage("Cancelled");
            return true;
        }
        if (mode_ == Mode::kConfirmClear && index == 0)
        {
            return clearPage();
        }
        if (mode_ == Mode::kChoose && index == 0)
        {
            return placeChosenModule();
        }
        if (mode_ == Mode::kMove && index == 0)
        {
            return confirmMove();
        }
        return false;
    }
    switch (index)
    {
        case 0:
            if (!cursorValid_)
            {
                setMessage("Press an empty pad first");
                return true;
            }
            mode_ = Mode::kChoose;
            message_[0] = '\0';
            touch();
            return true;
        case 1:
            if (selected_ == kInvalidModuleId)
            {
                setMessage("Select a module block first");
                return true;
            }
            mode_ = Mode::kMove;
            moveValid_ = false;
            setMessage("Press pads to position the block, then Place");
            return true;
        case 2: return focusedConnection() >= 0 ? deleteConnectionRow() : deleteSelected();
        case 3: return beginLink(Mode::kConnect);
        case 4: return beginLink(Mode::kDisconnect);
        default: return false;
    }
}

bool PatcherSession::arrow(Arrow direction)
{
    if (mode_ == Mode::kConfirmClear)
    {
        return false;
    }
    if (pageSelect_)
    {
        return false;
    }
    const int step = (direction == Arrow::kUp || direction == Arrow::kLeft) ? -1 : +1;
    if (mode_ == Mode::kChoose)
    {
        int n = catalogCount();
        int next = static_cast<int>(chooser_) + step;
        if (fine_ && (direction == Arrow::kUp || direction == Arrow::kDown) && n > 0)
        {
            // Shift + Up / Down: jump between the categories (Up goes to the start of this category first)
            const int current = static_cast<int>(catalogDisplayCategory(chooser_));
            if (step > 0)
            {
                next = chooser_;
                for (int c = current + 1; c < static_cast<int>(ModuleCategory::kCount); ++c)
                {
                    const int first = categoryFirstPosition(static_cast<ModuleCategory>(c));
                    if (first > chooser_)
                    {
                        next = first;
                        break;
                    }
                }
            }
            else
            {
                const int first = categoryFirstPosition(static_cast<ModuleCategory>(current));
                if (chooser_ > first)
                {
                    next = first;
                }
                else if (current > 0)
                {
                    next = categoryFirstPosition(static_cast<ModuleCategory>(current - 1));
                }
                else
                {
                    next = 0;
                }
            }
        }
        if (n > 0)
        {
            chooser_ = static_cast<uint8_t>(next < 0 ? 0 : (next >= n ? n - 1 : next));
        }
        touch();
        return true;
    }
    if (selected_ == kInvalidModuleId)
    {
        return false;
    }
    const int rows = paneRowCount();
    if (rows == 0)
    {
        return false;
    }
    int next = static_cast<int>(row_) + step;
    next = next < 0 ? 0 : (next >= rows ? rows - 1 : next);
    if (next == row_)
    {
        return false;
    }
    row_ = static_cast<uint8_t>(next);
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t != nullptr && row_ < widthOf(selected_))
    {
        focus_ = static_cast<uint8_t>(blockAtOrdinal(patch_.findModule(selected_), *t, row_));
    }
    touch();
    return true;
}

// Shift + Insert (Home): back to the top of the module list while choosing a module.
bool PatcherSession::insertKey()
{
    if (!fine_ || mode_ != Mode::kChoose)
    {
        return false;
    }
    chooser_ = 0;
    touch();
    return true;
}

bool PatcherSession::encoder(int delta)
{
    if (delta == 0 || pageSelect_)
    {
        return false;
    }
    if (mode_ == Mode::kChoose)
    {
        return arrow(delta > 0 ? Arrow::kDown : Arrow::kUp);
    }
    if (mode_ != Mode::kBrowse || selected_ == kInvalidModuleId)
    {
        return false;
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return false;
    }
    const RowRef ref = rowRef(row_);
    if (ref.kind == RowRef::kConnection)
    {
        const ConnectionRecord& c = patch_.connectionAt(ref.index);
        // Strength is shown in volts and stored as the gain: 1.00 V is a full-strength (unity)
        // connection, +-10.00 V is ten times that. The knob moves 0.01 V, with the fine key 1 V.
        const float stepV = fine_ ? 1.0f : 0.01f;
        float next = std::round((c.strength + static_cast<float>(delta) * stepV) * 100.0f) / 100.0f;
        next = next < -kMaxStrength ? -kMaxStrength : (next > kMaxStrength ? kMaxStrength : next);
        return next != c.strength && setStrength(ref.index, next);
    }
    const ValueDescriptor* vd = nullptr;
    if (ref.kind == RowRef::kBlock && t->blocks[ref.index].role == BlockRole::kParameter)
    {
        vd = findValue(*t, t->blocks[ref.index].key);
    }
    else if (ref.kind == RowRef::kOption)
    {
        vd = &t->values[ref.index];
    }
    float v = 0.0f;
    if (vd == nullptr || !patch_.getValue(selected_, vd->key, &v))
    {
        return false;
    }
    float next;
    if (t->typeId == 0x11 && vd->key == 1) // Osc frequency
    {
        // Slow turning (one detent per event) moves 0.1 Hz, faster turning moves 1 Hz per detent, and Shift moves
        // 100 Hz per detent. Each result snaps to its step, so 440 + one Shift detent is 500.
        const int magnitude = delta < 0 ? -delta : delta;
        const float step = fine_ ? 100.0f : (magnitude == 1 ? 0.1f : 1.0f);
        next = v + static_cast<float>(delta) * step;
        next = std::round(next / step) * step;
        next = std::round(next * 10.0f) / 10.0f; // no 0.1 Hz noise from float steps
    }
    else if (vd->law == ValueLaw::kExp && vd->kind == ValueKind::kParameter)
    {
        // 1/200 of the range per detent (1/2000 while the fine key is held), rounded to three
        // (four) significant digits.
        next = normToValue(*vd, valueToNorm(*vd, v) + static_cast<float>(delta) * (fine_ ? 0.0005f : 0.005f));
        const float mag = std::pow(10.0f, std::floor(std::log10(next)) - (fine_ ? 3.0f : 2.0f));
        next = std::round(next / mag) * mag;
    }
    else if (fine_ && vd->kind == ValueKind::kParameter && (vd->maxValue - vd->minValue) >= 20.0f * vd->step)
    {
        // A large linear range: a tenth of the step while the fine key is held.
        const float fineStep = vd->step * 0.1f;
        next = v + static_cast<float>(delta) * fineStep;
        next = vd->minValue + std::round((next - vd->minValue) / fineStep) * fineStep;
    }
    else
    {
        // A very large linear range (an oscillator's Hz): slow turning moves one step, and faster turning
        // (a larger delta per event) jumps progressively further.
        float d = static_cast<float>(delta);
        const bool wide = vd->kind == ValueKind::kParameter && (vd->maxValue - vd->minValue) >= 1000.0f * vd->step &&
                          vd->step >= 1.0f;
        if (wide)
        {
            d *= std::fabs(d);
        }
        next = v + d * vd->step;
        // Whole-unit ranges snap to whole units (a range that starts at 27.5 Hz still steps 440, 441, ...).
        next = wide ? std::round(next / vd->step) * vd->step
                    : vd->minValue + std::round((next - vd->minValue) / vd->step) * vd->step;
    }
    next = next < vd->minValue ? vd->minValue : (next > vd->maxValue ? vd->maxValue : next);
    if (next == v)
    {
        return false;
    }
    Edit edit;
    edit.kind = EditKind::kSetValue;
    edit.moduleId = selected_;
    edit.key = vd->key;
    edit.value = next;
    const uint16_t linksBefore = patch_.connectionCount();
    const EditResult r = patch_.apply(edit);
    if (r != EditResult::kOk)
    {
        setMessage(resultText(r)); // e.g. an option that adds blocks needs free cells to its right
        return true;
    }
    if (vd->kind == ValueKind::kOption)
    {
        // Keep the cursor on the option that was edited: the blocks above it may have changed.
        uint8_t optionOrdinal = 0;
        for (uint8_t v = 0; v < t->valueCount && &t->values[v] != vd; ++v)
        {
            optionOrdinal += t->values[v].kind == ValueKind::kOption ? 1 : 0;
        }
        row_ = static_cast<uint8_t>(widthOf(selected_) + optionOrdinal);
        repairSelection();
        const unsigned dropped = linksBefore - patch_.connectionCount();
        if (dropped > 0)
        {
            char text[56];
            snprintf(text, sizeof(text), "%u connection%s removed with the hidden block%s", dropped,
                     dropped == 1 ? "" : "s", dropped == 1 ? "" : "s");
            setMessage(text);
            return true;
        }
    }
    touch();
    return true;
}

bool PatcherSession::resetToDefault()
{
    if (mode_ != Mode::kBrowse || selected_ == kInvalidModuleId || pageSelect_)
    {
        return false;
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return false;
    }
    const RowRef ref = rowRef(row_);
    if (ref.kind == RowRef::kConnection)
    {
        const ConnectionRecord& c = patch_.connectionAt(ref.index);
        return c.strength != 1.0f && setStrength(ref.index, 1.0f);
    }
    const ValueDescriptor* vd = nullptr;
    if (ref.kind == RowRef::kBlock && t->blocks[ref.index].role == BlockRole::kParameter)
    {
        vd = findValue(*t, t->blocks[ref.index].key);
    }
    else if (ref.kind == RowRef::kOption)
    {
        vd = &t->values[ref.index];
    }
    float v = 0.0f;
    if (vd == nullptr || !patch_.getValue(selected_, vd->key, &v) || v == vd->defaultValue)
    {
        return false;
    }
    Edit edit;
    edit.kind = EditKind::kSetValue;
    edit.moduleId = selected_;
    edit.key = vd->key;
    edit.value = vd->defaultValue;
    const EditResult r = patch_.apply(edit);
    if (r != EditResult::kOk)
    {
        setMessage(resultText(r));
        return true;
    }
    if (vd->kind == ValueKind::kOption)
    {
        uint8_t optionOrdinal = 0;
        for (uint8_t i = 0; i < t->valueCount && &t->values[i] != vd; ++i)
        {
            optionOrdinal += t->values[i].kind == ValueKind::kOption ? 1 : 0;
        }
        row_ = static_cast<uint8_t>(widthOf(selected_) + optionOrdinal);
        repairSelection();
    }
    setMessage("Default restored");
    return true;
}

// -------------------------------------------------------------------------------- actions

bool PatcherSession::placeChosenModule()
{
    const ModuleTypeDescriptor* t = catalogDisplayAt(chooser_);
    if (t == nullptr || !cursorValid_)
    {
        return false;
    }
    Edit edit;
    edit.kind = EditKind::kAddModule;
    edit.type = ModuleTypeRef{ t->typeId, t->typeVersion };
    edit.page = page_;
    edit.column = cursorColumn_;
    edit.row = cursorRow_;
    EditResult r = patch_.apply(edit);
    if (r == EditResult::kOk)
    {
        selected_ = patch_.lastAddedModuleId();
        focus_ = 0;
        row_ = 0;
        cursorValid_ = false;
        mode_ = Mode::kBrowse;
        char text[56];
        snprintf(text, sizeof(text), "Added %s", t->name);
        setMessage(text);
    }
    else
    {
        setMessage(resultText(r));
    }
    return true;
}

// Move is a latch like Add: pads choose where the module goes (the chosen pad is where the focused
// block lands, the rest of the module follows it), Place confirms, Cancel abandons. Nothing changes
// in the patch until Place.
bool PatcherSession::moveOrigin(uint8_t column, uint8_t row, uint8_t* originColumn, uint8_t* originRow) const
{
    const int ord = rowOfBlock(selected_, focus_);
    const unsigned width = widthOf(selected_);
    // Single row first (the common case): the block row starts `ord` cells left of the pad.
    if (column >= ord && column - ord + width <= kGridColumns)
    {
        *originColumn = static_cast<uint8_t>(column - ord);
        *originRow = row;
        return true;
    }
    // Wrapped: find the origin whose wrapped layout puts block `ord` on this cell.
    for (int oc = column; oc >= 0; --oc)
    {
        const unsigned rw = wrapRowWidth(static_cast<uint8_t>(oc), width);
        if (rw == 0 || static_cast<unsigned>(ord) % rw != column - oc)
        {
            continue;
        }
        const int orow = static_cast<int>(row) - static_cast<int>(ord / rw);
        if (orow >= 0 && wrapCellMask(static_cast<uint8_t>(oc), static_cast<uint8_t>(orow), width) != 0)
        {
            *originColumn = static_cast<uint8_t>(oc);
            *originRow = static_cast<uint8_t>(orow);
            return true;
        }
    }
    return false;
}

bool PatcherSession::moveTarget(uint8_t column, uint8_t row)
{
    uint8_t oc, orow;
    if (!moveOrigin(column, row, &oc, &orow))
    {
        moveValid_ = false;
        setMessage("Does not fit there (off the page)");
        return true;
    }
    moveValid_ = true;
    moveColumn_ = column;
    moveRow_ = row;
    const uint64_t mask = wrapCellMask(oc, orow, widthOf(selected_));
    bool fits = mask != 0;
    for (int pad = 0; fits && pad < kGridColumns * kGridRows; ++pad)
    {
        if (((mask >> pad) & 1u) != 0)
        {
            const BlockInfo other = blockAt(static_cast<uint8_t>(pad % kGridColumns), static_cast<uint8_t>(pad / kGridColumns));
            fits = !(other.occupied && other.module != selected_);
        }
    }
    setMessage(fits ? "Place confirms the move" : "Does not fit there (cells in use or off the page)");
    return true;
}

bool PatcherSession::confirmMove()
{
    if (!moveValid_)
    {
        setMessage("Press a pad for the new place first");
        return true;
    }
    uint8_t oc = 0, orow = 0;
    moveOrigin(moveColumn_, moveRow_, &oc, &orow);
    Edit edit;
    edit.kind = EditKind::kMoveModule;
    edit.moduleId = selected_;
    edit.page = page_;
    edit.column = oc;
    edit.row = orow;
    EditResult r = patch_.apply(edit);
    if (r == EditResult::kOk)
    {
        mode_ = Mode::kBrowse;
        moveValid_ = false;
        setMessage("Moved");
    }
    else
    {
        setMessage(resultText(r)); // stay in Move: try another place, or Cancel
    }
    return true;
}

bool PatcherSession::deleteSelected()
{
    if (selected_ == kInvalidModuleId)
    {
        setMessage("Select a module block first");
        return true;
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    uint16_t links = 0;
    for (uint16_t i = 0; i < patch_.connectionCount(); ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        if (c.srcModule == selected_ || c.dstModule == selected_)
        {
            ++links;
        }
    }
    Edit edit;
    edit.kind = EditKind::kRemoveModule;
    edit.moduleId = selected_;
    EditResult r = patch_.apply(edit);
    if (r == EditResult::kOk)
    {
        char text[56];
        snprintf(text, sizeof(text), "Deleted %s (%u link%s removed)", t != nullptr ? t->name : "module",
                 static_cast<unsigned>(links), links == 1 ? "" : "s");
        clearSelection();
        setMessage(text);
    }
    else
    {
        setMessage(resultText(r));
    }
    return true;
}

bool PatcherSession::beginLink(Mode mode)
{
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr || focus_ >= t->blockCount ||
        (!blockIsSource(t->blocks[focus_]) && !blockIsDestination(t->blocks[focus_])))
    {
        setMessage("Select an input, output or CV-capable parameter block first");
        return true;
    }
    linkModule_ = selected_;
    linkBlock_ = focus_;
    mode_ = mode;
    heldPad_ = 0xFF;
    const bool fromOutput = blockIsSource(t->blocks[focus_]);
    char text[56];
    snprintf(text, sizeof(text), "%s %s: press %s block", mode == Mode::kConnect ? "Connect" : "Disconnect",
             t->blocks[focus_].label, fromOutput ? "an input" : "an output");
    setMessage(text);
    return true;
}

bool PatcherSession::finishLink(const BlockInfo& target)
{
    const ModuleTypeDescriptor* st = typeOf(linkModule_);
    if (st == nullptr)
    {
        mode_ = Mode::kBrowse;
        return true;
    }
    const BlockDescriptor& sb = st->blocks[linkBlock_];
    const BlockDescriptor& tb = *target.desc;
    const bool srcIsOutput = blockIsSource(sb);
    if (srcIsOutput ? !blockIsDestination(tb) : !(blockIsSource(tb) && blockIsDestination(sb)))
    {
        setMessage(srcIsOutput ? "Connect an output to an input or CV parameter"
                               : "Connect an input to an output");
        return true;
    }
    ConnectionRecord c;
    c.srcModule = srcIsOutput ? linkModule_ : target.module;
    c.srcPort = srcIsOutput ? blockPort(sb) : blockPort(tb);
    c.dstModule = srcIsOutput ? target.module : linkModule_;
    c.dstPort = srcIsOutput ? blockPort(tb) : blockPort(sb);
    c.strength = 1.0f;
    Edit edit;
    edit.kind = (mode_ == Mode::kConnect) ? EditKind::kConnect : EditKind::kDisconnect;
    edit.connection = c;
    EditResult r = patch_.apply(edit);
    if (r == EditResult::kOk)
    {
        char a[28], b[28], text[56];
        describeBlock(linkModule_, linkBlock_, a, sizeof(a));
        describeBlock(target.module, target.blockIndex, b, sizeof(b));
        snprintf(text, sizeof(text), "%.10s %.20s > %.20s", mode_ == Mode::kConnect ? "Connected" : "Disconnected", a, b);
        selected_ = linkModule_;
        focus_ = linkBlock_;
        row_ = rowOfBlock(linkModule_, linkBlock_);
        mode_ = Mode::kBrowse;
        setMessage(text);
    }
    else
    {
        setMessage(resultText(r));
    }
    return true;
}

// ------------------------------------------------------------------------------------ clipboard keys

bool PatcherSession::copyKey()
{
    if (clip_ == nullptr)
    {
        setMessage("No clipboard");
        return true;
    }
    if (mode_ != Mode::kBrowse)
    {
        return false;
    }
    return pageSelect_ ? false : copyModule(); // with the page button held, Copy is a soft key (Page actions)
}

bool PatcherSession::pasteKey()
{
    if (clip_ == nullptr)
    {
        setMessage("No clipboard");
        return true;
    }
    if (mode_ != Mode::kBrowse)
    {
        return false;
    }
    if (clip_->kind == PatcherClipboard::kEmpty)
    {
        setMessage("Nothing copied yet");
        return true;
    }
    return pageSelect_ ? false : pasteModule();
}

bool PatcherSession::deleteKey(bool allowModuleDelete)
{
    if (mode_ != Mode::kBrowse)
    {
        return false;
    }
    if (pageSelect_)
    {
        return false; // Page actions are soft keys while the page button is held
    }
    if (allowModuleDelete && holding() && selected_ != kInvalidModuleId)
    {
        heldPad_ = 0xFF; // the hold is over: the module it pointed at is gone
        return deleteSelected();
    }
    return resetToDefault();
}

bool PatcherSession::copyModule()
{
    const ModuleRecord* rec = patch_.findModule(selected_);
    LayoutEntry le;
    if (rec == nullptr || !patch_.getLayout(selected_, &le))
    {
        setMessage("Select a module block first");
        return true;
    }
    PatcherClipboard& c = *clip_;
    c.kind = PatcherClipboard::kModule;
    c.moduleCount = 1;
    c.connectionCount = 0;
    c.pageName[0] = '\0';
    PatcherClipboard::Mod& m = c.mods[0];
    m.typeId = rec->type.typeId;
    m.typeVersion = rec->type.typeVersion;
    m.slotCount = rec->slotCount;
    m.column = le.column;
    m.row = le.row;
    for (uint8_t i = 0; i < rec->slotCount; ++i)
    {
        m.slots[i] = { rec->slots[i].key, static_cast<uint8_t>(rec->slots[i].kind), rec->slots[i].value };
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    char text[56];
    snprintf(text, sizeof(text), "Copied %s", t != nullptr ? t->name : "module");
    setMessage(text);
    return true;
}

bool PatcherSession::fillFromPage(PatcherClipboard& c)
{
    ModuleId ids[kMaxModules];
    uint8_t n = 0;
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch_.moduleIdAtSlot(slot);
        LayoutEntry le;
        const ModuleRecord* rec = patch_.findModule(id);
        if (id == kInvalidModuleId || rec == nullptr || !patch_.getLayout(id, &le) || le.page != page_)
        {
            continue;
        }
        PatcherClipboard::Mod& m = c.mods[n];
        m.typeId = rec->type.typeId;
        m.typeVersion = rec->type.typeVersion;
        m.slotCount = rec->slotCount;
        m.column = le.column;
        m.row = le.row;
        for (uint8_t i = 0; i < rec->slotCount; ++i)
        {
            m.slots[i] = { rec->slots[i].key, static_cast<uint8_t>(rec->slots[i].kind), rec->slots[i].value };
        }
        ids[n++] = id;
    }
    if (n == 0)
    {
        setMessage("This page is empty");
        return false;
    }
    c.kind = PatcherClipboard::kPage;
    c.moduleCount = n;
    c.connectionCount = 0;
    snprintf(c.pageName, sizeof(c.pageName), "%s", patch_.pageName(page_));
    for (uint16_t i = 0; i < patch_.connectionCount(); ++i)
    {
        const ConnectionRecord& cr = patch_.connectionAt(i);
        int a = -1, b = -1;
        for (uint8_t k = 0; k < n; ++k)
        {
            a = cr.srcModule == ids[k] ? k : a;
            b = cr.dstModule == ids[k] ? k : b;
        }
        if (a >= 0 && b >= 0)
        {
            PatcherClipboard::Con& d = c.cons[c.connectionCount++];
            d.src = static_cast<uint8_t>(a);
            d.dst = static_cast<uint8_t>(b);
            d.srcPort = cr.srcPort;
            d.dstPort = cr.dstPort;
            d.strength = cr.strength;
            d.flags = cr.flags;
        }
    }
    return true;
}

bool PatcherSession::copyPage()
{
    if (!fillFromPage(*clip_))
    {
        return true;
    }
    char text[56];
    snprintf(text, sizeof(text), "Copied page %u (%u modules, %u links)", static_cast<unsigned>(page_ + 1),
             static_cast<unsigned>(clip_->moduleCount), static_cast<unsigned>(clip_->connectionCount));
    setMessage(text);
    return true;
}

bool PatcherSession::exportPage(PatcherClipboard* out)
{
    return out != nullptr && fillFromPage(*out);
}

void PatcherSession::rollback(const ModuleId* added, uint8_t count)
{
    for (uint8_t i = 0; i < count; ++i)
    {
        Edit edit;
        edit.kind = EditKind::kRemoveModule;
        edit.moduleId = added[i];
        patch_.apply(edit);
    }
}

namespace
{
// Adds clipboard module `m` with its origin at (column, row) on `page`; options first (they change the layout),
// then parameters. On any failure the partly built module is removed again.
EditResult addFromClipboard(PatchModel& patch, const PatcherClipboard::Mod& m, uint8_t page, uint8_t column,
                            uint8_t row, ModuleId* outId)
{
    Edit edit;
    edit.kind = EditKind::kAddModule;
    edit.type = ModuleTypeRef{ m.typeId, m.typeVersion };
    edit.page = page;
    edit.column = column;
    edit.row = row;
    EditResult r = patch.apply(edit);
    if (r != EditResult::kOk)
    {
        return r;
    }
    const ModuleId id = patch.lastAddedModuleId();
    for (int pass = 0; pass < 2 && r == EditResult::kOk; ++pass)
    {
        for (uint8_t i = 0; i < m.slotCount && r == EditResult::kOk; ++i)
        {
            if ((m.slots[i].kind == static_cast<uint8_t>(ValueKind::kOption)) == (pass == 0))
            {
                Edit set;
                set.kind = EditKind::kSetValue;
                set.moduleId = id;
                set.key = m.slots[i].key;
                set.value = m.slots[i].value;
                r = patch.apply(set);
            }
        }
    }
    if (r != EditResult::kOk)
    {
        Edit remove;
        remove.kind = EditKind::kRemoveModule;
        remove.moduleId = id;
        patch.apply(remove);
        return r;
    }
    *outId = id;
    return EditResult::kOk;
}
} // namespace

bool PatcherSession::pasteModule()
{
    if (clip_->kind != PatcherClipboard::kModule)
    {
        setMessage("Hold Page to paste a copied page");
        return true;
    }
    const PatcherClipboard::Mod& m = clip_->mods[0];
    ModuleId id = kInvalidModuleId;
    EditResult r = EditResult::kPlacementOverlap;
    if (cursorValid_)
    {
        r = addFromClipboard(patch_, m, page_, cursorColumn_, cursorRow_, &id);
    }
    else
    {
        // No cell chosen: the first free place on this page, reading order.
        for (uint8_t row = 0; row < kGridRows && id == kInvalidModuleId; ++row)
        {
            for (uint8_t col = 0; col < kGridColumns; ++col)
            {
                r = addFromClipboard(patch_, m, page_, col, row, &id);
                if (r == EditResult::kOk || (r != EditResult::kPlacementOverlap && r != EditResult::kPlacementOutOfGrid))
                {
                    break;
                }
            }
            if (r != EditResult::kOk && r != EditResult::kPlacementOverlap && r != EditResult::kPlacementOutOfGrid)
            {
                break;
            }
        }
    }
    if (r != EditResult::kOk)
    {
        setMessage(r == EditResult::kPlacementOverlap || r == EditResult::kPlacementOutOfGrid
                     ? "No room for the module here"
                     : resultText(r));
        return true;
    }
    selected_ = id;
    focus_ = 0;
    row_ = 0;
    cursorValid_ = false;
    const ModuleTypeDescriptor* t = typeOf(id);
    char text[56];
    snprintf(text, sizeof(text), "Pasted %s", t != nullptr ? t->name : "module");
    setMessage(text);
    return true;
}

bool PatcherSession::pastePage()
{
    if (clip_->kind != PatcherClipboard::kPage)
    {
        setMessage("Copy a page first (Page held + Copy)");
        return true;
    }
    buildPage(*clip_);
    return true;
}

bool PatcherSession::importPage(const PatcherClipboard& in) { return buildPage(in); }

bool PatcherSession::buildPage(const PatcherClipboard& c)
{
    if (pageHasModules(page_))
    {
        setMessage("Page is not empty: pick an empty page");
        return false;
    }
    ModuleId added[kMaxModules];
    uint8_t n = 0;
    EditResult r = EditResult::kOk;
    for (uint8_t i = 0; i < c.moduleCount && r == EditResult::kOk; ++i)
    {
        r = addFromClipboard(patch_, c.mods[i], page_, c.mods[i].column, c.mods[i].row, &added[n]);
        if (r == EditResult::kOk)
        {
            ++n;
        }
    }
    for (uint16_t i = 0; i < c.connectionCount && r == EditResult::kOk; ++i)
    {
        Edit edit;
        edit.kind = EditKind::kConnect;
        edit.connection.srcModule = added[c.cons[i].src];
        edit.connection.srcPort = c.cons[i].srcPort;
        edit.connection.dstModule = added[c.cons[i].dst];
        edit.connection.dstPort = c.cons[i].dstPort;
        edit.connection.strength = c.cons[i].strength;
        edit.connection.flags = c.cons[i].flags;
        r = patch_.apply(edit);
    }
    if (r != EditResult::kOk)
    {
        rollback(added, n);
        setMessage(r == EditResult::kModelFull ? "Not enough room in the patch" : resultText(r));
        return false;
    }
    if (c.pageName[0] != '\0')
    {
        Edit name;
        name.kind = EditKind::kSetPageName;
        name.page = page_;
        snprintf(name.name, sizeof(name.name), "%s", c.pageName);
        patch_.apply(name);
    }
    clearSelection();
    char text[56];
    snprintf(text, sizeof(text), "Pasted page (%u modules)", static_cast<unsigned>(n));
    setMessage(text);
    return true;
}

// Page button held + Delete asks first (Clear / Cancel soft keys); Clear removes every module on the page.
bool PatcherSession::askClearPage()
{
    unsigned n = 0;
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch_.moduleIdAtSlot(slot);
        LayoutEntry le;
        n += (id != kInvalidModuleId && patch_.getLayout(id, &le) && le.page == page_) ? 1u : 0u;
    }
    if (n == 0)
    {
        setMessage("This page is already empty");
        return true;
    }
    mode_ = Mode::kConfirmClear;
    char text[56];
    snprintf(text, sizeof(text), "Clear page %u (%u module%s)?", static_cast<unsigned>(page_ + 1), n, n == 1 ? "" : "s");
    setMessage(text);
    return true;
}

bool PatcherSession::clearPage()
{
    mode_ = Mode::kBrowse;
    ModuleId ids[kMaxModules];
    uint8_t n = 0;
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch_.moduleIdAtSlot(slot);
        LayoutEntry le;
        if (id != kInvalidModuleId && patch_.getLayout(id, &le) && le.page == page_)
        {
            ids[n++] = id;
        }
    }
    rollback(ids, n); // removing each module also removes its connections
    clearSelection();
    char text[56];
    snprintf(text, sizeof(text), "Cleared page %u (%u modules)", static_cast<unsigned>(page_ + 1),
             static_cast<unsigned>(n));
    setMessage(text);
    return true;
}

bool PatcherSession::setPage(uint8_t next)
{
    if (next >= kMaxPages)
    {
        return false;
    }
    if (next == page_)
    {
        return true;
    }
    page_ = next;
    if (mode_ == Mode::kBrowse)
    {
        clearSelection();
    }
    else if (mode_ == Mode::kChoose)
    {
        cursorValid_ = false;
        mode_ = Mode::kBrowse;
    }
    else if (mode_ == Mode::kMove)
    {
        moveValid_ = false; // the module keeps its place until a pad on this page is chosen
    }
    message_[0] = '\0';
    touch();
    return true;
}

// ------------------------------------------------------------------------ pane and labels

uint8_t PatcherSession::exportKind() const
{
    if (mode_ != Mode::kBrowse || selected_ == model::kInvalidModuleId)
    {
        return kExportNone;
    }
    const model::ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return kExportNone;
    }
    return (t->typeId == 0x4F || t->typeId == 0x50) ? kExportLoop : (t->typeId == 0x5B ? kExportSample : kExportNone);
}

const char* PatcherSession::softKeyLabel(uint8_t index) const
{
    if (index == 7)
    {
        snprintf(pageLabel_, sizeof(pageLabel_), "Page %u", static_cast<unsigned>(page_ + 1));
        return pageLabel_;
    }
    if (pageSelect_ && mode_ == Mode::kBrowse)
    {
        // Page button held: Page actions (Copy, Paste, Delete) and the page files (Export, Import).
        switch (index)
        {
            case 0: return "Copy";
            case 1: return "Paste";
            case 2: return "Delete";
            case 5: return "Export";
            case 6: return "Import";
            default: return "";
        }
    }
    if (index == 6 && mode_ != Mode::kBrowse)
    {
        return "";
    }
    switch (mode_)
    {
        case Mode::kBrowse:
            switch (index)
            {
                case 0: return "Add";
                case 1: return "Move";
                case 2: return focusedConnection() >= 0 ? "Del Con." : "Delete";
                case 3: return "Connect";
                case 4: return "Discon.";
                case 5: return exportKind() != kExportNone ? "Export" : "";
                default: return "";
            }
        case Mode::kChoose:
        case Mode::kMove:
            return index == 0 ? "Place" : (index == 2 ? "Cancel" : "");
        case Mode::kConfirmClear:
            return index == 0 ? "Clear" : (index == 2 ? "Cancel" : "");
        default: return index == 2 ? "Cancel" : "";
    }
}

const char* PatcherSession::paneTitle() const
{
    if (mode_ == Mode::kChoose)
    {
        return "Add module";
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    return t != nullptr ? t->name : "Patch";
}

uint8_t PatcherSession::paneRowCount() const
{
    if (mode_ == Mode::kChoose)
    {
        return catalogCount();
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return 0;
    }
    uint8_t n = widthOf(selected_);
    for (uint8_t v = 0; v < t->valueCount; ++v)
    {
        if (t->values[v].kind == ValueKind::kOption && n < kMaxPaneRows)
        {
            ++n;
        }
    }
    for (uint16_t i = 0; i < patch_.connectionCount() && n < kMaxPaneRows; ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        if (c.srcModule == selected_ || c.dstModule == selected_)
        {
            ++n;
        }
    }
    return n;
}

int8_t PatcherSession::paneCursor() const
{
    if (mode_ == Mode::kChoose)
    {
        return static_cast<int8_t>(chooser_);
    }
    if (selected_ == kInvalidModuleId)
    {
        return -1;
    }
    const uint8_t n = paneRowCount();
    return static_cast<int8_t>(row_ < n ? row_ : (n > 0 ? n - 1 : 0));
}

void PatcherSession::describeBlock(ModuleId module, uint8_t block, char* out, size_t size) const
{
    const ModuleTypeDescriptor* t = typeOf(module);
    if (t == nullptr || block >= t->blockCount)
    {
        snprintf(out, size, "?");
        return;
    }
    snprintf(out, size, "%s.%s", t->name, t->blocks[block].label);
}

void PatcherSession::peerText(ModuleId module, const BlockDescriptor& block, char* out, size_t size) const
{
    const bool isOutput = block.role == BlockRole::kOutput;
    unsigned count = 0;
    char first[28] = {};
    for (uint16_t i = 0; i < patch_.connectionCount(); ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        ModuleId peerModule;
        PortKey peerPort;
        if (isOutput && c.srcModule == module && c.srcPort == block.key)
        {
            peerModule = c.dstModule;
            peerPort = c.dstPort;
        }
        else if (!isOutput && c.dstModule == module && c.dstPort == block.key)
        {
            peerModule = c.srcModule;
            peerPort = c.srcPort;
        }
        else
        {
            continue;
        }
        if (count++ == 0)
        {
            const ModuleTypeDescriptor* pt = typeOf(peerModule);
            LayoutEntry le;
            int pb = (pt != nullptr) ? findBlockForPort(*pt, peerPort) : -1;
            if (pt != nullptr && pb >= 0 && patch_.getLayout(peerModule, &le))
            {
                if (le.page != page_)
                {
                    snprintf(first, sizeof(first), "%s.%s p%u", pt->name, pt->blocks[pb].label,
                             static_cast<unsigned>(le.page + 1));
                }
                else
                {
                    snprintf(first, sizeof(first), "%s.%s", pt->name, pt->blocks[pb].label);
                }
            }
        }
    }
    if (count == 0)
    {
        snprintf(out, size, "-");
    }
    else if (count == 1)
    {
        snprintf(out, size, "%s %s", isOutput ? ">" : "<", first);
    }
    else
    {
        snprintf(out, size, "%s %s +%u", isOutput ? ">" : "<", first, count - 1);
    }
}

void PatcherSession::paneRow(uint8_t row, char* name, size_t nameSize, char* value, size_t valueSize) const
{
    name[0] = value[0] = '\0';
    if (mode_ == Mode::kChoose)
    {
        const ModuleTypeDescriptor* t = catalogDisplayAt(row);
        if (t != nullptr)
        {
            snprintf(name, nameSize, "%s", t->name);
            snprintf(value, valueSize, "%s %u", categoryName(categoryOf(t->typeId)),
                     static_cast<unsigned>(presentBlockCount(nullptr, *t)));
        }
        return;
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return;
    }
    const RowRef ref = rowRef(row);
    switch (ref.kind)
    {
        case RowRef::kBlock:
        {
            const BlockDescriptor& b = t->blocks[ref.index];
            snprintf(name, nameSize, "%s", b.label);
            if (b.role == BlockRole::kParameter)
            {
                BlockInfo info;
                info.occupied = true;
                info.module = selected_;
                info.type = t;
                info.desc = &b;
                blockValueText(info, value, valueSize);
                if (blockConnected(info))
                {
                    size_t len = strlen(value);
                    if (len + 2 < valueSize)
                    {
                        snprintf(value + len, valueSize - len, " ~");
                    }
                }
            }
            else
            {
                peerText(selected_, b, value, valueSize);
            }
            break;
        }
        case RowRef::kOption:
        {
            const ValueDescriptor& vd = t->values[ref.index];
            snprintf(name, nameSize, "%s", vd.name != nullptr ? vd.name : "Option");
            float v = 0.0f;
            patch_.getValue(selected_, vd.key, &v);
            int idx = static_cast<int>(v + 0.5f);
            if (vd.noteName)
            {
                writeNoteName(value, valueSize, idx);
                break;
            }
            if (vd.numeric)
            {
                snprintf(value, valueSize, "%d", idx);
                break;
            }
            idx = idx < 0 ? 0 : (idx >= vd.choiceCount ? vd.choiceCount - 1 : idx);
            snprintf(value, valueSize, "%s", vd.choices[idx]);
            break;
        }
        case RowRef::kConnection:
        {
            const ConnectionRecord& c = patch_.connectionAt(ref.index);
            const bool outgoing = c.srcModule == selected_;
            const ModuleId peer = outgoing ? c.dstModule : c.srcModule;
            const PortKey peerPort = outgoing ? c.dstPort : c.srcPort;
            const PortKey ownPort = outgoing ? c.srcPort : c.dstPort;
            const ModuleTypeDescriptor* pt = typeOf(peer);
            const int pb = pt ? findBlockForPort(*pt, peerPort) : -1;
            const int ob = findBlockForPort(*t, ownPort);
            snprintf(name, nameSize, "%s %s %s.%s", ob >= 0 ? t->blocks[ob].label : "?",
                     outgoing ? ">" : "<", pt ? pt->name : "?", pb >= 0 ? pt->blocks[pb].label : "?");
            snprintf(value, valueSize, "%+.2fx", static_cast<double>(c.strength));
            break;
        }
        default: break;
    }
}

const char* PatcherSession::statusLine() const
{
    if (pageSelect_)
    {
        return "Hold Page and press a pad to pick the page (1-48)";
    }
    if (message_[0] != '\0')
    {
        return message_;
    }
    switch (mode_)
    {
        case Mode::kChoose: return "Up/Down/knob: choose. Shift+Up/Down: category. Shift+Insert: top";
        case Mode::kMove: return "Press pads to position the block, then Place";
        case Mode::kConnect: return "Press a block to connect to";
        case Mode::kDisconnect: return "Press a block to disconnect from";
        case Mode::kBrowse: break;
    }
    if (selected_ != kInvalidModuleId)
    {
        if (focusedConnection() >= 0)
        {
            return "Knob: connection strength. Del Con. removes it";
        }
        return "Knob edits. Up/Down: row. Hold a pad + press another: connect";
    }
    return cursorValid_ ? "Empty pad selected. Add places a module here"
                        : "Press a pad: a block selects it, an empty pad picks a place";
}

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
