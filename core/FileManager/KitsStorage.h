#ifndef FILEMANAGER_KITSSTORAGE_H_
#define FILEMANAGER_KITSSTORAGE_H_

#ifdef MOD_INSTRUMENT_KITS

// Persistence of the Instrument Kit sidecar file (kitsData), stored beside patternsMetadata.
// The project file format is not changed: projects without the sidecar simply have empty kits.
namespace kitsStorage
{
// Workspace file -> RAM. Missing or damaged files leave all kits empty.
void loadWorkspace();
// RAM -> workspace file (removes the file when there is nothing to keep). Marks the project unsaved.
void writeWorkspace();
// Project folder file -> RAM, then mirrored into the workspace (project open).
void importFromProject(const char* srcPath);
// RAM -> project folder file (project save). Removes a stale file when all kits are empty.
void exportToProject(const char* destPath);
// New project: clear RAM (the workspace was already cleared).
void resetForNewProject();
} // namespace kitsStorage

#endif
#endif
