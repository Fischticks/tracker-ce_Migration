#ifndef INTERFACE_SHIFTPATTERN_H_
#define INTERFACE_SHIFTPATTERN_H_

#ifdef MOD_PATTERN_SETTINGS

#include "core/modulesBase.h"

class cShiftPattern : public ModuleBase
{
  public:
    void update() override;
    void start(uint32_t options) override;
    void stop() override;
    void initDisplayControls() override;
    void destroyDisplayControls() override {}

    enum Category : uint8_t
    {
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
        categoryQuantize = 0,
        categoryPatternSettings,
#else
        categoryPatternSettings = 0,
#endif
        categoryCount
    };

    static constexpr uint8_t kColCategory = 0;
    static constexpr uint8_t kColLength = 1;
    static constexpr uint8_t kColDivider = 2;
    static constexpr uint8_t kColMasterLength = 3;
    static constexpr uint8_t kColPatternChange = 4;
    static constexpr uint8_t kColBpm = 7;
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    static constexpr uint8_t kQNoteOff = 1;
    static constexpr uint8_t kQQuantize = 2;
    static constexpr uint8_t kQStepQuantize = 3;
    static constexpr uint8_t kQDivision = 4;
    static constexpr uint8_t kQStrength = 5;
    static constexpr uint8_t kQQuarter = 6;
    static constexpr uint8_t kQBypass = 7;
#endif

    void showDefaultScreen();
    void showCategory();
    void activateFrame();
    void refreshValues(bool force);
    void changeCategory(int16_t value, bool rollOver);
    void selectColumn(uint8_t column);
    void moveSelection(int8_t direction);
    bool isColumnSelectable(uint8_t column) const;
    void changeSelectedValue(int16_t value);
    void resetSelectedValue(uint8_t column);
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    void initQuantizeControls();
    void hideQuantizeControls();
    void showQuantizeScreen();
    void refreshQuantizeValues();
    void changeQuantizeValue(int16_t value);
    void cycleQuantizeValue();
    bool isQuantizeColumnEditable(uint8_t column) const;
#endif

    static uint8_t getPatternLength();
    static uint8_t getPatternDivider();
    static uint8_t getMasterLength();
    static uint8_t getPatternChange();
    void setPatternLength(uint8_t length);
    void setPatternDivider(uint8_t divider);
    void setMasterLength(uint8_t multiplier);
    void setPatternChange(uint8_t mode);
#ifdef MOD_PATTERN_BPM
    static uint16_t getBpm();
    void setBpm(uint16_t bpm);
#endif

    uint8_t selectedPlace = kColCategory;
    uint8_t category = categoryPatternSettings;

    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    hControl frameControl = -1;
    hControl categoryListControl = -1;
    hControl barControl[5] = { -1, -1, -1, -1, -1 };
    hControl blankSpaceCover = -1;

    strFrameData frameData;
    strList categoryList;

    char lengthText[8] = {};
    char dividerText[8] = {};
    char masterLengthText[8] = {};
    char patternChangeText[12] = {};
    char bpmText[8] = {};

    uint8_t shownLength = 0;
    uint8_t shownDivider = 0;
    uint8_t shownMasterLength = 0;
    uint8_t shownPatternChange = 0xFF;
    uint16_t shownBpm = 0xFFFF;
    bool shownValid = false;
#ifdef MOD_SHIFT_PATTERN_QUANTIZE
    hControl qToggle[4] = { -1, -1, -1, -1 };
    hControl qDivision = -1;
    hControl qBar[2] = { -1, -1 };
    strList qToggleList[4];
    strList qDivisionList;
    char qStrengthText[8] = {};
    char qQuarterText[8] = {};
#endif
};

extern cShiftPattern shiftPattern;

#endif // MOD_PATTERN_SETTINGS
#endif // INTERFACE_SHIFTPATTERN_H_
