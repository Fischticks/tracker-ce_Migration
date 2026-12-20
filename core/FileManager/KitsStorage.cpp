#include "KitsStorage.h"

#ifdef MOD_INSTRUMENT_KITS

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "kitData.h"
#include "mtStructs.h"

#include <cstdio>
#include <cstring>

namespace
{
constexpr size_t kTempPathSize = PATCH_SIZE + 8;

// Name of the staging file written before the real file is replaced.
bool makeTempPath(const char* path, char* out)
{
    const int written = snprintf(out, kTempPathSize, "%s.tmp", path);
    return written > 0 && static_cast<size_t>(written) < kTempPathSize;
}

bool readImageFile(FileSystem* fs, const char* path)
{
    auto info = fs->openFile(path);
    if (!std::get<0>(info))
    {
        return false;
    }
    auto file = std::get<1>(info);
    kits::FileImage image;
    const int32_t got = fs->readFile(&image, sizeof(image), file);
    fs->closeFile(file);
    if (got != static_cast<int32_t>(sizeof(image)))
    {
        return false;
    }
    return kits::loadImage(image, kTotalInstrumentsCount);
}

// A missing main file with a complete staging file means a write was interrupted between removing
// the old file and renaming the new one; the staging file then holds the newest good data.
bool readImage(const char* path)
{
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs == nullptr)
    {
        return false;
    }
    if (fs->exists(path))
    {
        return readImageFile(fs, path);
    }
    char tempPath[kTempPathSize];
    if (makeTempPath(path, tempPath) && fs->exists(tempPath))
    {
        return readImageFile(fs, tempPath);
    }
    return false;
}

// Writes the current kits to `path`. The new data is written to a staging file and checked before it
// replaces the old file, so a failed write leaves the last good file in place.
bool writeImage(const char* path)
{
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs == nullptr)
    {
        return false;
    }
    char tempPath[kTempPathSize];
    if (!makeTempPath(path, tempPath))
    {
        return false;
    }
    if (fs->exists(tempPath))
    {
        fs->remove(tempPath); // leftover of an interrupted write
    }

    if (!kits::anyData())
    {
        // Nothing to keep: the file must not exist.
        return !fs->exists(path) || fs->remove(path);
    }

    kits::FileImage image;
    kits::buildImage(image);
    auto info = fs->openFile(tempPath, FileSystem::FileOpenMode::kWriteOpen);
    if (!std::get<0>(info))
    {
        return false;
    }
    auto file = std::get<1>(info);
    const int32_t written = fs->writeFile(&image, sizeof(image), file);
    fs->closeFile(file);
    if (written != static_cast<int32_t>(sizeof(image)))
    {
        fs->remove(tempPath);
        return false;
    }

    if (fs->exists(path) && !fs->remove(path))
    {
        fs->remove(tempPath);
        return false;
    }
    if (!fs->rename(tempPath, path))
    {
        // The staging file stays: readImage() recovers from it, and the next write retries.
        return false;
    }
    return true;
}
} // namespace

namespace kitsStorage
{
void loadWorkspace()
{
    if (!readImage(cWorkspaceKitsFilePath))
    {
        kits::reset();
    }
    kits::markPersisted();
}

bool isWorkspaceDirty()
{
    return kits::hasUnpersistedChanges();
}

bool writeWorkspace()
{
    newFileManager.createWorkspaceDirs();
    if (!writeImage(cWorkspaceKitsFilePath))
    {
        kits::markPersistenceUnknown();
        return false;
    }
    kits::markPersisted();
    return true;
}

void importFromProject(const char* srcPath)
{
    if (!readImage(srcPath))
    {
        kits::reset();
    }
    // Mirror into the workspace; if that fails the kits stay pending for a later autosave.
    kits::markPersistenceUnknown();
    writeWorkspace();
}

bool exportToProject(const char* destPath)
{
    return writeImage(destPath);
}

void resetForNewProject()
{
    kits::reset();
    // The workspace was cleared; only trust that if no kits file survived.
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs != nullptr && !fs->exists(cWorkspaceKitsFilePath))
    {
        kits::markPersisted();
    }
    else
    {
        kits::markPersistenceUnknown();
    }
}
} // namespace kitsStorage

#endif
