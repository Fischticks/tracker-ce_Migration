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

// How a parameter's 0..1 normalised position maps to its value. Connections add CV to the
// normalised position (ZOIA behaviour), so the law decides how a CV swing is heard.
enum class ValueLaw : uint8_t
{
    kLinear = 0,
    kExp = 1 // min * (max/min)^n; min must be > 0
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
    ValueLaw law = ValueLaw::kLinear;
    // Options only: the name shown in the parameter list (parameters use their block's label).
    const char* name = nullptr;
    // Exponential parameters only: octaves moved per 1.0 of CV (0 = the CV sweeps the whole range).
    // 10 gives the 1 V/oct convention over a 10 V range (0.1 CV per octave, 12 semitones = 0.1).
    float cvOctaves = 0.0f;
    // Options only: the value is a MIDI note number (0..127) shown as a note name (C4 = 60).
    bool noteName = false;
    // Options only: shown as the plain integer (for example a MIDI controller number).
    bool numeric = false;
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
    // Parameter blocks only: the input port that lets a connection drive this parameter (as on
    // the ZOIA, a parameter block is also a CV input), or 0 for none. The port is declared in the
    // module's ports[] like any other input.
    uint16_t cvPort = 0;
    // Option-dependent layout (as on the ZOIA, where options switch optional blocks on and off):
    // when optionKey != 0 the block exists only while that option's value v satisfies
    // (optionMask >> v) & 1. Blocks keep their descriptor index as identity; the grid position of a
    // block is its ordinal among the blocks that currently exist.
    ValueKey optionKey = 0;
    uint32_t optionMask = 0;
    // An optional second condition, ANDed with the first (e.g. a mixer's right input exists only
    // for a stereo mixer with enough channels).
    ValueKey optionKey2 = 0;
    uint32_t optionMask2 = 0;
};

// True when a connection can end on this block (an input block, or a parameter with a CV port).
inline bool blockIsDestination(const BlockDescriptor& b)
{
    return b.role == BlockRole::kInput || (b.role == BlockRole::kParameter && b.cvPort != 0);
}
inline bool blockIsSource(const BlockDescriptor& b) { return b.role == BlockRole::kOutput; }
// The port a connection uses on this block (0 for a plain parameter).
inline uint16_t blockPort(const BlockDescriptor& b)
{
    return b.role == BlockRole::kParameter ? b.cvPort : b.key;
}

struct ModuleTypeDescriptor
{
    uint16_t typeId;
    uint16_t typeVersion;
    const char* name;
    // Number of blocks in the descriptor = the widest layout. The blocks a module instance actually
    // shows depend on its options (see BlockDescriptor::optionKey); use presentBlockCount().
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

// The chooser lists the catalog by category, as the ZOIA does (Interface, Analysis, Audio, CV, Effects), and
// alphabetically inside a category. Positions are display positions; catalogAt() keeps the registry order.
enum class ModuleCategory : uint8_t
{
    kInterface,
    kAnalysis,
    kAudio,
    kCv,
    kEffects,
    kCount
};
const char* categoryName(ModuleCategory category);
ModuleCategory categoryOf(uint16_t typeId);
const ModuleTypeDescriptor* catalogDisplayAt(uint8_t position);
uint8_t catalogDisplayPosition(uint8_t registryIndex);        // where catalogAt(registryIndex) is listed
ModuleCategory catalogDisplayCategory(uint8_t position);
uint8_t categoryFirstPosition(ModuleCategory category);       // first listed position of a category

// Index of the block that carries `port` (including a parameter's CV port) / `value`, or -1.
int findBlockForPort(const ModuleTypeDescriptor& type, PortKey port);
int findBlockForValue(const ModuleTypeDescriptor& type, ValueKey value);

// Registry self-consistency (each block names an existing port/value of the right direction/kind,
// blockCount matches, every port is reachable through a block). Used by host tests.
bool validateRegistry();

// Enumeration for placement UIs: types are indexed 0..moduleTypeCount()-1 in registry order.
uint8_t moduleTypeCount();
const ModuleTypeDescriptor* moduleTypeAt(uint8_t index);

// ---- option-dependent layout. `rec` may be null, meaning "a new module with default options".
// Option values are read as the nearest integer.
float recordValue(const ModuleRecord* rec, const ModuleTypeDescriptor& type, ValueKey key);
bool blockPresent(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t block);
uint8_t presentBlockCount(const ModuleRecord* rec, const ModuleTypeDescriptor& type);
// Ordinal of a present block among the present blocks (its grid column offset), or -1 if absent.
int blockOrdinal(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t block);
// Descriptor index of the present block with the given ordinal, or -1.
int blockAtOrdinal(const ModuleRecord* rec, const ModuleTypeDescriptor& type, uint8_t ordinal);
// True when `port` is carried by a block that currently exists.
bool portPresent(const ModuleRecord* rec, const ModuleTypeDescriptor& type, PortKey port);
// True when changing option `key` can add or remove blocks.
bool optionAffectsLayout(const ModuleTypeDescriptor& type, ValueKey key);

const PortDescriptor* findPort(const ModuleTypeDescriptor& type, PortKey key);
const ValueDescriptor* findValue(const ModuleTypeDescriptor& type, ValueKey key);
// Ordinal of `port` among the type's ports of the same direction, in ports[] order, or -1.
int portOrdinal(const ModuleTypeDescriptor& type, PortKey port);
// Normalised position (0..1) of a parameter value and back, following the descriptor's law.
float valueToNorm(const ValueDescriptor& v, float value);
float normToValue(const ValueDescriptor& v, float norm);

} // namespace modular::model

#endif // MODULAR_INSTRUMENT
#endif /* MODULAR_MODULE_REGISTRY_H_ */
