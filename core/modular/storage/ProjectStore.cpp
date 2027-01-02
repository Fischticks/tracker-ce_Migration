#include "ProjectStore.h"

#ifdef MODULAR_INSTRUMENT

#include <cstdio>
#include <cstring>
#include <new>

namespace modular::storage
{
using model::PatchModel;

bool ProjectStore::validName(const char* name)
{
    if (name == nullptr)
    {
        return false;
    }
    const size_t total = std::strlen(name);
    if (total == 0 || total > kMaxProjectPath)
    {
        return false;
    }
    int depth = 0;
    const char* part = name;
    while (true)
    {
        const char* end = std::strchr(part, '/');
        const size_t n = end != nullptr ? static_cast<size_t>(end - part) : std::strlen(part);
        if (n == 0 || n > kMaxProjectName || part[0] == '.' || part[n - 1] == ' ' || part[n - 1] == '.' ||
            ++depth > kMaxProjectDepth)
        {
            return false;
        }
        for (size_t i = 0; i < n; ++i)
        {
            const unsigned char c = static_cast<unsigned char>(part[i]);
            if (c < 0x20 || c == 0x7F || std::strchr("\\:*?\"<>|", c) != nullptr)
            {
                return false;
            }
        }
        if (end == nullptr)
        {
            return true;
        }
        part = end + 1;
    }
}

void ProjectStore::setName(const char* name)
{
    std::snprintf(name_, sizeof(name_), "%s", name != nullptr ? name : "");
}

// Write to a temporary file, then replace the target, so a failed write never destroys the
// previous good file.
StoreResult ProjectStore::writePatch(const char* path)
{
    uint8_t* buf = new (std::nothrow) uint8_t[PatchModel::kMaxFileBytes];
    if (buf == nullptr)
    {
        return StoreResult::kNoMemory;
    }
    StoreResult r = StoreResult::kIoError;
    const size_t n = patch_.serialize(buf, PatchModel::kMaxFileBytes);
    char tmp[96];
    std::snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n != 0 && io_.writeAll(tmp, buf, n))
    {
        if (io_.exists(path))
        {
            io_.remove(path);
        }
        if (io_.rename(tmp, path))
        {
            r = StoreResult::kOk;
        }
    }
    delete[] buf;
    return r;
}

StoreResult ProjectStore::readPatch(const char* path)
{
    if (!io_.exists(path))
    {
        return StoreResult::kNotFound;
    }
    uint8_t* buf = new (std::nothrow) uint8_t[PatchModel::kMaxFileBytes];
    if (buf == nullptr)
    {
        return StoreResult::kNoMemory;
    }
    StoreResult r = StoreResult::kIoError;
    size_t n = 0;
    if (io_.readAll(path, buf, PatchModel::kMaxFileBytes, &n))
    {
        r = patch_.deserialize(buf, n) == PatchModel::LoadResult::kOk ? StoreResult::kOk : StoreResult::kBadFile;
    }
    delete[] buf;
    return r;
}

StoreResult ProjectStore::saveProject(const char* name)
{
    if (!validName(name))
    {
        return StoreResult::kBadName;
    }
    char dir[96], file[128];
    std::snprintf(dir, sizeof(dir), "%s/%s", kProjectsDir, name); // makeDir creates the parent folders
    std::snprintf(file, sizeof(file), "%s/%s", dir, kPatchFileName);
    if (!io_.makeDir(kProjectsDir, false) || !io_.makeDir(dir, false))
    {
        return StoreResult::kIoError;
    }
    const StoreResult r = writePatch(file);
    if (r == StoreResult::kOk)
    {
        setName(name);
        savedRevision_ = patch_.revision();
        touchRecent(name);
        saveWorkspace();
    }
    return r;
}

StoreResult ProjectStore::loadProject(const char* name)
{
    if (!validName(name))
    {
        return StoreResult::kBadName;
    }
    char file[128];
    std::snprintf(file, sizeof(file), "%s/%s/%s", kProjectsDir, name, kPatchFileName);
    const StoreResult r = readPatch(file);
    if (r == StoreResult::kOk)
    {
        setName(name);
        savedRevision_ = patch_.revision();
        touchRecent(name);
        saveWorkspace();
    }
    return r;
}

StoreResult ProjectStore::deleteProject(const char* name)
{
    if (!validName(name))
    {
        return StoreResult::kBadName;
    }
    if (std::strcmp(name, name_) == 0)
    {
        return StoreResult::kBadName; // the open project is never deleted
    }
    char dir[96];
    std::snprintf(dir, sizeof(dir), "%s/%s", kProjectsDir, name);
    if (!io_.exists(dir))
    {
        return StoreResult::kNotFound;
    }
    if (!io_.removeDirWithFiles(dir))
    {
        return StoreResult::kIoError;
    }
    forgetRecent(name);
    return StoreResult::kOk;
}

void ProjectStore::touchRecent(const char* name)
{
    int at = recentCount_;
    for (int i = 0; i < recentCount_; ++i)
    {
        if (std::strcmp(recent_[i], name) == 0)
        {
            at = i;
        }
    }
    if (at == recentCount_ && recentCount_ < kRecentMax)
    {
        ++recentCount_;
    }
    else if (at == recentCount_)
    {
        at = kRecentMax - 1;
    }
    for (int i = at; i > 0; --i)
    {
        std::memcpy(recent_[i], recent_[i - 1], sizeof(recent_[i]));
    }
    std::snprintf(recent_[0], sizeof(recent_[0]), "%s", name);
    saveRecent();
}

void ProjectStore::forgetRecent(const char* name)
{
    int out = 0;
    for (int i = 0; i < recentCount_; ++i)
    {
        if (std::strcmp(recent_[i], name) != 0)
        {
            if (out != i)
            {
                std::memcpy(recent_[out], recent_[i], sizeof(recent_[out]));
            }
            ++out;
        }
    }
    recentCount_ = out;
    saveRecent();
}

// recent.txt: one project name per line, newest first.
void ProjectStore::saveRecent()
{
    if (!io_.makeDir(kWorkspaceDir, true))
    {
        return;
    }
    char text[kRecentMax * (kMaxProjectPath + 1) + 1];
    size_t n = 0;
    for (int i = 0; i < recentCount_; ++i)
    {
        n += static_cast<size_t>(std::snprintf(text + n, sizeof(text) - n, "%s\n", recent_[i]));
    }
    char path[96];
    std::snprintf(path, sizeof(path), "%s/recent.txt", kWorkspaceDir);
    io_.writeAll(path, reinterpret_cast<const uint8_t*>(text), n);
}

void ProjectStore::loadRecent()
{
    recentCount_ = 0;
    char path[96];
    std::snprintf(path, sizeof(path), "%s/recent.txt", kWorkspaceDir);
    char text[kRecentMax * (kMaxProjectPath + 1) + 1] = {};
    size_t n = 0;
    if (!io_.exists(path) || !io_.readAll(path, reinterpret_cast<uint8_t*>(text), sizeof(text) - 1, &n))
    {
        return;
    }
    text[n] = '\0';
    char* line = text;
    while (*line != '\0' && recentCount_ < kRecentMax)
    {
        char* end = std::strchr(line, '\n');
        if (end != nullptr)
        {
            *end = '\0';
        }
        if (validName(line))
        {
            char dir[96];
            std::snprintf(dir, sizeof(dir), "%s/%s", kProjectsDir, line);
            if (io_.exists(dir)) // projects deleted outside the firmware drop out
            {
                std::snprintf(recent_[recentCount_++], sizeof(recent_[0]), "%s", line);
            }
        }
        if (end == nullptr)
        {
            break;
        }
        line = end + 1;
    }
}

void ProjectStore::newProject()
{
    patch_.clear();
    setName("");
    savedRevision_ = patch_.revision();
    saveWorkspace();
}

StoreResult ProjectStore::saveWorkspace()
{
    if (!io_.makeDir(kWorkspaceDir, true))
    {
        return StoreResult::kIoError;
    }
    char file[96];
    std::snprintf(file, sizeof(file), "%s/workspace.mdp", kWorkspaceDir);
    const StoreResult r = writePatch(file);
    if (r != StoreResult::kOk)
    {
        return r;
    }
    char meta[96];
    std::snprintf(meta, sizeof(meta), "%s/workspace.txt", kWorkspaceDir);
    const size_t n = std::strlen(name_);
    if (!io_.writeAll(meta, reinterpret_cast<const uint8_t*>(name_), n))
    {
        return StoreResult::kIoError;
    }
    workspaceRevision_ = patch_.revision();
    return StoreResult::kOk;
}

StoreResult ProjectStore::loadWorkspace()
{
    char file[96], meta[96];
    std::snprintf(file, sizeof(file), "%s/workspace.mdp", kWorkspaceDir);
    std::snprintf(meta, sizeof(meta), "%s/workspace.txt", kWorkspaceDir);
    const StoreResult r = readPatch(file);
    if (r != StoreResult::kOk)
    {
        return r;
    }
    char nm[kMaxProjectPath + 1] = {};
    size_t n = 0;
    if (io_.exists(meta) && io_.readAll(meta, reinterpret_cast<uint8_t*>(nm), kMaxProjectPath, &n))
    {
        nm[n < kMaxProjectPath ? n : kMaxProjectPath] = '\0';
    }
    setName(validName(nm) ? nm : "");
    // A restored workspace counts as unsaved work unless it is untitled and empty.
    savedRevision_ = patch_.revision() - 1;
    workspaceRevision_ = patch_.revision();
    return StoreResult::kOk;
}

StoreResult ProjectStore::autosaveWorkspace()
{
    return patch_.revision() == workspaceRevision_ ? StoreResult::kOk : saveWorkspace();
}

} // namespace modular::storage

#endif // MODULAR_INSTRUMENT
