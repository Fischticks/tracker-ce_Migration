// Host test for core/source/quantizeSettings.h: defaults, Bypass, and runtime reset.
#include "quantizeSettings.h"
#include <cstdio>

static int checks = 0;
static int failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

int main()
{
    using namespace quantizeSettings;

    resetToDefaults();
    CHECK(values.noteOff);
    CHECK(!values.quantize);
    CHECK(!values.stepQuantize);
    CHECK(values.division == quantizeGrid::kDefaultDivision);
    CHECK(values.strength == 100);
    CHECK(values.quarter == 4);
    CHECK(!values.bypass);

    values.noteOff = false;
    values.quantize = true;
    values.stepQuantize = true;
    values.division = quantizeGrid::div1_4D;
    values.strength = 37;
    values.quarter = 12;
    values.bypass = false;
    CHECK(effectiveStepQuantize());
    CHECK(effectiveDivision() == quantizeGrid::div1_4D);
    CHECK(effectiveStrength() == 37);
    CHECK(effectiveQuarter() == 12);
    CHECK(effectiveInterval() == quantizeGrid::intervalTicks(quantizeGrid::div1_4D, 12));

    values.bypass = true;
    CHECK(!effectiveStepQuantize());
    CHECK(effectiveDivision() == quantizeGrid::kDefaultDivision);
    CHECK(effectiveStrength() == quantizeGrid::kDefaultStrength);
    CHECK(effectiveQuarter() == quantizeGrid::kDefaultQuarter);
    CHECK(effectiveInterval() == quantizeGrid::intervalTicks(quantizeGrid::kDefaultDivision,
                                                              quantizeGrid::kDefaultQuarter));
    CHECK(!values.noteOff); // Note Off is not overridden by Bypass.
    CHECK(values.quantize); // Live Record Quantize remains independently editable.
    CHECK(values.stepQuantize); // Stored Step Quantize value remains unchanged.

    resetToDefaults();
    CHECK(values.noteOff);
    CHECK(!values.quantize);
    CHECK(!values.stepQuantize);
    CHECK(values.division == quantizeGrid::kDefaultDivision);
    CHECK(values.strength == quantizeGrid::kDefaultStrength);
    CHECK(values.quarter == quantizeGrid::kDefaultQuarter);
    CHECK(!values.bypass);

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
