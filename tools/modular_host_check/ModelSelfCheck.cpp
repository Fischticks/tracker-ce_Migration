// Host-only self-check of the authored patch model (core/modular/model).
// Builds with the system C++ compiler on a development host; it does NOT run on the Tracker and is
// NOT firmware or hardware validation. It exercises the invariants of D-016, D-017, D-018 and ID
// non-reuse, using the clearly named TEST module types only.
#include "PatchModel.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <map>

using namespace modular::model;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                           \
    do                                                                                        \
    {                                                                                         \
        ++g_checks;                                                                           \
        if (!(cond))                                                                          \
        {                                                                                     \
            ++g_failures;                                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);                       \
        }                                                                                     \
    } while (0)

// Observable state, connections sorted so restore order does not matter. Excludes the id counter.
static std::string snapshot(const PatchModel& m)
{
    std::string s;
    char buf[160];
    std::vector<std::string> mods;
    for (unsigned id = 1; id <= m.idsAllocated(); ++id)
    {
        const ModuleRecord* r = m.findModule(static_cast<ModuleId>(id));
        if (r == nullptr)
            continue;
        LayoutEntry le;
        m.getLayout(r->id, &le);
        std::snprintf(buf, sizeof buf, "M%u t%04x v%u p%u c%u r%u |", r->id, r->type.typeId,
                      r->type.typeVersion, le.page, le.column, le.row);
        std::string e = buf;
        for (unsigned i = 0; i < r->slotCount; ++i)
        {
            std::snprintf(buf, sizeof buf, " k%u:%u=%.9g", r->slots[i].key,
                          static_cast<unsigned>(r->slots[i].kind), r->slots[i].value);
            e += buf;
        }
        mods.push_back(e);
    }
    std::vector<std::string> conns;
    for (unsigned i = 0; i < m.connectionCount(); ++i)
    {
        const ConnectionRecord& c = m.connectionAt(static_cast<uint16_t>(i));
        std::snprintf(buf, sizeof buf, "C %u.%u->%u.%u s=%.9g f=%u", c.srcModule, c.srcPort,
                      c.dstModule, c.dstPort, c.strength, c.flags);
        conns.push_back(buf);
    }
    std::sort(conns.begin(), conns.end());
    for (auto& e : mods)
        s += e + "\n";
    for (auto& e : conns)
        s += e + "\n";
    for (unsigned p = 0; p < kMaxPages; ++p)
    {
        s += std::string("P") + std::to_string(p) + "=" + m.pageName(static_cast<uint8_t>(p)) + "\n";
    }
    s += "n=" + std::to_string(m.moduleCount()) + "/" + std::to_string(m.connectionCount()) + "\n";
    return s;
}

static Edit makeAdd(uint16_t type, uint8_t page, uint8_t col, uint8_t row)
{
    Edit e;
    e.kind = EditKind::kAddModule;
    e.type = { type, 1 };
    e.page = page;
    e.column = col;
    e.row = row;
    return e;
}
static Edit makeMove(ModuleId id, uint8_t page, uint8_t col, uint8_t row)
{
    Edit e;
    e.kind = EditKind::kMoveModule;
    e.moduleId = id;
    e.page = page;
    e.column = col;
    e.row = row;
    return e;
}
static Edit makeRemove(ModuleId id)
{
    Edit e;
    e.kind = EditKind::kRemoveModule;
    e.moduleId = id;
    return e;
}
static Edit makeConn(EditKind k, ModuleId s, PortKey sp, ModuleId d, PortKey dp, float str = 1.0f)
{
    Edit e;
    e.kind = k;
    e.connection.srcModule = s;
    e.connection.srcPort = sp;
    e.connection.dstModule = d;
    e.connection.dstPort = dp;
    e.connection.strength = str;
    return e;
}
static Edit makeSet(ModuleId id, ValueKey k, float v)
{
    Edit e;
    e.kind = EditKind::kSetValue;
    e.moduleId = id;
    e.key = k;
    e.value = v;
    return e;
}
static Edit makePageName(uint8_t page, const char* n)
{
    Edit e;
    e.kind = EditKind::kSetPageName;
    e.page = page;
    std::strncpy(e.name, n, kPageNameCapacity - 1);
    return e;
}

// Apply and require the model to stay consistent.
static EditResult run(PatchModel& m, const Edit& e, Edit* inv = nullptr)
{
    EditResult r = m.apply(e, inv);
    CHECK(m.checkInvariants());
    return r;
}

// A rejected edit must leave the model exactly as it was.
static void expectRejected(PatchModel& m, const Edit& e, EditResult want)
{
    std::string before = snapshot(m);
    uint16_t idsBefore = m.idsAllocated();
    Edit inv;
    inv.kind = EditKind::kAddModule; // sentinel; must stay untouched on failure
    EditResult r = run(m, e, &inv);
    if (r != want) std::printf("expectRejected got %d want %d kind %d page %d col %d row %d\n", (int)r, (int)want, (int)e.kind, (int)e.page, (int)e.column, (int)e.row);
    CHECK(r == want);
    CHECK(snapshot(m) == before);
    CHECK(m.idsAllocated() == idsBefore);
    CHECK(inv.kind == EditKind::kAddModule);
}

static void testPlacement()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    Edit inv;
    CHECK(run(m, makeAdd(kTestTypeSource, 0, 0, 0), &inv) == EditResult::kOk);
    CHECK(m.lastAddedModuleId() == 1);
    CHECK(run(m, makeAdd(kTestTypeGain, 0, 2, 0)) == EditResult::kOk); // blocks 2..3
    CHECK(run(m, makeAdd(kTestTypeSink, 0, 5, 0)) == EditResult::kOk);
    CHECK(m.moduleCount() == 3);
    float v = 0;
    CHECK(m.getValue(2, 1, &v) && v == 1.0f); // default of test.gain parameter 1

    // D-017: no overlap, no out-of-grid, nothing displaced
    expectRejected(m, makeAdd(kTestTypeSource, 0, 3, 0), EditResult::kPlacementOverlap);
    expectRejected(m, makeAdd(kTestTypeWide, 0, 11, 1), EditResult::kPlacementOutOfGrid); // wraps to 4 rows: 1..4 is off the grid
    expectRejected(m, makeAdd(kTestTypeWide, 0, 9, 3), EditResult::kPlacementOutOfGrid);  // wraps to 2 rows: 3..4 is off the grid
    expectRejected(m, makeAdd(kTestTypeSink, 0, 12, 0), EditResult::kPlacementOutOfGrid);
    expectRejected(m, makeAdd(kTestTypeSink, 0, 0, kGridRows), EditResult::kPlacementOutOfGrid);
    expectRejected(m, makeAdd(kTestTypeSink, kMaxPages, 0, 0), EditResult::kNoSuchPage);
    expectRejected(m, makeAdd(0x1234, 0, 8, 1), EditResult::kUnknownType);
    CHECK(run(m, makeAdd(kTestTypeWide, 0, 8, 0)) == EditResult::kOk); // exactly fits 8..11
    // same cells on another page and another row are fine
    CHECK(run(m, makeAdd(kTestTypeWide, 1, 8, 0)) == EditResult::kOk);
    // module wrapping: a wide module wraps under its origin column (10,1),(11,1),(10,2),(11,2)
    CHECK(run(m, makeAdd(kTestTypeWide, 0, 10, 1)) == EditResult::kOk);
    CHECK(m.moduleAtCell(0, 10, 2) == m.lastAddedModuleId() && m.moduleAtCell(0, 11, 2) == m.lastAddedModuleId());
    CHECK(m.moduleAtCell(0, 9, 2) == kInvalidModuleId && m.moduleAtCell(0, 10, 3) == kInvalidModuleId);
    expectRejected(m, makeAdd(kTestTypeSink, 0, 11, 2), EditResult::kPlacementOverlap);
    CHECK(run(m, makeAdd(kTestTypeSink, 0, 9, 2)) == EditResult::kOk);
    CHECK(m.checkInvariants());
    delete mp;
}

static void testMoveKeepsIdentityAndConnections()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    run(m, makeAdd(kTestTypeSource, 0, 0, 0));
    run(m, makeAdd(kTestTypeGain, 0, 2, 0));
    run(m, makeAdd(kTestTypeSink, 0, 5, 0));
    CHECK(run(m, makeConn(EditKind::kConnect, 1, 1, 2, 1, 0.5f)) == EditResult::kOk);
    CHECK(run(m, makeConn(EditKind::kConnect, 2, 2, 3, 1, 0.25f)) == EditResult::kOk);
    CHECK(run(m, makeSet(2, 1, 0.75f)) == EditResult::kOk);
    std::string before = snapshot(m);

    // D-016: move to another page; identity, values, connections intact
    Edit inv;
    CHECK(run(m, makeMove(2, 1, 6, 2), &inv) == EditResult::kOk);
    LayoutEntry le;
    CHECK(m.getLayout(2, &le) && le.page == 1 && le.column == 6 && le.row == 2);
    CHECK(m.connectionCount() == 2);
    float v = 0;
    CHECK(m.getValue(2, 1, &v) && v == 0.75f);
    CHECK(m.findModule(2) != nullptr && m.findModule(2)->id == 2);
    CHECK(run(m, inv) == EditResult::kOk); // inverse moves it back
    CHECK(snapshot(m) == before);

    // rejected moves change nothing
    expectRejected(m, makeMove(2, 0, 4, 0), EditResult::kPlacementOverlap); // gain 4..5 hits sink@5
    expectRejected(m, makeMove(2, 0, 11, 3), EditResult::kPlacementOutOfGrid);
    expectRejected(m, makeMove(99, 0, 0, 3), EditResult::kNoSuchModule);
    // overlapping its own old cells is fine
    CHECK(run(m, makeMove(2, 0, 3, 0)) == EditResult::kOk);
    delete mp;
}

static void testConnectionRules()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    run(m, makeAdd(kTestTypeSource, 0, 0, 0)); // 1
    run(m, makeAdd(kTestTypeSource, 0, 1, 0)); // 2
    run(m, makeAdd(kTestTypeGain, 0, 2, 0));   // 3
    run(m, makeAdd(kTestTypeSink, 0, 5, 0));   // 4
    CHECK(run(m, makeConn(EditKind::kConnect, 1, 1, 3, 1)) == EditResult::kOk);
    CHECK(run(m, makeConn(EditKind::kConnect, 2, 1, 3, 1)) == EditResult::kOk); // fan-in allowed
    CHECK(run(m, makeConn(EditKind::kConnect, 1, 1, 4, 1)) == EditResult::kOk); // fan-out allowed
    expectRejected(m, makeConn(EditKind::kConnect, 1, 1, 3, 1), EditResult::kDuplicateConnection);
    expectRejected(m, makeConn(EditKind::kConnect, 3, 1, 4, 1), EditResult::kWrongDirection); // in->in
    expectRejected(m, makeConn(EditKind::kConnect, 4, 1, 3, 1), EditResult::kWrongDirection); // in->in
    expectRejected(m, makeConn(EditKind::kConnect, 1, 9, 3, 1), EditResult::kNoSuchPort);
    expectRejected(m, makeConn(EditKind::kConnect, 1, 1, 77, 1), EditResult::kNoSuchModule);
    expectRejected(m, makeConn(EditKind::kConnect, 1, 1, 4, 1, NAN), EditResult::kInvalidValue);
    // feedback is not forbidden by the model (D-014): gain out -> its own input
    CHECK(run(m, makeConn(EditKind::kConnect, 3, 2, 3, 1)) == EditResult::kOk);
    // disconnect keeps strength in its inverse
    Edit inv;
    CHECK(run(m, makeConn(EditKind::kConnect, 2, 1, 4, 1, 0.125f)) == EditResult::kOk);
    std::string before = snapshot(m);
    CHECK(run(m, makeConn(EditKind::kDisconnect, 2, 1, 4, 1), &inv) == EditResult::kOk);
    CHECK(inv.kind == EditKind::kConnect && inv.connection.strength == 0.125f);
    CHECK(run(m, inv) == EditResult::kOk);
    CHECK(snapshot(m) == before);
    expectRejected(m, makeConn(EditKind::kDisconnect, 4, 1, 3, 1), EditResult::kNoSuchConnection);
    delete mp;
}

static void testRemoveUndoAndIdNonReuse()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    run(m, makeAdd(kTestTypeSource, 0, 0, 0)); // 1
    run(m, makeAdd(kTestTypeGain, 0, 2, 0));   // 2
    run(m, makeAdd(kTestTypeSink, 0, 5, 0));   // 3
    run(m, makeConn(EditKind::kConnect, 1, 1, 2, 1, 0.5f));
    run(m, makeConn(EditKind::kConnect, 2, 2, 3, 1, 0.25f));
    run(m, makeConn(EditKind::kConnect, 2, 2, 2, 1, 0.9f)); // self feedback
    run(m, makeSet(2, 1, 0.3f));
    run(m, makeSet(2, 2, 3.0f));
    std::string before = snapshot(m);

    Edit inv;
    CHECK(run(m, makeRemove(2), &inv) == EditResult::kOk); // D-018
    CHECK(m.findModule(2) == nullptr);
    CHECK(m.connectionCount() == 0); // all three were incident to module 2
    CHECK(inv.kind == EditKind::kRestoreModule && inv.restoredConnectionCount == 3);

    // ID non-reuse: a new module gets a fresh id even though id 2 is free
    CHECK(run(m, makeAdd(kTestTypeSink, 0, 2, 0)) == EditResult::kOk);
    CHECK(m.lastAddedModuleId() == 4);
    CHECK(m.idsAllocated() == 4);
    // restoring over a live placement is rejected atomically (cell 2 now occupied by module 4)
    expectRejected(m, inv, EditResult::kPlacementOverlap);
    // free the cell again and restore: same id, values, layout and connections
    Edit inv2;
    CHECK(run(m, makeRemove(4), &inv2) == EditResult::kOk);
    CHECK(run(m, inv) == EditResult::kOk);
    CHECK(m.idsAllocated() == 4); // restoring does not allocate
    CHECK(snapshot(m) == before);
    // id already in use
    expectRejected(m, inv, EditResult::kIdInUse);
    delete mp;
}

static void testRestoreAtomicity()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    run(m, makeAdd(kTestTypeSource, 0, 0, 0)); // 1
    run(m, makeAdd(kTestTypeGain, 0, 2, 0));   // 2
    run(m, makeConn(EditKind::kConnect, 1, 1, 2, 1));
    Edit inv;
    run(m, makeRemove(2), &inv);
    // Now remove module 1 as well, so the restore's connection partner no longer exists.
    Edit inv1;
    run(m, makeRemove(1), &inv1);
    expectRejected(m, inv, EditResult::kNoSuchModule); // partial restore must not happen
    // restoring in reverse order works
    CHECK(run(m, inv1) == EditResult::kOk);
    CHECK(run(m, inv) == EditResult::kOk);
    CHECK(m.connectionCount() == 1);
    delete mp;
}

static void testValuesAndPages()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    run(m, makeAdd(kTestTypeGain, 0, 0, 0)); // 1
    Edit inv;
    CHECK(run(m, makeSet(1, 1, 0.5f), &inv) == EditResult::kOk);
    CHECK(inv.value == 1.0f);
    CHECK(run(m, inv) == EditResult::kOk);
    float v = 0;
    CHECK(m.getValue(1, 1, &v) && v == 1.0f);
    expectRejected(m, makeSet(1, 77, 1.0f), EditResult::kNoSuchValue);
    expectRejected(m, makeSet(9, 1, 1.0f), EditResult::kNoSuchModule);
    expectRejected(m, makeSet(1, 1, NAN), EditResult::kInvalidValue);
    CHECK(run(m, makePageName(1, "Drums"), &inv) == EditResult::kOk);
    CHECK(std::strcmp(m.pageName(1), "Drums") == 0 && inv.name[0] == '\0');
    CHECK(run(m, inv) == EditResult::kOk);
    CHECK(m.pageName(1)[0] == '\0');
    Edit longName;
    longName.kind = EditKind::kSetPageName;
    longName.page = 0;
    std::memset(longName.name, 'x', kPageNameCapacity); // no terminator within capacity
    expectRejected(m, longName, EditResult::kInvalidEdit);
    expectRejected(m, makePageName(kMaxPages, "x"), EditResult::kNoSuchPage);
    delete mp;
}

static void testCapacity()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    // 16 sources then 16 sinks across pages: 12 per row, 4 rows, 4 pages
    unsigned placed = 0;
    for (unsigned i = 0; i < kMaxModules; ++i)
    {
        uint16_t type = (i < 16) ? kTestTypeSource : kTestTypeSink;
        uint8_t page = static_cast<uint8_t>(i / 12 / kGridRows);
        uint8_t row = static_cast<uint8_t>((i / 12) % kGridRows);
        uint8_t col = static_cast<uint8_t>(i % 12);
        CHECK(run(m, makeAdd(type, page, col, row)) == EditResult::kOk);
        ++placed;
    }
    CHECK(placed == kMaxModules && m.moduleCount() == kMaxModules);
    expectRejected(m, makeAdd(kTestTypeSink, 3, 11, 3), EditResult::kModelFull);
    // ids 1..16 are sources, 17..32 sinks: 16 x 8 = 128 distinct connections
    unsigned made = 0;
    for (unsigned s = 1; s <= 16; ++s)
        for (unsigned d = 17; d <= 24; ++d)
        {
            CHECK(run(m, makeConn(EditKind::kConnect, static_cast<ModuleId>(s), 1,
                                  static_cast<ModuleId>(d), 1)) == EditResult::kOk);
            ++made;
        }
    CHECK(made == kMaxConnections && m.connectionCount() == kMaxConnections);
    expectRejected(m, makeConn(EditKind::kConnect, 1, 1, 25, 1), EditResult::kModelFull);
    // removing a module with many incident connections still works and is undoable
    std::string before = snapshot(m);
    Edit inv;
    CHECK(run(m, makeRemove(1), &inv) == EditResult::kOk);
    CHECK(inv.restoredConnectionCount == 8);
    CHECK(run(m, inv) == EditResult::kOk);
    CHECK(snapshot(m) == before);
    delete mp;
}

// Deterministic pseudo-random walk: every rejected edit leaves state identical; every successful
// edit's inverse restores the previous state, and re-applying the inverse's inverse returns to the
// new state.
static void testRandomWalk()
{
    PatchModel* mp = new PatchModel();
    PatchModel& m = *mp;
    uint32_t rng = 0x12345678u;
    auto next = [&](uint32_t n) {
        rng = rng * 1664525u + 1013904223u;
        return (rng >> 8) % n;
    };
    std::map<int, unsigned> hist;
    unsigned ok = 0, rejected = 0, roundTrips = 0;
    const uint16_t types[4] = { kTestTypeSource, kTestTypeGain, kTestTypeSink, kTestTypeWide };
    const unsigned kSteps = 30000;
    uint16_t lastIds = 0;
    Edit* inv = new Edit();
    Edit* inv2 = new Edit();
    for (unsigned step = 0; step < kSteps; ++step)
    {
        Edit e;
        uint32_t pick = next(100);
        // Prefer ids of live modules so edits are meaningful; sometimes use a stale or unknown id.
        auto pickId = [&]() -> ModuleId {
            std::vector<ModuleId> live;
            for (unsigned id = 1; id <= m.idsAllocated(); ++id)
                if (m.findModule(static_cast<ModuleId>(id)))
                    live.push_back(static_cast<ModuleId>(id));
            if (!live.empty() && next(100) < 85)
                return live[next(static_cast<uint32_t>(live.size()))];
            return static_cast<ModuleId>(1 + next(m.idsAllocated() + 3));
        };
        ModuleId anyId = pickId();
        PortKey p1 = static_cast<PortKey>(1 + next(2)), p2 = static_cast<PortKey>(1 + next(2));
        if (pick < 22)
            e = makeAdd(types[next(4)], static_cast<uint8_t>(next(kMaxPages)),
                        static_cast<uint8_t>(next(kGridColumns)),
                        static_cast<uint8_t>(next(kGridRows + 1)));
        else if (pick < 36)
            e = makeRemove(anyId);
        else if (pick < 55)
            e = makeMove(anyId, static_cast<uint8_t>(next(kMaxPages + 1)),
                         static_cast<uint8_t>(next(kGridColumns + 1)),
                         static_cast<uint8_t>(next(kGridRows + 1)));
        else if (pick < 80)
            e = makeConn(EditKind::kConnect, anyId, p1, pickId(), p2,
                         static_cast<float>(next(100)) / 100.0f);
        else if (pick < 90)
        {
            if (m.connectionCount() > 0)
            {
                const ConnectionRecord& c = m.connectionAt(static_cast<uint16_t>(next(m.connectionCount())));
                e = makeConn(EditKind::kDisconnect, c.srcModule, c.srcPort, c.dstModule, c.dstPort);
            }
            else
                e = makeConn(EditKind::kDisconnect, 1, 1, 2, 1);
        }
        else
            e = makeSet(anyId, static_cast<ValueKey>(1 + next(3)), static_cast<float>(next(1000)) / 10.0f);

        std::string s0 = snapshot(m);
        uint16_t idsBefore = m.idsAllocated();
        EditResult r = m.apply(e, inv);
        CHECK(m.checkInvariants());
        CHECK(m.idsAllocated() >= idsBefore && m.idsAllocated() >= lastIds);
        lastIds = m.idsAllocated();
        ++hist[static_cast<int>(r)];
        if (r != EditResult::kOk)
        {
            ++rejected;
            CHECK(snapshot(m) == s0); // atomic rejection
            continue;
        }
        ++ok;
        std::string s1 = snapshot(m);
        if (step % 5 == 0) // round trip on a fraction of the successes to keep the run fast
        {
            EditResult u = m.apply(*inv, inv2);
            CHECK(u == EditResult::kOk);
            CHECK(m.checkInvariants());
            CHECK(snapshot(m) == s0); // undo restores the previous state
            EditResult rd = m.apply(*inv2, nullptr);
            CHECK(rd == EditResult::kOk);
            CHECK(m.checkInvariants());
            CHECK(snapshot(m) == s1); // redo returns to the edited state
            ++roundTrips;
        }
    }
    std::printf("random walk: %u steps, %u accepted, %u rejected, %u undo/redo round trips\n", kSteps, ok, rejected, roundTrips);
    static const char* names[] = { "Ok", "InvalidEdit", "UnknownType", "DescriptorTooLarge", "NoSuchModule", "NoSuchPage", "NoSuchPort", "NoSuchValue", "PlacementOutOfGrid", "PlacementOverlap", "ModelFull", "IdsExhausted", "IdInUse", "WrongDirection", "DuplicateConnection", "NoSuchConnection", "InvalidValue" };
    for (auto& kv : hist)
        std::printf("  %-20s %u\n", names[kv.first], kv.second);
    CHECK(ok > 1000 && rejected > 1000);
    delete inv;
    delete inv2;
    delete mp;
}

int main()
{
    std::printf("modular model host self-check (HOST ONLY, not firmware/hardware evidence)\n");
    std::printf("sizeof: PatchModel=%zu Edit=%zu ModuleRecord=%zu ConnectionRecord=%zu LayoutEntry=%zu\n",
                sizeof(PatchModel), sizeof(Edit), sizeof(ModuleRecord), sizeof(ConnectionRecord), sizeof(LayoutEntry));
    testPlacement();
    testMoveKeepsIdentityAndConnections();
    testConnectionRules();
    testRemoveUndoAndIdNonReuse();
    testRestoreAtomicity();
    testValuesAndPages();
    testCapacity();
    testRandomWalk();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
