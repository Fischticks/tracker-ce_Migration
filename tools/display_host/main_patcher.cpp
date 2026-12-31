// Host render of the patcher screens through the firmware's real display stack.
// Usage: patcher <output-directory>
// Drives PatcherController with key events, draws with FirmwareCanvas (display-list calls into the
// real cDisplay), rasterises the display lists and writes PNGs. Also checks frame budgets.
#include "FT812.h"
#include "HostDisplayDriver.h"
#include "HostTimer.h"
#include "InputEvent.h"
#include "PatcherController.h"
#include "PatcherView.h"
#include "FirmwareCanvas.h"
#include "Rasterizer.h"
#include "DisplayList.h"
#include "display.h"
#include <cstdio>
#include <string>

using namespace modular;
using namespace modular::model;
using namespace modular::ui;
using input::Event;
using input::Source;

static HostDisplayDriver driver;
static HostTimer timer;
static Rasterizer* raster;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static PatchModel patch;
static PatcherController controller(patch);
static FirmwareCanvas canvas;

static void press(uint8_t button)
{
    controller.handle(Event{ Source::kButtonPush, button, 0 });
    controller.handle(Event{ Source::kButtonRelease, button, 0 });
}
static void pressShift(uint8_t button)
{
    controller.handle(Event{ Source::kButtonPush, input::key::kShift, 0 });
    press(button);
    controller.handle(Event{ Source::kButtonRelease, input::key::kShift, 0 });
}
static void knob(int delta) { controller.handle(Event{ Source::kPot, 0, (int16_t)delta }); }

static uint32_t lastWords = 0;
static void render(const char* dir, const char* name)
{
    uint32_t overflowsBefore = displayList::overflows;
    drawPatcher(controller, canvas);
    display.composedFrame(lastWords);
    CHECK(displayList::overflows == overflowsBefore);
    std::string path = std::string(dir) + "/" + name + ".png";
    raster->writePng(path.c_str());
    std::printf("%-28s words %4u\n", name, lastWords);
}

int main(int argc, char** argv)
{
    const char* dir = argc > 1 ? argv[1] : ".";
    raster = new Rasterizer(driver.memoryG());
    driver.onSwap = [&](const uint32_t* l) { raster->execute(l, HostDisplayDriver::kListWords); };
    display.begin(&driver, &timer, nullptr);
    display.turnOn();

    // 1. Empty page
    render(dir, "01_empty_page");

    // 2. Build a small patch with the keys: source (1 block) at (1,1), gain (2) at (4,1),
    //    sink (1) at (8,1), wide (4) at (2,3).
    auto addAt = [&](int col, int row, int chooserSteps) {
        while (controller.column() < col) press(input::key::kRight);
        while (controller.column() > col) press(input::key::kLeft);
        while (controller.row() < row) press(input::key::kDown);
        while (controller.row() > row) press(input::key::kUp);
        press(input::key::kInsert);
        CHECK(controller.mode() == PatcherMode::kChooseModule);
        while (controller.chooserIndex() != chooserSteps) press(input::key::kDown); // chooser remembers its last type
        press(input::key::kInsert);
        CHECK(controller.mode() == PatcherMode::kNavigate);
    };
    addAt(1, 1, 0);
    render(dir, "02_one_module");
    press(input::key::kRight);
    press(input::key::kRight); // an empty cell (the module occupies the cell the cursor left)
    press(input::key::kInsert);
    CHECK(controller.mode() == PatcherMode::kChooseModule);
    render(dir, "03_chooser");
    press(input::key::kDelete); // cancel
    CHECK(controller.mode() == PatcherMode::kNavigate);
    CHECK(patch.moduleCount() == 1);
    addAt(4, 1, 1);
    addAt(8, 1, 2);
    addAt(2, 3, 3);
    CHECK(patch.moduleCount() == 4);
    render(dir, "04_four_modules");

    // 3. Connect source -> gain -> sink
    auto toCell = [&](int col, int row) {
        while (controller.column() < col) press(input::key::kRight);
        while (controller.column() > col) press(input::key::kLeft);
        while (controller.row() < row) press(input::key::kDown);
        while (controller.row() > row) press(input::key::kUp);
    };
    toCell(1, 1);
    press(input::key::kRec);
    CHECK(controller.mode() == PatcherMode::kConnect);
    toCell(4, 1);
    render(dir, "05_connecting");
    press(input::key::kRec);
    CHECK(controller.mode() == PatcherMode::kNavigate);
    CHECK(patch.connectionCount() == 1);
    toCell(4, 1);
    press(input::key::kRec);
    knob(1); // still on the source module: choose its (only) output
    toCell(8, 1);
    press(input::key::kRec);
    CHECK(patch.connectionCount() == 2);
    render(dir, "06_connected");

    // 4. Move the wide module to page 2 via Copy / Shift+Right / Copy
    toCell(2, 3);
    press(input::key::kCopy);
    CHECK(controller.mode() == PatcherMode::kMoveModule);
    press(input::key::kUp);
    render(dir, "07_moving");
    pressShift(input::key::kRight);
    CHECK(controller.page() == 1);
    render(dir, "08_moving_other_page");
    press(input::key::kCopy);
    CHECK(controller.mode() == PatcherMode::kNavigate);
    render(dir, "09_page2");
    pressShift(input::key::kLeft);
    render(dir, "10_page1_after_move");

    // 5. Cross-page connection marker: source on page 1 -> wide on page 2
    toCell(1, 1);
    press(input::key::kRec);
    pressShift(input::key::kRight); // Shift is ignored for page change while connecting
    CHECK(controller.page() == 0);
    press(input::key::kDelete);
    CHECK(patch.checkInvariants());

    // 6. Frame budget: 32 modules on one page and 128 connections
    PatchModel stress;
    {
        Edit e;
        for (int i = 0; i < 16; i++)
        {
            e.kind = EditKind::kAddModule;
            e.type = ModuleTypeRef{ kTestTypeSource, 1 };
            e.page = 3;
            e.column = i % 12;
            e.row = i / 12;
            if (e.column > 11) continue;
            stress.apply(e);
        }
        for (int i = 0; i < 16; i++)
        {
            e.kind = EditKind::kAddModule;
            e.type = ModuleTypeRef{ kTestTypeSink, 1 };
            e.page = 3;
            e.column = i % 12;
            e.row = 2 + i / 12;
            stress.apply(e);
        }
        int made = 0;
        for (int s = 1; s <= 16 && made < 128; s++)
            for (int d = 17; d <= 32 && made < 128; d++)
            {
                Edit c;
                c.kind = EditKind::kConnect;
                c.connection.srcModule = s;
                c.connection.srcPort = 1;
                c.connection.dstModule = d;
                c.connection.dstPort = 1;
                c.connection.strength = 1.0f;
                if (stress.apply(c) == EditResult::kOk) ++made;
            }
        std::printf("stress patch: %u modules, %u connections\n", stress.moduleCount(),
                    stress.connectionCount());
        PatcherController stressController(stress);
        // Move the stress controller to page 3 (index 3) with Shift+Right x3.
        for (int i = 0; i < 3; i++)
        {
            stressController.handle(Event{ Source::kButtonPush, input::key::kShift, 0 });
            stressController.handle(Event{ Source::kButtonPush, input::key::kRight, 0 });
            stressController.handle(Event{ Source::kButtonRelease, input::key::kShift, 0 });
        }
        uint32_t overflowsBefore = displayList::overflows;
        drawPatcher(stressController, canvas);
        uint32_t words;
        display.composedFrame(words);
        std::printf("worst-case frame: %u of 2047 words, overflows %u\n", words,
                    displayList::overflows - overflowsBefore);
        CHECK(displayList::overflows == overflowsBefore);
        std::string path = std::string(dir) + "/11_stress.png";
        raster->writePng(path.c_str());
        CHECK(stress.checkInvariants());
    }

    std::printf("rasteriser: executed %u, unsupported %u (mask %08x); dropped commands %u\n",
                raster->executed, raster->unsupported, raster->unsupportedMask,
                displayList::droppedCommands);
    CHECK(displayList::droppedCommands == 0);
    std::printf(failures == 0 ? "patcher harness: all checks passed\n" : "patcher harness: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
