#include "LoopStore.h"

#ifdef MODULAR_INSTRUMENT

#include <cstdio>
#include <cstring>

namespace modular::storage
{
namespace
{
void put32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}
void put16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
uint32_t get32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
} // namespace

void makeWavHeader(uint8_t* out, uint32_t samples, uint32_t sampleRate)
{
    const uint32_t dataBytes = samples * 2;
    std::memcpy(out, "RIFF", 4);
    put32(out + 4, 36 + dataBytes);
    std::memcpy(out + 8, "WAVEfmt ", 8);
    put32(out + 16, 16);
    put16(out + 20, 1);  // PCM
    put16(out + 22, 1);  // mono
    put32(out + 24, sampleRate);
    put32(out + 28, sampleRate * 2);
    put16(out + 32, 2);
    put16(out + 34, 16);
    std::memcpy(out + 36, "data", 4);
    put32(out + 40, dataBytes);
}

bool parseWavHeader(const uint8_t* h, uint32_t* samples, uint32_t* sampleRate)
{
    if (std::memcmp(h, "RIFF", 4) != 0 || std::memcmp(h + 8, "WAVEfmt ", 8) != 0 || get32(h + 16) != 16 || get16(h + 20) != 1 ||
        get16(h + 22) != 1 || get16(h + 34) != 16 || std::memcmp(h + 36, "data", 4) != 0)
    {
        return false;
    }
    *sampleRate = get32(h + 24);
    *samples = get32(h + 40) / 2;
    return true;
}

bool writeLoopWav(FileIo& io, const char* path, const int16_t* data, uint32_t count, uint32_t sampleRate)
{
    uint8_t header[kWavHeaderBytes];
    makeWavHeader(header, count, sampleRate);
    return io.writeParts(path, header, sizeof(header), reinterpret_cast<const uint8_t*>(data), static_cast<size_t>(count) * 2);
}

bool readLoopWav(FileIo& io, const char* path, int16_t* dest, uint32_t capacity, uint32_t* count)
{
    uint8_t header[kWavHeaderBytes];
    uint32_t samples = 0, rate = 0;
    if (!io.readRange(path, 0, header, sizeof(header)) || !parseWavHeader(header, &samples, &rate))
    {
        return false;
    }
    if (samples > capacity)
    {
        samples = capacity;
    }
    if (samples != 0 && !io.readRange(path, kWavHeaderBytes, reinterpret_cast<uint8_t*>(dest), static_cast<size_t>(samples) * 2))
    {
        return false;
    }
    *count = samples;
    return true;
}

bool saveLoops(FileIo& io, LoopHost& host, const model::PatchModel& patch, const char* projectDir)
{
    char dir[160];
    std::snprintf(dir, sizeof(dir), "%s/%s", projectDir, kLoopsDirName);
    io.removeDirWithFiles(dir); // loops of modules that are gone or empty now must not come back
    bool madeDir = false;
    bool ok = true;
    for (uint8_t slot = 0; slot < model::kMaxModules; ++slot)
    {
        const model::ModuleId id = patch.moduleIdAtSlot(slot);
        const model::ModuleRecord* rec = id != model::kInvalidModuleId ? patch.findModule(id) : nullptr;
        if (rec == nullptr || !isLoopType(rec->type.typeId))
        {
            continue;
        }
        int16_t* data = nullptr;
        uint32_t capacity = 0, count = 0, rate = 0;
        if (!host.info(id, &data, &capacity, &count, &rate) || count < 2 || data == nullptr)
        {
            continue;
        }
        if (!madeDir)
        {
            ok = io.makeDir(dir, false) && ok;
            madeDir = true;
        }
        char path[192];
        std::snprintf(path, sizeof(path), "%s/%u.wav", dir, static_cast<unsigned>(id));
        ok = writeLoopWav(io, path, data, count, rate) && ok;
    }
    return ok;
}

bool loadLoops(FileIo& io, LoopHost& host, const model::PatchModel& patch, const char* projectDir)
{
    model::ModuleId held[model::kMaxModules];
    uint8_t heldCount = 0;
    for (uint8_t slot = 0; slot < model::kMaxModules; ++slot)
    {
        const model::ModuleId id = patch.moduleIdAtSlot(slot);
        const model::ModuleRecord* rec = id != model::kInvalidModuleId ? patch.findModule(id) : nullptr;
        if (rec == nullptr || !isLoopType(rec->type.typeId))
        {
            continue;
        }
        char path[192];
        std::snprintf(path, sizeof(path), "%s/%s/%u.wav", projectDir, kLoopsDirName, static_cast<unsigned>(id));
        if (io.exists(path) && host.restoreBegin(id))
        {
            held[heldCount++] = id;
        }
    }
    host.sync();
    bool ok = true;
    for (uint8_t k = 0; k < heldCount; ++k)
    {
        const model::ModuleId id = held[k];
        char path[192];
        std::snprintf(path, sizeof(path), "%s/%s/%u.wav", projectDir, kLoopsDirName, static_cast<unsigned>(id));
        int16_t* data = nullptr;
        uint32_t capacity = 0, count = 0, rate = 0, read = 0;
        const bool have = host.info(id, &data, &capacity, &count, &rate) && data != nullptr && capacity != 0;
        if (have && readLoopWav(io, path, data, capacity, &read) && read > 1)
        {
            host.restoreApply(id, read);
        }
        else
        {
            host.restoreApply(id, 0);
            ok = false;
        }
    }
    return ok;
}
} // namespace modular::storage

#endif
