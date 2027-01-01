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
