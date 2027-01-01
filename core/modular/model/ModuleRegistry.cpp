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
constexpr const char* kGainChoices[] = { "A", "B" };
constexpr ValueDescriptor kGainValues[] = {
    { 1, ValueKind::kParameter, 1.0f },
    { 2, ValueKind::kOption, 0.0f, 0.0f, 1.0f, 1.0f, kGainChoices, 2, "" } };

constexpr PortDescriptor kSinkPorts[] = { { 1, PortDirection::kInput } };

constexpr PortDescriptor kWidePorts[] = { { 1, PortDirection::kInput },
                                          { 2, PortDirection::kOutput },
                                          { 3, PortDirection::kInput },
                                          { 4, PortDirection::kOutput } };
constexpr BlockDescriptor kWideBlocks[] = { { "In 1", BlockRole::kInput, 1 },
                                            { "Out 1", BlockRole::kOutput, 2 },
                                            { "In 2", BlockRole::kInput, 3 },
                                            { "Out 2", BlockRole::kOutput, 4 } };

constexpr BlockDescriptor kSourceBlocks[] = { { "Out", BlockRole::kOutput, 1 } };
constexpr BlockDescriptor kGainBlocks[] = { { "In", BlockRole::kInput, 1 },
                                            { "Out", BlockRole::kOutput, 2 } };
constexpr BlockDescriptor kSinkBlocks[] = { { "In", BlockRole::kInput, 1 } };

// Real catalog (Stage 3): a few representative modules to prove the block model. Descriptors only;
// no signal processing exists yet. Keys are semantic and stable.
constexpr const char* kWaveChoices[] = { "Sine", "Tri", "Saw", "Square" };
constexpr const char* kShapeChoices[] = { "Sine", "Tri", "Saw", "S&H" };
constexpr const char* kFilterChoices[] = { "LP", "HP", "BP" };

constexpr PortDescriptor kOscPorts[] = { { 1, PortDirection::kInput }, { 2, PortDirection::kOutput } };
constexpr ValueDescriptor kOscValues[] = {
    { 1, ValueKind::kParameter, 440.0f, 20.0f, 2000.0f, 1.0f, nullptr, 0, "Hz" },
    { 2, ValueKind::kParameter, 80.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%" },
    { 3, ValueKind::kOption, 0.0f, 0.0f, 3.0f, 1.0f, kWaveChoices, 4, "" },
};
constexpr BlockDescriptor kOscBlocks[] = { { "FM In", BlockRole::kInput, 1 },
                                           { "Freq", BlockRole::kParameter, 1 },
                                           { "Level", BlockRole::kParameter, 2 },
                                           { "Wave", BlockRole::kParameter, 3 },
                                           { "Out", BlockRole::kOutput, 2 } };

constexpr PortDescriptor kLfoPorts[] = { { 1, PortDirection::kOutput } };
constexpr ValueDescriptor kLfoValues[] = {
    { 1, ValueKind::kParameter, 1.0f, 0.01f, 20.0f, 0.01f, nullptr, 0, "Hz" },
    { 2, ValueKind::kParameter, 100.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%" },
    { 3, ValueKind::kOption, 0.0f, 0.0f, 3.0f, 1.0f, kShapeChoices, 4, "" },
};
constexpr BlockDescriptor kLfoBlocks[] = { { "Rate", BlockRole::kParameter, 1 },
                                           { "Depth", BlockRole::kParameter, 2 },
                                           { "Shape", BlockRole::kParameter, 3 },
                                           { "Out", BlockRole::kOutput, 1 } };

constexpr PortDescriptor kFilterPorts[] = { { 1, PortDirection::kInput },
                                            { 2, PortDirection::kInput },
                                            { 3, PortDirection::kOutput } };
constexpr ValueDescriptor kFilterValues[] = {
    { 1, ValueKind::kParameter, 2000.0f, 20.0f, 20000.0f, 10.0f, nullptr, 0, "Hz" },
    { 2, ValueKind::kParameter, 10.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%" },
    { 3, ValueKind::kOption, 0.0f, 0.0f, 2.0f, 1.0f, kFilterChoices, 3, "" },
};
constexpr BlockDescriptor kFilterBlocks[] = { { "In", BlockRole::kInput, 1 },
                                              { "Cutoff", BlockRole::kParameter, 1 },
                                              { "CV In", BlockRole::kInput, 2 },
                                              { "Reso", BlockRole::kParameter, 2 },
                                              { "Type", BlockRole::kParameter, 3 },
                                              { "Out", BlockRole::kOutput, 3 } };

constexpr PortDescriptor kOutputPorts[] = { { 1, PortDirection::kInput } };
constexpr ValueDescriptor kOutputValues[] = {
    { 1, ValueKind::kParameter, 80.0f, 0.0f, 100.0f, 1.0f, nullptr, 0, "%" },
};
constexpr BlockDescriptor kOutputBlocks[] = { { "In", BlockRole::kInput, 1 },
                                              { "Level", BlockRole::kParameter, 1 } };

constexpr uint16_t kTypeOsc = 1, kTypeLfo = 2, kTypeFilter = 3, kTypeOutput = 4;

// Real types first, then the test descriptors. The UI catalog is the leading run of real types.
constexpr ModuleTypeDescriptor kTypes[] = {
    { kTypeOsc, 1, "Osc", 5, 2, kOscPorts, 3, kOscValues, kOscBlocks },
    { kTypeLfo, 1, "LFO", 4, 1, kLfoPorts, 3, kLfoValues, kLfoBlocks },
    { kTypeFilter, 1, "Filter", 6, 3, kFilterPorts, 3, kFilterValues, kFilterBlocks },
    { kTypeOutput, 1, "Output", 2, 1, kOutputPorts, 1, kOutputValues, kOutputBlocks },
    { kTestTypeSource, 1, "test.source", 1, 1, kSourcePorts, 1, kSourceValues, kSourceBlocks },
    { kTestTypeGain, 1, "test.gain", 2, 2, kGainPorts, 2, kGainValues, kGainBlocks },
    { kTestTypeSink, 1, "test.sink", 1, 1, kSinkPorts, 0, nullptr, kSinkBlocks },
    { kTestTypeWide, 1, "test.wide", 4, 4, kWidePorts, 0, nullptr, kWideBlocks },
};

} // namespace

uint8_t catalogCount()
{
    uint8_t n = 0;
    while (n < moduleTypeCount() && !isTestType(kTypes[n].typeId))
    {
        ++n;
    }
    return n;
}

const ModuleTypeDescriptor* catalogAt(uint8_t index)
{
    return (index < catalogCount()) ? &kTypes[index] : nullptr;
}

int findBlockForPort(const ModuleTypeDescriptor& type, PortKey port)
{
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (type.blocks[i].role != BlockRole::kParameter && type.blocks[i].key == port)
        {
            return i;
        }
    }
    return -1;
}

int findBlockForValue(const ModuleTypeDescriptor& type, ValueKey value)
{
    for (uint8_t i = 0; i < type.blockCount; ++i)
    {
        if (type.blocks[i].role == BlockRole::kParameter && type.blocks[i].key == value)
        {
            return i;
        }
    }
    return -1;
}

bool validateRegistry()
{
    for (const ModuleTypeDescriptor& t : kTypes)
    {
        if (t.blocks == nullptr || t.blockCount == 0)
        {
            return false;
        }
        for (uint8_t i = 0; i < t.blockCount; ++i)
        {
            const BlockDescriptor& b = t.blocks[i];
            if (b.label == nullptr)
            {
                return false;
            }
            if (b.role == BlockRole::kParameter)
            {
                if (findValue(t, b.key) == nullptr || findBlockForValue(t, b.key) != i)
                {
                    return false;
                }
            }
            else
            {
                const PortDescriptor* p = findPort(t, b.key);
                PortDirection want =
                  (b.role == BlockRole::kInput) ? PortDirection::kInput : PortDirection::kOutput;
                if (p == nullptr || p->direction != want || findBlockForPort(t, b.key) != i)
                {
                    return false;
                }
            }
        }
        for (uint8_t i = 0; i < t.portCount; ++i)
        {
            if (findBlockForPort(t, t.ports[i].key) < 0)
            {
                return false;
            }
        }
        for (uint8_t i = 0; i < t.valueCount; ++i)
        {
            const ValueDescriptor& v = t.values[i];
            if (v.kind == ValueKind::kOption && (v.choices == nullptr || v.choiceCount == 0))
            {
                return false;
            }
            if (!(v.minValue <= v.defaultValue && v.defaultValue <= v.maxValue))
            {
                return false;
            }
        }
    }
    return true;
}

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
