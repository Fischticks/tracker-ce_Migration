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

    bool writeParts(const char* path, const uint8_t* head, size_t headSize, const uint8_t* body, size_t bodySize) override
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
        bool ok = true;
        // the body goes out in pieces so that one call never holds the card for long
        const int32_t first = headSize == 0 ? 0 : f->writeFile(head, headSize, h);
        ok = first >= 0 && static_cast<size_t>(first) == headSize;
        constexpr size_t kChunk = 32768;
        for (size_t done = 0; ok && done < bodySize;)
        {
            const size_t n = bodySize - done < kChunk ? bodySize - done : kChunk;
            const int32_t put = f->writeFile(body + done, n, h);
            ok = put >= 0 && static_cast<size_t>(put) == n;
            done += n;
        }
        f->closeFile(h);
        return ok;
    }

    bool readRange(const char* path, size_t offset, uint8_t* buffer, size_t length) override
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
        bool ok = f->getFileSize(h) >= offset + length && (offset == 0 || f->seekFile(static_cast<uint32_t>(offset), h));
        if (ok && length != 0)
        {
            const int32_t got = f->readFile(buffer, length, h);
            ok = got >= 0 && static_cast<size_t>(got) == length;
        }
        f->closeFile(h);
        return ok;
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
