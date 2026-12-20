#ifdef MOD_INSTRUMENT_KITS

#include "kitMode/kitMode.h"

#include <stdio.h>
#include <string.h>

#include <cr_section_macros.h>

#include "core/interfaceDefs.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "mtPadBoard.h"
#include "padToBeatNoteConverter.h"
#include "mtPadsBacklight.h"
#include "mtConfig.h"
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
    if (nameIdx <= 1 || nameIdx >= FX_COUNT)
    {
        snprintf(out, size, "OFF");
        return;
    }
    const char letter = interfaceGlobals.fxNames[nameIdx][0];
    char value[10];
    sequencer.makeFxValLabelWithAlgin(value, sizeof(value), m.fxType[f], m.fxValue[f],
                                      Sequencer::fxValLabelAlign_center);
    snprintf(out, size, "%c%s", letter, value);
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
            c[1] = th.patternTrackerColors[1]; // Match the disabled parameter-field background
            c[3] = th.songPlayerColors[4];
            break;
    }
    c[2] = c[1];
}

constexpr uint32_t kCellStyle =
  controlStyleBackground | controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
} // namespace

char* cKitMode::getPatternLabelBuffer(uint8_t column)
{
    return column < kits::kBankSize ? ui.patternLabelText[column] : nullptr;
}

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

    // ---- Kit Editor shell: member overview (2 x 8), kit overview (8), selected-member detail (5) ----
    strControlProperties cell;
    for (uint8_t i = 0; i < 16; ++i)
    {
        cell.value = 1; // draw both the primary label and secondary text line
        cell.data = nullptr;
        cell.text = const_cast<char*>("");
        cell.colors = display.getTheme().blankSpaceCoverLabelColors;
        cell.style = kCellStyle;
        cell.w = 800 / 8 - 6;
        cell.x = (800 / 8) * (i % 8) + (800 / 16);
        cell.y = 34 + (i / 8) * 70;
        cell.h = 64;
        memberCell[i] = display.createControl<cLabel>(&cell);
    }
    for (uint8_t i = 0; i < 8; ++i)
    {
        cell.colors = display.getTheme().blankSpaceCoverLabelColors;
        cell.w = 800 / 8 - 6;
        cell.x = (800 / 8) * i + (800 / 16);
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
        cell.w = 152;
        cell.x = 5 + i * 158 + (cell.w / 2); // Shift the unchanged field layout 2px right to center it
        cell.y = 350; // compact parameter row, bottom-aligned above the function labels
        cell.h = 56;
        detailCell[i] = display.createControl<cLabel>(&cell);
    }

    // One contextual description line, left-aligned above the five fixed parameter fields.
    strControlProperties descriptionProperties;
    descriptionProperties.value = 1;
    descriptionProperties.colors = display.getTheme().activeLabelsColors;
    descriptionProperties.text = const_cast<char*>("");
    // Align the larger description with the left edge of the unchanged parameter row.
    descriptionProperties.style = controlStyleRightX | controlStyleCenterY | controlStyleFont4;
    descriptionProperties.x = 790;
    descriptionProperties.y = 324;
    descriptionProperties.w = 780;
    descriptionProperties.h = 28;
    descriptionLabel = display.createControl<cLabel>(&descriptionProperties);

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
    }
    for (uint8_t i = 0; i < 5; ++i)
    {
        show ? display.setControlShow(detailCell[i]) : display.setControlHide(detailCell[i]);
    }
    show ? display.setControlShow(descriptionLabel) : display.setControlHide(descriptionLabel);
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
        display.setControlValue(label[column], 1);
        display.setControlShow(label[column]);
    }
    for (uint8_t i = 0; i < 16; ++i)
    {
        display.setControlStyle2(memberCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont4);
    }
    for (uint8_t i = 0; i < 8; ++i)
    {
        display.setControlStyle2(kitCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    }
    display.setControlValue(descriptionLabel, 1);
    display.setControlShow(descriptionLabel);
    for (uint8_t i = 0; i < 5; ++i)
    {
        display.setControlValue(detailCell[i], 1);
        display.setControlStyle2(detailCell[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    }
    showEditorControls(true);
    refresh(true);
}

void cKitMode::refresh(bool force)
{
    (void)force;
    dirty = false;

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
        case statusClipboardMismatch: statusText = "Clipboard mismatch"; break;
        default: break;
    }

    snprintf(ui.titleText, sizeof(ui.titleText), "Kit Editor  Kit %d  Pad %d", nav.kit + 1, nav.pad + 1);
    static const char* const fieldNames[cKitMode::fieldCount] =
      { "Note Edit", "Velocity Edit", "Instrument Edit", "FX1 Edit", "FX2 Edit" };
    const char* contextText = fieldHasFocus ? fieldNames[selectedField]
                              : (nav.focus == kits::kFocusKit ? "Kit Select" : "Pad Select");
    snprintf(ui.rightText, sizeof(ui.rightText), "%s", statusText != nullptr ? statusText : contextText);
    titleBar->setTitle(ui.titleText);
    titleBar->setRightLabel(ui.rightText);
    refreshEditor();
    display.synchronizeRefresh();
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
        uint32_t style = kCellStyle | controlStyleShow;
        if (i == nav.pad)
        {
            c[2] = nav.focus == kits::kFocusPad && !fieldHasFocus ? focusedBorder
                                                                  : unfocusedBorder;
            style |= controlStyleBorder | controlStyleThickBorder;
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
        uint32_t style = kCellStyle | controlStyleShow;
        if (k == nav.kit)
        {
            c[2] = nav.focus == kits::kFocusKit ? focusedBorder : unfocusedBorder;
            style |= controlStyleBorder | controlStyleThickBorder;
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

    const kits::Kit& kit = kits::kitConst(nav.kit);
    const kits::Member& m = kit.members[nav.pad];

    // ---- contextual description above the parameter row ----
    ui.descriptionText[0] = 0;
    if (fieldEditActive && selectedField == fieldInstrument)
    {
        patternEditor.fillInstrumentNames();
        uint8_t instrument = mtProject.values.lastUsedInstrument;
        bool hasInstrument = true;
        if (kit.type == kits::kTypeSynth)
        {
            hasInstrument = (kit.flags & kits::kKitHasSynth) != 0;
            if (hasInstrument)
            {
                instrument = kit.synthInstrument;
            }
        }
        else if (m.flags & kits::kHasInstrument)
        {
            instrument = m.instrument;
        }
        if (hasInstrument && instrument < kTotalInstrumentsCount)
        {
            snprintf(ui.descriptionText, sizeof(ui.descriptionText), "%s",
                     interfaceGlobals.intrumentsNames[instrument]);
        }
    }
    else if (fieldEditActive && (selectedField == fieldFx1 || selectedField == fieldFx2))
    {
        const uint8_t slot = selectedField == fieldFx1 ? 0 : 1;
        const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
        const uint8_t fxType = (m.flags & flag) ? m.fxType[slot] : kitMode.inheritedFxType();
        const uint8_t nameIndex = interfaceGlobals.fxIdToName(fxType);
        if (nameIndex < FX_COUNT)
        {
            snprintf(ui.descriptionText, sizeof(ui.descriptionText), "%s",
                     interfaceGlobals.fxNames[nameIndex]);
        }
    }
    display.setControlStyle(descriptionLabel,
                            controlStyleRightX | controlStyleCenterY | controlStyleFont4 |
                              controlStyleShow);
    display.setControlColors(descriptionLabel, th.activeLabelsColors);
    display.setControlText(descriptionLabel, ui.descriptionText);
    display.setControlShow(descriptionLabel);
    display.refreshControl(descriptionLabel);

    // ---- selected-member detail: Note, Velocity, Instrument, FX1, FX2 (Pattern field colours) ----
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
                    if (kit.flags & kits::kKitHasSynth)
                    {
                        snprintf(v, n, "Synth %d",
                                 kit.synthInstrument - SYNTH_INSTRUMENTS_START_IDX + 1);
                    }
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
        uint32_t fieldStyle = controlStyleBackground | controlStyleCenterX | controlStyleCenterY |
                              controlStyleFont3 | controlStyleShow;
        if (fieldEditActive && f == selectedField)
        {
            c[2] = fieldHasFocus ? focusedBorder : unfocusedBorder;
            fieldStyle |= controlStyleBorder | controlStyleThickBorder;
        }
        display.setControlStyle(detailCell[f], fieldStyle);
        display.setControlColors(detailCell[f], c);
        display.setControlText(detailCell[f], ui.detailName[f]);
        display.setControlText2(detailCell[f], ui.detailValue[f]);
        display.refreshControl(detailCell[f]);
    }

    // Mirror Pattern Editor value-to-pad feedback while a parameter is armed.
    padsBacklight.clearGlobalPads(1, 1, 0);
    if (fieldEditActive)
    {
        int selectedPad = -1;
        if (selectedField == fieldNote && selectedMemberIsBeatSlice())
        {
            // Mirror Pattern Editor: one pad per slice, and the pad of the current note on the front layer.
            const uint8_t instrument = (m.flags & kits::kHasInstrument)
                                         ? m.instrument
                                         : mtProject.values.lastUsedInstrument;
            for (uint8_t p = 0; p < mtProject.instrument[instrument].sliceNumber && p < interfacePadsCount;
                 ++p)
            {
                padsBacklight.setBackLayer(1, mtConfig.values.padsLightBack, p);
            }
            if ((m.flags & kits::kHasNote) && m.note >= FIRST_BEAT_SLICE_NOTE &&
                m.note <= FIRST_BEAT_SLICE_NOTE + 47)
            {
                padsBacklight.setFrontLayer(1,
                                            mtConfig.values.padsLightFront,
                                            padToBeatNoteConverter.getPadForNote(m.note));
            }
        }
        else if (selectedField == fieldNote && (m.flags & kits::kHasNote))
        {
            for (uint8_t p = 0; p < interfacePadsCount; ++p)
            {
                if (mtPadBoard.getNoteFromPad(p, false) == m.note)
                    padsBacklight.setBackLayer(1, mtConfig.values.padsLightBack, p);
            }
        }
        else if (selectedField == fieldVelocity && (m.flags & kits::kHasVelocity))
        {
            const int velocity = m.velocity > 100 ? 100 : m.velocity;
            selectedPad = (velocity * 47 + 50) / 100;
        }
        else if (selectedField == fieldInstrument)
        {
            int instrument = -1;
            if (kit.type == kits::kTypeSynth && (kit.flags & kits::kKitHasSynth))
                instrument = kit.synthInstrument - SYNTH_INSTRUMENTS_START_IDX;
            else if (kit.type == kits::kTypeMidi && (m.flags & kits::kHasInstrument))
                instrument = m.instrument - MIDI_INSTRUMENTS_START_IDX;
            else if (kit.type == kits::kTypeSample || kit.type == kits::kTypeNone)
                instrument = (m.flags & kits::kHasInstrument) ? m.instrument
                                                              : mtProject.values.lastUsedInstrument;
            if (instrument >= 0 && instrument < kSampleInstrumentsCount)
                selectedPad = instrument;
        }
        else if (selectedField == fieldFx1 || selectedField == fieldFx2)
        {
            const uint8_t slot = selectedField == fieldFx1 ? 0 : 1;
            const uint8_t flag = slot == 0 ? kits::kHasFx1 : kits::kHasFx2;
            const bool hasFx = (m.flags & flag) != 0;
            const uint8_t fxType = hasFx ? m.fxType[slot] : kitMode.inheritedFxType();
            const int minValue = sequencer.getFxMin(fxType);
            const int maxValue = sequencer.getFxMax(fxType);
            const int fxValue = hasFx ? m.fxValue[slot] : sequencer.getFxDefault(fxType);
            const int lastPad = (maxValue - minValue) < 47 ? (maxValue - minValue) : 47;
            if (lastPad > 0 && maxValue > minValue)
                selectedPad = ((fxValue - minValue) * lastPad + (maxValue - minValue) / 2) /
                              (maxValue - minValue);
        }
        if (selectedPad >= 0 && selectedPad < interfacePadsCount)
            padsBacklight.setBackLayer(1, mtConfig.values.padsLightBack, selectedPad);
    }

    // ---- eight function buttons, exact physical order (IK-D41) ----
    for (uint8_t column = 0; column < 8; ++column)
    {
        // Step popups hide the shared display controls. Restore the complete Kit Editor
        // presentation here; refreshing text alone leaves these labels hidden (and can
        // expose the cleared black background) after the Shift+Note popup closes.
        display.setControlStyle(label[column],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 |
                                  controlStyleShow);
        display.setControlStyle2(label[column],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlValue(label[column], 1);
        display.setControlColors(label[column], display.getTheme().activeLabelsColors);
        const char* functionLabel = kits::kEditorLabels[column];
        if (functionSelectMode)
        {
            if (nav.focus == kits::kFocusKit)
            {
                snprintf(ui.patternLabelText[column], sizeof(ui.patternLabelText[column]), "K%d", column + 1);
            }
            else
            {
                const uint8_t pad = static_cast<uint8_t>(column +
                  (editorShiftHeld ? kits::kBankSize : 0));
                snprintf(ui.patternLabelText[column], sizeof(ui.patternLabelText[column]), "P%02d", pad + 1);
            }
            functionLabel = ui.patternLabelText[column];
        }
        display.setControlText(label[column], const_cast<char*>(functionLabel));
        display.setControlText2(label[column], "");
        display.setControlShow(label[column]);
        display.refreshControl(label[column]);
    }
}

#endif // MOD_INSTRUMENT_KITS
