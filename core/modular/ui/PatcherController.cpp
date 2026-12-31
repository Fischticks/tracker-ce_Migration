#include "PatcherController.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::ui
{
using namespace model;

uint8_t countPorts(const ModuleTypeDescriptor& type, PortDirection dir)
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (type.ports[i].direction == dir)
        {
            ++n;
        }
    }
    return n;
}

const PortDescriptor* nthPort(const ModuleTypeDescriptor& type, PortDirection dir, uint8_t n)
{
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (type.ports[i].direction == dir)
        {
            if (n == 0)
            {
                return &type.ports[i];
            }
            --n;
        }
    }
    return nullptr;
}

const char* editResultText(EditResult result)
{
    switch (result)
    {
        case EditResult::kOk: return "OK";
        case EditResult::kPlacementOutOfGrid: return "Does not fit in the grid";
        case EditResult::kPlacementOverlap: return "Cell occupied";
        case EditResult::kModelFull: return "Patch is full";
        case EditResult::kDuplicateConnection: return "Already connected";
        case EditResult::kNoSuchConnection: return "Not connected";
        case EditResult::kWrongDirection: return "Output must go to an input";
        case EditResult::kNoSuchPort: return "No such port";
        default: return "Edit rejected";
    }
}

namespace
{
const ModuleTypeDescriptor* typeOf(const PatchModel& patch, ModuleId id)
{
    const ModuleRecord* m = patch.findModule(id);
    return (m != nullptr) ? findModuleType(m->type) : nullptr;
}

uint8_t wrapIndex(int value, uint8_t count)
{
    if (count == 0)
    {
        return 0;
    }
    int v = value % count;
    return static_cast<uint8_t>(v < 0 ? v + count : v);
}
} // namespace

PatcherController::PatcherController(PatchModel& patch)
  : patch_(patch)
{
}

void PatcherController::setResult(const char* okText, EditResult result)
{
    message_ = (result == EditResult::kOk) ? okText : editResultText(result);
}

unsigned PatcherController::heldBlocks() const
{
    const ModuleTypeDescriptor* t = typeOf(patch_, held_);
    return (t != nullptr && t->blockCount > 0) ? t->blockCount : 1u;
}

bool PatcherController::moveCursor(int dColumn, int dRow)
{
    int maxColumn = kGridColumns - 1;
    if (mode_ == PatcherMode::kMoveModule)
    {
        // Keep the whole carried module inside the grid.
        maxColumn = kGridColumns - static_cast<int>(heldBlocks());
    }
    int c = column_ + dColumn;
    int r = row_ + dRow;
    c = c < 0 ? 0 : (c > maxColumn ? maxColumn : c);
    r = r < 0 ? 0 : (r > kGridRows - 1 ? kGridRows - 1 : r);
    bool changed = (c != column_) || (r != row_);
    column_ = static_cast<uint8_t>(c);
    row_ = static_cast<uint8_t>(r);
    if (changed)
    {
        dstInIndex_ = 0;
    }
    return changed;
}

bool PatcherController::changePage(int delta)
{
    int p = page_ + delta;
    if (p < 0 || p >= kMaxPages)
    {
        return false;
    }
    page_ = static_cast<uint8_t>(p);
    dstInIndex_ = 0;
    return true;
}

bool PatcherController::handle(const input::Event& e)
{
    using input::Source;
    switch (e.source)
    {
        case Source::kButtonPush: return handleButton(e.index, false);
        case Source::kButtonHold: return handleButton(e.index, true);
        case Source::kButtonRelease:
            if (e.index == input::key::kShift && shift_)
            {
                shift_ = false;
                return true;
            }
            return false;
        case Source::kPot: return handlePot(e.delta);
        default: return false; // pads are not used by the patcher yet
    }
}

bool PatcherController::handlePot(int16_t delta)
{
    if (delta == 0)
    {
        return false;
    }
    switch (mode_)
    {
        case PatcherMode::kChooseModule:
            chooserIndex_ = wrapIndex(chooserIndex_ + delta, moduleTypeCount());
            return true;
        case PatcherMode::kConnect:
        {
            ModuleId under = patch_.moduleAtCell(page_, column_, row_);
            if (under == connectSrc_ && under != kInvalidModuleId)
            {
                const ModuleTypeDescriptor* t = typeOf(patch_, connectSrc_);
                if (t == nullptr)
                {
                    return false;
                }
                srcOutIndex_ = wrapIndex(srcOutIndex_ + delta, countPorts(*t, PortDirection::kOutput));
            }
            else
            {
                const ModuleTypeDescriptor* t = typeOf(patch_, under);
                if (t == nullptr)
                {
                    return false;
                }
                dstInIndex_ = wrapIndex(dstInIndex_ + delta, countPorts(*t, PortDirection::kInput));
            }
            return true;
        }
        default: return false;
    }
}

bool PatcherController::handleButton(uint8_t button, bool isRepeat)
{
    using namespace input::key;
    const bool arrow = (button == kUp || button == kDown || button == kLeft || button == kRight);

    if (button == kShift)
    {
        if (!shift_)
        {
            shift_ = true;
            return true;
        }
        return false;
    }
    if (isRepeat && !arrow)
    {
        return false; // only the arrows auto-repeat
    }

    if (mode_ == PatcherMode::kChooseModule)
    {
        const uint8_t count = moduleTypeCount();
        switch (button)
        {
            case kUp: chooserIndex_ = wrapIndex(chooserIndex_ - 1, count); return true;
            case kDown: chooserIndex_ = wrapIndex(chooserIndex_ + 1, count); return true;
            case kInsert:
            {
                const ModuleTypeDescriptor* t = moduleTypeAt(chooserIndex_);
                if (t == nullptr)
                {
                    return false;
                }
                Edit edit;
                edit.kind = EditKind::kAddModule;
                edit.type = ModuleTypeRef{ t->typeId, t->typeVersion };
                edit.page = page_;
                edit.column = column_;
                edit.row = row_;
                EditResult r = patch_.apply(edit);
                setResult("Module added", r);
                if (r == EditResult::kOk)
                {
                    mode_ = PatcherMode::kNavigate;
                }
                return true;
            }
            case kDelete:
                mode_ = PatcherMode::kNavigate;
                setMessage("Cancelled");
                return true;
            default: return false;
        }
    }

    switch (button)
    {
        case kLeft:
            if (shift_ && mode_ != PatcherMode::kConnect)
                return changePage(-1);
            return moveCursor(-1, 0);
        case kRight:
            if (shift_ && mode_ != PatcherMode::kConnect)
                return changePage(+1);
            return moveCursor(+1, 0);
        case kUp: return moveCursor(0, -1);
        case kDown: return moveCursor(0, +1);
        default: break;
    }

    const ModuleId under = patch_.moduleAtCell(page_, column_, row_);

    if (mode_ == PatcherMode::kNavigate)
    {
        switch (button)
        {
            case kInsert:
                if (under != kInvalidModuleId)
                {
                    setMessage("Cell occupied");
                }
                else
                {
                    mode_ = PatcherMode::kChooseModule;
                    setMessage("");
                }
                return true;
            case kDelete:
                if (under == kInvalidModuleId)
                {
                    return false;
                }
                {
                    Edit edit;
                    edit.kind = EditKind::kRemoveModule;
                    edit.moduleId = under;
                    setResult("Module removed", patch_.apply(edit));
                }
                return true;
            case kCopy:
                if (under == kInvalidModuleId)
                {
                    return false;
                }
                {
                    LayoutEntry layout;
                    patch_.getLayout(under, &layout);
                    held_ = under;
                    mode_ = PatcherMode::kMoveModule;
                    // The cursor carries the module's origin cell.
                    column_ = layout.column;
                    row_ = layout.row;
                    page_ = layout.page;
                    setMessage("Moving: arrows, Copy to drop, Delete to cancel");
                }
                return true;
            case kRec:
            {
                const ModuleTypeDescriptor* t = typeOf(patch_, under);
                if (t == nullptr || countPorts(*t, PortDirection::kOutput) == 0)
                {
                    setMessage(under == kInvalidModuleId ? "Select a module first"
                                                         : "No output on this module");
                    return true;
                }
                connectSrc_ = under;
                srcOutIndex_ = 0;
                dstInIndex_ = 0;
                mode_ = PatcherMode::kConnect;
                setMessage("");
                return true;
            }
            default: return false;
        }
    }

    if (mode_ == PatcherMode::kMoveModule)
    {
        switch (button)
        {
            case kCopy:
            {
                Edit edit;
                edit.kind = EditKind::kMoveModule;
                edit.moduleId = held_;
                edit.page = page_;
                edit.column = column_;
                edit.row = row_;
                EditResult r = patch_.apply(edit);
                setResult("Module moved", r);
                if (r == EditResult::kOk)
                {
                    mode_ = PatcherMode::kNavigate;
                    held_ = kInvalidModuleId;
                }
                return true;
            }
            case kDelete:
                mode_ = PatcherMode::kNavigate;
                held_ = kInvalidModuleId;
                setMessage("Cancelled");
                return true;
            default: return false;
        }
    }

    // kConnect
    switch (button)
    {
        case kDelete:
            mode_ = PatcherMode::kNavigate;
            connectSrc_ = kInvalidModuleId;
            setMessage("Cancelled");
            return true;
        case kRec:
        {
            const ModuleTypeDescriptor* st = typeOf(patch_, connectSrc_);
            const ModuleTypeDescriptor* dt = typeOf(patch_, under);
            if (st == nullptr)
            {
                mode_ = PatcherMode::kNavigate;
                return true;
            }
            if (under == kInvalidModuleId || under == connectSrc_ || dt == nullptr)
            {
                setMessage("Move to a different module");
                return true;
            }
            const PortDescriptor* sp = nthPort(*st, PortDirection::kOutput, srcOutIndex_);
            const PortDescriptor* dp = nthPort(*dt, PortDirection::kInput, dstInIndex_);
            if (sp == nullptr || dp == nullptr)
            {
                setMessage("No input on that module");
                return true;
            }
            Edit edit;
            edit.connection.srcModule = connectSrc_;
            edit.connection.srcPort = sp->key;
            edit.connection.dstModule = under;
            edit.connection.dstPort = dp->key;
            if (shift_)
            {
                edit.kind = EditKind::kDisconnect;
                setResult("Disconnected", patch_.apply(edit));
            }
            else
            {
                edit.kind = EditKind::kConnect;
                edit.connection.strength = 1.0f;
                EditResult r = patch_.apply(edit);
                setResult("Connected", r);
                if (r == EditResult::kOk)
                {
                    mode_ = PatcherMode::kNavigate;
                    connectSrc_ = kInvalidModuleId;
                }
            }
            return true;
        }
        default: return false;
    }
}

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
