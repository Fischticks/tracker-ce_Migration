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

} // namespace

PatcherSession::PatcherSession(PatchModel& patch)
  : patch_(patch)
{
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
    if (t == nullptr || t->blocks == nullptr || !patch_.getLayout(id, &le) || column < le.column ||
        column - le.column >= t->blockCount)
    {
        return info;
    }
    info.occupied = true;
    info.module = id;
    info.blockIndex = static_cast<uint8_t>(column - le.column);
    info.type = t;
    info.desc = &t->blocks[info.blockIndex];
    return info;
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
        snprintf(out, size, "%.*f%s", decimalsFor(vd->step), static_cast<double>(v), vd->unit);
    }
    return true;
}

bool PatcherSession::blockConnected(const BlockInfo& block) const
{
    if (!block.occupied || block.desc->role == BlockRole::kParameter)
    {
        return false;
    }
    for (uint16_t i = 0; i < patch_.connectionCount(); ++i)
    {
        const ConnectionRecord& c = patch_.connectionAt(i);
        if ((c.srcModule == block.module && c.srcPort == block.desc->key &&
             block.desc->role == BlockRole::kOutput) ||
            (c.dstModule == block.module && c.dstPort == block.desc->key &&
             block.desc->role == BlockRole::kInput))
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
    if (b < 0)
    {
        return false;
    }
    *page = le.page;
    *column = static_cast<uint8_t>(le.column + b);
    *row = le.row;
    return true;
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
                   (c.srcModule == selected_ || c.dstModule == selected_) };
    return true;
}

uint8_t PatcherSession::padLevel(uint8_t pad) const
{
    if (pad >= kPadCount)
    {
        return 0;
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
            const ModuleTypeDescriptor* t = catalogAt(chooser_);
            if (cursorValid_ && t != nullptr && row == cursorRow_ && column > cursorColumn_ &&
                column < cursorColumn_ + t->blockCount && !b.occupied)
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
                BlockRole want = (st->blocks[linkBlock_].role == BlockRole::kOutput)
                                   ? BlockRole::kInput
                                   : BlockRole::kOutput;
                if (b.desc->role == want)
                {
                    return 2;
                }
            }
            return 1;
        }
        case Mode::kMove:
            return b.occupied ? (b.module == selected_ ? 2 : 1) : 0;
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
    const uint8_t column = pad % kGridColumns, row = pad / kGridColumns;
    const BlockInfo b = blockAt(column, row);

    switch (mode_)
    {
        case Mode::kBrowse:
            message_[0] = '\0';
            if (b.occupied)
            {
                selected_ = b.module;
                focus_ = b.blockIndex;
                cursorValid_ = false;
            }
            else
            {
                selected_ = kInvalidModuleId;
                focus_ = 0;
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
        case Mode::kMove: return moveTo(column, row);
        case Mode::kConnect:
        case Mode::kDisconnect:
            if (!b.occupied || b.desc->role == BlockRole::kParameter)
            {
                setMessage("Press an input or output block");
                return true;
            }
            return finishLink(b);
    }
    return false;
}

bool PatcherSession::softKey(uint8_t index)
{
    if (index == 6 || index == 7)
    {
        return changePage(index == 6 ? -1 : +1);
    }
    if (mode_ != Mode::kBrowse)
    {
        if (index == 2)
        {
            mode_ = Mode::kBrowse;
            setMessage("Cancelled");
            return true;
        }
        if (mode_ == Mode::kChoose && index == 0)
        {
            return placeChosenModule();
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
            setMessage("Press the pad to put the selected block on");
            return true;
        case 2: return deleteSelected();
        case 3: return beginLink(Mode::kConnect);
        case 4: return beginLink(Mode::kDisconnect);
        default: return false;
    }
}

bool PatcherSession::arrow(Arrow direction)
{
    const int step = (direction == Arrow::kUp || direction == Arrow::kLeft) ? -1 : +1;
    if (mode_ == Mode::kChoose)
    {
        int n = catalogCount();
        int next = static_cast<int>(chooser_) + step;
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
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr)
    {
        return false;
    }
    int next = static_cast<int>(focus_) + step;
    next = next < 0 ? 0 : (next >= t->blockCount ? t->blockCount - 1 : next);
    if (next == focus_)
    {
        return false;
    }
    focus_ = static_cast<uint8_t>(next);
    touch();
    return true;
}

bool PatcherSession::encoder(int delta)
{
    if (delta == 0)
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
    if (t == nullptr || focus_ >= t->blockCount || t->blocks[focus_].role != BlockRole::kParameter)
    {
        return false;
    }
    const ValueDescriptor* vd = findValue(*t, t->blocks[focus_].key);
    float v = 0.0f;
    if (vd == nullptr || !patch_.getValue(selected_, vd->key, &v))
    {
        return false;
    }
    float next = v + static_cast<float>(delta) * vd->step;
    next = vd->minValue + std::round((next - vd->minValue) / vd->step) * vd->step;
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
    if (patch_.apply(edit) != EditResult::kOk)
    {
        return false;
    }
    touch();
    return true;
}

// -------------------------------------------------------------------------------- actions

bool PatcherSession::placeChosenModule()
{
    const ModuleTypeDescriptor* t = catalogAt(chooser_);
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

bool PatcherSession::moveTo(uint8_t column, uint8_t row)
{
    if (column < focus_)
    {
        setMessage("Does not fit: past the start of the row");
        return true;
    }
    Edit edit;
    edit.kind = EditKind::kMoveModule;
    edit.moduleId = selected_;
    edit.page = page_;
    edit.column = static_cast<uint8_t>(column - focus_);
    edit.row = row;
    EditResult r = patch_.apply(edit);
    if (r == EditResult::kOk)
    {
        mode_ = Mode::kBrowse;
    }
    setResult("Moved", r);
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
    if (t == nullptr || focus_ >= t->blockCount || t->blocks[focus_].role == BlockRole::kParameter)
    {
        setMessage("Select an input or output block first");
        return true;
    }
    linkModule_ = selected_;
    linkBlock_ = focus_;
    mode_ = mode;
    const bool fromOutput = t->blocks[focus_].role == BlockRole::kOutput;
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
    if (sb.role == tb.role)
    {
        setMessage(sb.role == BlockRole::kOutput ? "Connect an output to an input"
                                                 : "Connect an input to an output");
        return true;
    }
    const bool srcIsOutput = sb.role == BlockRole::kOutput;
    ConnectionRecord c;
    c.srcModule = srcIsOutput ? linkModule_ : target.module;
    c.srcPort = srcIsOutput ? sb.key : tb.key;
    c.dstModule = srcIsOutput ? target.module : linkModule_;
    c.dstPort = srcIsOutput ? tb.key : sb.key;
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
        mode_ = Mode::kBrowse;
        setMessage(text);
    }
    else
    {
        setMessage(resultText(r));
    }
    return true;
}

bool PatcherSession::changePage(int delta)
{
    int next = static_cast<int>(page_) + delta;
    next = next < 0 ? 0 : (next >= kMaxPages ? kMaxPages - 1 : next);
    if (next == page_)
    {
        return false;
    }
    page_ = static_cast<uint8_t>(next);
    if (mode_ == Mode::kBrowse)
    {
        clearSelection();
    }
    else if (mode_ == Mode::kChoose)
    {
        cursorValid_ = false;
        mode_ = Mode::kBrowse;
    }
    message_[0] = '\0';
    touch();
    return true;
}

// ------------------------------------------------------------------------ pane and labels

const char* PatcherSession::softKeyLabel(uint8_t index) const
{
    if (index == 6)
    {
        return "Page -";
    }
    if (index == 7)
    {
        return "Page +";
    }
    switch (mode_)
    {
        case Mode::kBrowse:
            switch (index)
            {
                case 0: return "Add";
                case 1: return "Move";
                case 2: return "Delete";
                case 3: return "Connect";
                case 4: return "Discon.";
                default: return "";
            }
        case Mode::kChoose:
            return index == 0 ? "Place" : (index == 2 ? "Cancel" : "");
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
    return t != nullptr ? t->blockCount : 0;
}

int8_t PatcherSession::paneCursor() const
{
    if (mode_ == Mode::kChoose)
    {
        return static_cast<int8_t>(chooser_);
    }
    return selected_ != kInvalidModuleId ? static_cast<int8_t>(focus_) : -1;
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
        const ModuleTypeDescriptor* t = catalogAt(row);
        if (t != nullptr)
        {
            snprintf(name, nameSize, "%s", t->name);
            snprintf(value, valueSize, "%u blocks", static_cast<unsigned>(t->blockCount));
        }
        return;
    }
    const ModuleTypeDescriptor* t = typeOf(selected_);
    if (t == nullptr || row >= t->blockCount)
    {
        return;
    }
    const BlockDescriptor& b = t->blocks[row];
    snprintf(name, nameSize, "%s", b.label);
    if (b.role == BlockRole::kParameter)
    {
        BlockInfo info;
        info.occupied = true;
        info.module = selected_;
        info.type = t;
        info.desc = &b;
        blockValueText(info, value, valueSize);
    }
    else
    {
        peerText(selected_, b, value, valueSize);
    }
}

const char* PatcherSession::statusLine() const
{
    if (message_[0] != '\0')
    {
        return message_;
    }
    switch (mode_)
    {
        case Mode::kChoose: return "Up/Down or knob: choose. Place to add.";
        case Mode::kMove: return "Press the pad to put the selected block on";
        case Mode::kConnect: return "Press a block to connect to";
        case Mode::kDisconnect: return "Press a block to disconnect from";
        case Mode::kBrowse: break;
    }
    if (selected_ != kInvalidModuleId)
    {
        return "Knob edits. Up/Down: parameter. Pads: other blocks";
    }
    return cursorValid_ ? "Empty pad selected. Add places a module here"
                        : "Press a pad: a block selects it, an empty pad picks a place";
}

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
