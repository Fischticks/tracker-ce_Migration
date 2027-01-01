#ifndef INTERFACE_SHIFTPATTERN_H_
#define INTERFACE_SHIFTPATTERN_H_
#ifdef MODULAR_INSTRUMENT

// Shift + Pattern screen (custom). Category based, laid out like the Sample Recorder config screen:
// column 0 selects the category, the other seven columns operate the selected category.
// Modular Instrument only (ported from Fischticks/tracker_ce_CleanEdits, MOD_PATTERN_SETTINGS and MOD_SHIFT_PATTERN_QUANTIZE).

#include "core/modulesBase.h"
#include "../../modular/seq/PatternSettings.h"

class cShiftPattern : public ModuleBase
{
  public:
    virtual void update();
    virtual void start(uint32_t options);
    virtual void stop();

    virtual void initDisplayControls();
    virtual void destroyDisplayControls() {}

    cShiftPattern() {}
    ~cShiftPattern() {}

    // Categories, in selector order.
    enum Category : uint8_t
    {
        categoryQuantize = 0,
        categoryPatternSettings,
        categoryTracks,
        categoryCount
    };

    // Columns of the Pattern Settings category (column 0 is the category selector).
    static constexpr uint8_t kColCategory = 0;
    static constexpr uint8_t kColLength = 1;
    static constexpr uint8_t kColDivider = 2;
    static constexpr uint8_t kColMasterLength = 3;
    static constexpr uint8_t kColMasterScale = 4;
    static constexpr uint8_t kColBpm = 7;

    // Columns of the Tracks category: the track being edited and its own length, scale and direction.
    static constexpr uint8_t kTColTrack = 1;
    static constexpr uint8_t kTColLength = 2;
    static constexpr uint8_t kTColScale = 3;
    static constexpr uint8_t kTColDirection = 4;

    // Reads the underlying settings and redraws the values that changed (all of them when force is set).
    void refreshValues(bool force);
    void showCategory();
    void showDefaultScreen();
    void activateFrame();

    void changeCategory(int16_t value, bool rollOver);
    void changeSelectedValue(int16_t value);
    void resetSelectedValue(uint8_t column);
    void moveSelection(int8_t direction);
    void selectColumn(uint8_t column);
    bool isColumnSelectable(uint8_t column) const;

    // underlying settings (no copies are kept; these read and write the shared state)
    static uint8_t getPatternLength();             // user value 1..128 (all tracks)
    static uint8_t getPatternDivider();            // user value 1..16
    static uint8_t getTrackLength(uint8_t track);  // user value 1..128
    void setPatternLength(uint8_t length);
    void setPatternDivider(uint8_t divider);
    void setTrackLength(uint8_t track, uint8_t length);
    // master length, master scale, Pattern BPM and the scale and direction of each track: the pattern's settings
    // (core/modular/seq/PatternSettings.h), stored in the pattern header.
    static void readSettings(modular::seq::PatternSettings& out);
    void writeSettings(const modular::seq::PatternSettings& settings);

    // Columns of the Quantize category (implemented in gShiftPatternQuantize.cpp).
    static constexpr uint8_t kQNoteOff = 1;
    static constexpr uint8_t kQQuantize = 2;
    static constexpr uint8_t kQStepQuantize = 3;
    static constexpr uint8_t kQDivision = 4;
    static constexpr uint8_t kQStrength = 5;
    static constexpr uint8_t kQQuarter = 6;
    static constexpr uint8_t kQBypass = 7;

    void initQuantizeControls();
    void showQuantizeScreen();   // shows and fills the Quantize controls (bottom labels included)
    void hideQuantizeControls();
    void refreshQuantizeValues();
    void changeQuantizeValue(int16_t value);
    void cycleQuantizeValue();
    bool isQuantizeColumnEditable(uint8_t column) const; // false for the controls dimmed by Bypass

    hControl qToggle[4]; // Note Off, Quantize, Step Quantize, Bypass
    hControl qDivision = -1;
    hControl qBar[2]; // Strength, Quarter Note Length
    strList qToggleList[4];
    strList qDivisionList;
    char qStrengthText[8];
    char qQuarterText[8];

    uint8_t selectedPlace = kColCategory;
    uint8_t category = 0; // kept between visits to the screen; the first category in the selector
    uint8_t selectedTrack = 0; // Tracks category: 0..7

    hControl label[8];
    hControl bgLabel = -1;
    hControl frameControl = -1;
    hControl categoryListControl = -1;
    hControl barControl[5];
    hControl blankSpaceCover = -1;
    hControl blankSpaceCover2 = -1; // column 7, Tracks category

    strFrameData frameData;
    strList categoryList;

    char lengthText[8];
    char dividerText[8];
    char masterLengthText[8];
    char masterScaleText[8];
    char bpmText[8];
    char trackText[8];
    char trackLengthText[8];
    char trackScaleText[8];
    char trackDirectionText[12];

    // values last drawn, used by update() to follow changes made elsewhere (e.g. a pattern change while playing)
    uint8_t shownLength = 0;
    uint8_t shownDivider = 0;
    uint16_t shownMasterLength = 0xFFFF;
    uint8_t shownMasterScale = 0xFF;
    uint16_t shownBpm = 0xFFFF;
    uint8_t shownTrack = 0xFF, shownTrackLength = 0, shownTrackScale = 0xFF, shownTrackDirection = 0xFF;
    bool shownValid = false;
};

extern cShiftPattern shiftPattern;


#endif // MODULAR_INSTRUMENT
#endif /* INTERFACE_SHIFTPATTERN_H_ */
