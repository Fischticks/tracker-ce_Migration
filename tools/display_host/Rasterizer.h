#ifndef RASTERIZER_H_
#define RASTERIZER_H_

// Software rasteriser for the subset of FT81x display-list commands the firmware's display stack
// emits. Host-only visual check, not a bit-exact emulation of the chip: anti-aliasing, bitmap
// filtering and the transform matrix are simplified, and unsupported commands are counted
// (see unsupported) so a rendered image is never silently trusted beyond what was executed.
#include <stdint.h>
#include <string>
#include <vector>

class Rasterizer
{
  public:
    static constexpr int kWidth = 800;
    static constexpr int kHeight = 480;

    Rasterizer(const uint8_t* ramG);

    // Executes a display list (up to and including DISPLAY()). Bitmap handle state persists
    // between calls, as it does on the chip.
    void execute(const uint32_t* words, uint32_t maxWords);
    bool writePng(const char* path) const;
    uint32_t pixel(int x, int y) const { return fb[y * kWidth + x]; } // 0xAARRGGBB

    uint32_t executed = 0;
    uint32_t unsupported = 0;
    uint32_t unsupportedMask = 0; // bit per first-byte opcode value (0..31), see source
    uint32_t drawnGlyphs = 0;
    uint32_t drawnRects = 0;

  private:
    struct Handle
    {
        uint32_t source = 0;
        uint8_t format = 0;
        uint16_t stride = 0;
        uint16_t height = 0;
        uint16_t width = 0;
    };
    struct State
    {
        uint8_t r = 255, g = 255, b = 255, a = 255;
        uint8_t clearR = 0, clearG = 0, clearB = 0, clearA = 0;
        int lineWidth = 16;
        int pointSize = 16;
        int vertexFrac = 4;
        int translateX = 0, translateY = 0;
        int scissorX = 0, scissorY = 0, scissorW = kWidth, scissorH = kHeight;
        uint8_t handle = 0;
        uint8_t cell = 0;
        uint32_t bitmapSource = 0;
        uint8_t layoutFormat = 0;
        uint16_t layoutStride = 0, layoutHeight = 0, sizeW = 0, sizeH = 0;
        int prim = 0;
        int pending = 0;       // vertices collected for the current primitive
        int vx[2] = { 0, 0 };
        int vy[2] = { 0, 0 };
        int srcFactor = 1, dstFactor = 5; // SRC_ALPHA, ONE_MINUS_SRC_ALPHA
    };

    void vertex(int x16, int y16, int cell, int handle, bool isII);
    void plot(int x, int y, uint32_t rgb, int alpha);
    void fillRect(int x0, int y0, int x1, int y1);
    void drawLine(int x0, int y0, int x1, int y1);
    void drawPoint(int x, int y);
    void drawBitmap(int x, int y, const Handle& h, int cell);

    const uint8_t* ram;
    std::vector<uint32_t> fb;
    Handle handles[32];
    State s;
    State saved[4];
    int savedDepth = 0;
};

#endif
