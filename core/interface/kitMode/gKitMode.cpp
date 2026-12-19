#ifdef MOD_INSTRUMENT_KITS

#include "kitMode/kitMode.h"

#include <stdio.h>
#include <string.h>

#include <cr_section_macros.h>

#include "mtSequencer.h"
#include "patternEditor/patternEditor.h"

namespace
{
__NOINIT(EXTERNAL_RAM)
cKitMode::UiText ui;

const char* const kNoteNames[12] = { "C-", "C#", "D-", "D#", "E-", "F-",
                                     "F#", "G-", "G#", "A-", "A#", "B-" };

const char* typeName(uint8_t type)
{
    switch (type)
    {
        case kits::kTypeMidi: return "MIDI";
        case kits::kTypeSynth: return "Synth";
        default: return "Sample";
    }
}

void memberSummary(char* out, size_t size, uint8_t kit, uint8_t member)
{
    kits::Trigger trigger;
    const kits::ResolveResult result = kits::resolve(kit, member, trigger);
    if (result == kits::kResolveEmpty)
    {
        snprintf(out, size, "Empty");
    }
    else if (result == kits::kResolveNoInstrument)
    {
        const kits::Member& m = kits::kitConst(kit).members[member];
        snprintf(out, size, "%s%d no instr", kNoteNames[m.note % 12], m.note / 12);
    }
    else
    {
        snprintf(out, size, "%s%d i%d", kNoteNames[trigger.note % 12], trigger.note / 12,
                 trigger.instrument + 1);
    }
}
} // namespace

void cKitMode::initDisplayControls()
{
    strControlProperties labelProperties;
    for (uint8_t column = 0; column < 8; ++column)
    {
        labelProperties.value = 1;
        labelProperties.colors = display.getTheme().activeLabelsColors;
        labelProperties.text = const_cast<char*>("");
        labelProperties.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
        labelProperties.x = (800 / 8) * column + (800 / 16);
        labelProperties.w = 800 / 8 - 6;
        labelProperties.y = 424;
        labelProperties.h = 55;
        label[column] = display.createControl<cLabel>(&labelProperties);
    }

    strControlProperties bodyProperties;
    for (uint8_t column = 0; column < 8; ++column)
    {
        bodyProperties.value = 0;
        bodyProperties.data = nullptr;
        bodyProperties.text = const_cast<char*>("");
        bodyProperties.colors = display.getTheme().blankSpaceCoverLabelColors;
        bodyProperties.style = controlStyleBackground | controlStyleCenterX | controlStyleCenterY |
                               controlStyleFont3 |
                               (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
        bodyProperties.x = (800 / 8) * column + 2;
        bodyProperties.w = 800 / 8 - 3;
        bodyProperties.y = 29;
        bodyProperties.h = 394;
        body[column] = display.createControl<cLabel>(&bodyProperties);
    }

    strControlProperties backgroundProperties;
    backgroundProperties.text = nullptr;
    backgroundProperties.colors = nullptr;
    backgroundProperties.value = 255;
    backgroundProperties.style = controlStyleNoTransparency | controlStyleShow;
    backgroundProperties.x = 0;
    backgroundProperties.w = 800;
    backgroundProperties.y = 425;
    backgroundProperties.h = 54;
    bgLabel = display.createControl<cBgLabel>(&backgroundProperties);
}

void cKitMode::showScreen()
{
    titleBar->show(true);
    display.setControlValue(bgLabel, 255);
    display.refreshControl(bgLabel);

    for (uint8_t column = 0; column < 8; ++column)
    {
        display.setControlStyle(label[column],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlStyle2(label[column],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlStyle2(body[column],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlValue(label[column], 1);
        display.setControlShow(body[column]);
        display.setControlShow(label[column]);
    }
    refresh(true);
}

void cKitMode::refresh(bool force)
{
    (void)force;
    dirty = false;
    const Layer layer = currentLayer();
    shownLayer = layer;

    // ---- title and mode ----
    const char* mode = sequencer.isRec() ? "REC" : (isEditMode() ? "STEP" : "AUDITION");
    if (screen == screenEdit)
    {
        snprintf(ui.titleText, sizeof(ui.titleText), "Kit %d Edit (placeholder)", activeKit + 1);
    }
    else if (layer == layerKitSelect)
    {
        snprintf(ui.titleText, sizeof(ui.titleText), "Select Kit");
    }
    else
    {
        snprintf(ui.titleText, sizeof(ui.titleText), "Kit %d  %s  %s", activeKit + 1,
                 typeName(kits::kitConst(activeKit).type),
                 layer == layerBank2 ? "9-16" : "1-8");
    }
    titleBar->setTitle(ui.titleText);

    const char* statusText = "";
    switch (status)
    {
        case statusEmptyMember: statusText = "Empty member"; break;
        case statusNoInstrument: statusText = "No instrument"; break;
        case statusIncompatibleTrack: statusText = "Incompatible track"; break;
        case statusNoSelection: statusText = "No step"; break;
        default: break;
    }
    snprintf(ui.rightText, sizeof(ui.rightText), "%s", status != statusNone ? statusText : mode);
    titleBar->setRightLabel(ui.rightText);

    // ---- body and bottom labels ----
    for (uint8_t column = 0; column < 8; ++column)
    {
        ui.bodyTitle[column][0] = 0;
        ui.bodyDetail[column][0] = 0;
        ui.labelTitle[column][0] = 0;
        ui.labelDetail[column][0] = 0;
        bool highlight = false;

        if (screen == screenEdit)
        {
            if (column == 0)
            {
                snprintf(ui.bodyTitle[0], sizeof(ui.bodyTitle[0]), "Kit");
                snprintf(ui.bodyDetail[0], sizeof(ui.bodyDetail[0]), "Not yet");
                snprintf(ui.labelTitle[0], sizeof(ui.labelTitle[0]), "Back");
                highlight = true;
            }
        }
        else if (layer == layerKitSelect)
        {
            snprintf(ui.bodyTitle[column], sizeof(ui.bodyTitle[column]), "Kit %d", column + 1);
            snprintf(ui.bodyDetail[column], sizeof(ui.bodyDetail[column]), "%s",
                     typeName(kits::kitConst(column).type));
            snprintf(ui.labelTitle[column], sizeof(ui.labelTitle[column]), "Kit %d", column + 1);
            highlight = column == activeKit;
            if (highlight)
            {
                snprintf(ui.labelDetail[column], sizeof(ui.labelDetail[column]), "Active");
            }
        }
        else
        {
            const uint8_t member = memberFor(layer == layerChord ? layerBank1 : layer, column);
            snprintf(ui.bodyTitle[column], sizeof(ui.bodyTitle[column]), "%d", member + 1);
            memberSummary(ui.bodyDetail[column], sizeof(ui.bodyDetail[column]), activeKit, member);
            snprintf(ui.labelTitle[column], sizeof(ui.labelTitle[column]), "M%d", member + 1);
            highlight = held[column].active;
        }

        display.setControlText(body[column], ui.bodyTitle[column]);
        display.setControlText2(body[column], ui.bodyDetail[column]);
        display.setControlColors(body[column],
                                 highlight ? display.getTheme().activeLabelsColors
                                           : display.getTheme().blankSpaceCoverLabelColors);
        display.refreshControl(body[column]);

        display.setControlText(label[column], ui.labelTitle[column]);
        display.setControlText2(label[column], ui.labelDetail[column]);
        display.refreshControl(label[column]);
    }
    display.synchronizeRefresh();
}

#endif // MOD_INSTRUMENT_KITS
