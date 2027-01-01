#include "ModularFilePage.h"

#ifdef MODULAR_INSTRUMENT

#include "../audio/ModularAudio.h"
#include "../storage/PlatformFileIo.h"
#include "core/interface.h"
#include "fileBrowser/GlobalFileBrowser.h"

#include <cstdio>
#include <cstring>

namespace modular::pages
{

ModularFilePage filePage;

namespace
{
char gStatus[64] = {};

// The patch was replaced by a load or New: the engine follows it and the patcher forgets its selection.
void patchReplaced()
{
    audio::sync(patch());
    patcher.notifyPatchReplaced();
}

const char* resultText(storage::StoreResult r)
{
    switch (r)
    {
        case storage::StoreResult::kOk: return "Done";
        case storage::StoreResult::kNoCard: return "No SD card";
        case storage::StoreResult::kBadName: return "Invalid project name";
        case storage::StoreResult::kNotFound: return "Project not found";
        case storage::StoreResult::kIoError: return "SD card error";
        case storage::StoreResult::kBadFile: return "Not a valid Modular project";
        case storage::StoreResult::kNoMemory: return "Out of memory";
    }
    return "";
}

// "/ModularProjects/My Song" -> "My Song", only when its parent is ModularProjects.
bool projectNameFromPath(const std::string& fullPath, char* name, size_t size)
{
    std::string p = fullPath;
    while (p.size() > 1 && p.back() == '/')
    {
        p.pop_back();
    }
    const size_t slash = p.rfind('/');
    if (slash == std::string::npos)
    {
        return false;
    }
    std::string parent = p.substr(0, slash);
    if (!parent.empty() && parent[0] == '/')
    {
        parent.erase(0, 1);
    }
    if (parent != storage::kProjectsDir)
    {
        return false;
    }
    std::snprintf(name, size, "%s", p.c_str() + slash + 1);
    return true;
}

void functNew(uint8_t) { filePage.onNew(); }
void functOpen(uint8_t) { filePage.onOpen(); }
void functSave(uint8_t) { filePage.onSave(); }
void functSaveAs(uint8_t) { filePage.onSaveAs(); }
} // namespace

void ModularFilePage::start(uint32_t options)
{
    PageBase::start(options);
    confirmNew = false;
    ensureWorkspaceRestored();
    ip->setButtonObj(interfaceButton0, buttonPress, functNew);
    ip->setButtonObj(interfaceButton1, buttonPress, functOpen);
    ip->setButtonObj(interfaceButton2, buttonPress, functSave);
    ip->setButtonObj(interfaceButton3, buttonPress, functSaveAs);
    if (storage::cardInserted())
    {
        store().autosaveWorkspace();
    }
}

const char* ModularFilePage::headline()
{
    storage::ProjectStore& s = store();
    std::snprintf(headlineBuffer, sizeof(headlineBuffer), "%s%s", s.hasName() ? s.currentName() : "Untitled",
                  s.modified() ? " *" : "");
    return headlineBuffer;
}

const char* ModularFilePage::detailText()
{
    std::snprintf(detailBuffer, sizeof(detailBuffer), "%s",
                  gStatus[0] != '\0' ? gStatus : "1 New   2 Open   3 Save   4 Save As");
    return detailBuffer;
}

void ModularFilePage::say(const char* text)
{
    std::snprintf(gStatus, sizeof(gStatus), "%s", text);
    refreshText();
}

void ModularFilePage::onNew()
{
    if (store().modified() && !confirmNew)
    {
        confirmNew = true;
        say("Unsaved changes: press 1 again to discard");
        return;
    }
    confirmNew = false;
    store().newProject();
    patchReplaced();
    say("New empty project");
}

void ModularFilePage::onSave()
{
    confirmNew = false;
    if (!storage::cardInserted())
    {
        say(resultText(storage::StoreResult::kNoCard));
        return;
    }
    if (!store().hasName())
    {
        openBrowser(true);
        return;
    }
    char name[storage::kMaxProjectName + 1];
    std::snprintf(name, sizeof(name), "%s", store().currentName());
    say(store().saveProject(name) == storage::StoreResult::kOk ? "Saved" : "Save failed");
}

void ModularFilePage::onSaveAs()
{
    confirmNew = false;
    if (!storage::cardInserted())
    {
        say(resultText(storage::StoreResult::kNoCard));
        return;
    }
    openBrowser(true);
}

void ModularFilePage::onOpen()
{
    confirmNew = false;
    if (!storage::cardInserted())
    {
        say(resultText(storage::StoreResult::kNoCard));
        return;
    }
    openBrowser(false);
}

void ModularFilePage::openBrowser(bool save)
{
    storage::platformFileIo().makeDir(storage::kProjectsDir, false);
    GlobalFileBrowserConfig cfg;
    cfg.mode = save ? GlobalFileBrowserConfig::Mode::kSaveFolderPackage
                    : GlobalFileBrowserConfig::Mode::kLoadFolderPackage;
    cfg.title = save ? "Save Project As" : "Open Project";
    cfg.packageMarkerFile = storage::kPatchFileName;
    cfg.initialDirectory = std::string("/") + storage::kProjectsDir;
    cfg.defaultFileName = store().hasName() ? store().currentName() : "Untitled";
    cfg.maxNameLength = storage::kMaxProjectName;
    cfg.contextKey = "modular_projects";
    cfg.returnModule = this;
    cfg.onConfirm = [save](const std::string& fullPath)
    {
        char name[storage::kMaxProjectName + 1];
        if (!projectNameFromPath(fullPath, name, sizeof(name)))
        {
            std::snprintf(gStatus, sizeof(gStatus), "Projects must be in /%s", storage::kProjectsDir);
            return;
        }
        const storage::StoreResult r = save ? store().saveProject(name) : store().loadProject(name);
        if (!save && r == storage::StoreResult::kOk)
        {
            patchReplaced();
        }
        std::snprintf(gStatus, sizeof(gStatus), "%s %s%s%s", save ? "Saved" : "Opened", name,
                      r == storage::StoreResult::kOk ? "" : ": ", r == storage::StoreResult::kOk ? "" : resultText(r));
    };
    cfg.onCancel = []() { gStatus[0] = '\0'; };
    openGlobalFileBrowser(cfg);
}

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
