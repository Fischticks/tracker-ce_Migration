
#ifndef FILEMANAGER_FILEMANAGERDEFS_H_
#define FILEMANAGER_FILEMANAGERDEFS_H_

#include "mtStructs.h"

#include <cr_section_macros.h>
#include <stdint.h>

struct strProjectFileHeader
{
    char id_file[2];              // typ pliku, np MT = plik projektu, TI = instrument
    uint16_t type;                // typ w liczbie
    char fwVersion[4];            // wersja fw w ktorej zapisano plik
    char fileStructureVersion[4]; // wersja struktury pliku
    uint16_t size;                // rozmiar
};

struct strInstrumentFile
{
    struct strInstrumentDataAndHeader
    {
        strProjectFileHeader instrHeader;
        strInstrument instrument;

    } instrumentDataAndHeader;

    uint32_t crc;
};

struct strProjectFile
{
    struct strProjectDataAndHeader
    {
        strProjectFileHeader projectHeader;
        strMtProjectRemote project;
    } projectDataAndHeader;

    uint32_t crc;
};

//----------------------------------------------------------------------------------

enum enFileManagerErrorSource
{
    errorSourceUnknow = 0,
    errorSourceProject,
    errorSourcePattern,
    errorSourceInstrument,
    errorSourceSample,

};

const char cNewProjectName[] = "New Project";

// Workspace root. The Modular Instrument firmware keeps the sample pool's working files in its own
// hidden folder and never touches the Tracker CE "Workspace" folder. The Tracker start-up sequence
// (Interface::openStartupProject / openNewProject) opens or creates that workspace project at boot.
#ifdef MODULAR_INSTRUMENT
#define FM_WORKSPACE_ROOT "ModularWorkspace/pool"
#else
#define FM_WORKSPACE_ROOT "Workspace"
#endif

const char cWorkspacePath[] = FM_WORKSPACE_ROOT "";
const char cProjectFileNameInWorkspace[] = FM_WORKSPACE_ROOT "/project.mt";
const char cWorkspacePatternsPath[] = FM_WORKSPACE_ROOT "/patterns";
const char cWorkspacePatternFileFormat[] = FM_WORKSPACE_ROOT "/patterns/pattern_%02d.mtp";
const char cWorkspaceInstrumentsPath[] = FM_WORKSPACE_ROOT "/instruments";
const char cWorkspaceInstrumentFileFormatOld[] = FM_WORKSPACE_ROOT "/instruments/instrument_%02d.mti";
const char cWorkspaceInstrumentFileFormatNew[] = FM_WORKSPACE_ROOT "/instruments/instrument_%02d.pti";
const char cWorkspaceSamplesPath[] = FM_WORKSPACE_ROOT "/samples";
const char cWorkspaceSamplesFilesFormat[] = FM_WORKSPACE_ROOT "/samples/instr%02d.wav";
const char cWorkspacePatternsMetadataFilePath[] = FM_WORKSPACE_ROOT "/patterns/patternsMetadata";

const char cDefaultProjectsPath[] = "Projects";
const char cProjectsPathFormat[] = "%s/%s";
const char cProjectFileInProjectsFormat[] = "%s/%s/project.mt";
const char cProjectsPatternsPathFormat[] = "%s/%s/patterns";
const char cProjectsPatternFileFormat[] = "%s/%s/patterns/pattern_%02d.mtp";
const char cProjectsPatternsMetadataFileFormat[] = "%s/%s/patterns/patternsMetadata";
const char cProjectsInstrumentsPathFormat[] = "%s/%s/instruments";
const char cProjectsInstrumentFileFormatOld[] = "%s/%s/instruments/instrument_%02d.mti";
const char cProjectsInstrumentFileFormatNew[] = "%s/%s/instruments/%d %s.pti";
const char cProjectsInstrumentFileFormatNewAlt[] = "%s/%s/instruments/%02d %s.pti";
const char cProjectsSamplesFilesFormat[] = "%s/%s/samples/instr%02d.wav";
const char cProjectsSamplesPathFormat[] = "%s/%s/samples";

const char cProjectSamplesExportFilesFormat[] = "%s/%s/export/samples/%s%s.wav";
const char cProjectSamplesExportPathFormat[] = "%s/%s/export/samples";
const char cProjectExportPathFormat[] = "%s/%s/export";

const char cExportPath[] = "Export";
const char cExportProjectPathFormat[] = "Export/%s";

const char cModsPath[] = "Mod";
const char cModsPathFormat[] = "Mod/%s";

const char cExportModPath[] = "Mod";
const char cExportModFilePathFormat[] = "Mod/%s.it";

const char cProjectFileName[] = "project.mt";

const char cProjectsRecentFilePath[] = "Projects/recents";

#ifdef MODULAR_INSTRUMENT
const uint8_t WORKSPACE_SAMPLES_FORMAT_MAX_LENGTH = 64;
#else
const uint8_t WORKSPACE_SAMPLES_FORMAT_MAX_LENGTH = 38;
#endif

#ifdef MODULAR_INSTRUMENT
const uint8_t WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH = 80;
#else
const uint8_t WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH = 47;
#endif

#endif /* FILEMANAGER_FILEMANAGERDEFS_H_ */
