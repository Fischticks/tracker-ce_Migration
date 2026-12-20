#ifndef FILEMANAGER_KITSSTORAGE_H_
#define FILEMANAGER_KITSSTORAGE_H_

#ifdef MOD_INSTRUMENT_KITS

// Persistence of the Instrument Kit sidecar file (kitsData), stored beside patternsMetadata.
// The project file format is not changed: projects without the sidecar simply have empty kits.
//
// Change tracking: kits::hasUnpersistedChanges() compares the live kits with a copy of what last
// reached storage. Writes happen only from the File Manager's own update steps (Workspace autosave
// and Project save), never from the Kit Editor, and every write reports success or failure.
namespace kitsStorage
{
// Workspace file -> RAM. Missing or damaged files leave all kits empty. Marks RAM as persisted.
void loadWorkspace();
// True when the live kits differ from the last successful workspace write/read (or that is unknown).
bool isWorkspaceDirty();
// RAM -> workspace file (removes the file when there is nothing to keep). Returns false on failure,
// in which case the kits stay pending so a later autosave retries.
bool writeWorkspace();
// Project folder file -> RAM, then mirrored into the workspace (project open).
void importFromProject(const char* srcPath);
// RAM -> project folder file (project save / save as). Removes a stale file when all kits are empty.
// Returns false when the file could not be written; the caller must treat the save as failed.
bool exportToProject(const char* destPath);
// New project: clear RAM (the workspace was already cleared).
void resetForNewProject();
} // namespace kitsStorage

#endif
#endif
