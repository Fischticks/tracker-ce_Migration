#ifdef MOD_INSTRUMENT_KITS

#include "kitMode/kitMode.h"

#include <stdio.h>
#include <string.h>

#include <cr_section_macros.h>

#include "core/interfaceDefs.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "patternEditor/patternEditor.h"

namespace
{
// Display text and colour buffers live in external RAM: DTC has < 1 KB of headroom.
__NOINIT(EXTERNAL_RAM)
cKitMode::UiText ui;

const char* const kNoteNames[12] = { "C-", "C#", "D-", "D#", "E-", "F-",
                                     "F#", "G-", "G#", "A-", "A#", "B-" };

const char* typeName(uint8_t type)
{
    switch (type)
    {
        case kits::kTypeSample: return "Sample";
        case kits::kTypeMidi: return "MIDI";
        case kits::kTypeSynth: return "Synth";
        default: return "--"; // unused kit: no type
    }
}

void noteText(char* out, size_t size, uint8_t note)
{
    snprintf(out, size, "%s%d", kNoteNames[note % 12], note / 12);
}

void fxText(char* out, size_t size, const kits::Member& m, uint8_t f)
{
    const uint8_t flag = f == 0 ? kits::kHasFx1 : kits::kHasFx2;
    if (!(m.flags & flag))
    {
        snprintf(out, size, "---");
        return;
    }
    const uint8_t nameIdx = interfaceGlobals.fxIdToName(m.fxType[f]);
    const char letter = (nameIdx > 0 && nameIdx < FX_COUNT) ? interfaceGlobals.fxNames[nameIdx][0] : '?';
    snprintf(out, size, "%c%02X", letter, m.fxValue[f]);
}

// Member summary used in the performance view and in the member overview.
void memberSummary(char* out, size_t size, uint8_t kit, uint8_t member)
{
    kits::Trigger t;
    const kits::ResolveResult r = kits::resolve(kit, member, mtProject.values.lastUsedInstrument, t);
    if (r == kits::kResolveEmptyMember)
    {
        snprintf(out, size, "Empty");
    }
    else if (r == kits::kResolveNoNote)
    {
        snprintf(out, size, "FX");
    }
    else
    {
        char note[6];
        noteText(note, sizeof(note), t.note);
        if (r == kits::kResolveSynthUnassigned)
        {
            snprintf(out, size, "%s synth?", note);
        }
        else if (t.instrumentFromTracker)
        {
            snprintf(out, size, "%s cur", note);
        }
        else
        {
            snprintf(out, size, "%s i%d", note, t.instrument + 1);
        }
    }
}

// Cell colours {text, background, border, text2} derived from the Song Mode palette (songPlayerColors):
// bright = has a Note, light gray = FX only, dark gray = empty.
void cellColors(uint32_t* c, kits::MemberState state)
{
    const Theme& th = display.getTheme();
    switch (state)
    {
        case kits::kMemberNote:
            c[0] = th.backgroundColor;
            c[1] = th.songPlayerColors[1];
            c[3] = th.backgroundColor;
            break;
        case kits::kMemberFxOnly:
            c[0] = th.backgroundColor;
            c[1] = th.songPlayerColors[2];
            c[3] = th.backgroundColor;
            break;
        default:
            c[0] = th.songPlayerColors[4];
            c[1] = th.songPlayerColors[8];
            c[3] = th.songPlayerColors[4];
            break;
    }
    c[2] = c[1];
}

constexpr uint32_t kCellStyle =
  controlStyleBackground | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
} // namespace

void cKitMode::initDisplayControls()
{
    // ---- Kit Performance view ----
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

    // ---- Kit Editor shell: member overview (2 x 8), kit overview (8), selected-member detail (5) ----
    strControlProperties cell;
    for (uint8_t i = 0; i < 16; ++i)
    {
        cell.value = 0;
        cell.data = nullptr;
        cell.text = const_cast<char*>("");
        cell.colors = display.getTheme().blankSpaceCoverLabelColors;
        cell.style = kCellStyle;
        cell.x = (800 / 8) * (i % 8) + 3;
        cell.w = 800 / 8 - 6;
        cell.y = 34 + (i / 8) * 70;
        cell.h = 64;
        memberCell[i] = display.createControl<cLabel>(&cell);
    }
    for (uint8_t i = 0; i < 8; ++i)
    {
        cell.colors = display.getTheme().blankSpaceCoverLabelColors;
        cell.x = (800 / 8) * i + 3;
        cell.w = 800 / 8 - 6;
        cell.y = 184;
        cell.h = 56;
        kitCell[i] = display.createControl<cLabel>(&cell);
    }
    const uint32_t detailStyle =
      controlStyleBackground | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
    for (uint8_t i = 0; i < 5; ++i)
    {
        cell.colors = display.getTheme().blankSpaceCoverLabelColors;
        cell.style = detailStyle;
        cell.x = 3 + i * 158;
        cell.w = 152;
        cell.y = 256;
        cell.h = 150;
        detailCell[i] = display.createControl<cLabel>(&cell);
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

void cKitMode::showEditorControls(bool show)
{
    for (uint8_t i = 0; i < 16; ++i)
    {
        show ? display.setControlShow(memberCell[i]) : display.setControlHide(memberCell[i]);
    }
    for (uint8_t i = 0; i < 8; ++i)
    {
        show ? display.setControlShow(kitCell[i]) : display.setControlHide(kitCell[i]);
        show ? display.setControlHide(body[i]) : display.setControlShow(body[i]);
    }
    for (uint8_t i = 0; i < 5; ++i)
    {
        show ? display.setControlShow(detailCell[i]) : display.setControlHide(detailCell[i]);
    }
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
        display.setControlShow(label[column]);
    }
    for (uint8_t i = 0; i < 16; ++i)
    {
        display.setControlStyle2(memberCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    }
    for (uint8_t i = 0; i < 8; ++i)
    {
        display.setControlStyle2(kitCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    }
    for (uint8_t i = 0; i < 5; ++i)
    {
        display.setControlStyle2(detailCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
    }
    showEditorControls(screen == screenEdit);
    refresh(true);
}

void cKitMode::refresh(bool force)
{
    (void)force;
    dirty = false;
    const Layer layer = currentLayer();
    shownLayer = layer;

    const char* statusText = nullptr;
    switch (status)
    {
        case statusEmptyMember: statusText = "Empty member"; break;
        case statusNoNote: statusText = "No note"; break;
        case statusNoSynth: statusText = "No synth"; break;
        case statusIncompatibleTrack: statusText = "Incompatible track"; break;
        case statusNoSelection: statusText = "No step"; break;
        case statusRecording: statusText = "Rec active"; break;
        case statusReserved: statusText = "Not available yet"; break;
        default: break;
    }

    if (screen == screenEdit)
    {
        snprintf(ui.titleText, sizeof(ui.titleText), "Kit Editor  Kit %d  Pad %d", nav.kit + 1, nav.pad + 1);
        snprintf(ui.rightText, sizeof(ui.rightText), "%s",
                 statusText != nullptr ? statusText : (nav.focus == kits::kFocusKit ? "Kit Select" : "Pad Select"));
        titleBar->setTitle(ui.titleText);
        titleBar->setRightLabel(ui.rightText);
        refreshEditor();
    }
    else
    {
        const char* mode = sequencer.isRec() ? "REC" : (isEditMode() ? "STEP" : "AUDITION");
        if (layer == layerKitSelect)
        {
            snprintf(ui.titleText, sizeof(ui.titleText), "Select Kit");
        }
        else
        {
            snprintf(ui.titleText, sizeof(ui.titleText), "Kit %d  %s  %s", nav.kit + 1,
                     typeName(kits::kitConst(nav.kit).type), layer == layerBank2 ? "9-16" : "1-8");
        }
        snprintf(ui.rightText, sizeof(ui.rightText), "%s", statusText != nullptr ? statusText : mode);
        titleBar->setTitle(ui.titleText);
        titleBar->setRightLabel(ui.rightText);
        refreshPerformance(layer);
    }
    display.synchronizeRefresh();
}

void cKitMode::refreshPerformance(Layer layer)
{
    for (uint8_t column = 0; column < 8; ++column)
    {
        bool highlight = false;

        char bodyTitleText[8] = "";
        char bodyDetailText[14] = "";
        char labelTitleText[8] = "";
        char labelDetailText[8] = "";

        if (layer == layerKitSelect)
        {
            snprintf(bodyTitleText, sizeof(bodyTitleText), "Kit %d", column + 1);
            snprintf(bodyDetailText, sizeof(bodyDetailText), "%s", typeName(kits::kitConst(column).type));
            snprintf(labelTitleText, sizeof(labelTitleText), "Kit %d", column + 1);
            highlight = column == nav.kit;
            if (highlight)
            {
                snprintf(labelDetailText, sizeof(labelDetailText), "Active");
            }
        }
        else
        {
            const uint8_t member = memberFor(layer == layerChord ? layerBank1 : layer, column);
            snprintf(bodyTitleText, sizeof(bodyTitleText), "%d", member + 1);
            memberSummary(bodyDetailText, sizeof(bodyDetailText), nav.kit, member);
            snprintf(labelTitleText, sizeof(labelTitleText), "M%d", member + 1);
            highlight = held.isActive(column);
        }

        // Texts are copied into the external-RAM buffers because the display keeps the pointers.
        snprintf(ui.cellTitle[column], sizeof(ui.cellTitle[column]), "%s", bodyTitleText);
        snprintf(ui.cellDetail[column], sizeof(ui.cellDetail[column]), "%s", bodyDetailText);
        display.setControlText(body[column], ui.cellTitle[column]);
        display.setControlText2(body[column], ui.cellDetail[column]);
        display.setControlColors(body[column],
                                 highlight ? display.getTheme().activeLabelsColors
                                           : display.getTheme().blankSpaceCoverLabelColors);
        display.refreshControl(body[column]);

        snprintf(ui.cellTitle[16 + column], sizeof(ui.cellTitle[16 + column]), "%s", labelTitleText);
        snprintf(ui.cellDetail[16 + column], sizeof(ui.cellDetail[16 + column]), "%s", labelDetailText);
        display.setControlText(label[column], ui.cellTitle[16 + column]);
        display.setControlText2(label[column], ui.cellDetail[16 + column]);
        display.refreshControl(label[column]);
    }
}

void cKitMode::refreshEditor()
{
    const Theme& th = display.getTheme();
    const uint32_t focusedBorder = th.patternTrackerColors[10]; // red: focused selection
    const uint32_t unfocusedBorder = th.greenFrameColors[0];    // green: selected but not focused

    // ---- member overview: 16 cells, state from the stored data ----
    for (uint8_t i = 0; i < 16; ++i)
    {
        const kits::MemberState state = kits::memberState(nav.kit, i);
        uint32_t* c = ui.cellColors[i];
        cellColors(c, state);
        uint32_t style = kCellStyle;
        if (i == nav.pad)
        {
            c[2] = nav.focus == kits::kFocusPad ? focusedBorder : unfocusedBorder;
            style |= controlStyleBorder;
        }
        snprintf(ui.cellTitle[i], sizeof(ui.cellTitle[i]), "%d", i + 1);
        if (state == kits::kMemberNote)
        {
            noteText(ui.cellDetail[i], sizeof(ui.cellDetail[i]), kits::kitConst(nav.kit).members[i].note);
        }
        else
        {
            snprintf(ui.cellDetail[i], sizeof(ui.cellDetail[i]), "%s", state == kits::kMemberFxOnly ? "FX" : "");
        }
        display.setControlStyle(memberCell[i], style);
        display.setControlColors(memberCell[i], c);
        display.setControlText(memberCell[i], ui.cellTitle[i]);
        display.setControlText2(memberCell[i], ui.cellDetail[i]);
        display.refreshControl(memberCell[i]);
    }

    // ---- kit overview: 8 cells; bright = kit in use, dark = unused ----
    for (uint8_t k = 0; k < 8; ++k)
    {
        uint32_t* c = ui.cellColors[16 + k];
        cellColors(c, kits::isUnused(kits::kitConst(k)) ? kits::kMemberEmpty : kits::kMemberNote);
        uint32_t style = kCellStyle;
        if (k == nav.kit)
        {
            c[2] = nav.focus == kits::kFocusKit ? focusedBorder : unfocusedBorder;
            style |= controlStyleBorder;
        }
        snprintf(ui.cellTitle[16 + k], sizeof(ui.cellTitle[16 + k]), "Kit %d", k + 1);
        snprintf(ui.cellDetail[16 + k], sizeof(ui.cellDetail[16 + k]), "%s",
                 typeName(kits::kitConst(k).type));
        display.setControlStyle(kitCell[k], style);
        display.setControlColors(kitCell[k], c);
        display.setControlText(kitCell[k], ui.cellTitle[16 + k]);
        display.setControlText2(kitCell[k], ui.cellDetail[16 + k]);
        display.refreshControl(kitCell[k]);
    }

    // ---- selected-member detail: Note, Velocity, Instrument, FX1, FX2 (Pattern field colours) ----
    const kits::Kit& kit = kits::kitConst(nav.kit);
    const kits::Member& m = kit.members[nav.pad];
    static const char* const names[5] = { "Note", "Velocity", "Instrument", "FX1", "FX2" };
    for (uint8_t f = 0; f < 5; ++f)
    {
        snprintf(ui.detailName[f], sizeof(ui.detailName[f]), "%s", names[f]);
        char* v = ui.detailValue[f];
        const size_t n = sizeof(ui.detailValue[f]);
        switch (f)
        {
            case 0:
                if (m.flags & kits::kHasNote) noteText(v, n, m.note); else snprintf(v, n, "---");
                break;
            case 1:
                if (m.flags & kits::kHasVelocity) snprintf(v, n, "%d", m.velocity); else snprintf(v, n, "---");
                break;
            case 2:
                if (kit.type == kits::kTypeSynth)
                {
                    if (kit.flags & kits::kKitHasSynth) snprintf(v, n, "Synth %d", kit.synthInstrument + 1);
                    else snprintf(v, n, "---");
                }
                else if (m.flags & kits::kHasInstrument) snprintf(v, n, "%d", m.instrument + 1);
                else snprintf(v, n, "---");
                break;
            case 3: fxText(v, n, m, 0); break;
            default: fxText(v, n, m, 1); break;
        }
        uint32_t* c = ui.cellColors[24 + f];
        const uint32_t fieldColor = f == 0   ? th.patternTrackerColors[2]
                                    : f == 2 ? th.patternTrackerColors[3]
                                    : f == 3 ? th.patternTrackerColors[4]
                                    : f == 4 ? th.patternTrackerColors[5]
                                             : th.activeLabelsColors[0];
        c[0] = fieldColor;
        c[1] = th.patternTrackerColors[1];
        c[2] = c[1];
        c[3] = fieldColor;
        display.setControlColors(detailCell[f], c);
        display.setControlText(detailCell[f], ui.detailName[f]);
        display.setControlText2(detailCell[f], ui.detailValue[f]);
        display.refreshControl(detailCell[f]);
    }

    // ---- eight function buttons, exact physical order (IK-D41) ----
    for (uint8_t column = 0; column < 8; ++column)
    {
        display.setControlText(label[column], kits::kEditorLabels[column]);
        display.setControlText2(label[column], "");
        display.refreshControl(label[column]);
    }
}

#endif // MOD_INSTRUMENT_KITS
