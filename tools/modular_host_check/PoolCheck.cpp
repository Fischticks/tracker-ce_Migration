// Host check of the sample pool project store (core/modular/pool/PoolStore). Not hardware validation.
#include "PoolStore.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

using namespace modular::pool;

static int gChecks = 0;
static int gFails = 0;
#define CHECK(c)                                                                  \
    do                                                                            \
    {                                                                             \
        ++gChecks;                                                                \
        if (!(c))                                                                 \
        {                                                                         \
            ++gFails;                                                             \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);                      \
        }                                                                         \
    } while (0)

struct FakeFs final : PoolFs
{
    std::map<std::string, std::string> files; // path -> content
    std::set<std::string> dirs;
    bool failCopyOf = false;
    std::string failPath;

    bool exists(const char* p) override { return files.count(p) || dirs.count(p); }
    bool makeDir(const char* p) override
    {
        std::string s(p);
        size_t slash = s.rfind('/');
        if (slash != std::string::npos && !dirs.count(s.substr(0, slash)))
        {
            return false; // one level only, like f_mkdir
        }
        dirs.insert(s);
        return true;
    }
    bool copyFile(const char* a, const char* b) override
    {
        if (!files.count(a) || (!failPath.empty() && failPath == a))
        {
            return false;
        }
        std::string d(b);
        if (!dirs.count(d.substr(0, d.rfind('/'))))
        {
            return false;
        }
        files[b] = files[a];
        return true;
    }
    bool removeTree(const char* p) override
    {
        std::string prefix = std::string(p) + "/";
        for (auto it = files.begin(); it != files.end();)
        {
            it = (it->first == p || it->first.rfind(prefix, 0) == 0) ? files.erase(it) : std::next(it);
        }
        for (auto it = dirs.begin(); it != dirs.end();)
        {
            it = (*it == p || it->rfind(prefix, 0) == 0) ? dirs.erase(it) : std::next(it);
        }
        return true;
    }
};

static void seedWorkspace(FakeFs& fs)
{
    for (const char* d : { "ModularWorkspace", "ModularWorkspace/pool", "ModularWorkspace/pool/patterns",
                           "ModularWorkspace/pool/instruments", "ModularWorkspace/pool/samples",
                           "ModularProjects", "ModularProjects/song" })
    {
        fs.dirs.insert(d);
    }
    fs.files["ModularWorkspace/pool/project.mt"] = "proj";
    fs.files["ModularWorkspace/pool/patterns/pattern_01.mtp"] = "pat";
    fs.files["ModularWorkspace/pool/patterns/patternsMetadata"] = "meta";
    fs.files["ModularWorkspace/pool/instruments/instrument_03.pti"] = "pti3";
    fs.files["ModularWorkspace/pool/samples/instr03.wav"] = "wav3";
    fs.files["ModularWorkspace/pool/instruments/instrument_48.pti"] = "pti48";
    fs.files["ModularWorkspace/pool/samples/instr48.wav"] = "wav48";
}

int main()
{
    // Save copies the pool's files, nothing else.
    {
        FakeFs fs;
        seedWorkspace(fs);
        CHECK(saveToProject(fs, "song") == Result::kOk);
        CHECK(fs.files["ModularProjects/song/pool/project.mt"] == "proj");
        CHECK(fs.files["ModularProjects/song/pool/samples/instr03.wav"] == "wav3");
        CHECK(fs.files["ModularProjects/song/pool/samples/instr48.wav"] == "wav48");
        CHECK(fs.files["ModularProjects/song/pool/instruments/instrument_03.pti"] == "pti3");
        CHECK(fs.files["ModularProjects/song/pool/patterns/pattern_01.mtp"] == "pat");
        CHECK(fs.files["ModularProjects/song/pool/patterns/patternsMetadata"] == "meta");
        CHECK(!fs.exists("ModularProjects/song/pool/samples/instr04.wav"));
    }
    // A second save replaces the first: a slot emptied in between is gone from the project.
    {
        FakeFs fs;
        seedWorkspace(fs);
        CHECK(saveToProject(fs, "song") == Result::kOk);
        fs.files.erase("ModularWorkspace/pool/samples/instr03.wav");
        fs.files.erase("ModularWorkspace/pool/instruments/instrument_03.pti");
        fs.files["ModularWorkspace/pool/samples/instr05.wav"] = "wav5";
        CHECK(saveToProject(fs, "song") == Result::kOk);
        CHECK(!fs.exists("ModularProjects/song/pool/samples/instr03.wav"));
        CHECK(!fs.exists("ModularProjects/song/pool/instruments/instrument_03.pti"));
        CHECK(fs.files["ModularProjects/song/pool/samples/instr05.wav"] == "wav5");
    }
    // Load replaces the workspace pool with the project's copy.
    {
        FakeFs fs;
        seedWorkspace(fs);
        CHECK(saveToProject(fs, "song") == Result::kOk);
        fs.files["ModularWorkspace/pool/samples/instr07.wav"] = "stale";
        fs.files["ModularWorkspace/pool/samples/instr03.wav"] = "edited";
        CHECK(loadFromProject(fs, "song") == Result::kOk);
        CHECK(fs.files["ModularWorkspace/pool/samples/instr03.wav"] == "wav3");
        CHECK(!fs.exists("ModularWorkspace/pool/samples/instr07.wav"));
        CHECK(fs.files["ModularWorkspace/pool/project.mt"] == "proj");
    }
    // A project without a pool leaves the workspace untouched.
    {
        FakeFs fs;
        seedWorkspace(fs);
        CHECK(loadFromProject(fs, "song") == Result::kNoPool);
        CHECK(fs.files["ModularWorkspace/pool/samples/instr03.wav"] == "wav3");
    }
    // No workspace pool: nothing to save, and a missing project folder is not created out of thin air.
    {
        FakeFs fs;
        fs.dirs.insert("ModularProjects");
        fs.dirs.insert("ModularProjects/song");
        CHECK(saveToProject(fs, "song") == Result::kNoPool);
        CHECK(!fs.exists("ModularProjects/song/pool"));
    }
    // A failing copy is reported.
    {
        FakeFs fs;
        seedWorkspace(fs);
        fs.failPath = "ModularWorkspace/pool/samples/instr03.wav";
        CHECK(saveToProject(fs, "song") == Result::kIoError);
    }
    // The original files are never touched: only workspace paths and the project folder change.
    {
        FakeFs fs;
        seedWorkspace(fs);
        fs.files["Samples/kick.wav"] = "original";
        CHECK(saveToProject(fs, "song") == Result::kOk);
        CHECK(loadFromProject(fs, "song") == Result::kOk);
        CHECK(fs.files["Samples/kick.wav"] == "original");
    }
    std::printf("pool check: %d checks, %d failures\n", gChecks, gFails);
    return gFails == 0 ? 0 : 1;
}
