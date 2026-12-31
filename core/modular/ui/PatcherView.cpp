#include "PatcherView.h"

#ifdef MODULAR_INSTRUMENT

#include <stdio.h>
#include <string.h>

namespace modular::ui
{
using namespace model;

namespace
{
constexpr int kMaxNameChars = 20;

const ModuleTypeDescriptor* typeOf(const PatchModel& patch, ModuleId id)
{
    const ModuleRecord* m = patch.findModule(id);
    return (m != nullptr) ? findModuleType(m->type) : nullptr;
}

// Index of `key` among the ports of the same direction (0-based, in descriptor order).
bool portSlot(const ModuleTypeDescriptor& type, PortKey key, PortDirection* dir, uint8_t* index)
{
    const PortDescriptor* p = findPort(type, key);
    if (p == nullptr)
    {
        return false;
    }
    uint8_t n = 0;
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (&type.ports[i] == p)
        {
            break;
        }
        if (type.ports[i].direction == p->direction)
        {
            ++n;
        }
    }
    *dir = p->direction;
    *index = n;
    return true;
}

void portPoint(const ModuleTypeDescriptor& type,
               const LayoutEntry& l,
               PortDirection dir,
               uint8_t index,
               int* x,
               int* y)
{
    const int count = countPorts(type, dir);
    const int left = layout::cellX(l.column);
    const int width = type.blockCount * layout::kCellW;
    *x = (dir == PortDirection::kInput) ? left + 2 : left + width - 2;
    *y = layout::cellY(l.row) + ((index + 1) * layout::kCellH) / (count + 1);
}

void drawPort(Canvas& c, int x, int y, uint32_t rgb)
{
    const int h = layout::kPortSize / 2;
    c.fillRect(x - h, y - h, x + h, y + h, rgb);
}

void drawModule(Canvas& c,
                const ModuleTypeDescriptor& type,
                const LayoutEntry& l,
                bool selected,
                bool ghost)
{
    const int x0 = layout::cellX(l.column) + 2;
    const int y0 = layout::cellY(l.row) + 6;
    const int x1 = layout::cellX(l.column) + type.blockCount * layout::kCellW - 2;
    const int y1 = layout::cellY(l.row) + layout::kCellH - 6;
    const uint32_t edge = ghost ? colors::kGhost : colors::kModuleEdge;
    c.fillRect(x0 - 1, y0 - 1, x1 + 1, y1 + 1, edge);
    c.fillRect(x0, y0, x1, y1, selected ? colors::kModuleSelected : colors::kModule);

    // Name, truncated to the block width (Roboto Mono 14 is about 7.5 px per character). Type names
    // are "group.name"; only the part after the last dot is shown.
    const char* shown = strrchr(type.name, '.');
    shown = (shown != nullptr) ? shown + 1 : type.name;
    int maxChars = (x1 - x0 - 4) / 8;
    if (maxChars > kMaxNameChars)
        maxChars = kMaxNameChars;
    if (maxChars < 1)
        maxChars = 1;
    char name[kMaxNameChars + 1];
    snprintf(name, sizeof(name), "%.*s", maxChars, shown);
    c.text((x0 + x1) / 2, y0 + 12, kFontBody, kTextCenterX | kTextCenterY, name, colors::kText);

    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        PortDirection dir;
        uint8_t index;
        if (!portSlot(type, type.ports[i].key, &dir, &index))
            continue;
        int px, py;
        portPoint(type, l, dir, index, &px, &py);
        drawPort(c, px, py, dir == PortDirection::kInput ? colors::kInputPort : colors::kOutputPort);
    }
}

void drawOutlineCell(Canvas& c, int column, int row, int blocks, uint32_t rgb)
{
    const int x0 = layout::cellX(column), y0 = layout::cellY(row);
    const int x1 = x0 + blocks * layout::kCellW, y1 = y0 + layout::kCellH;
    c.fillRect(x0, y0, x1, y0 + 2, rgb);
    c.fillRect(x0, y1 - 2, x1, y1, rgb);
    c.fillRect(x0, y0, x0 + 2, y1, rgb);
    c.fillRect(x1 - 2, y0, x1, y1, rgb);
}

const char* modeHelp(const PatcherController& pc)
{
    switch (pc.mode())
    {
        case PatcherMode::kNavigate:
            return "Arrows move  Shift+L/R page  Insert add  Delete remove  Copy move  Rec connect";
        case PatcherMode::kChooseModule: return "Up/Down or knob choose  Insert place  Delete cancel";
        case PatcherMode::kMoveModule: return "Arrows move  Shift+L/R page  Copy drop  Delete cancel";
        case PatcherMode::kConnect:
            return "Arrows to target  knob port  Rec connect  Shift+Rec disconnect  Delete cancel";
    }
    return "";
}

const char* modeName(const PatcherController& pc)
{
    switch (pc.mode())
    {
        case PatcherMode::kNavigate: return "PATCH";
        case PatcherMode::kChooseModule: return "ADD MODULE";
        case PatcherMode::kMoveModule: return "MOVE";
        case PatcherMode::kConnect: return "CONNECT";
    }
    return "";
}
} // namespace

bool portPosition(const PatchModel& patch,
                  ModuleId id,
                  PortKey key,
                  uint8_t page,
                  int* x,
                  int* y)
{
    LayoutEntry l;
    const ModuleTypeDescriptor* t = typeOf(patch, id);
    PortDirection dir;
    uint8_t index;
    if (t == nullptr || !patch.getLayout(id, &l) || l.page != page || !portSlot(*t, key, &dir, &index))
    {
        return false;
    }
    portPoint(*t, l, dir, index, x, y);
    return true;
}

void drawPatcher(const PatcherController& pc, Canvas& c)
{
    const PatchModel& patch = pc.patch();
    const uint8_t page = pc.page();

    c.begin();
    c.fillRect(0, 0, layout::kScreenW, layout::kScreenH, colors::kBackground);

    // Title bar
    char title[64];
    const char* pageName = patch.pageName(page);
    if (pageName != nullptr && pageName[0] != '\0')
        snprintf(title, sizeof(title), "%s  |  %s  %u/%u", modeName(pc), pageName, page + 1, kMaxPages);
    else
        snprintf(title, sizeof(title), "%s  |  Page %u/%u", modeName(pc), page + 1, kMaxPages);
    c.text(layout::kGridX, 28, kFontTitle, kTextCenterY, title, colors::kText);
    char count[32];
    snprintf(count, sizeof(count), "%u module%s  %u link%s", patch.moduleCount(),
             patch.moduleCount() == 1 ? "" : "s", patch.connectionCount(),
             patch.connectionCount() == 1 ? "" : "s");
    c.text(layout::kScreenW - layout::kGridX, 28, kFontSmall, kTextCenterY | kTextRight, count,
           colors::kTextDim);

    // Grid
    for (int col = 0; col <= kGridColumns; ++col)
        c.fillRect(layout::cellX(col), layout::kGridY, layout::cellX(col) + 1,
                   layout::cellY(kGridRows) + 1, colors::kGridLine);
    for (int row = 0; row <= kGridRows; ++row)
        c.fillRect(layout::kGridX, layout::cellY(row), layout::cellX(kGridColumns) + 1,
                   layout::cellY(row) + 1, colors::kGridLine);

    // Modules on this page
    for (uint8_t slot = 0; slot < kMaxModules; ++slot)
    {
        const ModuleId id = patch.moduleIdAtSlot(slot);
        LayoutEntry l;
        const ModuleTypeDescriptor* t = typeOf(patch, id);
        if (id == kInvalidModuleId || t == nullptr || !patch.getLayout(id, &l) || l.page != page)
            continue;
        const bool selected = pc.mode() == PatcherMode::kConnect && id == pc.connectSource();
        const bool carried = pc.mode() == PatcherMode::kMoveModule && id == pc.heldModule();
        if (!carried)
            drawModule(c, *t, l, selected, false);
        else
            drawModule(c, *t, l, false, false); // original position stays visible while carrying
    }

    // Connections: lines for those wholly on this page, a marker for cross-page ones.
    for (uint16_t i = 0; i < patch.connectionCount(); ++i)
    {
        const ConnectionRecord& k = patch.connectionAt(i);
        int sx, sy, dx, dy;
        const bool srcHere = portPosition(patch, k.srcModule, k.srcPort, page, &sx, &sy);
        const bool dstHere = portPosition(patch, k.dstModule, k.dstPort, page, &dx, &dy);
        if (srcHere && dstHere)
        {
            c.line(sx, sy, dx, dy, 2, colors::kConnection);
        }
        else if (srcHere)
        {
            c.line(sx, sy, sx + 10, sy, 2, colors::kConnection);
            c.text(sx + 12, sy, kFontSmall, kTextCenterY, ">>", colors::kTextDim);
        }
        else if (dstHere)
        {
            c.line(dx - 10, dy, dx, dy, 2, colors::kConnection);
            c.text(dx - 12, dy, kFontSmall, kTextCenterY | kTextRight, ">>", colors::kTextDim);
        }
    }

    // Mode-specific overlays
    if (pc.mode() == PatcherMode::kMoveModule)
    {
        const ModuleTypeDescriptor* t = typeOf(patch, pc.heldModule());
        if (t != nullptr)
        {
            LayoutEntry ghost{ pc.heldModule(), pc.page(), pc.column(), pc.row() };
            drawModule(c, *t, ghost, false, true);
            drawOutlineCell(c, pc.column(), pc.row(), t->blockCount, colors::kGhost);
        }
    }
    else if (pc.mode() == PatcherMode::kConnect)
    {
        const ModuleTypeDescriptor* st = typeOf(patch, pc.connectSource());
        LayoutEntry sl;
        if (st != nullptr && patch.getLayout(pc.connectSource(), &sl) && sl.page == page)
        {
            int px, py;
            portPoint(*st, sl, PortDirection::kOutput, pc.sourcePortIndex(), &px, &py);
            c.fillRect(px - 5, py - 5, px + 5, py + 5, colors::kPending);
            drawPort(c, px, py, colors::kOutputPort);
            const ModuleId under = patch.moduleAtCell(page, pc.column(), pc.row());
            const ModuleTypeDescriptor* dt = typeOf(patch, under);
            LayoutEntry dl;
            if (dt != nullptr && under != pc.connectSource() && patch.getLayout(under, &dl) &&
                countPorts(*dt, PortDirection::kInput) > 0)
            {
                int tx, ty;
                portPoint(*dt, dl, PortDirection::kInput,
                          pc.targetPortIndex() % countPorts(*dt, PortDirection::kInput), &tx, &ty);
                c.line(px, py, tx, ty, 2, colors::kPending);
                c.fillRect(tx - 5, ty - 5, tx + 5, ty + 5, colors::kPending);
                drawPort(c, tx, ty, colors::kInputPort);
            }
        }
    }

    // Cursor
    if (pc.mode() != PatcherMode::kMoveModule)
    {
        const ModuleId under = patch.moduleAtCell(page, pc.column(), pc.row());
        int blocks = 1, col = pc.column();
        const ModuleTypeDescriptor* t = typeOf(patch, under);
        LayoutEntry l;
        if (t != nullptr && patch.getLayout(under, &l))
        {
            blocks = t->blockCount;
            col = l.column;
        }
        drawOutlineCell(c, col, pc.row(), blocks, colors::kCursor);
    }

    // Module chooser panel
    if (pc.mode() == PatcherMode::kChooseModule)
    {
        const int px = layout::cellX(pc.column()), py = layout::cellY(pc.row());
        const int panelW = 220;
        int x0 = px;
        if (x0 + panelW > layout::kScreenW - 8)
            x0 = layout::kScreenW - 8 - panelW;
        const int rows = moduleTypeCount();
        const int rowH = 24;
        int y0 = py + layout::kCellH + 4;
        if (y0 + rows * rowH + 8 > layout::kScreenH - 44)
            y0 = py - rows * rowH - 12;
        c.fillRect(x0 - 2, y0 - 2, x0 + panelW + 2, y0 + rows * rowH + 10, colors::kModuleEdge);
        c.fillRect(x0, y0, x0 + panelW, y0 + rows * rowH + 8, colors::kChooserPanel);
        for (int i = 0; i < rows; ++i)
        {
            const ModuleTypeDescriptor* t = moduleTypeAt(static_cast<uint8_t>(i));
            if (i == pc.chooserIndex())
                c.fillRect(x0 + 2, y0 + 4 + i * rowH, x0 + panelW - 2, y0 + 4 + (i + 1) * rowH,
                           colors::kModuleSelected);
            char line[48];
            snprintf(line, sizeof(line), "%s  (%u block%s)", t->name, t->blockCount, t->blockCount == 1 ? "" : "s");
            c.text(x0 + 10, y0 + 4 + i * rowH + rowH / 2, kFontBody, kTextCenterY, line, colors::kText);
        }
    }

    // Status line
    const int statusY = layout::cellY(kGridRows) + 20;
    if (pc.message()[0] != '\0')
        c.text(layout::kGridX, statusY, kFontBody, kTextCenterY, pc.message(), colors::kCursor);
    c.text(layout::kGridX, statusY + 28, kFontSmall, kTextCenterY, modeHelp(pc), colors::kTextDim);
    c.end();
}

} // namespace modular::ui

#endif // MODULAR_INSTRUMENT
