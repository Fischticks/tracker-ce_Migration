#ifndef MODULAR_POOL_POOLSESSION_H_
#define MODULAR_POOL_POOLSESSION_H_

// Firmware side of the sample pool's project persistence (see PoolStore.h for the file logic).
//
// The Tracker start-up sequence opens or creates the pool workspace (ModularWorkspace/pool) at boot.
// These functions handle the later changes: saving the pool with a project, and replacing it when a
// project is opened or a new project is started. Reloading the Tracker project state from the
// workspace is asynchronous, so update() completes it; it only ever clears the file manager status
// for a reload started here, never for anyone else's operation.
#ifdef MODULAR_INSTRUMENT

namespace modular::pool
{

// Flushes pending pool edits to the workspace, then copies the pool into the project. False on an
// SD card error. A workspace without a pool counts as success (nothing to save).
bool saveProjectPool(const char* projectName);
// Copies the project's pool into the workspace and reloads it. A project without a pool gets an
// empty one. False on an SD card error.
bool loadProjectPool(const char* projectName);
// Replaces the pool by an empty one (New project).
bool resetPool();
// Call from the main loop.
void update();

} // namespace modular::pool

#endif // MODULAR_INSTRUMENT
#endif
