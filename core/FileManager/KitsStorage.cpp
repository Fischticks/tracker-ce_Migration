#include "KitsStorage.h"

#ifdef MOD_INSTRUMENT_KITS

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "kitData.h"
#include "mtStructs.h"

namespace
{
bool readImage(const char* path)
{
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs == nullptr || !fs->exists(path))
    {
        return false;
    }
    auto info = fs->openFile(path);
    if (!std::get<0>(info))
    {
        return false;
    }
    auto file = std::get<1>(info);
    kits::FileImage image;
    const int32_t got = fs->readFile(&image, sizeof(image), file);
    fs->closeFile(file);
    if (got != static_cast<int32_t>(sizeof(image)))
    {
        return false;
    }
    return kits::loadImage(image, kTotalInstrumentsCount);
}

void writeImage(const char* path)
{
    FileSystem* fs = newFileManager.getFileSystem();
    if (fs == nullptr)
    {
        return;
    }
    if (!kits::anyData())
    {
        if (fs->exists(path))
        {
            fs->remove(path);
        }
        return;
    }
    kits::FileImage image;
    kits::buildImage(image);
    auto info = fs->openFile(path, FileSystem::FileOpenMode::kWriteOpen);
    if (std::get<0>(info))
    {
        auto file = std::get<1>(info);
        fs->writeFile(&image, sizeof(image), file);
        fs->closeFile(file);
    }
}
} // namespace

namespace kitsStorage
{
void loadWorkspace()
{
    if (!readImage(cWorkspaceKitsFilePath))
    {
        kits::reset();
    }
}

void writeWorkspace()
{
    newFileManager.createWorkspaceDirs();
    writeImage(cWorkspaceKitsFilePath);
    mtProject.values.projectNotSavedFlag |= 1;
    newFileManager.setProjectStructChanged();
}

void importFromProject(const char* srcPath)
{
    if (!readImage(srcPath))
    {
        kits::reset();
    }
    newFileManager.createWorkspaceDirs();
    writeImage(cWorkspaceKitsFilePath);
}

void exportToProject(const char* destPath)
{
    writeImage(destPath);
}

void resetForNewProject()
{
    kits::reset();
}
} // namespace kitsStorage

#endif
