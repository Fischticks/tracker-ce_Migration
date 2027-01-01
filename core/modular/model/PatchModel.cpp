#include "PatchModel.h"

#ifdef MODULAR_INSTRUMENT

#include <cstring>

namespace modular::model
{

namespace
{

bool isNaN(float v)
{
    return v != v;
}

// Resets the scalar fields of an Edit without constructing a large temporary. Only the first
// `restoredConnectionCount` entries of restoredConnections are meaningful, so the array is not
// cleared. (Assigning `Edit{}` triggers a GCC 13 internal compiler error on the host.)
void resetEdit(Edit* e)
{
    e->kind = EditKind::kNone;
    e->type = ModuleTypeRef{};
    e->moduleId = kInvalidModuleId;
    e->page = 0;
    e->column = 0;
    e->row = 0;
    e->key = 0;
    e->value = 0.0f;
    e->connection = ConnectionRecord{};
    memset(e->name, 0, sizeof(e->name));
    e->module = ModuleRecord{};
    e->restoredConnectionCount = 0;
}

bool sameEndpoints(const ConnectionRecord& a, const ConnectionRecord& b)
{
    return a.srcModule == b.srcModule && a.srcPort == b.srcPort && a.dstModule == b.dstModule &&
           a.dstPort == b.dstPort;
}

} // namespace

int PatchModel::findModuleSlot(ModuleId id) const
{
    if (id == kInvalidModuleId)
    {
        return -1;
    }
    for (int i = 0; i < kMaxModules; ++i)
    {
        if (modules_[i].id == id)
        {
            return i;
        }
    }
    return -1;
}

int PatchModel::findLayoutSlot(ModuleId id) const
{
    if (id == kInvalidModuleId)
    {
        return -1;
    }
    for (int i = 0; i < kMaxModules; ++i)
    {
        if (layout_[i].id == id)
        {
            return i;
        }
    }
    return -1;
}

int PatchModel::findConnection(const ConnectionRecord& c) const
{
    for (uint16_t i = 0; i < connectionCount_; ++i)
    {
        if (sameEndpoints(connections_[i], c))
        {
            return i;
        }
    }
    return -1;
}

const ModuleRecord* PatchModel::findModule(ModuleId id) const
{
    int s = findModuleSlot(id);
    return (s >= 0) ? &modules_[s] : nullptr;
}

bool PatchModel::getLayout(ModuleId id, LayoutEntry* out) const
{
    int s = findLayoutSlot(id);
    if (s < 0)
    {
        return false;
    }
    if (out != nullptr)
    {
        *out = layout_[s];
    }
    return true;
}

bool PatchModel::getValue(ModuleId id, ValueKey key, float* out) const
{
    const ModuleRecord* m = findModule(id);
    if (m == nullptr)
    {
        return false;
    }
    for (uint8_t i = 0; i < m->slotCount; ++i)
    {
        if (m->slots[i].key == key)
        {
            if (out != nullptr)
            {
                *out = m->slots[i].value;
            }
            return true;
        }
    }
    return false;
}

const char* PatchModel::pageName(uint8_t page) const
{
    return (page < kMaxPages) ? pages_[page].name : nullptr;
}

// Row-major, no wrapping: the blocks of a module are consecutive cells of one row starting at the
// origin cell. A footprint that would cross the right edge of the page is rejected (Q-M2, D-017).
EditResult PatchModel::checkPlacement(const ModuleTypeDescriptor& type,
                                      unsigned width,
                                      uint8_t page,
                                      uint8_t column,
                                      uint8_t row,
                                      ModuleId ignoreId) const
{
    if (page >= kMaxPages)
    {
        return EditResult::kNoSuchPage;
    }
    (void)type;
    if (width == 0 || column >= kGridColumns || row >= kGridRows ||
        static_cast<unsigned>(column) + width > kGridColumns)
    {
        return EditResult::kPlacementOutOfGrid;
    }
    for (int i = 0; i < kMaxModules; ++i)
    {
        const LayoutEntry& other = layout_[i];
        if (other.id == kInvalidModuleId || other.id == ignoreId || other.page != page ||
            other.row != row)
        {
            continue;
        }
        const ModuleRecord* om = findModule(other.id);
        const ModuleTypeDescriptor* ot = (om != nullptr) ? findModuleType(om->type) : nullptr;
        unsigned otherBlocks = (ot != nullptr) ? presentBlockCount(om, *ot) : 1u;
        unsigned aBegin = column;
        unsigned aEnd = column + width;
        unsigned bBegin = other.column;
        unsigned bEnd = other.column + otherBlocks;
        if (aBegin < bEnd && bBegin < aEnd)
        {
            return EditResult::kPlacementOverlap;
        }
    }
    return EditResult::kOk;
}

// `pendingModuleId`: when restoring a module, its id is not yet live, so endpoints naming it are
// validated against the module being restored by the caller instead of the table.
EditResult PatchModel::checkConnection(const ConnectionRecord& c, bool pendingModuleId) const
{
    (void)pendingModuleId;
    if (isNaN(c.strength))
    {
        return EditResult::kInvalidValue;
    }
    const ModuleRecord* src = findModule(c.srcModule);
    const ModuleRecord* dst = findModule(c.dstModule);
    if (src == nullptr || dst == nullptr)
    {
        return EditResult::kNoSuchModule;
    }
    const ModuleTypeDescriptor* st = findModuleType(src->type);
    const ModuleTypeDescriptor* dt = findModuleType(dst->type);
    if (st == nullptr || dt == nullptr)
    {
        return EditResult::kUnknownType;
    }
    const PortDescriptor* sp = findPort(*st, c.srcPort);
    const PortDescriptor* dp = findPort(*dt, c.dstPort);
    if (sp == nullptr || dp == nullptr || !portPresent(src, *st, c.srcPort) ||
        !portPresent(dst, *dt, c.dstPort))
    {
        return EditResult::kNoSuchPort;
    }
    if (sp->direction != PortDirection::kOutput || dp->direction != PortDirection::kInput)
    {
        return EditResult::kWrongDirection;
    }
    return EditResult::kOk;
}

void PatchModel::removeConnectionAt(uint16_t index)
{
    // Stable compaction: remaining connections keep their relative order.
    for (uint16_t i = index; i + 1 < connectionCount_; ++i)
    {
        connections_[i] = connections_[i + 1];
    }
    --connectionCount_;
    connections_[connectionCount_] = ConnectionRecord{};
}

EditResult PatchModel::apply(const Edit& edit, Edit* inverse)
{
    switch (edit.kind)
    {
        case EditKind::kAddModule:
        {
            const ModuleTypeDescriptor* t = findModuleType(edit.type);
            if (t == nullptr)
            {
                return EditResult::kUnknownType;
            }
            if (t->valueCount > kMaxValueSlots)
            {
                return EditResult::kDescriptorTooLarge;
            }
            if (moduleCount_ >= kMaxModules)
            {
                return EditResult::kModelFull;
            }
            if (idCounter_ >= 0xFFFFu)
            {
                return EditResult::kIdsExhausted;
            }
            EditResult r = checkPlacement(*t, presentBlockCount(nullptr, *t), edit.page, edit.column,
                                          edit.row, kInvalidModuleId);
            if (r != EditResult::kOk)
            {
                return r;
            }
            // ---- validated; mutate ----
            int slot = -1;
            for (int i = 0; i < kMaxModules; ++i)
            {
                if (modules_[i].id == kInvalidModuleId)
                {
                    slot = i;
                    break;
                }
            }
            ModuleId id = static_cast<ModuleId>(++idCounter_);
            ModuleRecord& m = modules_[slot];
            m = ModuleRecord{};
            m.id = id;
            m.type = edit.type;
            m.slotCount = t->valueCount;
            for (uint8_t i = 0; i < t->valueCount; ++i)
            {
                m.slots[i].key = t->values[i].key;
                m.slots[i].kind = t->values[i].kind;
                m.slots[i].value = t->values[i].defaultValue;
            }
            layout_[slot] = LayoutEntry{ id, edit.page, edit.column, edit.row };
            ++moduleCount_;
            lastAdded_ = id;
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kRemoveModule;
                inverse->moduleId = id;
            }
            return EditResult::kOk;
        }

        case EditKind::kRemoveModule:
        {
            int slot = findModuleSlot(edit.moduleId);
            if (slot < 0)
            {
                return EditResult::kNoSuchModule;
            }
            // ---- validation complete (removal cannot fail); build inverse first, then mutate ----
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kRestoreModule;
                inverse->moduleId = edit.moduleId;
                inverse->module = modules_[slot];
                int ls = findLayoutSlot(edit.moduleId);
                if (ls >= 0)
                {
                    inverse->page = layout_[ls].page;
                    inverse->column = layout_[ls].column;
                    inverse->row = layout_[ls].row;
                }
                for (uint16_t i = 0; i < connectionCount_; ++i)
                {
                    if (connections_[i].srcModule == edit.moduleId ||
                        connections_[i].dstModule == edit.moduleId)
                    {
                        inverse->restoredConnections[inverse->restoredConnectionCount++] =
                          connections_[i];
                    }
                }
            }
            for (uint16_t i = 0; i < connectionCount_;)
            {
                if (connections_[i].srcModule == edit.moduleId ||
                    connections_[i].dstModule == edit.moduleId)
                {
                    removeConnectionAt(i);
                }
                else
                {
                    ++i;
                }
            }
            int ls = findLayoutSlot(edit.moduleId);
            if (ls >= 0)
            {
                layout_[ls] = LayoutEntry{};
            }
            modules_[slot] = ModuleRecord{};
            --moduleCount_;
            return EditResult::kOk;
        }

        case EditKind::kMoveModule:
        {
            const ModuleRecord* m = findModule(edit.moduleId);
            int ls = findLayoutSlot(edit.moduleId);
            if (m == nullptr || ls < 0)
            {
                return EditResult::kNoSuchModule;
            }
            const ModuleTypeDescriptor* t = findModuleType(m->type);
            if (t == nullptr)
            {
                return EditResult::kUnknownType;
            }
            EditResult r = checkPlacement(*t, presentBlockCount(m, *t), edit.page, edit.column, edit.row,
                                          edit.moduleId);
            if (r != EditResult::kOk)
            {
                return r;
            }
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kMoveModule;
                inverse->moduleId = edit.moduleId;
                inverse->page = layout_[ls].page;
                inverse->column = layout_[ls].column;
                inverse->row = layout_[ls].row;
            }
            layout_[ls].page = edit.page; // layout only: identity, values, connections untouched
            layout_[ls].column = edit.column;
            layout_[ls].row = edit.row;
            return EditResult::kOk;
        }

        case EditKind::kRestoreModule:
        {
            const ModuleRecord& rm = edit.module;
            if (rm.id == kInvalidModuleId || rm.id > idCounter_)
            {
                return EditResult::kInvalidEdit; // only ids this session has handed out
            }
            if (findModuleSlot(rm.id) >= 0)
            {
                return EditResult::kIdInUse;
            }
            const ModuleTypeDescriptor* t = findModuleType(rm.type);
            if (t == nullptr)
            {
                return EditResult::kUnknownType;
            }
            if (rm.slotCount > kMaxValueSlots)
            {
                return EditResult::kDescriptorTooLarge;
            }
            if (moduleCount_ >= kMaxModules)
            {
                return EditResult::kModelFull;
            }
            if (edit.restoredConnectionCount > kMaxConnections ||
                static_cast<unsigned>(connectionCount_) + edit.restoredConnectionCount >
                  kMaxConnections)
            {
                return EditResult::kModelFull;
            }
            EditResult r = checkPlacement(*t, presentBlockCount(&rm, *t), edit.page, edit.column,
                                          edit.row, kInvalidModuleId);
            if (r != EditResult::kOk)
            {
                return r;
            }
            // Validate each restored connection against the table plus the module being restored.
            // Done on a scratch copy of the module table slot to keep apply() atomic: we validate
            // by temporarily considering the module live without mutating the model.
            for (uint16_t i = 0; i < edit.restoredConnectionCount; ++i)
            {
                const ConnectionRecord& c = edit.restoredConnections[i];
                if (c.srcModule != rm.id && c.dstModule != rm.id)
                {
                    return EditResult::kInvalidEdit;
                }
                if (isNaN(c.strength))
                {
                    return EditResult::kInvalidValue;
                }
                const ModuleRecord* srcM = (c.srcModule == rm.id) ? &rm : findModule(c.srcModule);
                const ModuleRecord* dstM = (c.dstModule == rm.id) ? &rm : findModule(c.dstModule);
                if (srcM == nullptr || dstM == nullptr)
                {
                    return EditResult::kNoSuchModule;
                }
                const ModuleTypeDescriptor* st = findModuleType(srcM->type);
                const ModuleTypeDescriptor* dt = findModuleType(dstM->type);
                if (st == nullptr || dt == nullptr)
                {
                    return EditResult::kUnknownType;
                }
                const PortDescriptor* sp = findPort(*st, c.srcPort);
                const PortDescriptor* dp = findPort(*dt, c.dstPort);
                if (sp == nullptr || dp == nullptr || !portPresent(srcM, *st, c.srcPort) ||
                    !portPresent(dstM, *dt, c.dstPort))
                {
                    return EditResult::kNoSuchPort;
                }
                if (sp->direction != PortDirection::kOutput ||
                    dp->direction != PortDirection::kInput)
                {
                    return EditResult::kWrongDirection;
                }
                if (findConnection(c) >= 0)
                {
                    return EditResult::kDuplicateConnection;
                }
                for (uint16_t j = 0; j < i; ++j)
                {
                    if (sameEndpoints(edit.restoredConnections[j], c))
                    {
                        return EditResult::kDuplicateConnection;
                    }
                }
            }
            // ---- validated; mutate ----
            int slot = -1;
            for (int i = 0; i < kMaxModules; ++i)
            {
                if (modules_[i].id == kInvalidModuleId)
                {
                    slot = i;
                    break;
                }
            }
            modules_[slot] = rm;
            layout_[slot] = LayoutEntry{ rm.id, edit.page, edit.column, edit.row };
            ++moduleCount_;
            for (uint16_t i = 0; i < edit.restoredConnectionCount; ++i)
            {
                connections_[connectionCount_++] = edit.restoredConnections[i];
            }
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kRemoveModule;
                inverse->moduleId = rm.id;
            }
            return EditResult::kOk;
        }

        case EditKind::kConnect:
        {
            EditResult r = checkConnection(edit.connection, false);
            if (r != EditResult::kOk)
            {
                return r;
            }
            if (findConnection(edit.connection) >= 0)
            {
                return EditResult::kDuplicateConnection;
            }
            if (connectionCount_ >= kMaxConnections)
            {
                return EditResult::kModelFull;
            }
            connections_[connectionCount_++] = edit.connection;
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kDisconnect;
                inverse->connection = edit.connection;
            }
            return EditResult::kOk;
        }

        case EditKind::kDisconnect:
        {
            int idx = findConnection(edit.connection);
            if (idx < 0)
            {
                return EditResult::kNoSuchConnection;
            }
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kConnect;
                inverse->connection = connections_[idx]; // preserves strength and flags
            }
            removeConnectionAt(static_cast<uint16_t>(idx));
            return EditResult::kOk;
        }

        case EditKind::kSetStrength:
        {
            int idx = findConnection(edit.connection);
            if (idx < 0)
            {
                return EditResult::kNoSuchConnection;
            }
            const float st = edit.connection.strength;
            if (isNaN(st) || st < -kMaxStrength || st > kMaxStrength)
            {
                return EditResult::kInvalidValue;
            }
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kSetStrength;
                inverse->connection = connections_[idx];
            }
            connections_[idx].strength = st;
            return EditResult::kOk;
        }

        case EditKind::kSetValue:
        {
            int slot = findModuleSlot(edit.moduleId);
            if (slot < 0)
            {
                return EditResult::kNoSuchModule;
            }
            if (isNaN(edit.value))
            {
                return EditResult::kInvalidValue;
            }
            ModuleRecord& m = modules_[slot];
            int vi = -1;
            for (uint8_t i = 0; i < m.slotCount; ++i)
            {
                if (m.slots[i].key == edit.key)
                {
                    vi = i;
                    break;
                }
            }
            if (vi < 0)
            {
                return EditResult::kNoSuchValue;
            }
            const ModuleTypeDescriptor* t = findModuleType(m.type);
            // An option that switches blocks changes the module's layout: the new footprint must
            // fit, connections on blocks that disappear are removed (and restored by the inverse).
            uint16_t removed[kMaxConnections];
            uint16_t removedCount = 0;
            ModuleRecord trial = m;
            trial.slots[vi].value = edit.value;
            const bool layoutChange = t != nullptr && optionAffectsLayout(*t, edit.key);
            if (layoutChange)
            {
                const unsigned newWidth = presentBlockCount(&trial, *t);
                if (newWidth > presentBlockCount(&m, *t))
                {
                    const int ls = findLayoutSlot(edit.moduleId);
                    if (ls < 0)
                    {
                        return EditResult::kNoSuchModule;
                    }
                    EditResult r = checkPlacement(*t, newWidth, layout_[ls].page,
                                                  layout_[ls].column, layout_[ls].row,
                                                  edit.moduleId);
                    if (r != EditResult::kOk)
                    {
                        return r;
                    }
                }
                for (uint16_t i = 0; i < connectionCount_; ++i)
                {
                    const ConnectionRecord& c = connections_[i];
                    const bool lost = (c.srcModule == m.id && !portPresent(&trial, *t, c.srcPort)) ||
                                      (c.dstModule == m.id && !portPresent(&trial, *t, c.dstPort));
                    if (lost)
                    {
                        removed[removedCount++] = i;
                    }
                }
            }
            // Connections handed back by an inverse edit.
            if (edit.restoredConnectionCount > 0)
            {
                if (!layoutChange || edit.restoredConnectionCount > kMaxConnections ||
                    static_cast<unsigned>(connectionCount_) - removedCount +
                        edit.restoredConnectionCount > kMaxConnections)
                {
                    return EditResult::kModelFull;
                }
                for (uint16_t i = 0; i < edit.restoredConnectionCount; ++i)
                {
                    const ConnectionRecord& c = edit.restoredConnections[i];
                    if (c.srcModule != m.id && c.dstModule != m.id)
                    {
                        return EditResult::kInvalidEdit;
                    }
                    if (isNaN(c.strength))
                    {
                        return EditResult::kInvalidValue;
                    }
                    const ModuleRecord* srcM = (c.srcModule == m.id) ? &trial : findModule(c.srcModule);
                    const ModuleRecord* dstM = (c.dstModule == m.id) ? &trial : findModule(c.dstModule);
                    if (srcM == nullptr || dstM == nullptr)
                    {
                        return EditResult::kNoSuchModule;
                    }
                    const ModuleTypeDescriptor* st = findModuleType(srcM->type);
                    const ModuleTypeDescriptor* dt = findModuleType(dstM->type);
                    if (st == nullptr || dt == nullptr)
                    {
                        return EditResult::kUnknownType;
                    }
                    const PortDescriptor* sp = findPort(*st, c.srcPort);
                    const PortDescriptor* dp = findPort(*dt, c.dstPort);
                    if (sp == nullptr || dp == nullptr || !portPresent(srcM, *st, c.srcPort) ||
                        !portPresent(dstM, *dt, c.dstPort))
                    {
                        return EditResult::kNoSuchPort;
                    }
                    if (sp->direction != PortDirection::kOutput ||
                        dp->direction != PortDirection::kInput)
                    {
                        return EditResult::kWrongDirection;
                    }
                    if (findConnection(c) >= 0)
                    {
                        return EditResult::kDuplicateConnection;
                    }
                    for (uint16_t j = 0; j < i; ++j)
                    {
                        if (sameEndpoints(edit.restoredConnections[j], c))
                        {
                            return EditResult::kDuplicateConnection;
                        }
                    }
                }
            }
            // ---- validated; build the inverse, then mutate ----
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kSetValue;
                inverse->moduleId = edit.moduleId;
                inverse->key = edit.key;
                inverse->value = m.slots[vi].value;
                for (uint16_t i = 0; i < removedCount; ++i)
                {
                    inverse->restoredConnections[inverse->restoredConnectionCount++] =
                      connections_[removed[i]];
                }
            }
            for (int i = static_cast<int>(removedCount) - 1; i >= 0; --i)
            {
                removeConnectionAt(removed[i]);
            }
            m.slots[vi].value = edit.value;
            for (uint16_t i = 0; i < edit.restoredConnectionCount; ++i)
            {
                connections_[connectionCount_++] = edit.restoredConnections[i];
            }
            return EditResult::kOk;
        }

        case EditKind::kSetPageName:
        {
            if (edit.page >= kMaxPages)
            {
                return EditResult::kNoSuchPage;
            }
            size_t len = 0;
            while (len < kPageNameCapacity && edit.name[len] != '\0')
            {
                ++len;
            }
            if (len >= kPageNameCapacity)
            {
                return EditResult::kInvalidEdit; // not terminated within capacity
            }
            if (inverse != nullptr)
            {
                resetEdit(inverse);
                inverse->kind = EditKind::kSetPageName;
                inverse->page = edit.page;
                memcpy(inverse->name, pages_[edit.page].name, kPageNameCapacity);
            }
            memset(pages_[edit.page].name, 0, kPageNameCapacity);
            memcpy(pages_[edit.page].name, edit.name, len);
            return EditResult::kOk;
        }

        case EditKind::kNone:
        default: return EditResult::kInvalidEdit;
    }
}

bool PatchModel::checkInvariants() const
{
    unsigned live = 0;
    for (int i = 0; i < kMaxModules; ++i)
    {
        const ModuleRecord& m = modules_[i];
        if (m.id == kInvalidModuleId)
        {
            if (layout_[i].id != kInvalidModuleId)
            {
                return false;
            }
            continue;
        }
        ++live;
        if (m.id > idCounter_ || findModuleSlot(m.id) != i)
        {
            return false;
        }
        const ModuleTypeDescriptor* t = findModuleType(m.type);
        LayoutEntry le;
        if (t == nullptr || !getLayout(m.id, &le))
        {
            return false;
        }
        if (le.page >= kMaxPages || le.row >= kGridRows || le.column >= kGridColumns ||
            static_cast<unsigned>(le.column) + presentBlockCount(&m, *t) > kGridColumns)
        {
            return false;
        }
        for (int j = i + 1; j < kMaxModules; ++j)
        {
            if (modules_[j].id == kInvalidModuleId)
            {
                continue;
            }
            LayoutEntry lo;
            const ModuleTypeDescriptor* to = findModuleType(modules_[j].type);
            if (to == nullptr || !getLayout(modules_[j].id, &lo))
            {
                return false;
            }
            if (lo.page == le.page && lo.row == le.row)
            {
                unsigned aBegin = le.column, aEnd = le.column + presentBlockCount(&m, *t);
                unsigned bBegin = lo.column, bEnd = lo.column + presentBlockCount(&modules_[j], *to);
                if (aBegin < bEnd && bBegin < aEnd)
                {
                    return false;
                }
            }
        }
    }
    if (live != moduleCount_)
    {
        return false;
    }
    for (uint16_t i = 0; i < connectionCount_; ++i)
    {
        if (checkConnection(connections_[i], false) != EditResult::kOk)
        {
            return false;
        }
        for (uint16_t j = i + 1; j < connectionCount_; ++j)
        {
            if (sameEndpoints(connections_[i], connections_[j]))
            {
                return false;
            }
        }
    }
    return true;
}

ModuleId PatchModel::moduleAtCell(uint8_t page, uint8_t column, uint8_t row) const
{
    for (int i = 0; i < kMaxModules; ++i)
    {
        const LayoutEntry& l = layout_[i];
        if (l.id == kInvalidModuleId || l.page != page || l.row != row)
        {
            continue;
        }
        const ModuleRecord* m = findModule(l.id);
        const ModuleTypeDescriptor* t = (m != nullptr) ? findModuleType(m->type) : nullptr;
        unsigned blocks = (t != nullptr) ? presentBlockCount(m, *t) : 1u;
        if (column >= l.column && column < l.column + blocks)
        {
            return l.id;
        }
    }
    return kInvalidModuleId;
}

ModuleId PatchModel::moduleIdAtSlot(uint8_t slot) const
{
    return (slot < kMaxModules) ? modules_[slot].id : kInvalidModuleId;
}

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
