#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmony.h"
#include "harmony/harmonyModel.h"

#include "core/interface.h"
#include "core/interfaceMenuPopup.h"
#include "mtConfig.h"
#include "mtPadBoard.h"
#include "mtPadsBacklight.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "fileManager.h"
#include "patternEditor/patternEditor.h"

cHarmony harmony;
static cHarmony* H = &harmony;

static constexpr uint8_t kNoNote = 0xFF;
static constexpr uint8_t kBackButton = 7; // Back is always the rightmost function key

static void functSwitchModule(uint8_t button);
static void functReturnToCaller(uint8_t button);
static void functSelectButton(uint8_t button, uint8_t state);
static void functPlayAction();
static void functLeft();
static void functRight();
static void functUp();
static void functDown();
static void functEncoder(int16_t value);
static void functPads(uint8_t pad, uint8_t state, int16_t velo);
static void functMenu(uint8_t state);

void cHarmony::start(uint32_t options)
{
    (void)options;
    moduleRefresh = 1;
    harmonyModel::initialize();
    // The model belongs to the project (see harmonyModel::loadGeneration): when a project was created, opened or
    // resumed since this screen last looked, the Config screen follows the model. Otherwise the screen keeps its
    // own state (focus, column) and the model is left alone; entering the screen never writes into the model.
    if (syncedGeneration != harmonyModel::loadGeneration())
    {
        cfg = harmonyConfig::State();
        harmonyModel::configFromSettings(harmonyModel::getSettings(), cfg);
        harmonyPad::setMode(harmonyPad::Mode::Default);
        syncedGeneration = harmonyModel::loadGeneration();
    }
    screen = screenNoteEdit; // always entered through Shift + Note, which lands on Note Edit

    for (uint8_t pad = 0; pad < harmonyPad::kPads; ++pad)
    {
        heldNote[pad] = kNoNote;
    }

    ip->setButtonObj(interfaceButtonPerformance, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonParams, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonFile, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonConfig, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonMaster, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSamplePlay, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleEdit, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleRec, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSampleLoad, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonSong, buttonPress, functSwitchModule);
    ip->setButtonObj(interfaceButtonPattern, buttonPress, functReturnToCaller);
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlayAction);
    ip->setButtonObj(interfaceButtonMiniMenu, functMenu);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);

    for (uint8_t column = 0; column < performUi::kFunctionButtons; ++column)
    {
        ip->setButtonObj(interfaceButton0 + column, functSelectButton);
    }
    ip->setPotObj(interfacePot0, functEncoder);
    ip->setPadsGlobal(functPads);

    showScreen();
}

void cHarmony::stop()
{
    releaseAllPads();
    moduleRefresh = 0;
}

void cHarmony::update()
{
    // Static screens: everything is redrawn on input.
}

void cHarmony::releaseAllPads()
{
    for (uint8_t pad = 0; pad < harmonyPad::kPads; ++pad)
    {
        if (heldNote[pad] == kNoNote)
        {
            continue;
        }
        sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, heldNote[pad], 0, pad);
        padsBacklight.setFrontLayer(0, 0, pad);
        heldNote[pad] = kNoNote;
    }
}

void cHarmony::setScreen(Screen next)
{
    screen = next;
    showScreen();
}

void cHarmony::selectMode(harmonyPad::Mode mode)
{
    if (harmonyPad::mode() == mode)
    {
        return;
    }
    harmonyPad::setMode(mode);
    showNoteEdit();
}

void cHarmony::newProgression()
{
    // A fresh start: no progression, no anchors or locks, seed counter reset; the other settings are kept.
    for (uint8_t i = 0; i < harmonyConfig::kColumns; ++i)
        cfg.anchor[i] = harmonyConfig::kAnchorAuto;
    harmonyModel::newProgression();
    harmonyModel::setSettings(harmonyModel::settingsFromConfig(cfg));
    showScreen();
}

void cHarmony::newProgressionOrClear()
{
    // Shift + New Progression: clear every anchor (Lock, Lock + voicing, degree, Structural) but keep the progression.
    if (buttons->isButtonPressed(interfaceButtonShift))
    {
        for (uint8_t i = 0; i < harmonyConfig::kColumns; ++i)
            cfg.anchor[i] = harmonyConfig::kAnchorAuto;
        harmonyModel::clearAnchors();
        harmonyModel::setSettings(harmonyModel::settingsFromConfig(cfg));
        refreshConfigFields();
        showScreen();
    }
    else
    {
        newProgression();
    }
}

void cHarmony::applyConfigSettings()
{
    // Choosing "Lock" on the Chord field captures the chord currently generated at the selected position (with its
    // slash bass) as that position's anchor; "Lock + voicing" also captures its exact notes. With nothing generated
    // there the anchor stays Auto.
    if (cfg.focus == harmonyConfig::kChord && harmonyConfig::capturesChord(cfg.anchor[cfg.column]))
    {
        const bool withVoicing = cfg.anchor[cfg.column] == harmonyConfig::kAnchorLockVoicing;
        if (!(withVoicing ? harmonyModel::lockColumnVoicing(cfg.column) : harmonyModel::lockColumn(cfg.column)))
            cfg.anchor[cfg.column] = harmonyConfig::kAnchorAuto;
    }
    harmonyModel::setSettings(harmonyModel::settingsFromConfig(cfg));
}

// ------------------------------------------------------------------------------------------------
// Input. Buttons pressed on one screen are routed by `screen`; the 48 pads are performance controls
// on every screen and never navigate.
// ------------------------------------------------------------------------------------------------
void cHarmony::generateOrExpand()
{
    if (buttons->isButtonPressed(interfaceButtonShift))
    {
        // Four-chord expansion: every chord of the current progression becomes a Structural chord, spread over 12
        // columns (4 chords: columns 0, 3, 6, 9), and the gaps are generated. Nothing changes if that is impossible.
        harmonyModel::expandGenerate();            // false: nothing was changed, the sync below is then a no-op
        harmonyModel::configFromSettings(harmonyModel::getSettings(), cfg);
        refreshConfigFields();
    }
    else
    {
        harmonyModel::generate();
    }
    showScreen(); // redraw the complete result, or retain the previous result on failure
}

void cHarmony::onFunction(uint8_t button)
{
    if (button == kBackButton)
    {
        switch (screen)
        {
            case screenNoteEdit: eventFunct(eventSwitchToPreviousModule, this, nullptr, nullptr); break;
            case screenHarmony: setScreen(screenNoteEdit); break;
            case screenConfig: setScreen(screenHarmony); break;
        }
        return;
    }

    switch (screen)
    {
        case screenNoteEdit:
            if (button == 0)
                selectMode(harmonyPad::Mode::Default);
            else if (button == 1)
                selectMode(harmonyPad::Mode::Harmony);
            else if (button == 2)
                setScreen(screenHarmony); // Edit: opens Harmony without changing the pad context
            break;

        case screenHarmony:
            if (button == 0)
                setScreen(screenConfig);
            else if (button == 1)
            {
                generateOrExpand(); // Shift + Generate: the progression becomes the structural skeleton of a 12-chord one
            }
            else if (button == 2)
                newProgressionOrClear();
            else if (button == 3)
            {
                harmonyModel::revoice(); // same chords, new voicing; a failure keeps the previous voicing
                showScreen();
            }
            else if (button == 4)
            {
                if (buttons->isButtonPressed(interfaceButtonShift))
                    harmonyModel::substituteChord(cfg.column); // Shift + Regenerate chord: a related chord (tritone / relative / parallel / sus)
                else
                    harmonyModel::regenerateChord(cfg.column); // new harmony for the selected chord only; the rest is untouched
                showScreen();
            }
            else if (button == 5)
            {
                harmonyModel::regenerateSection(cfg.column); // the four-chord phrase containing the selected chord
                showScreen();
            }
            break;

        case screenConfig:
            if (button == 0 || button == 1)
            {
                harmonyConfig::jumpGroup(cfg, button == 0 ? -1 : 1);
                refreshConfigFields();
            }
            else if (button == 2 || button == 3)
            {
                harmonyConfig::moveColumn(cfg, button == 2 ? -1 : 1);
                showColumnFocus();
                refreshColumns(false);
                refreshConfigFields();
                refreshInfoLine();
            }
            else if (button == 4)
                newProgressionOrClear();
            else if (button == 5)
            {
                generateOrExpand();
            }
            else if (button == 6)
            {
                if (buttons->isButtonPressed(interfaceButtonShift))
                    harmonyModel::substituteChord(cfg.column);
                else
                    harmonyModel::regenerateChord(cfg.column);
                showScreen();
            }
            break;
    }
}

void cHarmony::onLeftRight(int8_t direction)
{
    switch (screen)
    {
        case screenNoteEdit:
            selectMode(direction < 0 ? harmonyPad::Mode::Default : harmonyPad::Mode::Harmony);
            break;
        case screenHarmony:
            harmonyConfig::moveColumn(cfg, direction);
            showColumnFocus();
            refreshColumns(true);
            refreshInfoLine();
            break;
        case screenConfig:
            harmonyConfig::moveFocus(cfg, direction);
            refreshConfigFields();
            break;
    }
}

void cHarmony::onUpDown(int8_t direction)
{
    if (screen == screenConfig)
    {
        // Tracker convention (as in Shift + Pattern): Up raises the value, Down lowers it.
        if (harmonyConfig::changeValue(cfg, direction))
        {
            applyConfigSettings();
            refreshConfigFields();
            refreshInfoLine();
        }
    }
}

void cHarmony::onEncoder(int16_t value)
{
    switch (screen)
    {
        case screenNoteEdit:
            if (value != 0)
                selectMode(value < 0 ? harmonyPad::Mode::Default : harmonyPad::Mode::Harmony);
            break;
        case screenHarmony:
            if (value != 0)
                onLeftRight(value < 0 ? -1 : 1);
            break;
        case screenConfig:
            if (harmonyConfig::changeValue(cfg, value))
            {
                applyConfigSettings();
                refreshConfigFields();
                refreshInfoLine();
            }
            break;
    }
}

void cHarmony::onPad(uint8_t pad, uint8_t state)
{
    if (pad >= harmonyPad::kPads)
    {
        return;
    }

    if (state == buttonPress)
    {
        const bool isBeatSlice =
          mtProject.values.lastUsedInstrument < kSampleInstrumentsCount &&
          mtProject.instrument[mtProject.values.lastUsedInstrument].playMode == playModeBeatSlice;
        // Default keeps the stock mapping; Harmony uses the generated grid when available and otherwise falls back to stock notes.
        const uint8_t note = harmonyPad::resolveNote(harmonyPad::mode(),
                                                     pad,
                                                     isBeatSlice,
                                                     mtPadBoard.getNoteFromPad(pad, isBeatSlice),
                                                     harmonyModel::noteGrid());

        if (heldNote[pad] != kNoNote)
        {
            sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, heldNote[pad], 0, pad);
        }
        heldNote[pad] = note; // remembered so the release matches even if the mode changes meanwhile
        padsBacklight.setFrontLayer(1, mtConfig.values.padsLightFront, pad);
        sequencer.handleNoteOn(Sequencer::GRID_OUTSIDE_PATTERN, note, -1, pad);
    }
    else if (state == buttonRelease)
    {
        if (heldNote[pad] == kNoNote)
        {
            return;
        }
        sequencer.handleNoteOff(Sequencer::GRID_OUTSIDE_PATTERN, heldNote[pad], 0, pad);
        padsBacklight.setFrontLayer(0, 0, pad);
        heldNote[pad] = kNoNote;
    }
}

static void functSwitchModule(uint8_t button)
{
    H->eventFunct(eventSwitchModule, H, &button, nullptr);
}

static void functReturnToCaller(uint8_t button)
{
    (void)button;
    H->eventFunct(eventSwitchToPreviousModule, H, nullptr, nullptr);
}

static void functSelectButton(uint8_t button, uint8_t state)
{
    if (state != buttonPress || button >= performUi::kFunctionButtons)
    {
        return;
    }
    H->onFunction(button);
}

static void functPlayAction()
{
    if (sequencer.getSeqState() == Sequencer::SEQ_STATE_STOP)
    {
        sequencer.playPattern();
    }
    else
    {
        sequencer.stop();
        patternEditor.trackerPattern.playheadPosition = 0;
    }
}

static void functLeft() { H->onLeftRight(-1); }
static void functRight() { H->onLeftRight(1); }
static void functUp() { H->onUpDown(1); }
static void functDown() { H->onUpDown(-1); }
static void functEncoder(int16_t value) { H->onEncoder(value); }

static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    (void)velo;
    H->onPad(pad, state);
}

static void functMenu(uint8_t state)
{
    if (state == buttonPress)
    {
        mtMenuPopup.showModulePopup(H);
    }
    else if (state == buttonRelease)
    {
        mtMenuPopup.hideModulePopup(H);
    }
}

#endif // MOD_CHORD_PAD_HARMONY
