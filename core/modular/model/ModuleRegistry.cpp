#include "ModuleRegistry.h"

#ifdef MODULAR_INSTRUMENT

namespace modular::model
{

namespace
{

// TEST descriptors only. Keys are semantic and stable; they are not positions.
constexpr PortDescriptor kSourcePorts[] = { { 1, PortDirection::kOutput } };
constexpr ValueDescriptor kSourceValues[] = { { 1, ValueKind::kParameter, 1.0f } };

constexpr PortDescriptor kGainPorts[] = { { 1, PortDirection::kInput },
                                          { 2, PortDirection::kOutput } };
constexpr ValueDescriptor kGainValues[] = { { 1, ValueKind::kParameter, 1.0f },
                                            { 2, ValueKind::kOption, 0.0f } };

constexpr PortDescriptor kSinkPorts[] = { { 1, PortDirection::kInput } };

constexpr PortDescriptor kWidePorts[] = { { 1, PortDirection::kInput },
                                          { 2, PortDirection::kOutput } };

constexpr ModuleTypeDescriptor kTypes[] = {
    { kTestTypeSource, 1, "test.source", 1, 1, kSourcePorts, 1, kSourceValues },
    { kTestTypeGain, 1, "test.gain", 2, 2, kGainPorts, 2, kGainValues },
    { kTestTypeSink, 1, "test.sink", 1, 1, kSinkPorts, 0, nullptr },
    { kTestTypeWide, 1, "test.wide", 4, 2, kWidePorts, 0, nullptr },
};

} // namespace

uint8_t moduleTypeCount()
{
    return static_cast<uint8_t>(sizeof(kTypes) / sizeof(kTypes[0]));
}

const ModuleTypeDescriptor* moduleTypeAt(uint8_t index)
{
    return (index < moduleTypeCount()) ? &kTypes[index] : nullptr;
}

const ModuleTypeDescriptor* findModuleType(ModuleTypeRef ref)
{
    for (const ModuleTypeDescriptor& t : kTypes)
    {
        if (t.typeId == ref.typeId)
        {
            return (t.typeVersion == ref.typeVersion) ? &t : nullptr;
        }
    }
    return nullptr;
}

const PortDescriptor* findPort(const ModuleTypeDescriptor& type, PortKey key)
{
    for (uint8_t i = 0; i < type.portCount; ++i)
    {
        if (type.ports[i].key == key)
        {
            return &type.ports[i];
        }
    }
    return nullptr;
}

const ValueDescriptor* findValue(const ModuleTypeDescriptor& type, ValueKey key)
{
    for (uint8_t i = 0; i < type.valueCount; ++i)
    {
        if (type.values[i].key == key)
        {
            return &type.values[i];
        }
    }
    return nullptr;
}

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
