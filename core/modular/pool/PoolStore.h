#ifndef MODULAR_POOL_POOLSTORE_H_
#define MODULAR_POOL_POOLSTORE_H_

// Saving and restoring the sample pool with a Modular Instrument project.
//
// The pool lives in the hidden working folder ModularWorkspace/pool (the Tracker CE file manager's
// workspace: project.mt, patterns/, instruments/*.pti, samples/*.wav, one pair per slot). A project
// keeps its own copy in ModularProjects/<name>/pool/. Saving copies the workspace files there,
// opening copies them back. Only a narrow file-system interface is used so that the logic can be
// host-tested.
//
// Files are plain copies: the imported original files are never touched, and edits to pooled samples
// only ever change the workspace copy.
#ifdef MODULAR_INSTRUMENT

#include <cstddef>

namespace modular::pool
{

inline constexpr const char* kWorkspacePool = "ModularWorkspace/pool";
inline constexpr int kSlots = 48;
inline constexpr int kMaxPatterns = 255;

class PoolFs
{
  public:
    virtual ~PoolFs() = default;
    virtual bool exists(const char* path) = 0;
    virtual bool makeDir(const char* path) = 0;                  // one level; ok if it exists
    virtual bool copyFile(const char* from, const char* to) = 0; // replaces the destination
    virtual bool removeTree(const char* path) = 0;               // ok if absent
};

enum class Result
{
    kOk,
    kNoPool, // the source has no pool (project saved before pools existed)
    kIoError,
};

// Workspace -> ModularProjects/<name>/pool. The project folder must already exist.
Result saveToProject(PoolFs& fs, const char* projectName);
// ModularProjects/<name>/pool -> workspace (the workspace pool folder is replaced). kNoPool leaves
// the workspace untouched.
Result loadFromProject(PoolFs& fs, const char* projectName);

} // namespace modular::pool

#endif // MODULAR_INSTRUMENT
#endif
