#ifndef MODULARAPP_H_
#define MODULARAPP_H_

// Modular instrument application entry point (Round 1 foundation skeleton).
//
// Compiled only when MODULAR_INSTRUMENT is defined (see Tracker::getInstance in
// source/Tracker.cpp). In that configuration the platform layer drives this
// object through the abstract Tracker interface instead of TrackerImpl.
//
// Round 1 / step 2: skeleton only. It owns the platform pointer and outputs
// silence. It does not initialise the Tracker engine, sequencer, interface or
// file manager.
#ifdef MODULAR_INSTRUMENT

#include "Tracker.h"
#include "model/PatchModel.h"

class ModularApp final : public Tracker
{
  public:
    void init(Platform* platform) override;
    void update() override;
    void updateAudioBuffers(void* left, void* right, int length) override;
    void updateInputAudioBuffers(void* dataI2s, void* dataUsb, int length) override;
    void (*getStartDisplayFunc())(Platform*) override;
    Platform* getPlatform() override;
    InputHandlers getInputHandlers() override;

    static ModularApp* getInstance();

    // Authored patch model (layer 1). Round 1 step 4: owned here, not yet edited by any UI.
    // Stored as a separate static (not a member) so its all-zero image lands in .bss; a member of
    // this polymorphic object would be emitted in .data and cost flash for the zeros.
    modular::model::PatchModel& getPatch();

  private:
    Platform* platform = nullptr;
};

#endif // MODULAR_INSTRUMENT

#endif /* MODULARAPP_H_ */
