#ifndef MODULAR_MODEL_TYPES_H_
#define MODULAR_MODEL_TYPES_H_

// Authored patch model (layer 1 of D-013): basic types, identifiers and limits.
// Independent of Tracker application classes and data (D-010, D-011).
#ifdef MODULAR_INSTRUMENT

#include <cstdint>

namespace modular::model
{

// ---------------------------------------------------------------------------------------------
// PROVISIONAL DEVELOPMENT LIMITS.
// These are placeholders chosen so the Round 1 skeleton fits the free static memory of the
// current build. They are NOT product limits and were not derived from measurement.
// ---------------------------------------------------------------------------------------------
inline constexpr uint8_t kGridColumns = 12;      // provisional (user decision Q-M1), not final
inline constexpr uint8_t kGridRows = 4;          // provisional (user decision Q-M1), not final
inline constexpr uint8_t kMaxPages = 48;         // provisional: one page per pad of the 4 x 12 grid
// Largest connection strength magnitude: 1.0 is a full-strength (unity) connection, 10.0 is ten times it.
inline constexpr float kMaxStrength = 10.0f;
inline constexpr uint8_t kMaxModules = 32;       // provisional
inline constexpr uint16_t kMaxConnections = 128; // provisional
inline constexpr uint8_t kMaxValueSlots = 16;    // provisional: options + parameters per module
inline constexpr uint8_t kPageNameCapacity = 17; // 16 characters + terminator

// ---------------------------------------------------------------------------------------------
// Module wrapping. A module's blocks are consecutive cells in reading order starting at its origin
// cell. When the blocks do not fit in the rest of the origin row, the module wraps: each further row
// of blocks starts under the origin column, and the row holds (kGridColumns - origin column) blocks.
// A module that fits in the remainder of its row is laid out exactly as before (one row).
// ---------------------------------------------------------------------------------------------
inline constexpr unsigned wrapRowWidth(uint8_t column, unsigned width)
{
    const unsigned room = column < kGridColumns ? kGridColumns - column : 0u;
    return width < room ? width : room;
}
inline constexpr unsigned wrapRowCount(uint8_t column, unsigned width)
{
    const unsigned rw = wrapRowWidth(column, width);
    return rw == 0 ? 0u : (width + rw - 1) / rw;
}
// Grid cell of block `ordinal`; false when the module does not fit the grid from this origin.
inline bool wrapCellOf(uint8_t column, uint8_t row, unsigned width, unsigned ordinal, uint8_t* outColumn, uint8_t* outRow)
{
    const unsigned rw = wrapRowWidth(column, width);
    if (rw == 0 || ordinal >= width || row + wrapRowCount(column, width) > kGridRows)
    {
        return false;
    }
    *outColumn = static_cast<uint8_t>(column + ordinal % rw);
    *outRow = static_cast<uint8_t>(row + ordinal / rw);
    return true;
}
// Ordinal of the block in cell (c, r) for a module at (column, row), or -1.
inline int wrapOrdinalAt(uint8_t column, uint8_t row, unsigned width, uint8_t c, uint8_t r)
{
    const unsigned rw = wrapRowWidth(column, width);
    if (rw == 0 || c < column || c >= column + rw || r < row)
    {
        return -1;
    }
    const unsigned k = (r - row) * rw + (c - column);
    return k < width ? static_cast<int>(k) : -1;
}
// Bit mask of the grid cells used (bit = row * kGridColumns + column); 0 when it does not fit.
inline uint64_t wrapCellMask(uint8_t column, uint8_t row, unsigned width)
{
    uint64_t mask = 0;
    for (unsigned k = 0; k < width; ++k)
    {
        uint8_t c, r;
        if (!wrapCellOf(column, row, width, k, &c, &r))
        {
            return 0;
        }
        mask |= uint64_t(1) << (r * kGridColumns + c);
    }
    return mask;
}

// Identifiers. Identity is never a position (D-013).
using ModuleId = uint16_t; // 0 is invalid; allocated monotonically, never reused in a patch session
using PortKey = uint16_t;  // semantic port identity, declared by the module type
using ValueKey = uint16_t; // semantic parameter/option identity, declared by the module type

inline constexpr ModuleId kInvalidModuleId = 0;

struct ModuleTypeRef
{
    uint16_t typeId = 0;
    uint16_t typeVersion = 0;
};

enum class ValueKind : uint8_t
{
    kParameter = 0,
    kOption = 1
};

struct ValueSlot
{
    ValueKey key = 0;
    ValueKind kind = ValueKind::kParameter;
    float value = 0.0f;
};

// Graph content of one module instance (no position: see LayoutEntry).
struct ModuleRecord
{
    ModuleId id = kInvalidModuleId;
    ModuleTypeRef type{};
    uint8_t slotCount = 0;
    ValueSlot slots[kMaxValueSlots];
};

inline constexpr uint8_t kConnectionDormant = 0x01; // flag only; no behaviour in this step (Q-M7)

struct ConnectionRecord
{
    ModuleId srcModule = kInvalidModuleId;
    PortKey srcPort = 0;
    ModuleId dstModule = kInvalidModuleId;
    PortKey dstPort = 0;
    float strength = 0.0f; // gain in volts: 1.00 V = unity, up to +-10.00 V (10x);  // no implicit default: callers set it explicitly (also keeps the pool all-zero for .bss)
    uint8_t flags = 0;
};

// Presentation metadata, kept apart from the graph (D-016: moving changes layout only).
struct LayoutEntry
{
    ModuleId id = kInvalidModuleId;
    uint8_t page = 0;
    uint8_t column = 0; // origin cell
    uint8_t row = 0;
};

struct PageRecord
{
    char name[kPageNameCapacity] = {};
    uint32_t displayColorRgb = 0; // display-only (D-022); no editing operation yet
};

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_MODEL_TYPES_H_ */
