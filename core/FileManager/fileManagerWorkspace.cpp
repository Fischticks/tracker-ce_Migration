#include "fileManagerDefs.h"
#include "mtStructs.h"

#include "mtSequencer.h"

#include "fileManager.h"

#include <cstring>

bool cFileManager::createNewProjectInWorkspace()
{
    addCurrentProjectToRecentList();

    clearWorkspace();
    createWorkspaceDirs();

    report(" crating new project ");

    strcpy(currentProjectName, cNewProjectName);
    currentProjectPatch[0] = 0;

    getDefaultProject(&mtProject);
    mtProject.values.projectNotSavedFlag = 2; // nie zapiany do folderu Projects
    mtProject.values.actualPattern = 1;

    // saveActualPattern(cWorkspacePatternsPath, mtProject.values.actualPattern);
    sequencer.clearAllPatternSlots(); // czyszczenie sekwencji przed pierwszym zapisem
    changesFlags.pattern[mtProject.values.actualPattern] = 1;
    savePatternToWorkspace();
    sequencer.saveToFileDone(); // xxx ?

    changesFlags.project = 1;
    saveProjectFileToWorkspace();
    currentOperationStep = 0;

    return true;
}

bool cFileManager::createWorkspaceDirs()
{
#ifdef MODULAR_INSTRUMENT
    // mkdir() creates one level only (f_mkdir ignores its parents flag), and the modular workspace
    // root is created later by the modular project store, so make sure it exists before the pool
    // workspace below it is created.
    if (!fileSystem->exists("ModularWorkspace"))
    {
        fileSystem->mkdir(1, "ModularWorkspace");
    }
#endif
    if (!fileSystem->exists(cWorkspacePath))
    {
        fileSystem->mkdir(1, cWorkspacePath);
    }

    if (!fileSystem->exists(cWorkspaceInstrumentsPath))
    {
        fileSystem->mkdir(1, cWorkspaceInstrumentsPath);
    }

    if (!fileSystem->exists(cWorkspacePatternsPath))
    {
        fileSystem->mkdir(1, cWorkspacePatternsPath);
    }

    if (!fileSystem->exists(cWorkspaceSamplesPath))
    {
        fileSystem->mkdir(1, cWorkspaceSamplesPath);
    }

    return true;
}

void cFileManager::clearWorkspace()
{
    fileSystem->removeDirWithFiles(cWorkspacePath);
}
