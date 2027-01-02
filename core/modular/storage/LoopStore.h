#ifndef MODULAR_STORAGE_LOOPSTORE_H_
#define MODULAR_STORAGE_LOOPSTORE_H_

// Recorded Looper / CV Loop contents: saved with a project (ModularProjects/<name>/loops/<module id>.wav) and
// exported as ordinary mono 16-bit WAV files (the same file). The sample rate in the header is the rate the loop
// is stored at (the longest Looper times store every 2nd / 3rd sample, a CV Loop every 8th).
//
// The audio is handled through a narrow interface (LoopHost) so that the logic is host-testable.
#ifdef MODULAR_INSTRUMENT

#include "../model/PatchModel.h"
#include "ProjectStore.h"

namespace modular::storage
{
inline constexpr const char* kLoopsDirName = "loops";
inline constexpr uint16_t kLooperTypeId = 0x4F, kCvLoopTypeId = 0x50, kSamplerTypeId = 0x5B;
inline constexpr size_t kWavHeaderBytes = 44;

inline bool isLoopType(uint16_t typeId) { return typeId == kLooperTypeId || typeId == kCvLoopTypeId; }

// 44-byte header of a mono 16-bit PCM file.
void makeWavHeader(uint8_t* out, uint32_t samples, uint32_t sampleRate);
// True for a mono 16-bit PCM file header; gives the number of samples and the rate.
bool parseWavHeader(const uint8_t* header, uint32_t* samples, uint32_t* sampleRate);

bool writeLoopWav(FileIo& io, const char* path, const int16_t* data, uint32_t count, uint32_t sampleRate);
// Reads at most `capacity` samples into `dest`; *count gets the number read.
bool readLoopWav(FileIo& io, const char* path, int16_t* dest, uint32_t capacity, uint32_t* count);

class LoopHost
{
  public:
    constexpr LoopHost() = default;
    virtual ~LoopHost() = default;
    // The module's memory and how much of it holds a recorded loop (count 0 = nothing recorded).
    virtual bool info(model::ModuleId id, int16_t** data, uint32_t* capacity, uint32_t* count, uint32_t* sampleRate) = 0;
    virtual bool restoreBegin(model::ModuleId id) = 0; // false: no room to hold another restore
    virtual void sync() = 0;                           // let the engine follow the patch (allocates the module memory)
    virtual void restoreApply(model::ModuleId id, uint32_t filled) = 0;
};

// Writes every recorded loop of the patch to <projectDir>/loops (replacing what was there). Returns false on an I/O error.
bool saveLoops(FileIo& io, LoopHost& host, const model::PatchModel& patch, const char* projectDir);
// Puts the loops saved in <projectDir>/loops back into the Looper modules of the patch. The engine is synced in here
// (host.sync()) after the restores are announced, so that no module clears its memory first. Loops that do not fit their module any more, or whose module is gone, are skipped.
bool loadLoops(FileIo& io, LoopHost& host, const model::PatchModel& patch, const char* projectDir);
} // namespace modular::storage

#endif
#endif
