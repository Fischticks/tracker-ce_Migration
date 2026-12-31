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
};

inline constexpr uint16_t kTestTypeSource = 0xFF01; // 1 block, 1 output
inline constexpr uint16_t kTestTypeGain = 0xFF02;   // 2 blocks, 1 input, 1 output
inline constexpr uint16_t kTestTypeSink = 0xFF03;   // 1 block, 1 input
inline constexpr uint16_t kTestTypeWide = 0xFF04;   // 4 blocks, 1 input, 1 output

// Returns the descriptor for a type reference, or nullptr if unknown (including version mismatch).
const ModuleTypeDescriptor* findModuleType(ModuleTypeRef ref);

// Enumeration for placement UIs: types are indexed 0..moduleTypeCount()-1 in registry order.
uint8_t moduleTypeCount();
const ModuleTypeDescriptor* moduleTypeAt(uint8_t index);

const PortDescriptor* findPort(const ModuleTypeDescriptor& type, PortKey key);
const ValueDescriptor* findValue(const ModuleTypeDescriptor& type, ValueKey key);

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_MODULE_REGISTRY_H_ */
