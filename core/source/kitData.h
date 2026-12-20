#ifndef KIT_DATA_H_
#define KIT_DATA_H_

// Instrument Kit data model and trigger resolution (MOD_INSTRUMENT_KITS).
//
// 8 kits per project, 16 members per kit. Accepted design (Instrument_Kits Design_Decisions):
//  - IK-D29: an unused kit has NO type; the first instrument assignment establishes Sample / MIDI / Synth.
//  - IK-D30: Sample assignment may create a default Note; MIDI and Synth assignment do not; the Synth
//            assignment is kit-level (shared by all 16 members).
//  - IK-D31: a member is Note / FX-only / empty; a Note without an explicit instrument uses the currently
//            selected Tracker instrument; Velocity is a Note attribute.
//  - IK-D49: incomplete members are triggered as stored; without a Note no sound is heard.
//  - IK-D51: ONE trigger-resolution entry point (kits::trigger) feeds Audition, Step Recording and
//            Realtime Recording; each mode keeps its own downstream behaviour.
//
// This file has no firmware dependencies so the host tests can compile it.

#include <stddef.h>
#include <stdint.h>

namespace kits
{
constexpr uint8_t kKitCount = 8;
constexpr uint8_t kMemberCount = 16;
constexpr uint8_t kBankSize = 8; // members per physical bank (8 hardware buttons)

enum KitType : uint8_t
{
    kTypeNone = 0, // unused kit: no type (IK-D29)
    kTypeSample = 1,
    kTypeMidi = 2,
    kTypeSynth = 3,
    kTypeCount
};

// Member field presence flags. A cleared flag means "not assigned".
enum MemberFlags : uint8_t
{
    kHasNote = 1 << 0,
    kHasInstrument = 1 << 1, // explicit member instrument; ignored for Synth kits (the kit owns it)
    kHasVelocity = 1 << 2,
    kHasFx1 = 1 << 3, // displayed FX1 (stored in step->fx[1])
    kHasFx2 = 1 << 4, // displayed FX2 (stored in step->fx[0])
    kMemberFlagsMask = 0x1F
};

struct Member
{
    uint8_t flags;
    uint8_t note;       // 0..127
    uint8_t instrument; // global instrument index
    uint8_t velocity;   // 0..127
    uint8_t fxType[2];  // [0] = displayed FX1, [1] = displayed FX2
    uint8_t fxValue[2];
};
static_assert(sizeof(Member) == 8, "kit member layout");

enum KitFlags : uint8_t
{
    kKitHasSynth = 1 << 0, // synthInstrument is assigned (Synth kits)
    kKitFlagsMask = 0x01
};

struct Kit
{
    uint8_t type; // KitType
    uint8_t flags;
    uint8_t synthInstrument; // global instrument index of the kit's shared synth instrument
    uint8_t reserved;
    Member members[kMemberCount];
};
static_assert(sizeof(Kit) == 4 + 16 * 8, "kit layout");

// Sidecar file: header + kKitCount kits. Version 2: type byte 0 now means "no type" (version 1 stored
// Sample as 0; no version-1 file was ever released, so version 1 is rejected rather than migrated).
constexpr char kFileId[4] = { 'K', 'I', 'T', 'S' };
constexpr uint16_t kFileVersion = 2;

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
    kLayerBank1 = 0, // members 1-8
    kLayerBank2,     // members 9-16 (Shift held)
    kLayerKitSelect, // buttons select kits 1-8 (Instrument held)
    kLayerChord,     // Shift + Instrument: reserved for the Kit Editor gesture, the 8 buttons are inert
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

// ---- Resolved trigger ----------------------------------------------------------------------------
// Everything a downstream mode needs, resolved once from the stored kit/member. Unset optional fields
// stay unset (hasVelocity / hasFx false); nothing is invented in storage.
struct Trigger
{
    uint8_t kit;
    uint8_t member;
    int16_t eventId; // unique per (kit, member), independent of the instrument index

    bool hasAnyData; // the member stores at least one field
    bool hasNote;
    uint8_t note;

    bool instrumentResolved;     // false: a Note exists but no instrument can be determined (see resolve())
    bool instrumentFromTracker;  // the instrument is the currently selected Tracker instrument
    uint8_t instrument;

    bool hasVelocity;
    uint8_t velocity;
    bool hasFx[2]; // [0] = displayed FX1, [1] = displayed FX2
    uint8_t fxType[2];
    uint8_t fxValue[2];
};

enum ResolveResult : uint8_t
{
    kResolveOk = 0,        // Note present and instrument resolved: can sound
    kResolveNoNote,        // stored data (maybe FX-only) but no Note: nothing sounds (IK-D49)
    kResolveEmptyMember,   // nothing stored at all
    kResolveSynthUnassigned // Note present, Synth kit, but no shared Synth assigned (see docs)
};

// Event identity range. Existing sources are pads 0..47 and MIDI note+100 (100..227).
constexpr int16_t kEventIdBase = 1000;
inline int16_t eventId(uint8_t kit, uint8_t member)
{
    return static_cast<int16_t>(kEventIdBase + kit * kMemberCount + member);
}

// ---- Step event (what a Kit trigger writes as a Pattern step) -----------------------------------
// Fields are indexed by STEP slot: slot 0 = step->fx[0] = displayed FX2, slot 1 = step->fx[1] =
// displayed FX1. Anything the member does not store is absent (the caller starts from an empty step),
// so a replacement never keeps stale destination fields.
struct StepEvent
{
    uint8_t note;
    uint8_t instrument;
    bool hasVelocity;
    uint8_t velocity;
    bool fxSet[2];
    uint8_t fxType[2];
    uint8_t fxValue[2];
};
StepEvent toStepEvent(const Trigger& t);

// ---- Held-event table (eight physical buttons) ---------------------------------------------------
// A press stores the resolved Trigger; a release returns exactly that Trigger, whatever the active kit,
// layer or modifiers are by then. cutOffAll() closes every held event at once (kit switch, IK-D43) and
// leaves nothing behind, so a late physical release finds no entry and cannot stop a newer event.
class HeldTable
{
  public:
    bool press(uint8_t button, const Trigger& t);
    bool release(uint8_t button, Trigger& out); // false when nothing is held on that button
    uint8_t cutOffAll(Trigger* out);            // fills up to kBankSize triggers, returns the count
    bool isActive(uint8_t button) const { return button < kBankSize && active[button]; }

  private:
    bool active[kBankSize] = {};
    Trigger trigger[kBankSize] = {};
};

// ---- Kit Editor shell navigation (pure) ---------------------------------------------------------
enum Focus : uint8_t
{
    kFocusPad = 0, // Pad Select
    kFocusKit      // Kit Select
};

enum EditorAction : uint8_t
{
    kActAudition = 0,
    kActPadSelect,
    kActKitSelect,
    kActReserved, // Pad Name, Kit Name, Kit Import, Kit Export: visible but inactive
    kActBack,
    kActNone
};

// Physical function buttons, left to right (IK-D41).
constexpr const char* kEditorLabels[8] = { "Audition", "Pad Select", "Kit Select", "Pad Name",
                                           "Kit Name",  "Kit Import",  "Kit Export", "Back" };
inline EditorAction editorActionFor(uint8_t button)
{
    switch (button)
    {
        case 0: return kActAudition;
        case 1: return kActPadSelect;
        case 2: return kActKitSelect;
        case 3:
        case 4:
        case 5:
        case 6: return kActReserved;
        case 7: return kActBack;
        default: return kActNone;
    }
}

enum Arrow : uint8_t
{
    kArrowLeft = 0,
    kArrowRight,
    kArrowUp,
    kArrowDown
};

struct EditorNav
{
    uint8_t kit = 0;
    uint8_t pad = 0;
    Focus focus = kFocusPad;

    // Per-Kit selected Pad history. Kit Mode pad presses and Kit Editor navigation both
    // update this so the editor opens on the most recently selected member for that Kit.
    // Performance Mode's own re-entry rule remains separately tracked by lastPlayed[].
    // Zero means that no member has yet been selected for this Kit.
    uint8_t lastSelectedPadPlus1[kKitCount] = {};

    // Performance Mode: select the last-played member, or Pad 1 when none has played.
    void enter(uint8_t lastPlayedPlus1) { pad = lastPlayedPlus1 ? lastPlayedPlus1 - 1 : 0; }

    // Kit Editor: restore this Kit's remembered Pad and always enter with Pad Select focused.
    void enterEditor()
    {
        focus = kFocusPad;
        pad = lastSelectedPadPlus1[kit] ? lastSelectedPadPlus1[kit] - 1 : 0;
    }

    // Focus is exclusive; changing it never changes either grid's selection.
    void setFocus(Focus f) { focus = f; }

    // Performance Mode kit changes always begin on Pad 1 (IK-D44).
    void selectKit(uint8_t k)
    {
        if (k < kKitCount && k != kit)
        {
            kit = k;
            pad = 0;
        }
    }

    // Kit Editor kit changes restore that Kit's own previous editor Pad selection.
    void selectKitEditor(uint8_t k)
    {
        if (k < kKitCount && k != kit)
        {
            lastSelectedPadPlus1[kit] = pad + 1;
            kit = k;
            pad = lastSelectedPadPlus1[kit] ? lastSelectedPadPlus1[kit] - 1 : 0;
        }
    }

    void selectPad(uint8_t p)
    {
        if (p < kMemberCount)
        {
            pad = p;
            lastSelectedPadPlus1[kit] = p + 1;
        }
    }

    void move(Arrow a)
    {
        if (focus == kFocusKit)
        {
            if (a == kArrowLeft && kit > 0) selectKitEditor(kit - 1);
            else if (a == kArrowRight) selectKitEditor(kit + 1);
        }
        else
        {
            if (a == kArrowLeft && pad > 0) selectPad(pad - 1);
            else if (a == kArrowRight && pad + 1 < kMemberCount) selectPad(pad + 1);
            else if (a == kArrowUp && pad >= kBankSize) selectPad(pad - kBankSize);
            else if (a == kArrowDown && pad < kBankSize) selectPad(pad + kBankSize);
        }
    }
};

// ---- Member visual / data state (IK-D31) ---------------------------------------------------------
enum MemberState : uint8_t
{
    kMemberEmpty = 0, // neither Note nor FX
    kMemberFxOnly,    // one or more FX, no Note
    kMemberNote       // has a Note (with or without FX)
};

// ---- Store ---------------------------------------------------------------------------------------
void reset();                       // every kit unused (no type), no members
Kit& kit(uint8_t index);            // index is clamped
const Kit& kitConst(uint8_t index); // index is clamped
bool isUnused(const Kit& k);        // no type, no synth, no member data
bool anyData();                     // any kit in use
void resetKit(uint8_t index);       // delete: returns the slot to unused / untyped

// Persistence tracking. Compares the live store with an exact copy of what last reached storage,
// so any mutation path is detected without instrumenting every editor operation.
void markPersisted();                // the live store is now what storage holds
void markPersistenceUnknown();       // storage may differ from the live store (forces a write)
bool hasUnpersistedChanges();        // live store differs from the last persisted copy, or unknown
void clearMember(uint8_t kitIndex, uint8_t member); // clear one complete Pad/member
MemberState memberState(uint8_t kitIndex, uint8_t member);

// Instrument assignment (data layer for the future editor; not wired to any UI yet).
enum AssignResult : uint8_t
{
    kAssignOk = 0,
    kAssignTypeMismatch, // the kit already has another type (IK-D29)
    kAssignBadArgument
};
// instrumentType must be kTypeSample / kTypeMidi / kTypeSynth. defaultNote is used only for Sample
// assignments to a member without a Note (IK-D30). The first assignment sets the kit type.
AssignResult assignInstrument(uint8_t kitIndex,
                              uint8_t member,
                              uint8_t instrument,
                              KitType instrumentType,
                              uint8_t defaultNote,
                              uint8_t instrumentLimit = 128);

// Safe member mutation API used by Kit Editor controls. Displayed FX slot 0 is FX1,
// slot 1 is FX2. Note and Velocity use Tracker's 0..127 range; FX type 0 means unset.
enum MutationResult : uint8_t
{
    kMutationOk = 0,
    kMutationBadArgument,
    kMutationNoNote
};
MutationResult setNote(uint8_t kitIndex, uint8_t member, uint8_t note);
MutationResult clearNote(uint8_t kitIndex, uint8_t member);
MutationResult setVelocity(uint8_t kitIndex, uint8_t member, uint8_t velocity);
MutationResult clearVelocity(uint8_t kitIndex, uint8_t member);
MutationResult setFx(uint8_t kitIndex, uint8_t member, uint8_t displayedSlot, uint8_t fxType, uint8_t fxValue);
MutationResult clearFx(uint8_t kitIndex, uint8_t member, uint8_t displayedSlot);

// ---- The single trigger-resolution entry point (IK-D51) -----------------------------------------
// Resolves kit/member into a Trigger. `out` is always fully written.
//   no Note                          -> kResolveNoNote (or kResolveEmptyMember when nothing is stored)
//   Note, explicit instrument        -> that instrument
//   Note, no explicit instrument     -> currentTrackerInstrument (IK-D31)
//   Note, Synth kit                  -> the shared Synth; unassigned -> kResolveSynthUnassigned
ResolveResult resolve(uint8_t kitIndex, uint8_t member, uint8_t currentTrackerInstrument, Trigger& out);

enum Mode : uint8_t
{
    kModeAudition = 0,
    kModeStepRecording,
    kModeRealtimeRecording
};

// Downstream, mode-specific behaviour. kits::trigger() resolves once and hands the SAME Trigger to the
// sink method of the active mode. A member that cannot sound (no Note / unresolved instrument) reaches no sink.
struct ModeSink
{
    virtual void audition(const Trigger& t) = 0;
    virtual void stepRecord(const Trigger& t) = 0;
    virtual void realtimeRecord(const Trigger& t) = 0;

  protected:
    ~ModeSink() = default; // never deleted through the interface
};

ResolveResult trigger(uint8_t kitIndex,
                      uint8_t member,
                      uint8_t currentTrackerInstrument,
                      Mode mode,
                      ModeSink& sink,
                      Trigger* resolved = nullptr);

// Sanitise unknown/out-of-range data after loading. instrumentLimit is the exclusive upper bound of
// valid instrument indices.
void sanitize(uint8_t instrumentLimit);

// (De)serialisation of the sidecar image. load() fails (and leaves the store untouched) for a wrong
// id, version, size or checksum.
void buildImage(FileImage& image);
bool loadImage(const FileImage& image, uint8_t instrumentLimit);
} // namespace kits

#endif // KIT_DATA_H_
