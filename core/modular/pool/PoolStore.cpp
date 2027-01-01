#include "PoolStore.h"

#ifdef MODULAR_INSTRUMENT

#include <cstdio>

namespace modular::pool
{
namespace
{
constexpr size_t kPath = 160;

// The Tracker CE workspace layout relative to the pool root.
constexpr const char* kProjectFile = "project.mt";
constexpr const char* kPatternsMeta = "patterns/patternsMetadata";

struct Roots
{
    char from[kPath];
    char to[kPath];
};

// Copies one file if it exists at the source; a missing source is not an error.
bool copyIfPresent(PoolFs& fs, const Roots& r, const char* relative)
{
    char src[kPath];
    char dst[kPath];
    std::snprintf(src, sizeof(src), "%s/%s", r.from, relative);
    std::snprintf(dst, sizeof(dst), "%s/%s", r.to, relative);
    if (!fs.exists(src))
    {
        return true;
    }
    return fs.copyFile(src, dst);
}

bool makeSubdirs(PoolFs& fs, const char* root)
{
    const char* const subs[] = { "", "/patterns", "/instruments", "/samples" };
    for (const char* sub : subs)
    {
        char path[kPath];
        std::snprintf(path, sizeof(path), "%s%s", root, sub);
        if (!fs.makeDir(path))
        {
            return false;
        }
    }
    return true;
}

bool copyPool(PoolFs& fs, const Roots& r)
{
    bool ok = copyIfPresent(fs, r, kProjectFile) && copyIfPresent(fs, r, kPatternsMeta);
    char rel[64];
    for (int i = 1; ok && i <= kMaxPatterns; i++)
    {
        std::snprintf(rel, sizeof(rel), "patterns/pattern_%02d.mtp", i);
        ok = copyIfPresent(fs, r, rel);
    }
    for (int i = 1; ok && i <= kSlots; i++)
    {
        std::snprintf(rel, sizeof(rel), "instruments/instrument_%02d.pti", i);
        ok = copyIfPresent(fs, r, rel);
        if (ok)
        {
            std::snprintf(rel, sizeof(rel), "samples/instr%02d.wav", i);
            ok = copyIfPresent(fs, r, rel);
        }
    }
    return ok;
}
} // namespace

Result saveToProject(PoolFs& fs, const char* projectName)
{
    Roots r;
    std::snprintf(r.from, sizeof(r.from), "%s", kWorkspacePool);
    std::snprintf(r.to, sizeof(r.to), "ModularProjects/%s/pool", projectName);
    char projectDir[kPath];
    std::snprintf(projectDir, sizeof(projectDir), "ModularProjects/%s", projectName);

    char src[kPath];
    std::snprintf(src, sizeof(src), "%s/%s", r.from, kProjectFile);
    if (!fs.exists(src))
    {
        return Result::kNoPool; // nothing to save
    }
    // A fresh copy: slots emptied since the last save must not linger in the project.
    if (!fs.makeDir(projectDir) || !fs.removeTree(r.to) || !makeSubdirs(fs, r.to))
    {
        return Result::kIoError;
    }
    return copyPool(fs, r) ? Result::kOk : Result::kIoError;
}

Result loadFromProject(PoolFs& fs, const char* projectName)
{
    Roots r;
    std::snprintf(r.from, sizeof(r.from), "ModularProjects/%s/pool", projectName);
    std::snprintf(r.to, sizeof(r.to), "%s", kWorkspacePool);

    char src[kPath];
    std::snprintf(src, sizeof(src), "%s/%s", r.from, kProjectFile);
    if (!fs.exists(src))
    {
        return Result::kNoPool;
    }
    if (!fs.makeDir("ModularWorkspace") || !fs.removeTree(r.to) || !makeSubdirs(fs, r.to))
    {
        return Result::kIoError;
    }
    return copyPool(fs, r) ? Result::kOk : Result::kIoError;
}

} // namespace modular::pool

#endif
