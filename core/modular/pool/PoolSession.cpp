#include "PoolSession.h"

#ifdef MODULAR_INSTRUMENT

#include "PlatformServices.h"
#include "PoolStore.h"
#include "fileManager.h"
#include "fileTransfer.h"

#include <cstring>

namespace modular::pool
{
namespace
{
bool gReloading = false;

class PlatformPoolFs final : public PoolFs
{
  public:
    static FileSystem* fs() { return platform_services::fileSystem(); }

    bool exists(const char* path) override { return fs() != nullptr && fs()->exists(path); }

    bool makeDir(const char* path) override
    {
        FileSystem* f = fs();
        if (f == nullptr)
        {
            return false;
        }
        if (f->exists(path))
        {
            return true;
        }
        // The modular working folder is hidden; project folders are ordinary ones.
        const bool hidden = std::strncmp(path, "ModularWorkspace", 16) == 0;
        return f->mkdir(hidden ? 1 : 0, path, false);
    }

    bool copyFile(const char* from, const char* to) override
    {
        FileSystem* f = fs();
        return f != nullptr && cFileTransfer::copyFile(f, from, to);
    }

    bool removeTree(const char* path) override
    {
        FileSystem* f = fs();
        return f != nullptr && (!f->exists(path) || f->removeDirWithFiles(path));
    }
};

bool startReload()
{
    if (newFileManager.getStatus() != fmIdle || newFileManager.getCurrentOperation() != fmNoOperation)
    {
        return false;
    }
    if (!newFileManager.openProjectFromWorkspace())
    {
        return false;
    }
    gReloading = true;
    return true;
}
} // namespace

bool saveProjectPool(const char* projectName)
{
    newFileManager.flushWorkspaceSave(); // false when busy; the workspace files are then as they are
    PlatformPoolFs fs;
    const Result r = saveToProject(fs, projectName);
    return r != Result::kIoError;
}

bool loadProjectPool(const char* projectName)
{
    PlatformPoolFs fs;
    const Result r = loadFromProject(fs, projectName);
    if (r == Result::kIoError)
    {
        return false;
    }
    if (r == Result::kNoPool)
    {
        return resetPool();
    }
    return startReload();
}

bool resetPool()
{
    if (newFileManager.getStatus() != fmIdle || newFileManager.getCurrentOperation() != fmNoOperation)
    {
        return false;
    }
    newFileManager.createNewProjectInWorkspace();
    return startReload();
}

void update()
{
    if (gReloading && newFileManager.getStatus() >= fmLoadEnd)
    {
        gReloading = false;
        newFileManager.clearStatus();
    }
}

} // namespace modular::pool

#endif
