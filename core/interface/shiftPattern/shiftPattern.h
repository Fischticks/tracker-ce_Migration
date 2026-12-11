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

    void showDefaultScreen();
    void activateFrame();
    void changeCategory(int16_t value, bool rollOver);
    void selectColumn(uint8_t column);
    void moveSelection(int8_t direction);
    bool isColumnSelectable(uint8_t column) const;

    uint8_t selectedPlace = kColCategory;
    uint8_t category = categoryPatternSettings;

    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl frameControl = -1;
    hControl categoryListControl = -1;
    hControl placeholderControl = -1;
    hControl bgLabel = -1;

    strFrameData frameData;
    strList categoryList;
};

extern cShiftPattern shiftPattern;

#endif // MOD_PATTERN_SETTINGS
#endif // INTERFACE_SHIFTPATTERN_H_
