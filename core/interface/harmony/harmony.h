#ifndef INTERFACE_HARMONY_H_
#define INTERFACE_HARMONY_H_

#ifdef MOD_CHORD_PAD_HARMONY

#include "core/modulesBase.h"
#include "harmony/harmonyConfigModel.h"
#include "harmony/harmonyPadContext.h"
#include "performanceMode/performUi.h"

// Chord Pad Harmonic Mapping - V005 Harmony UI and first engine-integration milestone (Tracker Plus only).
//
// One module owning three screens, entered from Pattern with Shift + Note:
//   Note Edit  - the Default / Harmony pad-context selector and an Edit key.
//   Harmony    - Perform-style 4 x 12 overview backed by an explicitly generated engine result.
//   Config     - functional key/scale, adventurousness, voice-leading and pitch-range controls,
//                plus read-only progression/chord/note diagnostics.
// Back returns Config -> Harmony -> Note Edit -> the originating Pattern screen. It reuses only the
// presentation layer of the Perform screen (performUi); it shares no Performance state or behaviour.
// Generated data and settings are runtime-only. User source-progression editing, local harmonic/note
// overrides, and project persistence remain future integration work.
class cHarmony : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    enum Screen : uint8_t
    {
        screenNoteEdit = 0,
        screenHarmony,
        screenConfig,
    };

    // ---- navigation / input ----
    void setScreen(Screen next);
    void onFunction(uint8_t button);
    void onLeftRight(int8_t direction);
    void onUpDown(int8_t direction);
    void onEncoder(int16_t value);
    void onPad(uint8_t pad, uint8_t state);
    void releaseAllPads();
    void selectMode(harmonyPad::Mode mode);
    void applyConfigSettings();

    // ---- display ----
    void showScreen();
    void showNoteEdit();
    void showHarmony();
    void showConfig();
    void showFunctionLabels();
    void showColumnFocus();
    void refreshColumns(bool withNotes);
    void refreshConfigFields();
    void hideAllScreenControls();
    void refreshInfoLine();

    Screen screen = screenNoteEdit;
    // Runtime UI state shared by the screens; it persists between entries within a power cycle.
    harmonyConfig::State cfg;

    // Perform-style shared structures (see performanceMode/performUi.h)
    hControl label[performUi::kFunctionButtons] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    hControl frameControl = -1;
    strFrameData frameData;
    hControl columnLabel[performUi::kColumns];

    // Harmony / Config shared info line below the columns
    hControl infoLabel = -1;
    char infoText[64] = {};

    // Note Edit body
    hControl bodyHeader = -1;
    hControl modeBox = -1;
    hControl descLine[2] = { -1, -1 };
    hControl hintLine = -1;

    // Config field columns (names left-aligned, values right-aligned), one pair per group
    hControl cfgName[harmonyConfig::kGroups];
    hControl cfgValue[harmonyConfig::kGroups];

    uint8_t heldNote[harmonyPad::kPads] = {}; // note sounding per pad, 0xFF = not held
};

extern cHarmony harmony;

#endif // MOD_CHORD_PAD_HARMONY
#endif // INTERFACE_HARMONY_H_
