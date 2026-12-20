#ifndef INTERFACE_KITMODE_H_
#define INTERFACE_KITMODE_H_

#ifdef MOD_INSTRUMENT_KITS

#include "core/modulesBase.h"
#include "kitData.h"

// Instrument Kit Mode is an overlay on the existing Pattern Editor. It remaps only the eight
// function buttons and their labels; the Pattern view and its other controls remain active.
// Holding Shift selects Pads 9-16; holding Instrument selects Kits 1-8. A second
// Shift+Instrument chord opens the separate Kit Editor module.
// A held member keeps its press-time identity so note-off remains correct across layer changes.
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
        screenEdit = 0,
    };

    using Layer = kits::Layer;
    static constexpr Layer layerBank1 = kits::kLayerBank1;
    static constexpr Layer layerBank2 = kits::kLayerBank2;
    static constexpr Layer layerKitSelect = kits::kLayerKitSelect;
    static constexpr Layer layerChord = kits::kLayerChord;

    enum EditorField : uint8_t
    {
        fieldNote = 0,
        fieldVelocity,
        fieldInstrument,
        fieldFx1,
        fieldFx2,
        fieldCount
    };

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
        statusClipboardMismatch
    };

    // The layer/member mapping is kits::layerFor / kits::memberFor (host-tested).
    static Layer layerFor(bool shiftHeld, bool instrumentHeld) { return kits::layerFor(shiftHeld, instrumentHeld); }
    static uint8_t memberFor(Layer layer, uint8_t button) { return kits::memberFor(layer, button); }

    // ---- input ----
    void onButton(uint8_t button, uint8_t state);
    bool onModifier(uint8_t modifierButton, uint8_t state);
    void enterPatternMode(bool fromChord = true);
    void leavePatternMode();
    bool isPatternModeActive() const { return patternModeActive; }
    void refreshPatternButtons();
    char* getPatternLabelBuffer(uint8_t column); // persistent external-RAM text storage
    void releaseAllMembers();
    void pressMember(uint8_t button, uint8_t member);
    void releaseMember(uint8_t button);
    void selectKit(uint8_t kit);
    void openEdit();
    void backToPerformance();
    void cutOffHeld();               // kit switch: every sounding member and Preview is cut off
    void onEditorButton(uint8_t button);
    void onArrow(uint8_t arrowButton);
    void selectEditorField(EditorField field);
    void changeEditorValue(int16_t delta, bool changeFxType = false);
    void onEditorPad(uint8_t pad, uint8_t state, int16_t velocity);
    // True when the selected member's instrument is a Beat Slice sample instrument. The instrument is
    // the member's own, or the current Tracker instrument when it has none (same rule as playback).
    bool selectedMemberIsBeatSlice() const;
    void openEditorPopup(EditorField field);
    void finishEditorPopup();
    void auditionSelectedPad(uint8_t sourcePad = 0xFF, uint8_t sourceButton = 0xFF);
    uint8_t inheritedFxType() const;
    void rememberFxType(uint8_t fxType);

    // ---- display ----
    void showScreen();
    void refresh(bool force);
    void refreshEditor();
    void showEditorControls(bool show);

    Layer currentLayer() const;

    kits::EditorNav nav;            // selected kit / pad / focus (pure, host-tested)
    uint8_t lastPlayed[8] = {};     // per kit: last pressed member + 1, 0 = none (runtime only)
    Screen screen = screenEdit;
    bool chordLatch = false; // suppresses the entry chord until both modifiers have been released
    bool patternModeActive = false;
    bool patternShiftHeld = false; // event-tracked only while the Pattern overlay is active
    bool patternInstrHeld = false;
    bool editorShiftHeld = false; // Shift selects the second Pad bank in temporary Pad Select context
    bool functionSelectMode = false; // function buttons temporarily select the focused grid
    bool kitDeleteConfirmationPending = false;
    bool dirty = true;
    Status status = statusNone;
    EditorField selectedField = fieldNote;
    // Runtime-only Kit Editor FX inheritance; never serialized into Kit data.
    uint8_t lastEditedFxType = 0;
    bool lastEditedFxTypeValid = false;
    bool fieldEditActive = false; // last selected parameter remains armed for rubber-pad entry
    bool fieldHasFocus = false;   // true only while arrows/jog are editing parameter fields
    static constexpr uint16_t kEditorNotePopupShowDelay = 500;
    static constexpr uint16_t kEditorPopupShowDelay = 180;
    elapsedMillis editorButtonTimers[4];
    bool editorButtonPressed[4] = {};
    bool editorPopupOpen = false;
    // Direct auditions while Pattern playback is active need the matching source release.
    kits::Trigger editorAuditionTrigger = {};
    bool editorAuditionNeedsOff = false;
    elapsedMillis editorAuditionTimer;
    uint8_t editorAuditionPad = 0xFF;
    uint8_t editorAuditionButton = 0xFF;
    EditorField editorPopupField = fieldNote;
    uint8_t editorPopupButton = 0xFF;

    kits::HeldTable held; // identity captured at press time, closed exactly once

    // Kit Editor controls. The Pattern overlay reuses patternEditor.label[] instead.
    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    // Kit Editor shell controls
    hControl memberCell[16];
    hControl kitCell[8];
    hControl detailCell[5];
    hControl descriptionLabel = -1;

    // Display text buffers live in external RAM (see gKitMode.cpp): DTC has < 1 KB of headroom.
    struct UiText
    {
        char titleText[32];
        char rightText[24];
        char descriptionText[64];
        // Kit Editor shell: per-cell colours {text, background, border, text2} and cell texts
        uint32_t cellColors[29][4];
        char cellTitle[24][6];
        char cellDetail[24][14];
        char patternLabelText[8][6];
        char detailName[5][12];
        char detailValue[5][12];
    };
};

extern cKitMode kitMode;

#endif // MOD_INSTRUMENT_KITS
#endif // INTERFACE_KITMODE_H_
