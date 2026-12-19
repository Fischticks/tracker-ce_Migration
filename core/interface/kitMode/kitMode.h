#ifndef INTERFACE_KITMODE_H_
#define INTERFACE_KITMODE_H_

#ifdef MOD_INSTRUMENT_KITS

#include "core/modulesBase.h"
#include "kitData.h"

// Instrument Kit Mode: a performance view reached from Pattern with Shift + Instrument.
//
// Input model (the eight physical buttons below the screen, interfaceButton0..7):
//   layer        = f(Shift held, Instrument held), evaluated on every button event
//   neither      : members 1-8
//   Shift        : members 9-16 (momentary)
//   Instrument   : buttons 1-8 select kits 1-8 (hold layer, not a toggle)
//   both         : reserved for the Shift+Instrument chord (Kit Edit); the 8 buttons are inert
// A held member keeps the identity it had at press time (kits::Trigger copy), so its note-off is
// correct even when the layer changes before release.
class cKitMode : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    enum Screen : uint8_t
    {
        screenPerformance = 0,
        screenEdit, // placeholder: no editing is implemented, only Back
    };

    using Layer = kits::Layer;
    static constexpr Layer layerBank1 = kits::kLayerBank1;
    static constexpr Layer layerBank2 = kits::kLayerBank2;
    static constexpr Layer layerKitSelect = kits::kLayerKitSelect;
    static constexpr Layer layerChord = kits::kLayerChord;

    enum Status : uint8_t
    {
        statusNone = 0,
        statusEmptyMember,
        statusNoInstrument,
        statusIncompatibleTrack,
        statusNoSelection,
    };

    // The layer/member mapping is kits::layerFor / kits::memberFor (host-tested).
    static Layer layerFor(bool shiftHeld, bool instrumentHeld) { return kits::layerFor(shiftHeld, instrumentHeld); }
    static uint8_t memberFor(Layer layer, uint8_t button) { return kits::memberFor(layer, button); }

    // ---- input ----
    void onButton(uint8_t button, uint8_t state);
    void onModifier(uint8_t modifierButton, uint8_t state);
    void releaseAllMembers();
    void pressMember(uint8_t button, uint8_t member);
    void releaseMember(uint8_t button);
    void selectKit(uint8_t kit);
    void openEdit();
    void backToPerformance();

    // ---- display ----
    void showScreen();
    void refresh(bool force);

    Layer currentLayer() const;

    uint8_t activeKit = 0;
    Screen screen = screenPerformance;
    bool chordLatch = false; // set on entry: the entering Shift+Instrument press must not open Kit Edit
    bool dirty = true;
    Status status = statusNone;

    struct Held
    {
        bool active = false;
        bool needsOff = false; // a note-off must be delivered on release (audition / realtime)
        kits::Trigger trigger{};
    } held[8];

    // controls
    hControl body[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;

    // Display text buffers live in external RAM (see gKitMode.cpp): DTC has < 1 KB of headroom.
    struct UiText
    {
        char bodyTitle[8][8];
        char bodyDetail[8][14];
        char labelTitle[8][8];
        char labelDetail[8][8];
        char titleText[32];
        char rightText[24];
    };
    Layer shownLayer = layerBank1;
};

extern cKitMode kitMode;

#endif // MOD_INSTRUMENT_KITS
#endif // INTERFACE_KITMODE_H_
