#ifndef MODULAR_PATCH_MODEL_H_
#define MODULAR_PATCH_MODEL_H_

// Authored patch model (layer 1 of D-013). Fixed-capacity, no heap, no Tracker dependencies.
//
// Every edit is validated completely before anything is changed: a rejected edit leaves the
// model exactly as it was (D-017). Every successful edit can report its inverse edit; applying
// the inverse restores the previous state, including the connections removed with a module
// (D-018). There is no undo ring (Q-M6): the caller keeps whatever inverse records it wants.
#ifdef MODULAR_INSTRUMENT

#include <cstddef>
#include "ModelTypes.h"
#include "ModuleRegistry.h"

namespace modular::model
{

enum class EditKind : uint8_t
{
    kNone = 0,
    kAddModule,     // type, page, column, row  -> new id (see lastAddedModuleId)
    kRemoveModule,  // moduleId; removes incident connections
    kMoveModule,    // moduleId, page, column, row (layout only)
    kRestoreModule, // module, page/column/row, restoredConnections (inverse of kRemoveModule)
    kConnect,       // connection
    kDisconnect,    // connection endpoints (strength/flags ignored when matching)
    kSetValue,      // moduleId, key, value (an option may change the layout; its inverse
                    // then carries the connections removed with the hidden blocks)
    kSetStrength,   // connection endpoints + strength (-10..+10; 1 = unity); flags untouched
    kSetPageName    // page, name
};

enum class EditResult : uint8_t
{
    kOk = 0,
    kInvalidEdit,
    kUnknownType,
    kDescriptorTooLarge,
    kNoSuchModule,
    kNoSuchPage,
    kNoSuchPort,
    kNoSuchValue,
    kPlacementOutOfGrid,
    kPlacementOverlap,
    kModelFull,
    kIdsExhausted,
    kIdInUse,
    kWrongDirection,
    kDuplicateConnection,
    kNoSuchConnection,
    kInvalidValue
};

struct Edit
{
    EditKind kind = EditKind::kNone;
    ModuleTypeRef type{};
    ModuleId moduleId = kInvalidModuleId;
    uint8_t page = 0;
    uint8_t column = 0;
    uint8_t row = 0;
    ValueKey key = 0;
    float value = 0.0f;
    ConnectionRecord connection{};
    char name[kPageNameCapacity] = {};
    // Only used by kRestoreModule:
    ModuleRecord module{};
    uint16_t restoredConnectionCount = 0;
    ConnectionRecord restoredConnections[kMaxConnections];
};

class PatchModel
{
  public:
    // Applies one edit atomically. If `inverse` is non-null and the edit succeeds, it receives the
    // edit that undoes this one. On failure the model and `inverse` are unchanged.
    EditResult apply(const Edit& edit, Edit* inverse = nullptr);

    // Counts successful edits and loads; lets a caller tell whether the patch changed (unsaved
    // indicator, workspace autosave). Not stored in the file.
    uint32_t revision() const { return revision_; }
    // Empties the patch (no modules, connections or page names); ids restart.
    void clear();

    // ---- Patch file (core/modular/model/PatchFile.cpp) ----
    // Binary, little-endian, versioned, CRC-protected. See PatchFile.cpp for the layout.
    static constexpr size_t kMaxFileBytes = 16 * 1024;
    // Writes the patch into `out`; returns the byte count, or 0 if `capacity` is too small.
    size_t serialize(uint8_t* out, size_t capacity) const;
    enum class LoadResult : uint8_t
    {
        kOk, kTooShort, kBadMagic, kBadVersion, kBadChecksum, kCorrupt, kUnknownType, kNoMemory
    };
    // Replaces the patch with the file content. On any failure the patch is left unchanged.
    LoadResult deserialize(const uint8_t* data, size_t size);

    // Queries
    uint8_t moduleCount() const { return moduleCount_; }
    uint16_t connectionCount() const { return connectionCount_; }
    // Id handed out by the most recent successful kAddModule (or kInvalidModuleId).
    ModuleId lastAddedModuleId() const { return lastAdded_; }
    // Number of ids ever allocated in this patch session; ids are never reused.
    uint16_t idsAllocated() const { return idCounter_; }
    const ModuleRecord* findModule(ModuleId id) const;
    bool getLayout(ModuleId id, LayoutEntry* out) const;
    const ConnectionRecord& connectionAt(uint16_t index) const { return connections_[index]; }
    bool getValue(ModuleId id, ValueKey key, float* out) const;
    const char* pageName(uint8_t page) const;
    // Module whose blocks cover the given cell, or kInvalidModuleId. A module covers its present
    // blocks (option-dependent) cells to the right of its origin cell.
    ModuleId moduleAtCell(uint8_t page, uint8_t column, uint8_t row) const;
    // Id stored in table slot 0..kMaxModules-1, or kInvalidModuleId for an empty slot. Lets a
    // caller walk the live modules without scanning every id ever allocated.
    ModuleId moduleIdAtSlot(uint8_t slot) const;

    // Consistency check used by the host self-check: ids unique, every module has layout inside
    // the grid, no overlaps, every connection endpoint exists with the right direction, no
    // duplicate connections.
    bool checkInvariants() const;

  private:
    EditResult applyImpl(const Edit& edit, Edit* inverse);
    int findModuleSlot(ModuleId id) const;
    int findLayoutSlot(ModuleId id) const;
    int findConnection(const ConnectionRecord& c) const;
    EditResult checkPlacement(const ModuleTypeDescriptor& type,
                              unsigned width,
                              uint8_t page,
                              uint8_t column,
                              uint8_t row,
                              ModuleId ignoreId) const;
    EditResult checkConnection(const ConnectionRecord& c, bool pendingModuleId) const;
    void removeConnectionAt(uint16_t index);

    ModuleRecord modules_[kMaxModules];
    LayoutEntry layout_[kMaxModules];
    ConnectionRecord connections_[kMaxConnections];
    PageRecord pages_[kMaxPages];
    uint16_t connectionCount_ = 0;
    uint32_t revision_ = 0;
    uint16_t idCounter_ = 0; // all-zero initial state so the object can live in .bss
    uint8_t moduleCount_ = 0;
    ModuleId lastAdded_ = kInvalidModuleId;
};

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_PATCH_MODEL_H_ */
