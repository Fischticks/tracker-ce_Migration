#ifndef MODULAR_PAGES_MODULEAUDIOFILES_H_
#define MODULAR_PAGES_MODULEAUDIOFILES_H_

// Audio files of modules: the Looper / CV Loop contents (saved with the project, exported as WAV) and the Sampler's
// pool sample (exported as WAV).
#ifdef MODULAR_INSTRUMENT

#include "../model/ModelTypes.h"
#include "../storage/LoopStore.h"

class ModuleBase;

namespace modular::pages
{
// The loop host on the running engine (for LoopStore).
storage::LoopHost& loopHost();
// Patcher soft key "Export": opens the file browser and writes the module's loop (or the Sampler's pool sample) as a
// .wav file. `returnTo` is the page the browser returns to.
void exportModuleAudio(model::ModuleId id, bool sampler, ModuleBase* returnTo);
} // namespace modular::pages

#endif
#endif
