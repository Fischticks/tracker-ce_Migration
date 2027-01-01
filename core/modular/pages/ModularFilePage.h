#ifndef MODULAR_PAGES_MODULARFILEPAGE_H_
#define MODULAR_PAGES_MODULARFILEPAGE_H_
#ifdef MODULAR_INSTRUMENT

#include "ModularPages.h"

namespace modular::pages
{

// File page of the Modular Instrument (File button): New / Open / Save / Save As for projects in
// /ModularProjects, using the Tracker CE global file browser for Open and Save As. The working copy
// lives in the hidden /ModularWorkspace folder (see storage/ProjectStore.h).
class ModularFilePage : public PageBase
{
  public:
    ModularFilePage() : PageBase("File") {}
    void start(uint32_t options) override;

    void onNew();
    void onOpen();
    void onSave();
    void onSaveAs();

  protected:
    const char* headline() override;
    const char* detailText() override;

  private:
    void openBrowser(bool save);
    void say(const char* text);

    char headlineBuffer[48] = {};
    bool confirmNew = false;
};

extern ModularFilePage filePage;

} // namespace modular::pages

#endif
#endif
