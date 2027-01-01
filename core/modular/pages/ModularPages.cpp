#include "ModularPages.h"

#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"
#include "../storage/PlatformFileIo.h"
#include "ModularFilePage.h"
#include "core/interface.h"
#include "core/songTimer.h"

#include <cstdio>

namespace modular::pages
{

static model::PatchModel patchInstance;
static ModuleBase* activePage = nullptr;

model::PatchModel& patch()
{
    return patchInstance;
}

storage::ProjectStore& store()
{
    static storage::ProjectStore instance(storage::platformFileIo(), patchInstance);
    return instance;
}

void ensureWorkspaceRestored()
{
    static bool done = false;
    if (!done && storage::cardInserted())
    {
        done = true;
        store().loadWorkspace(); // a missing or damaged workspace simply leaves the empty patch
    }
}

// Same switch mechanism every Tracker page uses (see cInfoViewer): forward the pressed page
// button to the interface, which activates the module mapped to it in Interface::modulesButtons.
static void functSwitchModule(uint8_t button)
{
    if (activePage != nullptr)
    {
        ModuleBase::eventFunct(eventSwitchModule, activePage, &button, 0);
    }
}

void registerPageSwitchButtons(ModuleBase* self)
{
    activePage = self;
    static const uint8_t pageButtons[] = {
        interfaceButtonPerformance, interfaceButtonParams,  interfaceButtonFile,
        interfaceButtonConfig,      interfaceButtonMaster,  interfaceButtonSamplePlay,
        interfaceButtonSampleEdit,  interfaceButtonSampleRec, interfaceButtonSampleLoad,
        interfaceButtonSong,        interfaceButtonPattern, interfaceButtonGame,
    };
    for (uint8_t button : pageButtons)
    {
        ModuleBase::ip->setButtonObj(button, buttonPress, functSwitchModule);
    }
}

void unregisterPageSwitchOwner(ModuleBase* self)
{
    if (activePage == self)
    {
        activePage = nullptr;
    }
}

void PageBase::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    songTimer.hide();

    titleBar->show();
    titleBar->showRightLabel(false);
    titleBar->setTitle(title);

    registerPageSwitchButtons(this);
    refreshText();
}

void PageBase::stop()
{
    moduleRefresh = 0;
    unregisterPageSwitchOwner(this);
}

void PageBase::initDisplayControls()
{
    strControlProperties prop{};
    prop.colors = display.getTheme().noSdInfoTextColors;
    prop.style = controlStyleCenterX | controlStyleCenterY;
    prop.x = 400;
    prop.y = 215;
    prop.w = 700;
    prop.h = 30;
    textControl = display.createControl<cSimpleText>(&prop);

    prop.y = 255;
    detailControl = display.createControl<cSimpleText>(&prop);
}

void PageBase::destroyDisplayControls()
{
    // Module controls are destroyed in bulk by Interface::deactivateModule.
    textControl = -1;
    detailControl = -1;
}

void PageBase::refreshText()
{
    display.setControlText(textControl, headline());
    display.setControlShow(textControl);
    display.refreshControl(textControl);

    const char* detail = detailText();
    if (detail != nullptr)
    {
        display.setControlText(detailControl, detail);
        display.setControlShow(detailControl);
        display.refreshControl(detailControl);
    }
}

PlaceholderPage sampleLoad("Sample Load"), pattern("Pattern"),
  samplePlay("Sample Play"), song("Song"), sampleEdit("Sample Edit"), sampleRec("Sample Rec"),
  performance("Performance"), info("Info"), browser("File Browser"), master("Master"),
  fileManager("File Manager");

} // namespace modular::pages

#endif // MODULAR_INSTRUMENT
