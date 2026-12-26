#ifndef INTERFACE_HARMONY_STORE_H_
#define INTERFACE_HARMONY_STORE_H_
// Harmony state <-> files, independent of the platform file system (host-testable through harmonyStore::Io).
// Lifecycle rules (docs/migration/harmony-persistence.md):
//   * the Harmony model is owned by the project: reset on a new project, replaced on project open / workspace resume;
//   * files are written by the File Manager's own steps (workspace autosave, project save), never by the Harmony UI;
//   * a pristine model has no file (a stale file is removed);
//   * a file this firmware cannot represent (newer version, unknown ids), or one that is not in canonical form, is
//     preserved: its original bytes stay in a file (the workspace copy) and are copied back unchanged on the next save,
//     unless the user changed the Harmony state meanwhile. They are never held in RAM;
//   * a damaged file (bad CRC, truncated, not a HARM container) is discarded: the model starts at defaults;
//   * RAM use is one shared 1 KB scratch buffer, one PersistentState and a few fingerprints.
#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyPersist.h"
#include <stddef.h>
#include <stdint.h>
namespace harmonyStore {
constexpr size_t kScratchSize = harmonyPersist::kMaxImageSize;   // the only large buffer (shared); files above it are never interpreted

// Minimal byte-oriented file access. Paths are the caller's business. Nothing here may allocate.
class Io {
  public:
    virtual ~Io() {}
    virtual bool exists(const char* path) = 0;
    virtual int32_t fileSize(const char* path) = 0;                                          // -1 when missing
    virtual bool read(const char* path, uint32_t offset, uint8_t* buf, uint32_t size) = 0;   // exactly `size` bytes
    virtual bool write(const char* path, const uint8_t* data, uint32_t size) = 0;            // create / replace; true only if complete
    virtual bool copy(const char* from, const char* to) = 0;                                 // create / replace `to`, streamed; true only if complete
    virtual bool remove(const char* path) = 0;
    virtual bool rename(const char* from, const char* to) = 0;
};

enum class LoadResult : uint8_t {
    Absent,        // no file: defaults
    Loaded,        // restored exactly
    Preserved,     // restored or defaulted, original bytes kept for write-back (unsupported or non-canonical file)
    Discarded      // damaged or oversized: defaults
};

LoadResult loadWorkspace(Io& io, const char* path);
// True when the live state differs from what last reached storage (or that is unknown).
bool isDirty();
// Writes the workspace copy. False on failure; the state then stays pending so a later autosave retries.
bool writeWorkspace(Io& io, const char* path);
// Project file -> model, then mirrored into the workspace copy.
LoadResult importFromProject(Io& io, const char* srcPath, const char* workspacePath);
// Model -> project file. False means the project save must be reported as failed.
bool exportToProject(Io& io, const char* destPath);
void resetForNewProject(Io& io, const char* workspacePath);
}
#endif
#endif
