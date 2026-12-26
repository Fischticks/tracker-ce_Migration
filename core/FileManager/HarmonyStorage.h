#ifndef FILEMANAGER_HARMONYSTORAGE_H_
#define FILEMANAGER_HARMONYSTORAGE_H_

#ifdef MOD_CHORD_PAD_HARMONY

// Persistence of the Harmony Engine state (harmonyData), stored beside patternsMetadata and kitsData.
// The project file format is not changed: projects without the sidecar simply start with default Harmony state.
// The logic (format, dirty tracking, preservation of files this firmware cannot interpret) lives in
// interface/harmony/harmonyStore; this layer only maps it onto the File Manager's paths and file system.
// Like kitsStorage, writes happen only from the File Manager's own steps and every write reports success or failure.
namespace harmonyStorage
{
// Workspace file -> model (workspace resume). Missing or damaged files leave the defaults.
void loadWorkspace();
// True when the live Harmony state differs from what last reached storage (or that is unknown).
bool isWorkspaceDirty();
// Model -> workspace file. False on failure; the state then stays pending so a later autosave retries.
bool writeWorkspace();
// Project folder file -> model, then mirrored into the workspace (project open).
void importFromProject(const char* srcPath);
// Model -> project folder file (project save / save as). False when it could not be written; the caller must
// treat the save as failed.
bool exportToProject(const char* destPath);
// New project: defaults (the workspace was already cleared).
void resetForNewProject();
} // namespace harmonyStorage

#endif
#endif
