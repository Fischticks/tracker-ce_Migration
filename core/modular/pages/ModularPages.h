#ifndef MODULAR_PAGES_MODULARPAGES_H_
#define MODULAR_PAGES_MODULARPAGES_H_

// Modular Instrument pages for the Tracker CE application shell (Interface).
//
// In a MODULAR_INSTRUMENT build the Tracker application (TrackerImpl / Interface) runs unchanged,
// including the Config editor (firmware update, USB options, USB disk mode). Every page except
// Config is replaced in Interface::modules[] by a page from this file:
//   - the Params page slot hosts the Patcher page;
//   - all other Tracker pages are placeholders.
#ifdef MODULAR_INSTRUMENT

#include "core/modulesBase.h"

namespace modular::model
{
class PatchModel;
}

namespace modular::pages
{

// The one authored patch held by the modular application.
model::PatchModel& patch();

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

// Params-page slot. Stage 2: shows that the patch model is wired in; the pad-driven patcher
// replaces this in Stage 3.
class PatcherPage : public PageBase
{
  public:
    PatcherPage() : PageBase("Patcher") {}
    void update() override;

  protected:
    const char* headline() override { return "Patcher - redesign in progress"; }
    const char* detailText() override;
};

extern PlaceholderPage file, sampleLoad, pattern, samplePlay, song, sampleEdit, sampleRec,
  performance, info, browser, master, fileManager;
extern PatcherPage patcher;

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_PAGES_MODULARPAGES_H_ */
