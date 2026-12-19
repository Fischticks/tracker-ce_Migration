#ifndef KIT_DATA_H_
#define KIT_DATA_H_

// Instrument Kit data model (MOD_INSTRUMENT_KITS).
//
// 8 kits per project, 16 members per kit. A kit has a type (Sample, MIDI or Synth). Every member
// field is individually optional: a member may be empty or partially configured and nothing is
// ever filled in behind the user's back. The Kit Editor is not part of this module; the data layer
// only stores, validates and (de)serialises what the editor will later produce.
//
// This file deliberately has no firmware dependencies so it can be compiled by the host tests.

#include <stddef.h>
#include <stdint.h>

namespace kits
{
constexpr uint8_t kKitCount = 8;
constexpr uint8_t kMemberCount = 16;
constexpr uint8_t kBankSize = 8; // members per physical bank (8 hardware buttons)

enum KitType : uint8_t
{
    kTypeSample = 0, // default type of a never-configured kit
    kTypeMidi = 1,
    kTypeSynth = 2,
    kTypeCount
};

// Member field presence flags. A cleared flag means "not assigned".
enum MemberFlags : uint8_t
{
    kHasNote = 1 << 0,
    kHasInstrument = 1 << 1, // ignored for Synth kits (the kit owns the instrument)
    kHasVelocity = 1 << 2,
    kHasFx1 = 1 << 3, // displayed FX1 (stored in step->fx[1])
    kHasFx2 = 1 << 4, // displayed FX2 (stored in step->fx[0])
    kMemberFlagsMask = 0x1F
};

struct Member
{
    uint8_t flags;
    uint8_t note;       // 0..127
    uint8_t instrument; // global instrument index, Sample/MIDI kits only
    uint8_t velocity;   // 0..127
    uint8_t fxType[2];  // [0] = displayed FX1, [1] = displayed FX2
    uint8_t fxValue[2];
};
static_assert(sizeof(Member) == 8, "kit member layout");

enum KitFlags : uint8_t
{
    kKitInitialized = 1 << 0, // the kit has been selected at least once
    kKitHasSynth = 1 << 1,    // synthInstrument is assigned (Synth kits)
    kKitFlagsMask = 0x03
};

struct Kit
{
    uint8_t type;
    uint8_t flags;
    uint8_t synthInstrument; // global instrument index of the kit's shared synth instrument
    uint8_t reserved;
    Member members[kMemberCount];
};
static_assert(sizeof(Kit) == 4 + 16 * 8, "kit layout");

// Sidecar file: header + kKitCount kits.
constexpr char kFileId[4] = { 'K', 'I', 'T', 'S' };
constexpr uint16_t kFileVersion = 1;

struct FileImage
{
    char id[4];
    uint16_t version;
    uint16_t kitCount;
    uint32_t dataSize; // sizeof(FileImage)
    uint32_t checksum; // simple additive checksum of the kit data
    Kit kit[kKitCount];
};

// ---- Button layer state machine (pure) -----------------------------------------------------------
enum Layer : uint8_t
{
    kLayerBank1 = 0,   // members 1-8
    kLayerBank2,       // members 9-16 (Shift held)
    kLayerKitSelect,   // buttons select kits 1-8 (Instrument held)
    kLayerChord,       // Shift + Instrument: reserved for the Kit Edit chord, the 8 buttons are inert
};

inline Layer layerFor(bool shiftHeld, bool instrumentHeld)
{
    if (shiftHeld && instrumentHeld)
    {
        return kLayerChord;
    }
    if (instrumentHeld)
    {
        return kLayerKitSelect;
    }
    return shiftHeld ? kLayerBank2 : kLayerBank1;
}

// Member index (0..15) a physical button addresses in a layer, or 0xFF when the layer has none.
inline uint8_t memberFor(Layer layer, uint8_t button)
{
    if (button >= kBankSize)
    {
        return 0xFF;
    }
    if (layer == kLayerBank1)
    {
        return button;
    }
    if (layer == kLayerBank2)
    {
        return kBankSize + button;
    }
    return 0xFF;
}

// ---- Resolved trigger: what a physical press means for the sequencer ----------------------------

struct Trigger
{
    bool valid;         // false when the member cannot sound (see reason)
    uint8_t note;
    uint8_t instrument; // resolved global instrument index
    bool hasVelocity;
    uint8_t velocity;
    bool hasFx[2]; // [0] = displayed FX1, [1] = displayed FX2
    uint8_t fxType[2];
    uint8_t fxValue[2];
    int16_t eventId; // unique per (kit, member), independent of the instrument index
};

enum ResolveResult : uint8_t
{
    kResolveOk = 0,
    kResolveEmpty,        // member has no note
    kResolveNoInstrument, // member needs an instrument that is not assigned
};

// Event identity range. Existing sources are pads 0..47 and MIDI note+100 (100..227).
constexpr int16_t kEventIdBase = 1000;
inline int16_t eventId(uint8_t kit, uint8_t member)
{
    return static_cast<int16_t>(kEventIdBase + kit * kMemberCount + member);
}

// ---- Policies for the decisions the specification leaves open (see docs) ------------------------
// A: step entry writes the member's assigned FX over the destination's FX in the same slot;
//    unassigned member FX slots leave the destination untouched.
constexpr bool kStepEntryReplacesAssignedFx = true;
// B: step entry replaces the note and the instrument at the destination; realtime never does.
constexpr bool kStepEntryReplacesNoteInstrument = true;

// ---- Store --------------------------------------------------------------------------------------
void reset();                       // all kits empty, type Sample, not initialised
Kit& kit(uint8_t index);            // index is clamped
const Kit& kitConst(uint8_t index); // index is clamped
bool isEmpty(const Kit& k);         // no assignments and never initialised
bool anyData();                     // any kit initialised or holding assignments

// Resolve a member into a trigger. Never invents an instrument.
ResolveResult resolve(uint8_t kitIndex, uint8_t member, Trigger& out);

// Selecting a kit initialises it without creating member assignments. Returns true when this
// changed stored data (first selection).
bool selectKit(uint8_t kitIndex);

// Sanitise unknown/out-of-range data after loading. instrumentLimit is the exclusive upper bound of
// valid instrument indices.
void sanitize(uint8_t instrumentLimit);

// (De)serialisation of the sidecar image. load() fails (and leaves the store untouched) for a wrong
// id, version, size or checksum.
void buildImage(FileImage& image);
bool loadImage(const FileImage& image, uint8_t instrumentLimit);
} // namespace kits

#endif // KIT_DATA_H_
