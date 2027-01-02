#ifndef MODULAR_STORAGE_PROJECTSTORE_H_
#define MODULAR_STORAGE_PROJECTSTORE_H_

// Modular Instrument projects on the SD card.
//
//   /ModularProjects/<name>/patch.mdp   saved projects (a folder per project, so the Tracker CE
//                                       global file browser can treat it as a "package")
//   /ModularWorkspace/                  hidden working folder of the Modular firmware:
//       workspace.mdp                   the patch being edited (autosave)
//       workspace.txt                   name of the project it came from ("" = untitled)
//
// The Tracker CE folders ("Projects", "Workspace") are never read, written or removed here.
// All file access goes through FileIo so the logic is host-testable.
#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace modular::storage
{

inline constexpr const char* kProjectsDir = "ModularProjects";
inline constexpr const char* kWorkspaceDir = "ModularWorkspace";
inline constexpr const char* kPatchFileName = "patch.mdp";
inline constexpr size_t kMaxProjectName = 30; // one path component (the project folder's name)
// A project is identified by its path below /ModularProjects: "Name" or "Folder/Sub/Name" (at most 4 levels).
inline constexpr size_t kMaxProjectPath = 64;
inline constexpr int kMaxProjectDepth = 4;

class FileIo
{
  public:
    virtual ~FileIo() = default;
    virtual bool exists(const char* path) = 0;
    virtual bool makeDir(const char* path, bool hidden) = 0; // creates parents; ok if it exists
    virtual bool readAll(const char* path, uint8_t* buffer, size_t capacity, size_t* size) = 0;
    virtual bool writeAll(const char* path, const uint8_t* data, size_t size) = 0; // creates or replaces
    virtual bool rename(const char* from, const char* to) = 0;
    virtual bool remove(const char* path) = 0;
    virtual bool removeDirWithFiles(const char* path) = 0;
    // Large files (a recorded loop is up to a megabyte): written as a header and a body without joining them, and
    // read in ranges. The defaults go through writeAll / readAll (hosts); the platform overrides them.
    virtual bool writeParts(const char* path, const uint8_t* head, size_t headSize, const uint8_t* body, size_t bodySize)
    {
        uint8_t* all = new uint8_t[headSize + bodySize];
        std::memcpy(all, head, headSize);
        if (bodySize != 0) std::memcpy(all + headSize, body, bodySize);
        const bool ok = writeAll(path, all, headSize + bodySize);
        delete[] all;
        return ok;
    }
    virtual bool readRange(const char* path, size_t offset, uint8_t* buffer, size_t length)
    {
        const size_t cap = offset + length + 1;
        uint8_t* all = new uint8_t[cap];
        size_t size = 0;
        bool ok = readAll(path, all, cap, &size) && size >= offset + length;
        if (ok) std::memcpy(buffer, all + offset, length);
        delete[] all;
        return ok;
    }
};

enum class StoreResult : uint8_t
{
    kOk,
    kNoCard,       // reserved for the firmware adapter
    kBadName,
    kNotFound,
    kIoError,
    kBadFile,      // present but not a valid patch (nothing was changed)
    kNoMemory,
};

class ProjectStore
{
  public:
    ProjectStore(FileIo& io, model::PatchModel& patch) : io_(io), patch_(patch) {}

    // Valid project name: a path of 1..4 components separated by '/', at most 64 characters in all; each
    // component is 1..30 printable characters, none of  \ : * ? " < > |, not starting with '.', no trailing
    // space or dot. "Folder/My Song" is a project inside the folder Folder.
    static bool validName(const char* name);

    StoreResult saveProject(const char* name);   // becomes the current project on success
    StoreResult loadProject(const char* name);   // becomes the current project on success
    void newProject();                           // empty untitled patch
    StoreResult saveWorkspace();                 // working copy of the current patch
    StoreResult loadWorkspace();                 // restores patch and current project name
    // Writes the workspace only if the patch changed since the last save/autosave.
    StoreResult autosaveWorkspace();
    // Deletes /ModularProjects/<name> (the current project cannot be deleted).
    StoreResult deleteProject(const char* name);

    // Most recently saved or opened projects, newest first (persisted in the workspace folder).
    static constexpr int kRecentMax = 10;
    int recentCount() const { return recentCount_; }
    const char* recentName(int index) const { return index >= 0 && index < recentCount_ ? recent_[index] : ""; }
    void loadRecent();

    // "" when untitled.
    const char* currentName() const { return name_; }
    // The project's own folder name (the last path component).
    const char* currentLeaf() const
    {
        const char* slash = std::strrchr(name_, '/');
        return slash != nullptr ? slash + 1 : name_;
    }
    bool hasName() const { return name_[0] != '\0'; }
    // True when the patch differs from the last save/load of the project.
    bool modified() const { return patch_.revision() != savedRevision_; }

  private:
    StoreResult writePatch(const char* path);
    StoreResult readPatch(const char* path);
    void setName(const char* name);
    void touchRecent(const char* name);
    void forgetRecent(const char* name);
    void saveRecent();

    FileIo& io_;
    model::PatchModel& patch_;
    char name_[kMaxProjectPath + 1] = {};
    uint32_t savedRevision_ = 0;
    uint32_t workspaceRevision_ = 0;
    char recent_[kRecentMax][kMaxProjectPath + 1] = {};
    int recentCount_ = 0;
};

} // namespace modular::storage

#endif // MODULAR_INSTRUMENT
#endif
