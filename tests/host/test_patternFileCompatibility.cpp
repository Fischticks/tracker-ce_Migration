// Host tests for pattern-file layout validation and versioned metadata migration.
// Build: g++ -std=c++17 -Wall -Wextra -Icore/include tests/host/test_patternFileCompatibility.cpp
#include "patternFileMigration.h"
#include "patternFileValidation.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int checks = 0;
static int failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

struct PatternHeaderFixture
{
    uint8_t fileStructureVersion[4];
};

struct PatternFixture
{
    PatternHeaderFixture header;
    uint8_t rezerwa1;
    uint8_t rezerwa2;
    uint8_t rezerwa3;
    uint8_t rezerwa4;
    std::array<uint8_t, 32> payload;
};

static PatternFixture makeFixture(uint8_t version)
{
    PatternFixture p{};
    for (uint8_t& v : p.header.fileStructureVersion) v = version;
    p.rezerwa1 = 0xA1;
    p.rezerwa2 = 0xA2;
    p.rezerwa3 = 0xA3;
    p.rezerwa4 = 0xA4;
    for (size_t i = 0; i < p.payload.size(); ++i) p.payload[i] = static_cast<uint8_t>(i * 7);
    return p;
}

static void checkLayout(uint8_t version, uint16_t size)
{
    PatternFileValidation::Layout layout{};
    CHECK(PatternFileValidation::resolveLayout(version, size, size, layout));
    CHECK(layout.hasCrc);
    CHECK(layout.crcDataSize == size - sizeof(uint32_t));

    CHECK(!PatternFileValidation::resolveLayout(version, size, size - 1, layout));
    CHECK(!PatternFileValidation::resolveLayout(version, size, size + 1, layout));
}

int main()
{
    using namespace PatternFileValidation;

    // Known current-layout versions: v6, v8, v9, and v10 all use the current sizes.
    checkLayout(6, k8TracksPatternSize);
    checkLayout(8, k12TracksPatternSize);
    checkLayout(9, k16TracksPatternSize);
    checkLayout(10, k16TracksPatternSize);

    // The known 8/12/16-track sizes are accepted for each supported current-layout version.
    for (uint8_t version : { 6, 7, 8, 9, 10 })
    {
        CHECK(isKnownPatternSize(version, k8TracksPatternSize));
        CHECK(isKnownPatternSize(version, k12TracksPatternSize));
        CHECK(isKnownPatternSize(version, k16TracksPatternSize));
    }

    // Legacy v0-v5 files may omit the CRC; v6 and later may not.
    Layout legacy{};
    CHECK(resolveLayout(5, k16TracksPatternSizeV5, k16TracksPatternSizeV5, legacy));
    CHECK(legacy.hasCrc);
    CHECK(resolveLayout(5, k16TracksPatternSizeV5, k16TracksPatternSizeV5 - kCrcSize, legacy));
    CHECK(!legacy.hasCrc);
    CHECK(!resolveLayout(6, k16TracksPatternSize, k16TracksPatternSize - kCrcSize, legacy));

    // Reject unknown future versions and unsupported size/version combinations.
    CHECK(!isKnownPatternSize(11, k16TracksPatternSize));
    CHECK(!resolveLayout(11, k16TracksPatternSize, k16TracksPatternSize, legacy));
    CHECK(!isKnownPatternSize(10, k16TracksPatternSizeV5));
    CHECK(!isKnownPatternSize(5, k16TracksPatternSize));
    CHECK(!resolveLayout(10, k16TracksPatternSize, k12TracksPatternSize, legacy));

    // v6 -> v8: initialize all reserved bytes that did not yet have defined meaning.
    PatternFixture v6 = makeFixture(6);
    PatternFileMigration::applyFormatMetadata(v6, 6, 8);
    CHECK(v6.rezerwa1 == 0 && v6.rezerwa2 == 0 && v6.rezerwa3 == 0 && v6.rezerwa4 == 0);
    for (uint8_t version : v6.header.fileStructureVersion) CHECK(version == 8);

    // v8 -> v8: preserve v7/v8 metadata, initialize only the v9/v10 reserved field.
    PatternFixture v8 = makeFixture(8);
    PatternFileMigration::applyFormatMetadata(v8, 8, 8);
    CHECK(v8.rezerwa1 == 0xA1 && v8.rezerwa2 == 0xA2 && v8.rezerwa3 == 0xA3);
    CHECK(v8.rezerwa4 == 0);
    for (uint8_t version : v8.header.fileStructureVersion) CHECK(version == 8);

    // v9 remains v9; its defined metadata is retained while the v10 field is initialized.
    PatternFixture v9 = makeFixture(9);
    PatternFileMigration::applyFormatMetadata(v9, 9, 8);
    CHECK(v9.rezerwa1 == 0xA1 && v9.rezerwa2 == 0xA2 && v9.rezerwa3 == 0xA3);
    CHECK(v9.rezerwa4 == 0);
    for (uint8_t version : v9.header.fileStructureVersion) CHECK(version == 9);

    // v10 remains v10 and all four reserved bytes are preserved.
    PatternFixture v10 = makeFixture(10);
    PatternFileMigration::applyFormatMetadata(v10, 10, 8);
    CHECK(v10.rezerwa1 == 0xA1 && v10.rezerwa2 == 0xA2 && v10.rezerwa3 == 0xA3 && v10.rezerwa4 == 0xA4);
    for (uint8_t version : v10.header.fileStructureVersion) CHECK(version == 10);

    // The migrated metadata survives a binary copy, as it does across a save/load buffer.
    PatternFixture roundTripSource = makeFixture(10);
    PatternFileMigration::applyFormatMetadata(roundTripSource, 10, 8);
    PatternFixture roundTripCopy{};
    std::memcpy(&roundTripCopy, &roundTripSource, sizeof(PatternFixture));
    CHECK(std::memcmp(&roundTripCopy, &roundTripSource, sizeof(PatternFixture)) == 0);

    // Header promotion is monotonic: old formats advance to the current version; known newer
    // formats are never downgraded by this intermediate firmware.
    CHECK(PatternFileMigration::outputVersion(6, 8) == 8);
    CHECK(PatternFileMigration::outputVersion(8, 8) == 8);
    CHECK(PatternFileMigration::outputVersion(9, 8) == 9);
    CHECK(PatternFileMigration::outputVersion(10, 8) == 10);

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
