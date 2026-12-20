// Host tests for the Instrument Kit data model, trigger resolution and pure state machines.
// Build: g++ -std=c++17 -Wall -Wextra -DMOD_INSTRUMENT_KITS -DKIT_DATA_HOST_TEST -Icore/source
//   tests/host/test_instrumentKits.cpp core/source/kitData.cpp -o /tmp/test_instrumentKits
//
// Scope: everything that lives in kitData (no firmware dependencies). Behaviour that lives inside the
// sequencer or the display (Preview injection, realtime non-destructiveness, Step Quantize, rendering)
// cannot be host-built and is NOT covered here; see docs/migration/instrument-kits.md section 8.
#include "kitData.h"

#include <cstdio>
#include <cstring>
#include <vector>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                     \
    do                                                                       \
    {                                                                        \
        checks++;                                                            \
        if (!(condition))                                                    \
        {                                                                    \
            failures++;                                                      \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); \
        }                                                                    \
    } while (0)

using namespace kits;

static const uint8_t kInstrumentLimit = 67;
static const uint8_t kTrackerInstrument = 9;

struct RecordingSink : ModeSink
{
    std::vector<int> calls; // mode of each call
    std::vector<Trigger> seen;
    void audition(const Trigger& t) override { calls.push_back(kModeAudition); seen.push_back(t); }
    void stepRecord(const Trigger& t) override { calls.push_back(kModeStepRecording); seen.push_back(t); }
    void realtimeRecord(const Trigger& t) override { calls.push_back(kModeRealtimeRecording); seen.push_back(t); }
};

static void setNote(Kit& k, uint8_t m, uint8_t note, uint8_t instrument, bool explicitInstrument)
{
    k.members[m].flags |= kHasNote;
    k.members[m].note = note;
    if (explicitInstrument)
    {
        k.members[m].flags |= kHasInstrument;
        k.members[m].instrument = instrument;
    }
}

int main()
{
    // ---- layer state machine ----
    CHECK(layerFor(false, false) == kLayerBank1);
    CHECK(layerFor(true, false) == kLayerBank2);
    CHECK(layerFor(false, true) == kLayerKitSelect);
    CHECK(layerFor(true, true) == kLayerChord);
    for (uint8_t b = 0; b < 8; b++)
    {
        CHECK(memberFor(kLayerBank1, b) == b);
        CHECK(memberFor(kLayerBank2, b) == 8 + b);
        CHECK(memberFor(kLayerKitSelect, b) == 0xFF);
        CHECK(memberFor(kLayerChord, b) == 0xFF); // both modifiers: buttons are inert
    }
    CHECK(memberFor(kLayerBank1, 8) == 0xFF);

    // ---- IK-D29: an unused kit has no type ----
    reset();
    CHECK(!anyData());
    for (uint8_t k = 0; k < kKitCount; k++)
    {
        CHECK(isUnused(kitConst(k)));
        CHECK(kitConst(k).type == kTypeNone);
        for (uint8_t m = 0; m < kMemberCount; m++)
        {
            CHECK(memberState(k, m) == kMemberEmpty);
            Trigger t;
            CHECK(resolve(k, m, kTrackerInstrument, t) == kResolveEmptyMember);
            CHECK(!t.hasNote && !t.hasAnyData);
        }
    }
    // there is no select/initialise operation any more: nothing a selection could dirty or type
    CHECK(!anyData());

    // ---- first instrument assignment establishes the type ----
    CHECK(assignInstrument(0, 0, 5, kTypeSample, 60) == kAssignOk);
    CHECK(kitConst(0).type == kTypeSample);
    CHECK(kitConst(0).members[0].flags & kHasNote); // IK-D30: Sample creates a default Note
    CHECK(kitConst(0).members[0].note == 60);
    CHECK(assignInstrument(0, 1, 6, kTypeMidi, 60) == kAssignTypeMismatch); // type already Sample
    CHECK(kitConst(0).members[1].flags == 0);

    CHECK(assignInstrument(1, 0, 3, kTypeMidi, 60) == kAssignOk);
    CHECK(kitConst(1).type == kTypeMidi);
    CHECK(!(kitConst(1).members[0].flags & kHasNote)); // MIDI creates no Note
    CHECK(memberState(1, 0) == kMemberEmpty);          // instrument alone is not a member state

    CHECK(assignInstrument(2, 4, 66, kTypeSynth, 60) == kAssignOk);
    CHECK(kitConst(2).type == kTypeSynth);
    CHECK((kitConst(2).flags & kKitHasSynth) && kitConst(2).synthInstrument == 66);
    CHECK(kitConst(2).members[4].flags == 0); // Synth is kit-level: no member data, no Note
    CHECK(assignInstrument(3, 0, 1, kTypeNone, 60) == kAssignBadArgument);
    CHECK(assignInstrument(9, 0, 1, kTypeSample, 60) == kAssignBadArgument);

    // a second Sample assignment keeps an existing Note
    kit(0).members[0].note = 40;
    CHECK(assignInstrument(0, 0, 7, kTypeSample, 60) == kAssignOk);
    CHECK(kitConst(0).members[0].note == 40 && kitConst(0).members[0].instrument == 7);

    // ---- safe Kit Editor member mutation API ----
    reset();
    CHECK(setNote(0, 0, 60) == kMutationOk);
    CHECK(kitConst(0).members[0].flags == kHasNote && kitConst(0).members[0].note == 60);
    CHECK(setNote(0, 0, 127) == kMutationOk && kitConst(0).members[0].note == 127);
    CHECK(setNote(0, 0, 128) == kMutationBadArgument);
    CHECK(setNote(8, 0, 60) == kMutationBadArgument);
    CHECK(setVelocity(0, 0, 0) == kMutationOk);
    CHECK(kitConst(0).members[0].flags & kHasVelocity);
    CHECK(setVelocity(0, 0, 127) == kMutationOk && kitConst(0).members[0].velocity == 100);
    CHECK(setVelocity(0, 0, 101) == kMutationOk && kitConst(0).members[0].velocity == 100);
    CHECK(setVelocity(0, 0, 128) == kMutationBadArgument);
    CHECK(setVelocity(0, 1, 90) == kMutationNoNote);
    CHECK(clearVelocity(0, 0) == kMutationOk);
    CHECK(!(kitConst(0).members[0].flags & kHasVelocity) && kitConst(0).members[0].velocity == 0);
    CHECK(setFx(0, 0, 0, 7, 0) == kMutationOk);
    CHECK(setFx(0, 0, 1, 9, 255) == kMutationOk);
    CHECK((kitConst(0).members[0].flags & (kHasFx1 | kHasFx2)) == (kHasFx1 | kHasFx2));
    CHECK(kitConst(0).members[0].fxType[0] == 7 && kitConst(0).members[0].fxValue[0] == 0);
    CHECK(kitConst(0).members[0].fxType[1] == 9 && kitConst(0).members[0].fxValue[1] == 255);
    CHECK(setFx(0, 0, 2, 7, 1) == kMutationBadArgument);
    CHECK(setFx(0, 0, 0, 0, 1) == kMutationBadArgument);
    CHECK(clearFx(0, 0, 0) == kMutationOk);
    CHECK(!(kitConst(0).members[0].flags & kHasFx1) && (kitConst(0).members[0].flags & kHasFx2));
    CHECK(setNote(0, 0, 64) == kMutationOk);
    CHECK(setVelocity(0, 0, 100) == kMutationOk);
    CHECK(clearNote(0, 0) == kMutationOk);
    CHECK(!(kitConst(0).members[0].flags & (kHasNote | kHasVelocity)) &&
          kitConst(0).members[0].note == 0 && kitConst(0).members[0].velocity == 0);
    CHECK(memberState(0, 0) == kMemberFxOnly); // FX2 remains after Note clear
    CHECK(clearFx(0, 0, 1) == kMutationOk && memberState(0, 0) == kMemberEmpty);
    CHECK(clearNote(0, 16) == kMutationBadArgument);
    CHECK(clearFx(0, 0, 2) == kMutationBadArgument);
    clearMember(0, 0);
    CHECK(kitConst(0).members[0].flags == 0);
    CHECK(kitConst(0).members[0].note == 0 && kitConst(0).members[0].instrument == 0 &&
          kitConst(0).members[0].velocity == 0 && kitConst(0).members[0].fxType[0] == 0 &&
          kitConst(0).members[0].fxType[1] == 0 && kitConst(0).members[0].fxValue[0] == 0 &&
          kitConst(0).members[0].fxValue[1] == 0);
    clearMember(0, 16); // invalid indices are ignored safely
    CHECK(assignInstrument(0, 0, 128, kTypeSample, 60, 128) == kAssignBadArgument);
    CHECK(assignInstrument(0, 0, 66, kTypeSample, 60, 67) == kAssignOk);

    // ---- delete / reset returns to unused and untyped; other Kits remain untouched ----
    CHECK(assignInstrument(1, 0, 3, kTypeMidi, 60) == kAssignOk);
    resetKit(0);
    CHECK(isUnused(kitConst(0)) && kitConst(0).type == kTypeNone);
    CHECK(!isUnused(kitConst(1)));
    reset();
    CHECK(!anyData());

    // ---- the five incomplete-member cases (IK-D31 / IK-D49) ----
    Kit& k = kit(0);
    Trigger t;
    // 5. entirely empty member
    CHECK(resolve(0, 0, kTrackerInstrument, t) == kResolveEmptyMember);
    // 4. FX-only member: valid, stored values survive, but no Note => no sound
    k.members[1].flags = kHasFx1;
    k.members[1].fxType[0] = 7;
    k.members[1].fxValue[0] = 33;
    CHECK(resolve(0, 1, kTrackerInstrument, t) == kResolveNoNote);
    CHECK(!t.hasNote && t.hasAnyData && t.hasFx[0] && t.fxType[0] == 7 && t.fxValue[0] == 33);
    CHECK(memberState(0, 1) == kMemberFxOnly);
    // 1. no Note (instrument only): not an error, no sound
    k.members[2].flags = kHasInstrument;
    k.members[2].instrument = 12;
    CHECK(resolve(0, 2, kTrackerInstrument, t) == kResolveNoNote);
    CHECK(!t.hasNote);
    // 2. Note without explicit instrument: currently selected Tracker instrument
    setNote(k, 3, 48, 0, false);
    CHECK(resolve(0, 3, kTrackerInstrument, t) == kResolveOk);
    CHECK(t.hasNote && t.instrumentResolved && t.instrumentFromTracker && t.instrument == kTrackerInstrument);
    CHECK(resolve(0, 3, 21, t) == kResolveOk && t.instrument == 21); // follows the selection
    // Note with explicit instrument: that instrument
    setNote(k, 4, 50, 33, true);
    CHECK(resolve(0, 4, kTrackerInstrument, t) == kResolveOk);
    CHECK(t.instrument == 33 && !t.instrumentFromTracker);
    // 3. Synth kit without a shared Synth: nothing is invented
    kit(1).type = kTypeSynth;
    setNote(kit(1), 0, 60, 0, false);
    CHECK(resolve(1, 0, kTrackerInstrument, t) == kResolveSynthUnassigned);
    CHECK(t.hasNote && !t.instrumentResolved);
    kit(1).flags |= kKitHasSynth;
    kit(1).synthInstrument = 66;
    CHECK(resolve(1, 0, kTrackerInstrument, t) == kResolveOk && t.instrument == 66);
    kit(1).members[0].flags |= kHasInstrument; // member instrument is ignored in a Synth kit
    kit(1).members[0].instrument = 4;
    CHECK(resolve(1, 0, kTrackerInstrument, t) == kResolveOk && t.instrument == 66);

    // ---- velocity and FX stay optional and per-field ----
    k.members[5].flags = kHasNote | kHasInstrument | kHasVelocity | kHasFx1 | kHasFx2;
    k.members[5].note = 36;
    k.members[5].instrument = 50;
    k.members[5].velocity = 90;
    k.members[5].fxType[0] = 7;
    k.members[5].fxValue[0] = 11;
    k.members[5].fxType[1] = 9;
    k.members[5].fxValue[1] = 22;
    CHECK(resolve(0, 5, kTrackerInstrument, t) == kResolveOk);
    CHECK(t.hasVelocity && t.velocity == 90);
    CHECK(t.hasFx[0] && t.fxType[0] == 7 && t.fxValue[0] == 11);
    CHECK(t.hasFx[1] && t.fxType[1] == 9 && t.fxValue[1] == 22);
    CHECK(resolve(0, 4, kTrackerInstrument, t) == kResolveOk && !t.hasVelocity && !t.hasFx[0] && !t.hasFx[1]);

    // ---- one resolution entry point hands the SAME trigger to each mode ----
    for (int mode = kModeAudition; mode <= kModeRealtimeRecording; mode++)
    {
        RecordingSink sink;
        Trigger resolved;
        CHECK(trigger(0, 5, kTrackerInstrument, static_cast<Mode>(mode), sink, &resolved) == kResolveOk);
        CHECK(sink.calls.size() == 1 && sink.calls[0] == mode); // only the active mode runs
        CHECK(std::memcmp(&sink.seen[0], &resolved, sizeof(Trigger)) == 0);
    }
    {
        Trigger a, b, c;
        RecordingSink sa, sb, sc;
        trigger(0, 5, kTrackerInstrument, kModeAudition, sa, &a);
        trigger(0, 5, kTrackerInstrument, kModeStepRecording, sb, &b);
        trigger(0, 5, kTrackerInstrument, kModeRealtimeRecording, sc, &c);
        CHECK(std::memcmp(&a, &b, sizeof(Trigger)) == 0 && std::memcmp(&b, &c, sizeof(Trigger)) == 0);
    }
    // a member that cannot sound reaches no mode (no note-on, nothing written), data stays stored
    for (int mode = kModeAudition; mode <= kModeRealtimeRecording; mode++)
    {
        RecordingSink sink;
        CHECK(trigger(0, 1, kTrackerInstrument, static_cast<Mode>(mode), sink) == kResolveNoNote);
        CHECK(sink.calls.empty());
        CHECK(trigger(0, 0, kTrackerInstrument, static_cast<Mode>(mode), sink) == kResolveEmptyMember);
        CHECK(sink.calls.empty());
        CHECK(trigger(1, 3, kTrackerInstrument, static_cast<Mode>(mode), sink) == kResolveEmptyMember);
    }
    CHECK(kitConst(0).members[1].flags == kHasFx1 && kitConst(0).members[1].fxValue[0] == 33);

    // ---- Step Recording builds a COMPLETE event; absent fields are absent, never stale ----
    {
        Trigger full, bare;
        resolve(0, 5, kTrackerInstrument, full);
        resolve(0, 4, kTrackerInstrument, bare);
        const StepEvent ef = toStepEvent(full);
        CHECK(ef.note == 36 && ef.instrument == 50 && ef.hasVelocity && ef.velocity == 90);
        CHECK(ef.fxSet[1] && ef.fxType[1] == 7 && ef.fxValue[1] == 11); // displayed FX1 -> step->fx[1]
        CHECK(ef.fxSet[0] && ef.fxType[0] == 9 && ef.fxValue[0] == 22); // displayed FX2 -> step->fx[0]

        // Replacement model: destination fully overwritten from an empty step plus the event.
        struct SimStep { int note, instrument, volume, fxT[2], fxV[2]; };
        auto record = [](SimStep& dst, const StepEvent& e) {
            dst = SimStep{ -1, 0, -1, { 0, 0 }, { 0, 0 } }; // clearStep
            dst.note = e.note;
            dst.instrument = e.instrument;
            if (e.hasVelocity) dst.volume = e.velocity;
            for (int s = 0; s < 2; s++)
                if (e.fxSet[s]) { dst.fxT[s] = e.fxType[s]; dst.fxV[s] = e.fxValue[s]; }
        };
        SimStep dest{ 10, 3, 77, { 5, 6 }, { 1, 2 } }; // occupied destination with stale fields
        record(dest, toStepEvent(bare));
        CHECK(dest.note == 50 && dest.instrument == 33);
        CHECK(dest.volume == -1);                  // member has no velocity: not left at 77
        CHECK(dest.fxT[0] == 0 && dest.fxT[1] == 0 && dest.fxV[0] == 0 && dest.fxV[1] == 0); // no stale FX
        record(dest, ef);
        CHECK(dest.volume == 90 && dest.fxT[1] == 7 && dest.fxT[0] == 9);
        // FX1 only: FX2 slot must be cleared, not kept
        SimStep dest2{ 10, 3, 77, { 5, 6 }, { 1, 2 } };
        Kit& kk = kit(2);
        kk.members[0].flags = kHasNote | kHasInstrument | kHasFx1;
        kk.members[0].note = 30;
        kk.members[0].instrument = 2;
        kk.members[0].fxType[0] = 4;
        kk.members[0].fxValue[0] = 8;
        Trigger one;
        resolve(2, 0, kTrackerInstrument, one);
        record(dest2, toStepEvent(one));
        CHECK(dest2.fxT[1] == 4 && dest2.fxV[1] == 8 && dest2.fxT[0] == 0 && dest2.fxV[0] == 0);
    }

    // ---- event identity: unique per (kit, member), independent of the instrument ----
    {
        Trigger a, b;
        setNote(kit(0), 6, 60, 12, true);
        setNote(kit(0), 7, 60, 12, true); // same note AND same instrument
        resolve(0, 6, kTrackerInstrument, a);
        resolve(0, 7, kTrackerInstrument, b);
        CHECK(a.instrument == b.instrument && a.note == b.note && a.eventId != b.eventId);
        bool seen[kKitCount * kMemberCount] = {};
        for (uint8_t kk = 0; kk < kKitCount; kk++)
            for (uint8_t m = 0; m < kMemberCount; m++)
            {
                const int idx = eventId(kk, m) - kEventIdBase;
                CHECK(idx >= 0 && idx < kKitCount * kMemberCount && !seen[idx]);
                seen[idx] = true;
                CHECK(eventId(kk, m) > 227);
            }
    }

    // ---- held events: identity survives kit switches; cut-off leaves nothing to release late ----
    {
        HeldTable held;
        Trigger a, b, out;
        resolve(0, 6, kTrackerInstrument, a); // kit 1, member 7
        resolve(0, 7, kTrackerInstrument, b); // same instrument and note, different member
        CHECK(held.press(0, a) && held.press(1, b));
        // release uses the captured identity regardless of anything else
        CHECK(held.release(1, out) && out.eventId == b.eventId && out.member == 7);
        CHECK(!held.release(1, out)); // double release is a no-op
        // kit switch while button 0 is still held: cut-off closes it once
        Trigger cut[kBankSize];
        CHECK(held.cutOffAll(cut) == 1 && cut[0].eventId == a.eventId && cut[0].kit == 0);
        CHECK(!held.isActive(0));
        // the new kit's event on the same physical button is a different identity
        Trigger c;
        setNote(kit(3), 6, 60, 12, true);
        resolve(3, 6, kTrackerInstrument, c);
        CHECK(c.eventId != a.eventId && held.press(0, c));
        // the OLD physical release (late) finds the new press only if it is on the same button; the
        // module only calls release for a button whose press it recorded, so the new event is released
        // with ITS identity, never the old one.
        CHECK(held.release(0, out) && out.eventId == c.eventId);
        CHECK(held.cutOffAll(cut) == 0);
        CHECK(!held.press(8, a) && !held.release(8, out));
    }

    // ---- Kit Editor shell: labels, actions, focus, per-Kit editor selection ----
    {
        const char* expected[8] = { "Audition", "Pad Select", "Kit Select", "Pad Name",
                                    "Kit Name", "Kit Import", "Kit Export", "Back" };
        for (int i = 0; i < 8; i++) CHECK(std::strcmp(kEditorLabels[i], expected[i]) == 0);
        CHECK(editorActionFor(0) == kActAudition && editorActionFor(1) == kActPadSelect);
        CHECK(editorActionFor(2) == kActKitSelect && editorActionFor(7) == kActBack);
        for (int i = 3; i <= 6; i++) CHECK(editorActionFor(i) == kActReserved);
        CHECK(editorActionFor(8) == kActNone);

        EditorNav nav;
        CHECK(nav.focus == kFocusPad && nav.kit == 0 && nav.pad == 0);
        nav.enterEditor();
        CHECK(nav.focus == kFocusPad && nav.pad == 0); // first entry defaults to Pad 1
        nav.selectPad(5);
        nav.setFocus(kFocusKit);
        nav.move(kArrowRight);
        CHECK(nav.kit == 1 && nav.pad == 0 && nav.focus == kFocusKit); // Kit 2 has no remembered Pad
        nav.setFocus(kFocusPad);
        nav.move(kArrowDown);
        CHECK(nav.pad == 8);
        nav.move(kArrowRight);
        CHECK(nav.pad == 9);
        nav.move(kArrowUp);
        CHECK(nav.pad == 1);
        nav.move(kArrowLeft);
        CHECK(nav.pad == 0);
        nav.selectPad(3); // Kit 2 remembers its own editor selection
        nav.setFocus(kFocusKit);
        nav.selectKitEditor(0);
        CHECK(nav.kit == 0 && nav.pad == 5 && nav.focus == kFocusKit); // restore Kit 1's Pad
        nav.selectKitEditor(1);
        CHECK(nav.kit == 1 && nav.pad == 3); // restore Kit 2's Pad
        nav.enterEditor();
        CHECK(nav.kit == 1 && nav.pad == 3 && nav.focus == kFocusPad); // re-entry restores Pad and focus
        nav.selectPad(11); // Kit Mode's most recently pressed Pad uses the shared per-Kit history
        nav.enterEditor();
        CHECK(nav.pad == 11 && nav.focus == kFocusPad); // editor opens on the last pressed Kit Mode Pad

        nav.selectKit(4); // Performance Mode has deliberately different semantics
        CHECK(nav.kit == 4 && nav.pad == 0);
        nav.selectPad(6); // selected-member history is retained separately from lastPlayed[]
        nav.enter(12);
        CHECK(nav.pad == 11); // Performance re-entry restores last-played Pad
        nav.enter(0);
        CHECK(nav.pad == 0); // no last-played Pad: Pad 1
        nav.enterEditor();
        CHECK(nav.kit == 4 && nav.pad == 6 && nav.focus == kFocusPad); // editor history remains independent
    }

    // ---- serialisation round trip, no-sidecar / damaged behaviour ----
    reset();
    setNote(kit(0), 0, 60, 5, true);
    kit(0).type = kTypeSample;
    kit(2).type = kTypeSynth;
    kit(2).flags |= kKitHasSynth;
    kit(2).synthInstrument = 66;
    kit(1).members[3].flags = kHasFx2; // FX-only member must survive
    kit(1).members[3].fxType[1] = 9;
    kit(1).members[3].fxValue[1] = 4;
    FileImage image;
    buildImage(image);
    CHECK(std::memcmp(image.id, "KITS", 4) == 0 && image.version == 2);
    reset();
    CHECK(loadImage(image, kInstrumentLimit));
    CHECK(kitConst(3).type == kTypeNone && isUnused(kitConst(3))); // untouched kits stay untyped
    CHECK(kitConst(2).type == kTypeSynth && kitConst(2).synthInstrument == 66);
    CHECK(kitConst(1).members[3].flags == kHasFx2 && kitConst(1).members[3].fxValue[1] == 4);
    FileImage bad = image;
    bad.kit[0].members[0].note ^= 0x40;
    CHECK(!loadImage(bad, kInstrumentLimit));
    bad = image;
    bad.version = 1; // never-released v1 layout (type 0 = Sample) is rejected, not misread
    CHECK(!loadImage(bad, kInstrumentLimit));
    bad = image;
    bad.id[0] = 'X';
    CHECK(!loadImage(bad, kInstrumentLimit));
    bad = image;
    bad.dataSize = 12;
    CHECK(!loadImage(bad, kInstrumentLimit));
    CHECK(kitConst(0).members[0].note == 60); // rejected images leave the store untouched
    // no sidecar == reset(): everything unused
    reset();
    CHECK(!anyData());

    // ---- sanitising ----
    reset();
    kit(0).type = 9;
    kit(0).members[0].flags = kHasNote | kHasInstrument | kHasVelocity | kHasFx1;
    kit(0).members[0].note = 200;
    kit(0).members[0].instrument = 200;
    kit(0).members[0].velocity = 200;
    kit(1).members[0].flags = kHasNote | kHasVelocity;
    kit(1).members[0].note = 60;
    kit(1).members[0].velocity = 127;
    kit(0).flags = 0xFF;
    kit(0).synthInstrument = 250;
    sanitize(kInstrumentLimit);
    CHECK(kitConst(0).type == kTypeNone);
    CHECK(kitConst(0).members[0].flags == kHasVelocity); // invalid Note/Instrument/FX clear; Velocity remains and clamps
    CHECK(kitConst(0).members[0].velocity == 100);
    CHECK((kitConst(0).flags & ~kKitFlagsMask) == 0 && !(kitConst(0).flags & kKitHasSynth));
    CHECK(kitConst(0).synthInstrument == 0);
    CHECK(kitConst(1).members[0].velocity == 100); // legacy velocity clamps to Pattern's range
    CHECK(&kit(200) == &kit(kKitCount - 1));

    // ---- persistence tracking (kits::hasUnpersistedChanges) ----
    reset();
    markPersistenceUnknown();
    CHECK(hasUnpersistedChanges());  // unknown storage state forces a write
    markPersisted();
    CHECK(!hasUnpersistedChanges()); // unchanged data causes no write
    CHECK(!hasUnpersistedChanges());
    assignInstrument(2, 5, 40, kTypeSample, 60);
    CHECK(hasUnpersistedChanges());  // any mutation path is seen
    markPersisted();
    CHECK(!hasUnpersistedChanges());
    kit(7).members[15].fxValue[1] ^= 1; // one bit anywhere in the store
    CHECK(hasUnpersistedChanges());
    markPersistenceUnknown();        // a failed write must not count as success
    CHECK(hasUnpersistedChanges());
    markPersisted();
    kit(7).members[15].fxValue[1] ^= 1; // reverting to the old content is also a change vs the copy
    CHECK(hasUnpersistedChanges());
    // two mutations that a rotate-xor checksum could cancel are still detected
    markPersisted();
    kit(0).members[0].note ^= 0x10;
    kit(4).members[0].note ^= 0x10; // same field, 4 members (32 bytes) apart... across kits here
    CHECK(hasUnpersistedChanges());
    kit(0).members[4].velocity ^= 0x08;
    kit(0).members[0].velocity ^= 0x08;
    CHECK(hasUnpersistedChanges());
    resetKit(2);
    markPersisted();
    FileImage a;
    buildImage(a);
    reset();
    CHECK(hasUnpersistedChanges()); // reset after persisting is a change (e.g. delete all)
    CHECK(loadImage(a, kInstrumentLimit));
    markPersisted();
    CHECK(!hasUnpersistedChanges()); // load then mark = clean

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
