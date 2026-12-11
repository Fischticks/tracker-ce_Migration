#ifndef PATTERN_FILE_MIGRATION_H
#define PATTERN_FILE_MIGRATION_H

#include <stdint.h>

namespace PatternFileMigration
{
// Apply the reserved-byte initialization policy for the file's original version.
// This is deliberately independent of feature defines: format compatibility must
// remain identical in Pattern BPM-enabled and Pattern BPM-disabled builds.
template <typename Pattern>
inline void initializeReservedMetadata(Pattern& pattern, uint8_t sourceVersion)
{
    if (sourceVersion < 7)
    {
        pattern.rezerwa1 = 0;
    }
    if (sourceVersion < 8)
    {
        pattern.rezerwa2 = 0;
        pattern.rezerwa3 = 0;
    }
    if (sourceVersion < 10)
    {
        pattern.rezerwa4 = 0;
    }
}

inline uint8_t outputVersion(uint8_t sourceVersion, uint8_t currentVersion)
{
    return sourceVersion > currentVersion ? sourceVersion : currentVersion;
}

template <typename Pattern>
inline void applyFormatMetadata(Pattern& pattern, uint8_t sourceVersion, uint8_t currentVersion)
{
    initializeReservedMetadata(pattern, sourceVersion);
    const uint8_t version = outputVersion(sourceVersion, currentVersion);
    for (uint8_t i = 0; i < 4; ++i)
    {
        pattern.header.fileStructureVersion[i] = version;
    }
}
}

#endif
