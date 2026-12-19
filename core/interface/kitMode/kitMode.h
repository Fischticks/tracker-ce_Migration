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
        statusNoNote,
        statusNoSynth,
        statusIncompatibleTrack,
        statusNoSelection,
        statusRecording, // Audition unavailable while recording
        statusReserved,  // function not implemented yet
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
    void cutOffHeld();               // kit switch: every sounding member and Preview is cut off
    void onEditorButton(uint8_t button);
    void onArrow(uint8_t arrowButton);
    void auditionSelectedPad();

    // ---- display ----
    void showScreen();
    void refresh(bool force);
    void refreshPerformance(Layer layer);
    void refreshEditor();
    void showEditorControls(bool show);

    Layer currentLayer() const;

    kits::EditorNav nav;            // selected kit / pad / focus (pure, host-tested)
    uint8_t lastPlayed[8] = {};     // per kit: last pressed member + 1, 0 = none (runtime only)
    Screen screen = screenPerformance;
    bool chordLatch = false; // set on entry: the entering Shift+Instrument press must not open Kit Edit
    bool dirty = true;
    Status status = statusNone;

    kits::HeldTable held; // identity captured at press time, closed exactly once

    // controls
    hControl body[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    // Kit Editor shell controls
    hControl memberCell[16];
    hControl kitCell[8];
    hControl detailCell[5];

    // Display text buffers live in external RAM (see gKitMode.cpp): DTC has < 1 KB of headroom.
    struct UiText
    {
        char bodyTitle[8][8];
        char bodyDetail[8][14];
        char labelTitle[8][8];
        char labelDetail[8][8];
        char titleText[32];
        char rightText[24];
        // Kit Editor shell: per-cell colours {text, background, border, text2} and cell texts
        uint32_t cellColors[29][4];
        char cellTitle[24][6];
        char cellDetail[24][14];
        char detailName[5][12];
        char detailValue[5][12];
    };
    Layer shownLayer = layerBank1;
};

extern cKitMode kitMode;

#endif // MOD_INSTRUMENT_KITS
#endif // INTERFACE_KITMODE_H_
