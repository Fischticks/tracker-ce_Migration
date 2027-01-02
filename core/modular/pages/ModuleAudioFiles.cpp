#include "ModuleAudioFiles.h"

#ifdef MODULAR_INSTRUMENT

#include "../audio/ModularAudio.h"
#include "../storage/PlatformFileIo.h"
#include "ModularPages.h"
#include "PlatformServices.h"
#include "core/interfacePopups.h"
#include "fileBrowser/GlobalFileBrowser.h"
#include "fileTransfer.h"

#include <cstdio>
#include <functional>
#include <string>

namespace modular::pages
{
namespace
{
class EngineLoopHost : public storage::LoopHost
{
  public:
    constexpr EngineLoopHost() = default;
    bool info(model::ModuleId id, int16_t** data, uint32_t* capacity, uint32_t* count, uint32_t* sampleRate) override
    {
        audio::PatchEngine::LoopInfo li;
        if (!audio::loopInfo(id, &li))
        {
            return false;
        }
        *data = li.data;
        *capacity = li.capacity;
        *count = li.count;
        *sampleRate = li.sampleRate;
        return true;
    }
    bool restoreBegin(model::ModuleId id) override { return audio::loopRestoreBegin(id); }
    void restoreApply(model::ModuleId id, uint32_t filled) override { audio::loopRestoreApply(id, filled); }
    void sync() override { audio::sync(patch()); }
};

EngineLoopHost gLoopHost;

const char* relativePath(const std::string& fullPath)
{
    return (!fullPath.empty() && fullPath[0] == '/') ? fullPath.c_str() + 1 : fullPath.c_str();
}

void openWavBrowser(const char* title, const char* defaultName, ModuleBase* returnTo, std::function<void(const std::string&)> onConfirm)
{
    GlobalFileBrowserConfig cfg;
    cfg.mode = GlobalFileBrowserConfig::Mode::kSaveGenericFile;
    cfg.title = title;
    cfg.initialDirectory = "/";
    cfg.defaultFileName = defaultName;
    cfg.extensionFilter = ".wav";
    cfg.contextKey = "modular_audio_export";
    cfg.maxNameLength = 16;
    cfg.returnModule = returnTo;
    cfg.returnModuleOptions = 0;
    cfg.onConfirm = std::move(onConfirm);
    openGlobalFileBrowser(cfg);
}
} // namespace

storage::LoopHost& loopHost() { return gLoopHost; }

void exportModuleAudio(model::ModuleId id, bool sampler, ModuleBase* returnTo)
{
    if (!storage::cardInserted())
    {
        mtPopups.show(1, "No SD card.", "");
        return;
    }
    char name[20];
    if (sampler)
    {
        float slotValue = 0.0f;
        if (!patch().getValue(id, 14, &slotValue))
        {
            return;
        }
        const int slot = static_cast<int>(slotValue + 0.5f);
        char src[64];
        std::snprintf(src, sizeof(src), "ModularWorkspace/pool/samples/instr%02d.wav", slot + 1);
        if (!storage::platformFileIo().exists(src))
        {
            mtPopups.show(1, "This pool slot has no sample.", "");
            return;
        }
        std::snprintf(name, sizeof(name), "Sample %d", slot + 1);
        openWavBrowser("Export Sample", name, returnTo, [slot](const std::string& fullPath)
        {
            char from[64];
            std::snprintf(from, sizeof(from), "ModularWorkspace/pool/samples/instr%02d.wav", slot + 1);
            FileSystem* fs = platform_services::fileSystem();
            if (fs == nullptr || !cFileTransfer::copyFile(fs, from, relativePath(fullPath)))
            {
                mtPopups.show(1, "Could not export the sample.", "SD card error.");
            }
        });
        return;
    }
    audio::PatchEngine::LoopInfo li;
    if (!audio::loopInfo(id, &li) || li.count < 2)
    {
        mtPopups.show(1, "Nothing recorded yet.", "Record a loop first.");
        return;
    }
    std::snprintf(name, sizeof(name), "%s %u", li.cv ? "CV Loop" : "Loop", static_cast<unsigned>(id));
    openWavBrowser("Export Loop", name, returnTo, [id](const std::string& fullPath)
    {
        audio::PatchEngine::LoopInfo now;
        if (!audio::loopInfo(id, &now) || now.count < 2 ||
            !storage::writeLoopWav(storage::platformFileIo(), relativePath(fullPath), now.data, now.count, now.sampleRate))
        {
            mtPopups.show(1, "Could not export the loop.", "SD card error.");
        }
    });
}
} // namespace modular::pages

#endif
