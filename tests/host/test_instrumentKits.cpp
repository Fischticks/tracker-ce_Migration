// Host tests for the Instrument Kit data model and button-layer state machine.
// Build: g++ -std=c++17 -Wall -Wextra -DMOD_INSTRUMENT_KITS -DKIT_DATA_HOST_TEST -Icore/source
//   tests/host/test_instrumentKits.cpp core/source/kitData.cpp -o /tmp/test_instrumentKits && /tmp/test_instrumentKits
#include "kitData.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                          \
    do                                                                            \
    {                                                                             \
        checks++;                                                                 \
        if (!(condition))                                                         \
        {                                                                         \
            failures++;                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);      \
        }                                                                         \
    } while (0)

using namespace kits;

static const uint8_t kInstrumentLimit = 67; // 48 sample + 16 MIDI + 3 synth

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
        CHECK(memberFor(kLayerChord, b) == 0xFF);
    }
    CHECK(memberFor(kLayerBank1, 8) == 0xFF);

    // ---- empty store ----
    reset();
    CHECK(!anyData());
    for (uint8_t k = 0; k < kKitCount; k++)
    {
        CHECK(isEmpty(kitConst(k)));
        CHECK(kitConst(k).type == kTypeSample);
        for (uint8_t m = 0; m < kMemberCount; m++)
        {
            Trigger t;
            CHECK(resolve(k, m, t) == kResolveEmpty); // no hidden defaults
            CHECK(!t.valid);
        }
    }

    // ---- selecting a kit initialises without creating members ----
    CHECK(selectKit(2) == true);
    CHECK(selectKit(2) == false);
    CHECK(kitConst(2).flags & kKitInitialized);
    CHECK(anyData());
    for (uint8_t m = 0; m < kMemberCount; m++)
    {
        CHECK(kitConst(2).members[m].flags == 0);
    }

    // ---- resolve: partial members ----
    Kit& k0 = kit(0);
    k0.members[0].flags = kHasNote;
    k0.members[0].note = 60;
    Trigger t;
    CHECK(resolve(0, 0, t) == kResolveNoInstrument); // note but no instrument, never a default
    CHECK(!t.valid);

    k0.members[0].flags |= kHasInstrument;
    k0.members[0].instrument = 5;
    CHECK(resolve(0, 0, t) == kResolveOk);
    CHECK(t.valid && t.note == 60 && t.instrument == 5);
    CHECK(!t.hasVelocity && !t.hasFx[0] && !t.hasFx[1]);
    CHECK(t.eventId == eventId(0, 0));

    k0.members[1].flags = kHasInstrument; // instrument but no note
    k0.members[1].instrument = 3;
    CHECK(resolve(0, 1, t) == kResolveEmpty);

    // ---- resolve: velocity and FX ----
    k0.members[2].flags = kHasNote | kHasInstrument | kHasVelocity | kHasFx1 | kHasFx2;
    k0.members[2].note = 36;
    k0.members[2].instrument = 50;
    k0.members[2].velocity = 90;
    k0.members[2].fxType[0] = 7;
    k0.members[2].fxValue[0] = 11;
    k0.members[2].fxType[1] = 9;
    k0.members[2].fxValue[1] = 22;
    CHECK(resolve(0, 2, t) == kResolveOk);
    CHECK(t.hasVelocity && t.velocity == 90);
    CHECK(t.hasFx[0] && t.fxType[0] == 7 && t.fxValue[0] == 11); // displayed FX1
    CHECK(t.hasFx[1] && t.fxType[1] == 9 && t.fxValue[1] == 22); // displayed FX2

    // ---- Synth kit: shared instrument, per-member note/velocity/FX ----
    Kit& ks = kit(1);
    ks.type = kTypeSynth;
    ks.members[0].flags = kHasNote;
    ks.members[0].note = 48;
    CHECK(resolve(1, 0, t) == kResolveNoInstrument); // kit has no synth instrument yet
    ks.flags |= kKitHasSynth;
    ks.synthInstrument = 66;
    ks.members[0].instrument = 4; // ignored in Synth kits
    ks.members[0].flags |= kHasInstrument;
    CHECK(resolve(1, 0, t) == kResolveOk);
    CHECK(t.instrument == 66);

    // ---- event identity is independent of the instrument and unique per (kit, member) ----
    k0.members[3] = k0.members[0];
    CHECK(resolve(0, 3, t) == kResolveOk);
    Trigger u;
    CHECK(resolve(0, 0, u) == kResolveOk);
    CHECK(t.instrument == u.instrument && t.eventId != u.eventId); // two members, same instrument
    bool seen[kKitCount * kMemberCount] = {};
    for (uint8_t a = 0; a < kKitCount; a++)
    {
        for (uint8_t m = 0; m < kMemberCount; m++)
        {
            const int idx = eventId(a, m) - kEventIdBase;
            CHECK(idx >= 0 && idx < kKitCount * kMemberCount && !seen[idx]);
            seen[idx] = true;
            CHECK(eventId(a, m) > 227); // does not collide with pad / MIDI-note sources
        }
    }

    // ---- serialisation round trip ----
    FileImage image;
    buildImage(image);
    CHECK(std::memcmp(image.id, "KITS", 4) == 0);
    CHECK(image.dataSize == sizeof(FileImage));
    reset();
    CHECK(!anyData());
    CHECK(loadImage(image, kInstrumentLimit));
    CHECK(resolve(0, 2, t) == kResolveOk && t.velocity == 90 && t.fxType[1] == 9);
    CHECK(resolve(1, 0, t) == kResolveOk && t.instrument == 66);
    CHECK(kitConst(2).flags & kKitInitialized);

    // ---- damaged / foreign images are rejected and leave the store untouched ----
    FileImage bad = image;
    bad.kit[0].members[0].note ^= 0x40;
    CHECK(!loadImage(bad, kInstrumentLimit)); // checksum
    bad = image;
    bad.id[0] = 'X';
    CHECK(!loadImage(bad, kInstrumentLimit));
    bad = image;
    bad.version = 99;
    CHECK(!loadImage(bad, kInstrumentLimit));
    bad = image;
    bad.dataSize = 12;
    CHECK(!loadImage(bad, kInstrumentLimit));
    CHECK(resolve(0, 2, t) == kResolveOk && t.velocity == 90);

    // ---- sanitising out-of-range content (valid checksum, bad values) ----
    reset();
    kit(0).type = 9;
    kit(0).members[0].flags = kHasNote | kHasInstrument | kHasVelocity | kHasFx1;
    kit(0).members[0].note = 200;
    kit(0).members[0].instrument = 200;
    kit(0).members[0].velocity = 200;
    kit(0).members[0].fxType[0] = 0; // FX flagged but no type
    kit(0).flags = 0xFF;
    kit(0).synthInstrument = 250;
    sanitize(kInstrumentLimit);
    CHECK(kitConst(0).type == kTypeSample);
    CHECK(kitConst(0).members[0].flags == 0);
    CHECK((kitConst(0).flags & ~kKitFlagsMask) == 0);
    CHECK(!(kitConst(0).flags & kKitHasSynth));

    // ---- kit index clamping never goes out of range ----
    CHECK(&kit(200) == &kit(kKitCount - 1));

    // ---- policy constants are the values documented as recommendations ----
    CHECK(kStepEntryReplacesAssignedFx);
    CHECK(kStepEntryReplacesNoteInstrument);

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
