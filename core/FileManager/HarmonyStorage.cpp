#include "HarmonyStorage.h"

#ifdef MOD_CHORD_PAD_HARMONY

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "harmony/harmonyStore.h"

namespace
{
class FileSystemIo final : public harmonyStore::Io
{
  public:
    bool exists(const char* path) override
    {
        FileSystem* fs = fileSystem();
        return fs != nullptr && fs->exists(path);
    }
    int32_t fileSize(const char* path) override
    {
        FileSystem* fs = fileSystem();
        if (fs == nullptr || !fs->exists(path))
        {
            return -1;
        }
        return static_cast<int32_t>(fs->getFileSize(path));
    }
    bool read(const char* path, uint32_t offset, uint8_t* buf, uint32_t size) override
    {
        FileSystem* fs = fileSystem();
        if (fs == nullptr)
        {
            return false;
        }
        auto info = fs->openFile(path);
        if (!std::get<0>(info))
        {
            return false;
        }
        auto file = std::get<1>(info);
        bool ok = offset == 0 || fs->seekFile(offset, file);
        if (ok)
        {
            ok = fs->readFile(buf, size, file) == static_cast<int32_t>(size);
        }
        fs->closeFile(file);
        return ok;
    }
    // Streams in small chunks: the original of a preserved file is never held in RAM.
    bool copy(const char* from, const char* to) override
    {
        FileSystem* fs = fileSystem();
        if (fs == nullptr)
        {
            return false;
        }
        auto in = fs->openFile(from);
        if (!std::get<0>(in))
        {
            return false;
        }
        auto src = std::get<1>(in);
        auto out = fs->openFile(to, FileSystem::FileOpenMode::kWriteOpen);
        if (!std::get<0>(out))
        {
            fs->closeFile(src);
            return false;
        }
        auto dst = std::get<1>(out);
        size_t left = fs->getFileSize(src);
        bool ok = true;
        uint8_t chunk[256];
        while (ok && left > 0)
        {
            const size_t n = left < sizeof(chunk) ? left : sizeof(chunk);
            ok = fs->readFile(chunk, n, src) == static_cast<int32_t>(n) &&
                 fs->writeFile(chunk, n, dst) == static_cast<int32_t>(n);
            left -= n;
        }
        fs->closeFile(dst);
        fs->closeFile(src);
        return ok;
    }
    bool write(const char* path, const uint8_t* data, uint32_t size) override
    {
        FileSystem* fs = fileSystem();
        if (fs == nullptr)
        {
            return false;
        }
        auto info = fs->openFile(path, FileSystem::FileOpenMode::kWriteOpen);
        if (!std::get<0>(info))
        {
            return false;
        }
        auto file = std::get<1>(info);
        const int32_t written = size > 0 ? fs->writeFile(data, size, file) : 0;
        fs->closeFile(file);
        return written == static_cast<int32_t>(size);
    }
    bool remove(const char* path) override
    {
        FileSystem* fs = fileSystem();
        return fs != nullptr && fs->remove(path);
    }
    bool rename(const char* from, const char* to) override
    {
        FileSystem* fs = fileSystem();
        return fs != nullptr && fs->rename(from, to);
    }

  private:
    static FileSystem* fileSystem() { return newFileManager.getFileSystem(); }
};

FileSystemIo io;
} // namespace

namespace harmonyStorage
{
void loadWorkspace()
{
    harmonyStore::loadWorkspace(io, cWorkspaceHarmonyFilePath);
}

bool isWorkspaceDirty()
{
    return harmonyStore::isDirty();
}

bool writeWorkspace()
{
    newFileManager.createWorkspaceDirs();
    return harmonyStore::writeWorkspace(io, cWorkspaceHarmonyFilePath);
}

void importFromProject(const char* srcPath)
{
    newFileManager.createWorkspaceDirs();
    harmonyStore::importFromProject(io, srcPath, cWorkspaceHarmonyFilePath);
}

bool exportToProject(const char* destPath)
{
    return harmonyStore::exportToProject(io, destPath);
}

void resetForNewProject()
{
    harmonyStore::resetForNewProject(io, cWorkspaceHarmonyFilePath);
}
} // namespace harmonyStorage

#endif
