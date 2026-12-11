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
        categoryPatternSettings = 0,
        categoryCount
    };

    static constexpr uint8_t kColCategory = 0;
    static constexpr uint8_t kColLength = 1;
    static constexpr uint8_t kColDivider = 2;
    static constexpr uint8_t kColBpm = 7;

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

    static uint8_t getPatternLength();
    static uint8_t getPatternDivider();
    void setPatternLength(uint8_t length);
    void setPatternDivider(uint8_t divider);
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
    hControl barControl[3] = { -1, -1, -1 };
    hControl blankSpaceCover = -1;

    strFrameData frameData;
    strList categoryList;

    char lengthText[8] = {};
    char dividerText[8] = {};
    char bpmText[8] = {};

    uint8_t shownLength = 0;
    uint8_t shownDivider = 0;
    uint16_t shownBpm = 0xFFFF;
    bool shownValid = false;
};

extern cShiftPattern shiftPattern;

#endif // MOD_PATTERN_SETTINGS
#endif // INTERFACE_SHIFTPATTERN_H_
