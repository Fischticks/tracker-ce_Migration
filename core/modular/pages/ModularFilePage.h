#ifndef MODULAR_PAGES_MODULARFILEPAGE_H_
#define MODULAR_PAGES_MODULARFILEPAGE_H_
#ifdef MODULAR_INSTRUMENT

#include "ModularPages.h"

namespace modular::pages
{

// The File page of the Modular Instrument. It keeps the layout and behaviour of the Tracker CE
// project editor (core/interface/projectEditor): button labels New Project / Open / (Import Mod,
// unused) / Save / Save As / (Export, unused) / (empty) / File Manager, "save changes?" window,
// the global file browser for Open and Save As (with a Recent list), and the project name in the
// title bar. Projects live in /ModularProjects and the working copy in the hidden /ModularWorkspace
// (see storage/ProjectStore.h) instead of the Tracker CE Projects / Workspace folders.
class ModularFilePage : public ModuleBase
{
  public:
    void update() override {}
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    void showDefaultScreen();
    void setDefaultScreenFunct();
    void showSaveLastWindow();

    enum class Pending : uint8_t { kNone, kNew, kOpen };
    Pending pending = Pending::kNone;
    char pendingName[32] = {};

    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    hControl blankSpaceCover = -1;

    char currentInfo[64] = {};
    char titleName[28] = {};
};

extern ModularFilePage filePage;

} // namespace modular::pages

#endif
#endif
