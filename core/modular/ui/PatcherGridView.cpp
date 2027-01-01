#include "PatcherGridView.h"

#ifdef MODULAR_INSTRUMENT

#include <cstdio>

namespace modular::ui
{

using namespace model;
using namespace gridlayout;

GridColors defaultGridColors()
{
    return GridColors{ 0x3F3F3F, 0x222222, 0x575757, 0x6F6F6F, 0xFFFFFF, 0xD0281E, 0xFFFFFF,
                       0xA0A0A0, 0x3CC850, 0xE0A030, 0x777777, 0x3CC850, 0x3CC850 };
}

namespace
{
constexpr int kInset = 2;

int cellX(int column) { return kOriginX + column * kCellW; }
int cellY(int row) { return kOriginY + row * kCellH; }

void frame(Canvas& c, int x0, int y0, int x1, int y1, int t, uint32_t rgb)
{
    c.fillRect(x0, y0, x1, y0 + t, rgb);
    c.fillRect(x0, y1 - t, x1, y1, rgb);
    c.fillRect(x0, y0 + t, x0 + t, y1 - t, rgb);
    c.fillRect(x1 - t, y0 + t, x1, y1 - t, rgb);
}

} // namespace

void drawGrid(const PatcherSession& s, Canvas& c, const GridColors& k)
{
    c.begin();

    // 1. Grid lines (empty cells are just the grid).
    for (int col = 0; col <= 12; ++col)
    {
        c.line(cellX(col), kOriginY, cellX(col), kOriginY + kHeight, 1, k.gridLine);
    }
    for (int row = 0; row <= 4; ++row)
    {
        c.line(kOriginX, cellY(row), kOriginX + kWidth, cellY(row), 1, k.gridLine);
    }

    // Page picker (the page button is held): the grid shows the 48 pages, one per pad.
    if (s.pageSelecting())
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int col = 0; col < 12; ++col)
            {
                const uint8_t page = static_cast<uint8_t>(row * 12 + col);
                const uint8_t level = s.padLevel(page);
                if (level >= 2)
                {
                    c.fillRect(cellX(col) + kInset, cellY(row) + kInset, cellX(col + 1) - kInset,
                               cellY(row + 1) - kInset, level == 3 ? k.blockSelected : k.blockFill);
                }
                if (level == 3)
                {
                    frame(c, cellX(col), cellY(row), cellX(col + 1), cellY(row + 1), 2, k.focus);
                }
                char num[4];
                snprintf(num, sizeof(num), "%u", static_cast<unsigned>(page + 1));
                c.text(cellX(col) + kCellW / 2, cellY(row) + kCellH / 2, kFontSmall,
                       kTextCenterX | kTextCenterY, num, level >= 2 ? k.text : k.textDim);
            }
        }
        c.end();
        return;
    }

    // 2. Block fills. Selected module slightly lighter (D-020 on the pads, mirrored here).
    for (int row = 0; row < 4; ++row)
    {
        for (int col = 0; col < 12; ++col)
        {
            BlockInfo b = s.blockAt(static_cast<uint8_t>(col), static_cast<uint8_t>(row));
            if (!b.occupied)
            {
                continue;
            }
            const uint32_t fill = (b.module == s.selectedModule()) ? k.blockSelected : k.blockFill;
            c.fillRect(cellX(col) + kInset, cellY(row) + kInset, cellX(col + 1) - kInset,
                       cellY(row + 1) - kInset, fill);
        }
    }

    // 3. Role markers on connection blocks: input on the left edge, output on the right edge;
    //    wider when the block has a connection.
    for (int row = 0; row < 4; ++row)
    {
        for (int col = 0; col < 12; ++col)
        {
            BlockInfo b = s.blockAt(static_cast<uint8_t>(col), static_cast<uint8_t>(row));
            if (!b.occupied)
            {
                continue;
            }
            // A parameter block is also a CV input: its marker shows only when it is connected.
            const bool cvParam = b.desc->role == BlockRole::kParameter;
            if (cvParam && (b.desc->cvPort == 0 || !s.blockConnected(b)))
            {
                continue;
            }
            const int w = s.blockConnected(b) ? 7 : 3;
            const int y0 = cellY(row) + kInset + 8, y1 = cellY(row + 1) - kInset - 8;
            if (b.desc->role != BlockRole::kOutput)
            {
                c.fillRect(cellX(col) + kInset, y0, cellX(col) + kInset + w, y1, k.input);
            }
            else
            {
                c.fillRect(cellX(col + 1) - kInset - w, y0, cellX(col + 1) - kInset, y1, k.output);
            }
        }
    }

    // 4. Module outlines: one frame around all blocks of a module, so blocks of one module read
    //    as a group. Drawn once per module, at its first block.
    for (int row = 0; row < 4; ++row)
    {
        for (int col = 0; col < 12; ++col)
        {
            BlockInfo b = s.blockAt(static_cast<uint8_t>(col), static_cast<uint8_t>(row));
            if (!b.occupied || b.rowWidth == 0 || b.ordinal % b.rowWidth != 0)
            {
                continue;
            }
            // One frame per row of the module; a wrapped module's later rows carry a small tab at the
            // top-left corner marking them as a continuation.
            const int seg = (b.width - b.ordinal) < b.rowWidth ? (b.width - b.ordinal) : b.rowWidth;
            const bool sel = b.module == s.selectedModule();
            const uint32_t fc = sel ? k.moduleFrameSelected : k.moduleFrame;
            frame(c, cellX(col) + 1, cellY(row) + 1, cellX(col + seg) - 1, cellY(row + 1) - 1, 1, fc);
            if (b.ordinal != 0)
            {
                c.fillRect(cellX(col) + 1, cellY(row) + 1, cellX(col) + 9, cellY(row) + 4, fc);
            }
        }
    }

    // 5. Mode highlights: valid connection targets, cursor, focused block.
    const Mode mode = s.mode();
    for (int row = 0; row < 4; ++row)
    {
        for (int col = 0; col < 12; ++col)
        {
            const uint8_t level = s.padLevel(static_cast<uint8_t>(row * 12 + col));
            const bool isCursor = s.hasCursor() && col == s.cursorColumn() && row == s.cursorRow();
            if (level == 3 || (isCursor && mode != Mode::kChoose))
            {
                const bool link = (mode == Mode::kConnect || mode == Mode::kDisconnect);
                frame(c, cellX(col), cellY(row), cellX(col + 1), cellY(row + 1), 2,
                      link ? k.target : k.focus);
            }
            else if (level == 2 && (mode == Mode::kConnect || mode == Mode::kDisconnect))
            {
                frame(c, cellX(col) + 1, cellY(row) + 1, cellX(col + 1) - 1, cellY(row + 1) - 1, 1,
                      k.target);
            }
            else if (level == 2 && (mode == Mode::kChoose || mode == Mode::kMove))
            {
                frame(c, cellX(col) + 1, cellY(row) + 1, cellX(col + 1) - 1, cellY(row + 1) - 1, 1,
                      k.moduleFrameSelected);
            }
        }
    }

    // 6. Connections: cables from the right edge of the source block to the left edge of the
    //    destination block. Only the selected module's connections are drawn (less clutter);
    //    a contextual "show all" toggle may be added later (pass 0 draws the others, thin/grey).
    constexpr bool kShowAllLinks = false;
    for (int pass = kShowAllLinks ? 0 : 1; pass < 2; ++pass)
    {
        for (uint16_t i = 0; i < 128; ++i)
        {
            Link l;
            if (!s.link(i, &l) || l.touchesSelection != (pass == 1))
            {
                continue;
            }
            const int x0 = cellX(l.fromColumn + 1) - kInset;
            const int y0 = cellY(l.fromRow) + kCellH / 2;
            const int x1 = cellX(l.toColumn) + kInset;
            const int y1 = cellY(l.toRow) + kCellH / 2;
            c.line(x0, y0, x1, y1, l.focused ? 4 : (pass == 1 ? 2 : 1),
                   l.focused ? k.focus : (pass == 1 ? k.linkActive : k.link));
        }
    }

    // 7. Labels. Parameter values are shown for the selected module only; the pane lists them all.
    for (int row = 0; row < 4; ++row)
    {
        for (int col = 0; col < 12; ++col)
        {
            BlockInfo b = s.blockAt(static_cast<uint8_t>(col), static_cast<uint8_t>(row));
            if (!b.occupied)
            {
                continue;
            }
            const int cx = cellX(col) + kCellW / 2;
            const bool withValue =
              b.module == s.selectedModule() && b.desc->role == BlockRole::kParameter;
            c.text(cx, cellY(row) + (withValue ? 14 : kCellH / 2), kFontSmall,
                   kTextCenterX | kTextCenterY, b.desc->label, k.text);
            if (withValue)
            {
                char value[20];
                if (s.blockValueText(b, value, sizeof(value)))
                {
                    c.text(cx, cellY(row) + 31, kFontSmall, kTextCenterX | kTextCenterY, value,
                           k.textDim);
                }
            }
        }
    }

    c.end();
}

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
