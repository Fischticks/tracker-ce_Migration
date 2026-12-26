#include "harmony/harmonyStore.h"
#ifdef MOD_CHORD_PAD_HARMONY
#include "harmony/harmonyModel.h"
#include "harmony/harmonyPersist.h"
#include <stdio.h>
#include <string.h>
#ifdef PLATFORM_IMX
#include <cr_section_macros.h>
#include <new>
#endif
// Fast RAM is full on the Tracker Plus, so the working buffers live in external RAM there (like the model state).

namespace {
namespace hm = harmonyModel;
namespace hp = harmonyPersist;
constexpr size_t kPathMax = 288;

// What the persistence layer remembers about storage: fingerprints, not copies.
struct Fingerprint {
    uint32_t len = 0, crc = 0, fnv = 0;
    bool operator==(const Fingerprint& o) const { return len == o.len && crc == o.crc && fnv == o.fnv; }
};
Fingerprint fingerprintOf(const uint8_t* d, size_t n) {
    Fingerprint f;
    f.len = static_cast<uint32_t>(n);
    f.crc = hp::crc32(d, n);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 16777619u;
    f.fnv = h;
    return f;
}

struct Work {
    uint8_t scratch[harmonyStore::kScratchSize];       // file bytes or an encoded image; used by one operation at a time
    hm::PersistentState state;                         // single-threaded File Manager / UI context
    Fingerprint persisted;                             // image that last reached storage
    Fingerprint baseline;                              // canonical image right after load ("unchanged since load")
    bool persistedKnown = false;
    bool rawActive = false;                            // a preserved original exists at rawSource
    bool mirrorFailed = false;                         // project open could not mirror into the workspace
    char rawSource[kPathMax] = {};
};
#ifdef PLATFORM_IMX
__NOINIT(EXTERNAL_RAM) uint8_t workRaw[sizeof(Work)] __attribute__((aligned(8)));
bool workInitialized = false;
Work& W() {
    if (!workInitialized) { new (workRaw) Work(); workInitialized = true; }
    return *reinterpret_cast<Work*>(workRaw);
}
#else
Work& W() { static Work w; return w; }
#endif

// Current model as a canonical image in the scratch buffer; 0 if it cannot be encoded.
size_t currentImage() {
    Work& w = W();
    hm::exportState(w.state);
    return hp::encode(w.state, w.scratch, sizeof(w.scratch));
}
Fingerprint currentFingerprint(bool& ok) {
    const size_t n = currentImage();
    ok = n != 0;
    return fingerprintOf(W().scratch, n);
}
void markPersistedNow() {
    bool ok;
    Work& w = W();
    w.persisted = currentFingerprint(ok);
    w.persistedKnown = ok;
}
void markBaselineNow() {
    bool ok;
    W().baseline = currentFingerprint(ok);
}

bool tempPath(const char* path, char* out) {
    const int n = snprintf(out, kPathMax, "%s.tmp", path);
    return n > 0 && static_cast<size_t>(n) < kPathMax;
}

// The file, or the staging file left by an interrupted write when the main file is missing. nullptr = nothing.
const char* existingFile(harmonyStore::Io& io, const char* path, char* tmp) {
    if (io.exists(path)) return path;
    if (tempPath(path, tmp) && io.exists(tmp)) return tmp;
    return nullptr;
}

// Moves a completed staging file over `path`; the last good file survives any earlier failure.
bool replaceWithTemp(harmonyStore::Io& io, const char* path, const char* tmp) {
    if (io.exists(path) && !io.remove(path)) { io.remove(tmp); return false; }
    return io.rename(tmp, path);     // on failure the staging file stays: existingFile() recovers from it, the next write retries
}
bool writeAtomic(harmonyStore::Io& io, const char* path, const uint8_t* data, uint32_t size) {
    char tmp[kPathMax];
    if (!tempPath(path, tmp)) return false;
    if (io.exists(tmp)) io.remove(tmp);
    if (!io.write(tmp, data, size)) { io.remove(tmp); return false; }
    return replaceWithTemp(io, path, tmp);
}
bool copyAtomic(harmonyStore::Io& io, const char* from, const char* to) {
    if (strcmp(from, to) == 0) return io.exists(to);
    char tmp[kPathMax];
    if (!tempPath(to, tmp)) return false;
    if (io.exists(tmp)) io.remove(tmp);
    if (!io.copy(from, tmp)) { io.remove(tmp); return false; }
    return replaceWithTemp(io, to, tmp);
}
bool removeFile(harmonyStore::Io& io, const char* path) {
    char tmp[kPathMax];
    if (tempPath(path, tmp) && io.exists(tmp)) io.remove(tmp);
    return !io.exists(path) || io.remove(path);
}

// True while a preserved original exists and the Harmony state is unchanged since it was loaded.
bool rawStillValid() {
    Work& w = W();
    if (!w.rawActive) return false;
    bool ok;
    return currentFingerprint(ok) == w.baseline && ok;
}
bool dirtyNow() {
    Work& w = W();
    if (!w.persistedKnown) return true;
    bool ok;
    const Fingerprint f = currentFingerprint(ok);
    return ok && !(f == w.persisted);   // not representable: nothing sensible to write
}

// Writes what the model needs stored: the preserved original while the state is unchanged since load, otherwise the
// canonical image, otherwise (pristine) no file at all. Does not touch the tracking state.
bool writeFor(harmonyStore::Io& io, const char* path, bool useRaw) {
    Work& w = W();
    if (useRaw) return copyAtomic(io, w.rawSource, path);
    if (hm::isPristine()) return removeFile(io, path);
    const size_t n = currentImage();
    if (n == 0) return false;
    return writeAtomic(io, path, w.scratch, static_cast<uint32_t>(n));
}
void setRawSource(const char* path) { snprintf(W().rawSource, kPathMax, "%s", path); }
}

namespace harmonyStore {
LoadResult loadWorkspace(Io& io, const char* path) {
    Work& w = W();
    if (w.mirrorFailed) {            // the state just opened from the project exists only in RAM; do not replace it from a file that lacks it
        w.mirrorFailed = false;
        return w.rawActive ? LoadResult::Preserved : LoadResult::Loaded;
    }
    LoadResult result = LoadResult::Absent;
    hm::resetToDefaults();
    w.rawActive = false;
    char tmp[kPathMax];
    const char* use = existingFile(io, path, tmp);
    if (use) {
        const int32_t size = io.fileSize(use);
        bool keepRaw = false;
        if (size < 0) {
            result = LoadResult::Discarded;
        } else if (static_cast<size_t>(size) > kScratchSize) {
            // Larger than anything this firmware writes: never interpreted. Keep it only if it is a well-formed HARM container.
            uint8_t head[hp::kHeaderSize];
            if (io.read(use, 0, head, hp::kHeaderSize) && memcmp(head, "HARM", 4) == 0) {
                const uint32_t total = static_cast<uint32_t>(head[8]) | (static_cast<uint32_t>(head[9]) << 8) |
                                       (static_cast<uint32_t>(head[10]) << 16) | (static_cast<uint32_t>(head[11]) << 24);
                if (total == static_cast<uint32_t>(size)) keepRaw = true;
            }
            if (!keepRaw) result = LoadResult::Discarded;
        } else if (size == 0 || !io.read(use, 0, w.scratch, static_cast<uint32_t>(size))) {
            result = LoadResult::Discarded;
        } else {
            const Fingerprint file = fingerprintOf(w.scratch, static_cast<size_t>(size));
            const hp::DecodeStatus ds = hp::decode(w.scratch, static_cast<size_t>(size), w.state);
            if (ds == hp::DecodeStatus::Ok && hm::importState(w.state)) {
                result = LoadResult::Loaded;
                bool ok;
                keepRaw = !(currentFingerprint(ok) == file);   // not canonical (e.g. extra optional records from a newer firmware)
            } else if (ds == hp::DecodeStatus::Invalid) {
                result = LoadResult::Discarded;
            } else {
                keepRaw = true;      // Unsupported, or well-formed but rejected by the model: keep, do not interpret
            }
        }
        if (keepRaw) {
            w.rawActive = true;
            setRawSource(use);
            result = LoadResult::Preserved;
        }
    }
    markPersistedNow();
    markBaselineNow();
    return result;
}

bool isDirty() { return dirtyNow(); }

bool writeWorkspace(Io& io, const char* path) {
    Work& w = W();
    if (w.persistedKnown && !dirtyNow()) return true;
    const bool useRaw = rawStillValid();
    if (!writeFor(io, path, useRaw)) { w.persistedKnown = false; return false; }
    if (useRaw) setRawSource(path); else w.rawActive = false;     // the user's state replaced the preserved original
    markPersistedNow();
    return true;
}

LoadResult importFromProject(Io& io, const char* srcPath, const char* workspacePath) {
    Work& w = W();
    w.mirrorFailed = false;
    const LoadResult r = loadWorkspace(io, srcPath);
    // Mirror into the workspace copy; if that fails the state stays pending for a later autosave.
    if (!writeFor(io, workspacePath, w.rawActive)) { w.persistedKnown = false; w.mirrorFailed = true; }
    else if (w.rawActive) setRawSource(workspacePath);
    return r;
}

bool exportToProject(Io& io, const char* destPath) {
    return writeFor(io, destPath, rawStillValid());
}

void resetForNewProject(Io& io, const char* workspacePath) {
    Work& w = W();
    w.mirrorFailed = false;
    hm::resetToDefaults();
    w.rawActive = false;
    markPersistedNow();
    markBaselineNow();
    if (io.exists(workspacePath)) w.persistedKnown = false;   // the workspace was cleared; do not trust a surviving file
}
}
#endif
