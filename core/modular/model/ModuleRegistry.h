#ifndef MODULAR_MODULE_REGISTRY_H_
#define MODULAR_MODULE_REGISTRY_H_

// Module type registry interface. Round 1 contains only clearly identified TEST descriptors
// (type ids 0xFF01..0xFF04); there is no real module catalog yet (Q-M8).
#ifdef MODULAR_INSTRUMENT

#include "ModelTypes.h"

namespace modular::model
{

enum class PortDirection : uint8_t
{
    kInput = 0,
    kOutput = 1
};

struct PortDescriptor
{
    PortKey key;
    PortDirection direction;
};

struct ValueDescriptor
{
    ValueKey key;
    ValueKind kind;
    float defaultValue;
    // Editing metadata (used by the patcher UI; the model itself only rejects NaN).
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float step = 0.01f;
    // Options only: display names for minValue..maxValue (choiceCount entries), else null.
    const char* const* choices = nullptr;
    uint8_t choiceCount = 0;
    const char* unit = "";
};

// A module is a row of independently selectable blocks (D-020). Each block is one function or
// parameter of the module: a parameter block edits a value, an input/output block is the
// connection point of a port. Connections attach to blocks; the model stores them as port keys.
enum class BlockRole : uint8_t
{
    kParameter = 0, // key is a ValueKey
    kInput = 1,     // key is a PortKey (direction kInput)
    kOutput = 2     // key is a PortKey (direction kOutput)
};

struct BlockDescriptor
{
    const char* label; // short, shown on the block (<= 7 characters)
    BlockRole role;
    uint16_t key;
};

struct ModuleTypeDescriptor
{
    uint16_t typeId;
    uint16_t typeVersion;
    const char* name;
    // Number of grid blocks the module occupies. Fixed per type in this step; later it may depend
    // on options.
    uint8_t blockCount;
    uint8_t portCount;
    const PortDescriptor* ports;
    uint8_t valueCount;
    const ValueDescriptor* values;
    // blockCount entries, in grid order (left to right from the module's origin cell).
    const BlockDescriptor* blocks = nullptr;
};

inline constexpr uint16_t kTestTypeSource = 0xFF01; // 1 block, 1 output
inline constexpr uint16_t kTestTypeGain = 0xFF02;   // 2 blocks, 1 input, 1 output
inline constexpr uint16_t kTestTypeSink = 0xFF03;   // 1 block, 1 input
inline constexpr uint16_t kTestTypeWide = 0xFF04;   // 4 blocks, 1 input, 1 output

// Returns the descriptor for a type reference, or nullptr if unknown (including version mismatch).
const ModuleTypeDescriptor* findModuleType(ModuleTypeRef ref);

// Types the patcher UI offers for placement: real module types, not the 0xFF.. test descriptors.
inline bool isTestType(uint16_t typeId) { return typeId >= 0xFF00; }
uint8_t catalogCount();
const ModuleTypeDescriptor* catalogAt(uint8_t index);

// Index of the block that carries `port` / `value`, or -1.
int findBlockForPort(const ModuleTypeDescriptor& type, PortKey port);
int findBlockForValue(const ModuleTypeDescriptor& type, ValueKey value);

// Registry self-consistency (each block names an existing port/value of the right direction/kind,
// blockCount matches, every port is reachable through a block). Used by host tests.
bool validateRegistry();

// Enumeration for placement UIs: types are indexed 0..moduleTypeCount()-1 in registry order.
uint8_t moduleTypeCount();
const ModuleTypeDescriptor* moduleTypeAt(uint8_t index);

const PortDescriptor* findPort(const ModuleTypeDescriptor& type, PortKey key);
const ValueDescriptor* findValue(const ModuleTypeDescriptor& type, ValueKey key);

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_MODULE_REGISTRY_H_ */
