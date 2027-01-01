#include "PlatformFileIo.h"

#ifdef MODULAR_INSTRUMENT

#include "PlatformServices.h"

namespace modular::storage
{
namespace
{
class PlatformIo final : public FileIo
{
  public:
    static FileSystem* fs() { return platform_services::fileSystem(); }

    bool exists(const char* path) override { return fs() != nullptr && fs()->exists(path); }

    bool makeDir(const char* path, bool hidden) override
    {
        FileSystem* f = fs();
        if (f == nullptr)
        {
            return false;
        }
        return f->exists(path) || f->mkdir(hidden ? 1 : 0, path, true);
    }

    bool readAll(const char* path, uint8_t* buffer, size_t capacity, size_t* size) override
    {
        FileSystem* f = fs();
        if (f == nullptr || !f->exists(path))
        {
            return false;
        }
        auto [open, h] = f->openFile(path, FileSystem::kRead);
        if (!open || h == nullptr)
        {
            return false;
        }
        const size_t len = f->getFileSize(h);
        bool ok = len <= capacity;
        if (ok)
        {
            const int32_t got = len == 0 ? 0 : f->readFile(buffer, len, h);
            ok = got >= 0 && static_cast<size_t>(got) == len;
            *size = len;
        }
        f->closeFile(h);
        return ok;
    }

    bool writeAll(const char* path, const uint8_t* data, size_t size) override
    {
        FileSystem* f = fs();
        if (f == nullptr)
        {
            return false;
        }
        auto [open, h] = f->openFile(path, FileSystem::kWriteCreateNew);
        if (!open || h == nullptr)
        {
            return false;
        }
        const int32_t put = size == 0 ? 0 : f->writeFile(data, size, h);
        f->closeFile(h);
        return put >= 0 && static_cast<size_t>(put) == size;
    }

    bool rename(const char* from, const char* to) override { return fs() != nullptr && fs()->rename(from, to); }
    bool remove(const char* path) override { return fs() != nullptr && fs()->remove(path); }
    bool removeDirWithFiles(const char* path) override { return fs() != nullptr && fs()->removeDirWithFiles(path); }
};
} // namespace

FileIo& platformFileIo()
{
    static PlatformIo io;
    return io;
}

bool cardInserted()
{
    FileSystem* f = platform_services::fileSystem();
    return f != nullptr && f->isSdCardInserted();
}

} // namespace modular::storage

#endif
