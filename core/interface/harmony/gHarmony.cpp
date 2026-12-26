#ifdef MOD_CHORD_PAD_HARMONY

#include "harmony/harmony.h"
#include "harmony/harmonyModel.h"

#include <cr_section_macros.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include "core/interface.h"
#include "mtStructs.h"

namespace
{
// Multi-line control data is kept in external RAM (DTC has very little headroom). It is placement-
// constructed in initDisplayControls(), so the NOINIT section never needs a static initializer.
struct UiData
{
    strMultiLabelData notes[performUi::kColumns];
    strMultiLabelData cfgName[harmonyConfig::kGroups];
    strMultiLabelData cfgValue[harmonyConfig::kGroups];
};

__NOINIT(EXTERNAL_RAM)
uint8_t uiRaw[sizeof(UiData)] __attribute__((aligned(8)));

UiData& ui()
{
    return *reinterpret_cast<UiData*>(uiRaw);
}

// The chord labels are independent, compact horizontal controls. Harmony's four note rows begin
// immediately below them; Config keeps only the label strip visible.
constexpr uint16_t kChordY = 34;
constexpr uint16_t kChordHeight = 52;
constexpr uint16_t kNoteY = kChordY + kChordHeight;
constexpr uint16_t kNoteHeight = 244;
constexpr uint16_t kHarmonyFrameHeight = kNoteY + kNoteHeight - performUi::kFrameY;
constexpr performUi::ColumnPlaces kHarmonyPlaces(kHarmonyFrameHeight);
constexpr performUi::ColumnPlaces kConfigPlaces(kChordHeight + 3);

constexpr uint16_t kConfigInfoY = kChordY + kChordHeight + 2;
constexpr uint16_t kCfgTop = kConfigInfoY + 24;
constexpr uint16_t kCfgBottom = 410;
constexpr uint16_t kCfgRowHeight = (kCfgBottom - kCfgTop) / 2;
constexpr uint16_t kCfgGroupWidth = 3 * performUi::kColumnPitch - 3;

const char* noteName(uint8_t note)
{
    return mtNotes[note < 128 ? note : 127];
}
} // namespace

void cHarmony::initDisplayControls()
{
    new (uiRaw) UiData();

    // Separate selection frames keep the Config highlight confined to the compact chord strip.
    performUi::initColumnFrame(frameData, frameControl, kHarmonyPlaces);
    performUi::initColumnFrame(configFrameData, configFrameControl, kConfigPlaces);
    performUi::initFunctionLabels(label, bgLabel);

    // The chord-name strip is a separate set of compact horizontal labels, aligned to Perform's
    // twelve columns and using its dark value background and selection colours.
    for (uint8_t i = 0; i < performUi::kColumns; ++i)
    {
        strControlProperties chord;
        chord.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2 |
                      controlStyleBackground;
        chord.data = nullptr;
        chord.value = 0;
        chord.x = 42 + performUi::kColumnPitch * i;
        chord.y = kChordY;
        chord.w = performUi::kColumnWidth;
        chord.h = kChordHeight;
        chord.colors = display.getTheme().perfValueNormalMLabelColors;
        chord.text = const_cast<char*>(harmonyModel::chordLabel(i));
        chordLabel[i] = display.createControl<cLabel>(&chord);

        strMultiLabelData& d = ui().notes[i];
        d.textLinesCount = harmonyPad::kRows;
        d.yForFxTextHole = 0;
        d.xOffset = 0;
        d.yOffset = 0;
        noteColumn[i] = performUi::createColumnLabel(i, kNoteY, kNoteHeight, &d);
    }

    strControlProperties prop;

    // Harmony's status line sits below the complete note grid. Config has a compact status
    // line immediately below the chord strip, leaving the remaining screen for parameters.
    prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;
    prop.colors = display.getTheme().activeLabelsColors;
    prop.x = 400;
    prop.y = kNoteY + kNoteHeight + 8;
    prop.w = 780;
    prop.h = 60;
    prop.text = infoText;
    infoLabel = display.createControl<cLabel>(&prop);

    prop.y = kConfigInfoY;
    prop.h = 24;
    configInfoLabel = display.createControl<cLabel>(&prop);

    // Config fields: seven groups in a 4 x 2 arrangement over the lower area, each three columns wide.
    for (uint8_t g = 0; g < harmonyConfig::kGroups; ++g)
    {
        const uint16_t x0 = performUi::kColumnX0 + 3 * performUi::kColumnPitch * (g % 4);
        const uint16_t y0 = kCfgTop + kCfgRowHeight * (g / 4);

        strMultiLabelData& n = ui().cfgName[g];
        n.textLinesCount = 4; // three fields + the group title in the top row
        n.text[0] = const_cast<char*>(harmonyConfig::group(g).fields[0].name);
        n.text[1] = const_cast<char*>(harmonyConfig::group(g).fields[1].name);
        n.text[2] = const_cast<char*>(harmonyConfig::group(g).fields[2].name);
        n.text[3] = const_cast<char*>(harmonyConfig::group(g).title);

        strMultiLabelData& v = ui().cfgValue[g];
        v.textLinesCount = 4;

        prop.colors = display.getTheme().perfValueNormalMLabelColors;
        prop.y = y0;
        // cMultiLabel positions text from its x coordinate; width does not clip or reserve a
        // text column. Keep names left-anchored and values right-anchored at the group edge.
        prop.w = kCfgGroupWidth;
        prop.h = kCfgRowHeight;
        prop.text = nullptr;

        prop.style = controlStyleFont2;
        prop.x = x0 + 6;
        prop.data = &n;
        cfgName[g] = display.createControl<cMultiLabel>(&prop);

        prop.style = controlStyleFont2 | controlStyleRightX;
        prop.w = kCfgGroupWidth;
        prop.x = x0 + kCfgGroupWidth - 6;
        prop.data = &v;
        cfgValue[g] = display.createControl<cMultiLabel>(&prop);
    }

    // Note Edit body.
    strControlProperties body;
    body.colors = display.getTheme().activeLabelsColors;
    body.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
    body.x = 400;
    body.w = 700;
    body.y = 70;
    body.h = 40;
    body.text = "Pad context";
    bodyHeader = display.createControl<cLabel>(&body);

    body.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont4 | controlStyleBackground;
    body.w = 320;
    body.y = 130;
    body.h = 80;
    body.text = "";
    modeBox = display.createControl<cLabel>(&body);

    body.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;
    body.w = 700;
    body.h = 34;
    body.y = 240;
    descLine[0] = display.createControl<cLabel>(&body);
    body.y = 276;
    descLine[1] = display.createControl<cLabel>(&body);
    body.y = 340;
    body.text = "";
    body.colors = display.getTheme().inactiveLabelsColors;
    hintLine = display.createControl<cLabel>(&body);
}

void cHarmony::hideAllScreenControls()
{
    display.setControlHide(frameControl);
    display.setControlHide(configFrameControl);
    for (uint8_t i = 0; i < performUi::kColumns; ++i)
    {
        display.setControlHide(chordLabel[i]);
        display.setControlHide(noteColumn[i]);
    }
    display.setControlHide(infoLabel);
    display.setControlHide(configInfoLabel);
    for (uint8_t g = 0; g < harmonyConfig::kGroups; ++g)
    {
        display.setControlHide(cfgName[g]);
        display.setControlHide(cfgValue[g]);
    }
    display.setControlHide(bodyHeader);
    display.setControlHide(modeBox);
    display.setControlHide(descLine[0]);
    display.setControlHide(descLine[1]);
    display.setControlHide(hintLine);
}

void cHarmony::showScreen()
{
    hideAllScreenControls();
    titleBar->show();
    switch (screen)
    {
        case screenNoteEdit: titleBar->setTitle("Note Edit"); showNoteEdit(); break;
        case screenHarmony: titleBar->setTitle("Harmony"); showHarmony(); break;
        case screenConfig: titleBar->setTitle("Harmony Config"); showConfig(); break;
    }
    showFunctionLabels();
    display.setControlShow(bgLabel);
    display.refreshControl(bgLabel);
    display.synchronizeRefresh();
}

void cHarmony::showFunctionLabels()
{
    const char* text[performUi::kFunctionButtons] = { "", "", "", "", "", "", "", "" };
    bool emphasised[performUi::kFunctionButtons] = {};

    switch (screen)
    {
        case screenNoteEdit:
            text[0] = "Default";
            text[1] = "Harmony";
            text[2] = "Edit";
            emphasised[0] = harmonyPad::mode() == harmonyPad::Mode::Default;
            emphasised[1] = harmonyPad::mode() == harmonyPad::Mode::Harmony;
            break;
        case screenHarmony:
            text[0] = "Config";
            text[1] = "Generate";
            text[2] = "New";
            text[3] = "Revoice";
            text[4] = "Regen Chd";
            text[5] = "Regen Sec";
            break;
        case screenConfig:
            text[0] = "Group -";
            text[1] = "Group +";
            text[2] = "Chord -";
            text[3] = "Chord +";
            text[4] = "New";
            text[5] = "Generate";
            text[6] = "Regen Chd";
            break;
    }
    text[7] = "Back";

    for (uint8_t i = 0; i < performUi::kFunctionButtons; ++i)
    {
        const bool used = text[i][0] != 0;
        display.setControlText(label[i], text[i]);
        display.setControlText2(label[i], "");
        display.setControlColors(label[i],
                                 used ? display.getTheme().activeLabelsColors
                                      : display.getTheme().inactiveLabelsColors);
        display.setControlStyle(label[i],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 |
                                  (emphasised[i] ? controlStyleBackground : 0));
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);
    }
}

void cHarmony::showNoteEdit()
{
    const bool harmonyMode = harmonyPad::mode() == harmonyPad::Mode::Harmony;
    display.setControlText(modeBox, harmonyMode ? "Harmony" : "Default");
    display.setControlText(descLine[0],
                           harmonyMode
                             ? (harmonyModel::hasGenerated() ? "The 4 x 12 pads play the generated progression."
                                                             : "Harmony is selected; no progression has been generated.")
                             : "The pads keep the standard Tracker note mapping.");
    display.setControlText(descLine[1],
                           harmonyMode
                             ? (harmonyModel::hasGenerated() ? "Set generation options in Config, then press Generate."
                                                             : "Open Edit, then press Generate to assign chord notes.")
                             : "Select Harmony to change the project-wide pad context.");
    display.setControlText(hintLine, "Edit opens the Harmony screen without changing the pad context.");

    display.setControlShow(bodyHeader);
    display.setControlShow(modeBox);
    display.setControlShow(descLine[0]);
    display.setControlShow(descLine[1]);
    display.setControlShow(hintLine);
    display.refreshControl(bodyHeader);
    display.refreshControl(modeBox);
    display.refreshControl(descLine[0]);
    display.refreshControl(descLine[1]);
    display.refreshControl(hintLine);
    showFunctionLabels();
    display.synchronizeRefresh();
}

void cHarmony::refreshColumns(bool withNotes)
{
    for (uint8_t i = 0; i < performUi::kColumns; ++i)
    {
        const bool selected = i == cfg.column;
        display.setControlText(chordLabel[i], const_cast<char*>(harmonyModel::chordLabel(i)));
        display.setControlColors(chordLabel[i], selected
                                                   ? display.getTheme().perfValueEditMLabelColors
                                                   : display.getTheme().perfValueNormalMLabelColors);
        display.setControlShow(chordLabel[i]);
        display.refreshControl(chordLabel[i]);

        strMultiLabelData& d = ui().notes[i];
        for (uint8_t row = 0; row < harmonyPad::kRows; ++row)
        {
            // The top note row is the highest voice, matching the physical pad-board orientation.
            d.text[row] = (withNotes && harmonyModel::hasGenerated())
                            ? const_cast<char*>(noteName(harmonyModel::noteAt(i, harmonyPad::kRows - 1 - row)))
                            : nullptr;
        }
        if (withNotes)
        {
            display.setControlShow(noteColumn[i]);
            display.refreshControl(noteColumn[i]);
        }
        else
        {
            display.setControlHide(noteColumn[i]);
        }
    }
}

void cHarmony::showColumnFocus()
{
    hControl activeFrame = screen == screenConfig ? configFrameControl : frameControl;
    hControl inactiveFrame = screen == screenConfig ? frameControl : configFrameControl;
    display.setControlHide(inactiveFrame);
    display.setControlValue(activeFrame, cfg.column);
    display.setControlColors(activeFrame, display.getTheme().frameColors);
    display.setControlShow(activeFrame);
    display.refreshControl(activeFrame);
}

void cHarmony::refreshInfoLine()
{
    const bool harmonyMode = harmonyPad::mode() == harmonyPad::Mode::Harmony;
    if (screen == screenHarmony)
    {
        if (!harmonyModel::hasGenerated())
        {
            if (harmonyModel::hasAttempted() && harmonyModel::lastStatus() != harmonyEngine::Status::Ok)
                snprintf(infoText, sizeof(infoText), "Generate failed (%s)", harmonyEngine::statusName(harmonyModel::lastStatus()));
            else if (harmonyModel::progressionState() == harmonyModel::ProgressionState::Initialized)
                snprintf(infoText, sizeof(infoText), "New progression: %u empty positions - press Generate",
                         static_cast<unsigned>(harmonyModel::progressionLength()));
            else
                snprintf(infoText, sizeof(infoText), "No progression - Generate");
        }
        else if (harmonyModel::lastStatus() != harmonyEngine::Status::Ok)
        {
            snprintf(infoText,
                     sizeof(infoText),
                     "Generate failed (%s) - previous result kept",
                     harmonyEngine::statusName(harmonyModel::lastStatus()));
        }
        else if (harmonyModel::lastEditResult() != harmonyModel::EditResult::Ok)
        {
            switch (harmonyModel::lastEditResult())
            {
                case harmonyModel::EditResult::Preset:
                    snprintf(infoText, sizeof(infoText), "Regenerate needs the Generated source");
                    break;
                case harmonyModel::EditResult::Protected:
                    snprintf(infoText, sizeof(infoText), "Locked or anchored - not changed");
                    break;
                case harmonyModel::EditResult::NoAlternative:
                    snprintf(infoText, sizeof(infoText), "No alternative found - unchanged");
                    break;
                case harmonyModel::EditResult::Failed:
                    snprintf(infoText, sizeof(infoText), "Regenerate failed (%s) - previous kept",
                             harmonyEngine::statusName(harmonyModel::lastEditStatus()));
                    break;
                default:
                    snprintf(infoText, sizeof(infoText), "Nothing to regenerate yet");
                    break;
            }
        }
        else if (harmonyModel::lastRevoiceStatus() != harmonyEngine::Status::Ok)
        {
            snprintf(infoText,
                     sizeof(infoText),
                     "Revoice failed (%s) - previous voicing kept",
                     harmonyEngine::statusName(harmonyModel::lastRevoiceStatus()));
        }
        else if (harmonyModel::revoiceCount() > 0 || harmonyModel::editCount() > 0)
        {
            snprintf(infoText,
                     sizeof(infoText),
                     "%s  Pad: %s  Col %d: %s  Revoice %u  Regen %u",
                     harmonyModel::statusLabel(),
                     harmonyMode ? "Harmony" : "Default",
                     cfg.column + 1,
                     harmonyModel::chordLabel(cfg.column),
                     static_cast<unsigned>(harmonyModel::revoiceCount()),
                     static_cast<unsigned>(harmonyModel::editCount()));
        }
        else
        {
            snprintf(infoText,
                     sizeof(infoText),
                     "%s  Pad: %s  Col %d: %s",
                     harmonyModel::statusLabel(),
                     harmonyMode ? "Harmony" : "Default",
                     cfg.column + 1,
                     harmonyModel::chordLabel(cfg.column));
        }
    }
    else
    {
        snprintf(infoText,
                 sizeof(infoText),
                 "Status: %s  Col %d: %s",
                 harmonyModel::statusLabel(),
                 cfg.column + 1,
                 harmonyModel::chordLabel(cfg.column));
    }

    hControl activeInfo = screen == screenConfig ? configInfoLabel : infoLabel;
    hControl inactiveInfo = screen == screenConfig ? infoLabel : configInfoLabel;
    display.setControlHide(inactiveInfo);
    display.setControlText(activeInfo, infoText);
    display.setControlShow(activeInfo);
    display.refreshControl(activeInfo);
}

void cHarmony::showHarmony()
{
    refreshColumns(true);
    showColumnFocus();
    refreshInfoLine();
    display.synchronizeRefresh();
}

void cHarmony::refreshConfigFields()
{
    for (uint8_t g = 0; g < harmonyConfig::kGroups; ++g)
    {
        const harmonyConfig::Group& group = harmonyConfig::group(g);
        strMultiLabelData& n = ui().cfgName[g];
        strMultiLabelData& v = ui().cfgValue[g];
        for (uint8_t f = 0; f < harmonyConfig::kFieldsPerGroup; ++f)
        {
            const harmonyConfig::Field& field = group.fields[f];
            const char* valueText = "";
            switch (field.special)
            {
                case harmonyConfig::Special::SelectedChordName:
                    valueText = harmonyModel::chordFieldLabel(cfg.column);
                    break;
                case harmonyConfig::Special::SelectedNotePitch:
                {
                    const uint8_t rowIdx = cfg.value[18];
                    valueText = harmonyModel::hasGenerated() ? noteName(harmonyModel::noteAt(cfg.column, rowIdx)) : "--";
                    break;
                }
                case harmonyConfig::Special::GenerationStatus: valueText = harmonyModel::statusLabel(); break;
                case harmonyConfig::Special::GenerationSeed: valueText = harmonyModel::seedLabel(); break;
                case harmonyConfig::Special::SelectedChordQuality: valueText = harmonyModel::qualityLabel(cfg.column); break;
                case harmonyConfig::Special::SelectedChordFunction: valueText = harmonyModel::functionLabel(cfg.column); break;
                case harmonyConfig::Special::SelectedSpan: valueText = harmonyModel::spanLabel(cfg.column); break;
                case harmonyConfig::Special::SelectedNoteRole: valueText = harmonyModel::noteRoleLabel(cfg.column, cfg.value[18]); break;
                case harmonyConfig::Special::ReadOnly: valueText = field.values[0]; break;
                case harmonyConfig::Special::None:
                    valueText = field.values[cfg.value[g * harmonyConfig::kFieldsPerGroup + f]];
                    break;
            }
            v.text[f] = const_cast<char*>(valueText);
        }
        v.text[3] = nullptr;

        const bool groupFocused = harmonyConfig::focusGroup(cfg) == g;
        n.selected = groupFocused ? harmonyConfig::focusField(cfg) + 1 : 0;
        v.selected = n.selected;

        display.setControlShow(cfgName[g]);
        display.setControlShow(cfgValue[g]);
        display.refreshControl(cfgName[g]);
        display.refreshControl(cfgValue[g]);
    }
}

void cHarmony::showConfig()
{
    // Reuse the same chord-label controls, but keep the note-grid controls hidden.
    refreshColumns(false);
    showColumnFocus();
    refreshConfigFields();
    refreshInfoLine();
    display.synchronizeRefresh();
}

#endif // MOD_CHORD_PAD_HARMONY
