#ifndef MODULAR_PAGES_MODULARPAGES_H_
#define MODULAR_PAGES_MODULARPAGES_H_

// Modular Instrument pages for the Tracker CE application shell (Interface).
//
// In a MODULAR_INSTRUMENT build the Tracker application (TrackerImpl / Interface) runs unchanged,
// including the Config editor (firmware update, USB options, USB disk mode). Every page except
// Config is replaced in Interface::modules[] by a page from this file:
//   - the Params page slot hosts the Patcher page (PatcherPage.h);
//   - all other Tracker pages are placeholders.
#ifdef MODULAR_INSTRUMENT

#include "core/modulesBase.h"
#include "PatcherPage.h"
#include "../storage/ProjectStore.h"

namespace modular::model
{
class PatchModel;
}

namespace modular::pages
{

// The one authored patch held by the modular application.
model::PatchModel& patch();
// Projects on the SD card (ModularProjects / hidden ModularWorkspace).
storage::ProjectStore& store();
// Restores the workspace copy of the patch once per power-up, when an SD card is present.
void ensureWorkspaceRestored();

// Shared behaviour: Tracker page-switch buttons, title bar, and a centred text block.
class PageBase : public ModuleBase
{
  public:
    explicit PageBase(const char* pageTitle) : title(pageTitle) {}

    void update() override {}
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override;

  protected:
    // Second line of the centred text; default none.
    virtual const char* detailText() { return nullptr; }
    virtual const char* headline() = 0;
    void refreshText();

    const char* title;
    hControl textControl = -1;
    hControl detailControl = -1;
    char detailBuffer[64] = {};
};

// Stand-in for a Tracker page that the Modular Instrument does not use.
class PlaceholderPage : public PageBase
{
  public:
    explicit PlaceholderPage(const char* pageTitle) : PageBase(pageTitle) {}

  protected:
    const char* headline() override { return "Not available in Modular Instrument"; }
};

// The page-switch buttons every page registers; `self` is the page that is on screen.
void registerPageSwitchButtons(ModuleBase* self);
void unregisterPageSwitchOwner(ModuleBase* self);

extern PlaceholderPage sampleLoad, pattern, samplePlay, song, sampleEdit, sampleRec,
  performance, info, browser, master, fileManager;

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_PAGES_MODULARPAGES_H_ */
