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
    strMultiLabelData column[performUi::kColumns];
    strMultiLabelData cfgName[harmonyConfig::kGroups];
    strMultiLabelData cfgValue[harmonyConfig::kGroups];
};

__NOINIT(EXTERNAL_RAM)
uint8_t uiRaw[sizeof(UiData)] __attribute__((aligned(8)));

UiData& ui()
{
    return *reinterpret_cast<UiData*>(uiRaw);
}

// Same frame rectangles as Perform but shorter columns (chord strip + four note rows).
constexpr uint16_t kColumnY = 34;
constexpr uint16_t kColumnHeight = 300;
constexpr uint16_t kStripHeight = kColumnHeight / 5; // the multi-line control's top "CC" row
constexpr uint16_t kColumnYOffset = 40;              // centres the chord label inside the strip
constexpr performUi::ColumnPlaces kHarmonyPlaces(kColumnHeight + 3);

constexpr uint16_t kCfgTop = kColumnY + kStripHeight; // below the shared chord-label strip
constexpr uint16_t kCfgRowHeight = (kColumnHeight - kStripHeight) / 2;
constexpr uint16_t kCfgGroupWidth = 3 * performUi::kColumnPitch - 3;

const char* noteName(uint8_t note)
{
    return mtNotes[note < 128 ? note : 127];
}
} // namespace

void cHarmony::initDisplayControls()
{
    new (uiRaw) UiData();

    // Shared Perform-style frame and function-key row.
    performUi::initColumnFrame(frameData, frameControl, kHarmonyPlaces);
    performUi::initFunctionLabels(label, bgLabel);

    // Twelve Perform-style progression columns: top row = chord label, then four note rows.
    for (uint8_t i = 0; i < performUi::kColumns; ++i)
    {
        strMultiLabelData& d = ui().column[i];
        d.textLinesCount = 5;
        d.yForFxTextHole = 0;
        d.xOffset = 0;
        d.yOffset = kColumnYOffset;
        columnLabel[i] = performUi::createColumnLabel(i, kColumnY, kColumnHeight, &d);
    }

    strControlProperties prop;

    // Info line under the columns (Harmony and Config).
    prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;
    prop.colors = display.getTheme().activeLabelsColors;
    prop.x = 400;
    prop.y = kColumnY + kColumnHeight + 14;
    prop.w = 780;
    prop.h = 60;
    prop.text = infoText;
    infoLabel = display.createControl<cLabel>(&prop);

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
        prop.w = kCfgGroupWidth;
        prop.h = kCfgRowHeight;
        prop.text = nullptr;

        prop.style = controlStyleFont2;
        prop.x = x0 + 6;
        prop.data = &n;
        cfgName[g] = display.createControl<cMultiLabel>(&prop);

        prop.style = controlStyleFont2 | controlStyleRightX;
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
    for (uint8_t i = 0; i < performUi::kColumns; ++i)
        display.setControlHide(columnLabel[i]);
    display.setControlHide(infoLabel);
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
            break;
        case screenConfig:
            text[0] = "Group -";
            text[1] = "Group +";
            text[2] = "Chord -";
            text[3] = "Chord +";
            text[5] = "Generate";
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
        strMultiLabelData& d = ui().column[i];
        d.text[4] = const_cast<char*>(harmonyModel::chordLabel(i));
        for (uint8_t row = 0; row < harmonyPad::kRows; ++row)
        {
            // text[0] is the top note row = highest voice, matching the pad board orientation.
            d.text[row] = (withNotes && harmonyModel::hasGenerated())
                            ? const_cast<char*>(noteName(harmonyModel::noteAt(i, harmonyPad::kRows - 1 - row)))
                            : nullptr;
        }
        d.selected = (i == cfg.column) ? 5 : 0; // the focused column's chord label uses the selected colour
        display.setControlShow(columnLabel[i]);
        display.refreshControl(columnLabel[i]);
    }
}

void cHarmony::showColumnFocus()
{
    display.setControlValue(frameControl, cfg.column);
    display.setControlColors(frameControl, display.getTheme().frameColors);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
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
            else
                snprintf(infoText, sizeof(infoText), "No progression - press Generate");
        }
        else if (harmonyModel::lastStatus() != harmonyEngine::Status::Ok)
        {
            snprintf(infoText,
                     sizeof(infoText),
                     "Generate failed (%s) - previous result kept",
                     harmonyEngine::statusName(harmonyModel::lastStatus()));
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
    display.setControlText(infoLabel, infoText);
    display.setControlShow(infoLabel);
    display.refreshControl(infoLabel);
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
                    valueText = harmonyModel::chordLabel(cfg.column);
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
    // The same chord-label strip as Harmony, with the note rows left empty.
    refreshColumns(false);
    showColumnFocus();
    refreshConfigFields();
    refreshInfoLine();
    display.synchronizeRefresh();
}

#endif // MOD_CHORD_PAD_HARMONY
