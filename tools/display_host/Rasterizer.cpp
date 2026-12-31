#include "Rasterizer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

Rasterizer::Rasterizer(const uint8_t* ramG)
  : ram(ramG)
  , fb(kWidth * kHeight, 0xFF000000)
{
}

void Rasterizer::plot(int x, int y, uint32_t rgb, int alpha)
{
    if (x < s.scissorX || y < s.scissorY || x >= s.scissorX + s.scissorW ||
        y >= s.scissorY + s.scissorH || x < 0 || y < 0 || x >= kWidth || y >= kHeight)
        return;
    if (alpha <= 0)
        return;
    uint32_t& d = fb[y * kWidth + x];
    int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
    int sr = (rgb >> 16) & 255, sg = (rgb >> 8) & 255, sb = rgb & 255;
    // Default blend only: SRC_ALPHA, ONE_MINUS_SRC_ALPHA. Other factors (ONE) are applied below.
    int a = alpha;
    if (s.srcFactor == 1 && s.dstFactor == 0) // ONE, ZERO
        a = 255;
    int or_ = (sr * a + dr * (255 - a)) / 255;
    int og = (sg * a + dg * (255 - a)) / 255;
    int ob = (sb * a + db * (255 - a)) / 255;
    d = 0xFF000000 | (or_ << 16) | (og << 8) | ob;
}

void Rasterizer::fillRect(int x0, int y0, int x1, int y1)
{
    if (x1 < x0)
        std::swap(x0, x1);
    if (y1 < y0)
        std::swap(y0, y1);
    uint32_t rgb = (s.r << 16) | (s.g << 8) | s.b;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            plot(x, y, rgb, s.a);
    ++drawnRects;
}

void Rasterizer::drawLine(int x0, int y0, int x1, int y1)
{
    // Thick line: every pixel whose centre lies within half the line width of the segment.
    float hw = s.lineWidth / 16.0f;
    if (hw < 0.5f)
        hw = 0.5f;
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
    float len2 = dx * dx + dy * dy;
    int minx = (int)std::floor(std::min(x0, x1) - hw), maxx = (int)std::ceil(std::max(x0, x1) + hw);
    int miny = (int)std::floor(std::min(y0, y1) - hw), maxy = (int)std::ceil(std::max(y0, y1) + hw);
    uint32_t rgb = (s.r << 16) | (s.g << 8) | s.b;
    for (int y = miny; y <= maxy; y++)
        for (int x = minx; x <= maxx; x++)
        {
            float px = x + 0.5f - x0, py = y + 0.5f - y0;
            float t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            float cx = t * dx - px, cy = t * dy - py;
            float dist = std::sqrt(cx * cx + cy * cy);
            if (dist <= hw)
                plot(x, y, rgb, s.a);
        }
}

void Rasterizer::drawPoint(int x, int y)
{
    float r = s.pointSize / 16.0f;
    uint32_t rgb = (s.r << 16) | (s.g << 8) | s.b;
    for (int py = (int)(y - r - 1); py <= (int)(y + r + 1); py++)
        for (int px = (int)(x - r - 1); px <= (int)(x + r + 1); px++)
        {
            float dx = px + 0.5f - x, dy = py + 0.5f - y;
            if (dx * dx + dy * dy <= r * r)
                plot(px, py, rgb, s.a);
        }
}

void Rasterizer::drawBitmap(int x, int y, const Handle& h, int cell)
{
    if (h.stride == 0 || h.height == 0 || h.width == 0)
        return;
    uint32_t rgb = (s.r << 16) | (s.g << 8) | s.b;
    uint32_t base = h.source + (uint32_t)cell * h.stride * h.height;
    for (int by = 0; by < h.height; by++)
        for (int bx = 0; bx < h.width; bx++)
        {
            int alpha = 0;
            uint32_t row = base + by * h.stride;
            switch (h.format)
            {
                case 2: // L4
                {
                    uint8_t byte = ram[row + bx / 2];
                    int v = (bx & 1) ? (byte & 15) : (byte >> 4);
                    alpha = v * 17;
                    break;
                }
                case 1: // L1
                    alpha = ((ram[row + bx / 8] >> (7 - (bx & 7))) & 1) ? 255 : 0;
                    break;
                case 3: // L8
                    alpha = ram[row + bx];
                    break;
                default: // formats the firmware uses for icons are L4/L8; others are not drawn
                    ++unsupported;
                    return;
            }
            plot(x + bx, y + by, rgb, alpha * s.a / 255);
        }
    ++drawnGlyphs;
}

void Rasterizer::vertex(int x16, int y16, int cell, int handle, bool isII)
{
    // x16/y16 are in units of 1/(1<<vertexFrac) pixels unless the vertex is VERTEX2II (whole px).
    int x = isII ? x16 : ((x16 >> s.vertexFrac) + s.translateX);
    int y = isII ? y16 : ((y16 >> s.vertexFrac) + s.translateY);
    switch (s.prim)
    {
        case 1: // BITMAPS
        {
            int hdl = isII ? handle : s.handle;
            int c = isII ? cell : s.cell;
            Handle h = handles[hdl & 31];
            if (hdl == s.handle || h.stride == 0)
            {
                // The current layout/size/source set in this list apply to the current handle.
                h.source = s.bitmapSource;
                h.format = s.layoutFormat;
                h.stride = s.layoutStride;
                h.height = s.layoutHeight;
                h.width = s.sizeW;
            }
            drawBitmap(x, y, h, c);
            break;
        }
        case 2: drawPoint(x, y); break;
        case 3: // LINES
            s.vx[s.pending] = x;
            s.vy[s.pending] = y;
            if (++s.pending == 2)
            {
                drawLine(s.vx[0], s.vy[0], s.vx[1], s.vy[1]);
                s.pending = 0;
            }
            break;
        case 4: // LINE_STRIP
            if (s.pending == 1)
                drawLine(s.vx[0], s.vy[0], x, y);
            s.vx[0] = x;
            s.vy[0] = y;
            s.pending = 1;
            break;
        case 9: // RECTS: corners grow by the line width (the corner radius)
            s.vx[s.pending] = x;
            s.vy[s.pending] = y;
            if (++s.pending == 2)
            {
                int g = s.lineWidth / 16;
                int x0 = std::min(s.vx[0], s.vx[1]) - g, x1 = std::max(s.vx[0], s.vx[1]) + g - 1;
                int y0 = std::min(s.vy[0], s.vy[1]) - g, y1 = std::max(s.vy[0], s.vy[1]) + g - 1;
                fillRect(x0, y0, x1, y1);
                s.pending = 0;
            }
            break;
        default: ++unsupported; break;
    }
}

void Rasterizer::execute(const uint32_t* words, uint32_t maxWords)
{
    savedDepth = 0;
    uint32_t returnStack[4];
    int returnDepth = 0;
    (void)returnStack;
    (void)returnDepth;
    for (uint32_t i = 0; i < maxWords; i++)
    {
        uint32_t w = words[i];
        ++executed;
        uint32_t top = w >> 30;
        if (top == 2) // VERTEX2II
        {
            vertex((w >> 21) & 511, (w >> 12) & 511, w & 127, (w >> 7) & 31, true);
            continue;
        }
        if (top == 1) // VERTEX2F
        {
            int x = (int)((w >> 15) & 0x7FFF), y = (int)(w & 0x7FFF);
            if (x & 0x4000)
                x -= 0x8000;
            if (y & 0x4000)
                y -= 0x8000;
            vertex(x, y, 0, 0, false);
            continue;
        }
        uint32_t op = w >> 24;
        uint32_t arg = w & 0xFFFFFF;
        switch (op)
        {
            case 0x00: return; // DISPLAY
            case 0x01: s.bitmapSource = arg; break;
            case 0x02: s.clearR = arg >> 16; s.clearG = arg >> 8; s.clearB = arg; break;
            case 0x04: s.r = arg >> 16; s.g = arg >> 8; s.b = arg; break;
            case 0x05: s.handle = arg & 31; break;
            case 0x06: s.cell = arg & 127; break;
            case 0x07: // BITMAP_LAYOUT
                s.layoutFormat = (arg >> 19) & 31;
                s.layoutStride = (arg >> 9) & 1023;
                s.layoutHeight = arg & 511;
                handles[s.handle].source = s.bitmapSource;
                handles[s.handle].format = s.layoutFormat;
                handles[s.handle].stride = s.layoutStride;
                handles[s.handle].height = s.layoutHeight;
                break;
            case 0x08: // BITMAP_SIZE
                s.sizeW = (arg >> 9) & 511;
                s.sizeH = arg & 511;
                handles[s.handle].width = s.sizeW;
                break;
            case 0x09: case 0x0B: // ALPHA_FUNC, BLEND_FUNC
                if (op == 0x0B)
                {
                    s.srcFactor = (arg >> 3) & 7;
                    s.dstFactor = arg & 7;
                }
                break;
            case 0x0D: s.pointSize = arg & 0x1FFF; break;
            case 0x0E: s.lineWidth = arg & 0xFFF; break;
            case 0x10: s.a = arg & 255; break;
            case 0x1B: s.scissorX = (arg >> 11) & 2047; s.scissorY = arg & 2047; break;
            case 0x1C: s.scissorW = (arg >> 12) & 4095; s.scissorH = arg & 4095; break;
            case 0x1F: s.prim = arg & 15; s.pending = 0; break; // BEGIN
            case 0x21: s.pending = 0; s.prim = 0; break;         // END
            case 0x22: // SAVE_CONTEXT
                if (savedDepth < 4)
                    saved[savedDepth++] = s;
                break;
            case 0x23: // RESTORE_CONTEXT
                if (savedDepth > 0)
                {
                    int keepHandle = s.handle;
                    (void)keepHandle;
                    s = saved[--savedDepth];
                }
                break;
            case 0x26: // CLEAR
                if (arg & 4)
                {
                    uint32_t c = 0xFF000000 | (s.clearR << 16) | (s.clearG << 8) | s.clearB;
                    int x0 = s.scissorX, y0 = s.scissorY;
                    for (int y = y0; y < std::min(kHeight, y0 + s.scissorH); y++)
                        for (int x = x0; x < std::min(kWidth, x0 + s.scissorW); x++)
                            fb[y * kWidth + x] = c;
                }
                break;
            case 0x27: s.vertexFrac = std::min<int>(arg & 7, 4); break; // VERTEX_FORMAT: fractional bits
            case 0x28: case 0x29: case 0x03: case 0x14: break; // *_H, TAG, TAG_MASK: no effect on pixels
            case 0x2B: s.translateX = (int)(arg & 0x1FFFF) / 16; break;
            case 0x2C: s.translateY = (int)(arg & 0x1FFFF) / 16; break;
            default:
                ++unsupported;
                if (op < 32)
                    unsupportedMask |= 1u << op;
                break;
        }
    }
}

namespace
{
uint32_t crcTable[256];
void initCrc()
{
    for (uint32_t n = 0; n < 256; n++)
    {
        uint32_t c = n;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crcTable[n] = c;
    }
}
uint32_t crc(uint32_t c, const uint8_t* d, size_t n)
{
    for (size_t i = 0; i < n; i++)
        c = crcTable[(c ^ d[i]) & 255] ^ (c >> 8);
    return c;
}
void be32(std::vector<uint8_t>& v, uint32_t x)
{
    for (int i = 3; i >= 0; i--)
        v.push_back(x >> (8 * i));
}
void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data)
{
    std::vector<uint8_t> b;
    be32(b, (uint32_t)data.size());
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), data.begin(), data.end());
    uint32_t c = crc(0xFFFFFFFFu, b.data() + 4, b.size() - 4) ^ 0xFFFFFFFFu;
    be32(b, c);
    fwrite(b.data(), 1, b.size(), f);
}
} // namespace

bool Rasterizer::writePng(const char* path) const
{
    initCrc();
    FILE* f = fopen(path, "wb");
    if (!f)
        return false;
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    std::vector<uint8_t> ihdr;
    be32(ihdr, kWidth);
    be32(ihdr, kHeight);
    ihdr.insert(ihdr.end(), { 8, 2, 0, 0, 0 });
    chunk(f, "IHDR", ihdr);
    std::vector<uint8_t> raw;
    for (int y = 0; y < kHeight; y++)
    {
        raw.push_back(0);
        for (int x = 0; x < kWidth; x++)
        {
            uint32_t p = fb[y * kWidth + x];
            raw.push_back(p >> 16);
            raw.push_back(p >> 8);
            raw.push_back(p);
        }
    }
    // zlib stream with stored (uncompressed) deflate blocks.
    std::vector<uint8_t> z = { 0x78, 0x01 };
    size_t pos = 0;
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw)
    {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    while (pos < raw.size())
    {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        z.push_back(pos + n == raw.size() ? 1 : 0);
        z.push_back(n & 255);
        z.push_back(n >> 8);
        z.push_back(~n & 255);
        z.push_back((~n >> 8) & 255);
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    be32(z, (b << 16) | a);
    chunk(f, "IDAT", z);
    chunk(f, "IEND", {});
    fclose(f);
    return true;
}
