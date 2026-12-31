// Host display harness smoke test: runs the firmware's real cDisplay on the host and renders the
// frame it composes. Usage: display_host <out.png>
#include "HostDisplayDriver.h"
#include "HostTimer.h"
#include "Rasterizer.h"
#include "commonControls.h"
#include "display.h"
#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    const char* out = argc > 1 ? argv[1] : "frame.png";
    static HostDisplayDriver driver;
    static HostTimer timer;
    Rasterizer r(driver.memoryG());
    driver.onSwap = [&](const uint32_t* list) { r.execute(list, HostDisplayDriver::kListWords); };
    display.begin(&driver, &timer, nullptr);
    display.turnOn();

    static const uint32_t colors[4] = { 0xFFFFFF, 0x333333, 0xFF0000, 0xFFFFFF };
    strControlProperties p = {};
    p.colors = colors;
    p.x = 40;
    p.y = 40;
    p.w = 300;
    p.h = 30;
    p.text = "Host display harness";
    p.style = controlStyleShow | controlStyleFont3;
    hControl label = display.createControl<cLabel>(&p);
    display.setControlShow(label);
    display.refreshControl(label);

    for (int i = 0; i < 200; i++)
    {
        timer.advanceMs(2);
        display.update();
    }
    uint32_t words = 0;
    display.composedFrame(words);
    if (std::getenv("DUMP"))
        for (uint32_t i = 0; i < words; i++) std::printf("%3u %08x\n", i, display.composedFrame(words)[i]);
    r.writePng(out);
    std::printf("composed words %u, swaps %u, executed %u, unsupported %u, glyphs %u, rects %u\n",
                words, driver.swaps, r.executed, r.unsupported, r.drawnGlyphs, r.drawnRects);
    return 0;
}
