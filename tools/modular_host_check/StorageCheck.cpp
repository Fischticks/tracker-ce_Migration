// Host check of the patch file format and the Modular project store (fake file system).
#include "LoopStore.h"
#include "PatchModel.h"
#include "ModuleRegistry.h"
#include "ProjectStore.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace modular::model;
using namespace modular::storage;

static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

struct FakeIo : FileIo
{
    std::map<std::string, std::vector<uint8_t>> files;
    std::set<std::string> dirs, hidden, touched;
    bool failWrites = false;
    void note(const char* p) { touched.insert(p); }
    bool exists(const char* p) override { note(p); return files.count(p) || dirs.count(p); }
    bool makeDir(const char* p, bool h) override { note(p); dirs.insert(p); if (h) hidden.insert(p); return true; }
    bool readAll(const char* p, uint8_t* b, size_t cap, size_t* n) override
    {
        note(p); auto it = files.find(p); if (it == files.end() || it->second.size() > cap) return false;
        std::memcpy(b, it->second.data(), it->second.size()); *n = it->second.size(); return true;
    }
    bool writeAll(const char* p, const uint8_t* d, size_t n) override
    {
        note(p); if (failWrites) return false; files[p].assign(d, d + n); return true;
    }
    bool rename(const char* a, const char* b) override
    {
        note(a); note(b); auto it = files.find(a); if (it == files.end()) return false; files[b] = it->second; files.erase(it); return true;
    }
    bool readRange(const char* p, size_t off, uint8_t* b, size_t len) override
    {
        note(p); auto it = files.find(p); if (it == files.end() || it->second.size() < off + len) return false;
        std::memcpy(b, it->second.data() + off, len); return true;
    }
    bool remove(const char* p) override { note(p); return files.erase(p) > 0; }
    bool removeDirWithFiles(const char* p) override
    {
        note(p); const std::string pre = std::string(p) + "/"; bool any = dirs.erase(p) > 0;
        for (auto it = files.begin(); it != files.end();) { if (it->first.rfind(pre, 0) == 0) { it = files.erase(it); any = true; } else ++it; }
        return any;
    }
};

static bool addMod(PatchModel& m, int type, int col, int row, int page = 0)
{
    Edit e; e.kind = EditKind::kAddModule; e.type = ModuleTypeRef{ (uint16_t)type, 1 };
    e.page = page; e.column = col; e.row = row; return m.apply(e) == EditResult::kOk;
}
static void fill(PatchModel& m)
{
    CHECK(addMod(m, 0x11, 0, 0));                  // Osc
    const ModuleId osc = m.lastAddedModuleId();
    CHECK(addMod(m, 0x14, 0, 1, 2));               // VCA on page 3
    CHECK(addMod(m, 0x10, 0, 2));                  // Output
    const ModuleId out = m.lastAddedModuleId();
    Edit s; s.kind = EditKind::kSetValue; s.moduleId = osc; s.key = 1; s.value = 123.5f; CHECK(m.apply(s) == EditResult::kOk);
    Edit c; c.kind = EditKind::kConnect; c.connection.srcModule = osc; c.connection.srcPort = 20;
    c.connection.dstModule = out; c.connection.dstPort = 10; c.connection.strength = 2.5f; CHECK(m.apply(c) == EditResult::kOk);
}
static std::vector<uint8_t> bytes(const PatchModel& m)
{
    std::vector<uint8_t> b(PatchModel::kMaxFileBytes); b.resize(m.serialize(b.data(), b.size())); return b;
}

int main()
{
    {   // round trip
        PatchModel* a = new PatchModel(); fill(*a);
        auto f = bytes(*a); CHECK(!f.empty() && f.size() < PatchModel::kMaxFileBytes);
        PatchModel* b = new PatchModel();
        CHECK(b->deserialize(f.data(), f.size()) == PatchModel::LoadResult::kOk);
        CHECK(bytes(*b) == f); CHECK(b->checkInvariants());
        CHECK(b->moduleCount() == 3 && b->connectionCount() == 1);
        float v = 0; CHECK(b->getValue(1, 1, &v) && v == 123.5f);
        // an edit after loading still works (ids continue)
        CHECK(addMod(*b, 0x11, 5, 0) && b->lastAddedModuleId() == a->idsAllocated() + 1);
        // serialize into a too-small buffer fails cleanly
        uint8_t tiny[8]; CHECK(a->serialize(tiny, sizeof(tiny)) == 0);
        uint8_t small[200]; CHECK(a->serialize(small, sizeof(small)) == 0);
        delete a; delete b;
    }
    {   // corruption leaves the patch untouched
        PatchModel* a = new PatchModel(); fill(*a); auto f = bytes(*a);
        PatchModel* b = new PatchModel(); addMod(*b, 0x16, 3, 3); auto before = bytes(*b);
        auto bad = f; bad[bad.size() / 2] ^= 0x40;
        CHECK(b->deserialize(bad.data(), bad.size()) == PatchModel::LoadResult::kBadChecksum && bytes(*b) == before);
        auto magic = f; magic[0] = 'X';
        CHECK(b->deserialize(magic.data(), magic.size()) == PatchModel::LoadResult::kBadMagic && bytes(*b) == before);
        auto ver = f; ver[4] = 9;
        CHECK(b->deserialize(ver.data(), ver.size()) == PatchModel::LoadResult::kBadVersion && bytes(*b) == before);
        CHECK(b->deserialize(f.data(), 10) == PatchModel::LoadResult::kTooShort && bytes(*b) == before);
        CHECK(b->deserialize(f.data(), f.size() - 3) == PatchModel::LoadResult::kTooShort && bytes(*b) == before);
        // a valid checksum over nonsense (module id beyond the counter) is rejected as corrupt
        auto junk = f; const size_t p = 16 + 6 + 48 * 21; junk[p] = 0xFF; junk[p + 1] = 0x7F; // first module id
        uint32_t c = 0xFFFFFFFFu; for (size_t i = 16; i < junk.size(); ++i) { c ^= junk[i]; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); } c = ~c;
        std::memcpy(&junk[12], &c, 4);
        CHECK(b->deserialize(junk.data(), junk.size()) == PatchModel::LoadResult::kCorrupt && bytes(*b) == before);
        // unknown module type
        auto unk = f; unk[p + 2] = 0xEE; unk[p + 3] = 0x7E; c = 0xFFFFFFFFu;
        for (size_t i = 16; i < unk.size(); ++i) { c ^= unk[i]; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); } c = ~c; std::memcpy(&unk[12], &c, 4);
        CHECK(b->deserialize(unk.data(), unk.size()) == PatchModel::LoadResult::kUnknownType && bytes(*b) == before);
        delete a; delete b;
    }
    {   // projects can live in sub-folders of ModularProjects
        PatchModel* p = new PatchModel(); FakeIo io; ProjectStore st(io, *p); fill(*p);
        CHECK(st.saveProject("Jams/2027/Take 1") == StoreResult::kOk && std::strcmp(st.currentName(), "Jams/2027/Take 1") == 0 &&
              std::strcmp(st.currentLeaf(), "Take 1") == 0 && io.files.count("ModularProjects/Jams/2027/Take 1/patch.mdp"));
        CHECK(st.loadProject("Jams/2027/Take 1") == StoreResult::kOk && st.recentCount() == 1 && std::strcmp(st.recentName(0), "Jams/2027/Take 1") == 0);
        CHECK(st.saveProject("Top") == StoreResult::kOk && std::strcmp(st.currentLeaf(), "Top") == 0);
        CHECK(st.deleteProject("Jams/2027/Take 1") == StoreResult::kOk && !io.files.count("ModularProjects/Jams/2027/Take 1/patch.mdp"));
        delete p;
    }
    {   // project store
        PatchModel* p = new PatchModel(); FakeIo io; ProjectStore st(io, *p);
        CHECK(!ProjectStore::validName("") && !ProjectStore::validName("a//b") && !ProjectStore::validName("/a") && !ProjectStore::validName("a/") && !ProjectStore::validName("a/.hid") && !ProjectStore::validName("a/b./c") && !ProjectStore::validName("a/b/c/d/e") && ProjectStore::validName("a/b/c/d") && !ProjectStore::validName(".hid") &&
              !ProjectStore::validName("x.") && !ProjectStore::validName("a:b") && !ProjectStore::validName("0123456789012345678901234567890") &&
              ProjectStore::validName("My Patch 01") && ProjectStore::validName("Bass-Line_2"));
        CHECK(st.saveProject("../evil") == StoreResult::kBadName && st.saveProject("a/../evil") == StoreResult::kBadName);
        fill(*p); CHECK(st.modified() && !st.hasName());
        CHECK(st.saveProject("Song One") == StoreResult::kOk && !st.modified() && std::strcmp(st.currentName(), "Song One") == 0);
        CHECK(io.files.count("ModularProjects/Song One/patch.mdp") && !io.files.count("ModularProjects/Song One/patch.mdp.tmp"));
        CHECK(io.hidden.count("ModularWorkspace") && io.files.count("ModularWorkspace/workspace.mdp"));
        const auto saved = bytes(*p);
        addMod(*p, 0x16, 6, 3); CHECK(st.modified());
        CHECK(st.autosaveWorkspace() == StoreResult::kOk);
        auto rev = io.files["ModularWorkspace/workspace.mdp"]; io.files["ModularWorkspace/workspace.mdp"].clear();
        CHECK(st.autosaveWorkspace() == StoreResult::kOk && io.files["ModularWorkspace/workspace.mdp"].empty()); // unchanged: not rewritten
        io.files["ModularWorkspace/workspace.mdp"] = rev;
        // load the saved project back over the edited patch
        CHECK(st.loadProject("Song One") == StoreResult::kOk && bytes(*p) == saved && !st.modified());
        CHECK(st.loadProject("Nope") == StoreResult::kNotFound);
        // a corrupt project file does not change the patch
        io.files["ModularProjects/Broken/patch.mdp"] = std::vector<uint8_t>(100, 0x55);
        CHECK(st.loadProject("Broken") == StoreResult::kBadFile && bytes(*p) == saved && std::strcmp(st.currentName(), "Song One") == 0);
        // failed write keeps the old file
        const auto old = io.files["ModularProjects/Song One/patch.mdp"]; addMod(*p, 0x16, 6, 3); io.failWrites = true;
        CHECK(st.saveProject("Song One") == StoreResult::kIoError && io.files["ModularProjects/Song One/patch.mdp"] == old && st.modified());
        io.failWrites = false;
        // workspace restore into a fresh session
        CHECK(st.saveWorkspace() == StoreResult::kOk);
        PatchModel* q = new PatchModel(); ProjectStore st2(io, *q);
        CHECK(st2.loadWorkspace() == StoreResult::kOk && bytes(*q) == bytes(*p) && std::strcmp(st2.currentName(), "Song One") == 0 && st2.modified());
        // recent list and delete
        CHECK(st.saveProject("Second") == StoreResult::kOk && st.recentCount() == 2 && std::strcmp(st.recentName(0), "Second") == 0 &&
              std::strcmp(st.recentName(1), "Song One") == 0);
        CHECK(st.loadProject("Song One") == StoreResult::kOk && std::strcmp(st.recentName(0), "Song One") == 0 && st.recentCount() == 2);
        CHECK(st.deleteProject("Song One") == StoreResult::kBadName); // open project is protected
        CHECK(st.deleteProject("Second") == StoreResult::kOk && !io.files.count("ModularProjects/Second/patch.mdp") && st.recentCount() == 1);
        CHECK(st.deleteProject("Second") == StoreResult::kNotFound);
        { PatchModel* r = new PatchModel(); ProjectStore s3(io, *r); s3.loadRecent(); CHECK(s3.recentCount() == 1 && std::strcmp(s3.recentName(0), "Song One") == 0); delete r; }
        for (int i = 0; i < 12; ++i) { char nm[16]; std::snprintf(nm, sizeof(nm), "P%02d", i); CHECK(st.saveProject(nm) == StoreResult::kOk); }
        CHECK(st.recentCount() == ProjectStore::kRecentMax && std::strcmp(st.recentName(0), "P11") == 0);
        CHECK(st.loadProject("Song One") == StoreResult::kOk);
        // new project
        st2.newProject(); CHECK(q->moduleCount() == 0 && !st2.hasName() && !st2.modified());
        // isolation: nothing outside the two Modular folders was ever touched, in particular not the Tracker CE ones
        for (const std::string& t : io.touched)
            CHECK(t.rfind("ModularProjects", 0) == 0 || t.rfind("ModularWorkspace", 0) == 0);
        CHECK(!io.touched.count("Workspace") && !io.touched.count("Projects"));
        delete p; delete q;
    }
    // Loop store: Looper / CV Loop contents are saved with the project as WAV files and restored into the modules
    {
        struct TestHost : LoopHost
        {
            std::map<uint16_t, std::vector<int16_t>> mem; std::map<uint16_t, uint32_t> count; std::map<uint16_t, uint32_t> applied;
            std::vector<uint16_t> held; int syncs = 0; bool full = false;
            bool info(ModuleId id, int16_t** d, uint32_t* cap, uint32_t* cnt, uint32_t* rate) override
            {
                auto it = mem.find(id); if (it == mem.end()) return false;
                *d = it->second.data(); *cap = (uint32_t)it->second.size(); *cnt = count[id]; *rate = id == 2 ? 5512 : 44100; return true;
            }
            bool restoreBegin(ModuleId id) override { if (full) return false; held.push_back(id); return true; }
            void restoreApply(ModuleId id, uint32_t f) override { applied[id] = f; }
            void sync() override { ++syncs; }
        };
        FakeIo io; PatchModel* p = new PatchModel();
        CHECK(addMod(*p, 0x4F, 0, 0) && addMod(*p, 0x50, 0, 1) && addMod(*p, 0x4F, 0, 2) && addMod(*p, 0x11, 0, 3));
        TestHost h; h.mem[1].assign(65536, 0); h.mem[2].assign(32768, 0); h.mem[3].assign(65536, 0);
        for (int i = 0; i < 1000; ++i) h.mem[1][i] = (int16_t)(i * 13 - 6000);
        h.count[1] = 1000; h.mem[2][0] = 123; h.mem[2][1] = -7; h.count[2] = 2; h.count[3] = 0; // module 3 empty
        CHECK(saveLoops(io, h, *p, "ModularProjects/X"));
        CHECK(io.files.count("ModularProjects/X/loops/1.wav") && io.files.count("ModularProjects/X/loops/2.wav") && !io.files.count("ModularProjects/X/loops/3.wav"));
        const auto& w = io.files["ModularProjects/X/loops/1.wav"];
        uint32_t ns = 0, sr = 0; CHECK(w.size() == 44 + 2000 && parseWavHeader(w.data(), &ns, &sr) && ns == 1000 && sr == 44100);
        { uint32_t n2 = 0, r2 = 0; const auto& w2 = io.files["ModularProjects/X/loops/2.wav"]; CHECK(parseWavHeader(w2.data(), &n2, &r2) && n2 == 2 && r2 == 5512); }
        // restore into a cleared engine
        TestHost g; g.mem[1].assign(65536, 0); g.mem[2].assign(32768, 0); g.mem[3].assign(65536, 0); g.count[1] = 0;
        CHECK(loadLoops(io, g, *p, "ModularProjects/X"));
        CHECK(g.syncs == 1 && g.held.size() == 2 && g.applied[1] == 1000 && g.applied[2] == 2 && !g.applied.count(3));
        CHECK(g.mem[1] == h.mem[1] && g.mem[2][0] == 123 && g.mem[2][1] == -7);
        // a loop longer than the module's memory is cut; a broken file reports an error and restores nothing
        TestHost s; s.mem[1].assign(500, 0); s.mem[2].assign(32768, 0);
        CHECK(loadLoops(io, s, *p, "ModularProjects/X") && s.applied[1] == 500);
        io.files["ModularProjects/X/loops/2.wav"].resize(20);
        TestHost b; b.mem[1].assign(65536, 0); b.mem[2].assign(32768, 0);
        CHECK(!loadLoops(io, b, *p, "ModularProjects/X") && b.applied[2] == 0 && b.applied[1] == 1000);
        // a full restore table skips the loop but the others still load
        TestHost f2; f2.mem[1].assign(65536, 0); f2.full = true;
        CHECK(loadLoops(io, f2, *p, "ModularProjects/X") && f2.applied.empty() && f2.syncs == 1);
        // saving again replaces the folder: an emptied loop leaves no stale file
        h.count[2] = 0; CHECK(saveLoops(io, h, *p, "ModularProjects/X") && !io.files.count("ModularProjects/X/loops/2.wav") && io.files.count("ModularProjects/X/loops/1.wav"));
        delete p;
    }
    std::printf("storage check: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
