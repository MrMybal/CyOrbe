// CyOrbe.PersistenceSafetyRegression: saves, sectors, rollback and replication that used to lose
// data without an error (audit of 2026-12-22). Each case names the finding it covers.
//   CyOrbePersistenceSafetyTests [case...]   runs the named cases only.
#include "cyorbe/CyOrbe.h"
#include "cyorbe/persistence/PrefabAsset.h"
#include "cyorbe/persistence/Replication.h"
#include "cyorbe/persistence/SectorStreamer.h"
#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

struct Life {
    int32_t points{0};
};

struct Title {
    std::string text;
};

struct Owns {
    static constexpr cyorbe::RelationId id = cyorbe::stableRelationId("test.Owns");
    static constexpr std::string_view name = "test.Owns";
};

} // namespace

template <>
struct cykive::TypeSchema<Life> {
    static constexpr std::string_view kTypeName = "test.Life";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("points", &Life::points); }
};

template <>
struct cykive::TypeSchema<Title> {
    static constexpr std::string_view kTypeName = "test.Title";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("text", &Title::text); }
};

namespace {

cyorbe::PersistenceRegistry makeRollbackRegistry() {
    cyorbe::PersistenceRegistry registry;
    registry.registerComponent<Life>({}, {}, false, true);
    registry.registerComponent<Title>({}, {}, false, true);
    return registry;
}

cyorbe::EntityId spawn(cyorbe::World& world, int32_t points, const char* title = "a title long enough to be on the heap") {
    const auto e = world.createEntity();
    world.add<cyorbe::RollbackStateTag>(e);
    world.add<Life>(e, points);
    world.add<Title>(e, Title{title});
    return e;
}

// B4 (a): what was destroyed after the capture comes back, under its id.
void testRollbackRestoresDestroyedEntities() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto a = spawn(world, 1);
    const auto b = spawn(world, 2);
    const auto child = spawn(world, 3);
    CHECK(world.addRelation<cyorbe::ChildOf>(child, b));
    CHECK(world.addRelation<Owns>(a, b));
    world.setFlag(b, cyorbe::EntityFlag::IsDisabled);
    CHECK(buffer.captureTick(world, 10u).ok());
    const uint64_t captured = world.stateHash64();

    CHECK(world.destroyEntity(b)); // takes its child with it
    world.getMut<Life>(a)->points = 100;
    CHECK(world.entityCount() == 1u);
    CHECK(buffer.restoreTick(world, 10u).ok());
    CHECK(world.entityCount() == 3u);
    CHECK(world.isAlive(b) && world.isAlive(child));
    if (world.isAlive(b) && world.isAlive(child)) {
        CHECK(world.get<Life>(b)->points == 2 && world.get<Title>(b)->text == world.get<Title>(a)->text);
        CHECK(world.parentOf(child).identityKey() == b.identityKey());
        CHECK(world.hasRelation<Owns>(a, b));
    }
    CHECK(world.stateHash64() == captured);

    // The places of the destroyed entities were taken by others since: these go, the ids come back.
    world.destroyEntity(b);
    const auto later = spawn(world, 50);
    const auto later2 = spawn(world, 51);
    CHECK(later.index() == b.index() || later.index() == child.index());
    CHECK(buffer.restoreTick(world, 10u).ok());
    CHECK(world.stateHash64() == captured);
    CHECK(!world.isAlive(later) && !world.isAlive(later2));

    // An id given once is not given again to somebody else after a restore.
    world.destroyEntity(b);
    const auto next = spawn(world, 60);
    const auto next2 = spawn(world, 61);
    for (const auto old : {b, child, later, later2}) {
        CHECK(next.identityKey() != old.identityKey() && next2.identityKey() != old.identityKey());
    }
}

// B4 (b): an entity attached after the capture to one that did not exist then does not die with it.
void testRollbackKeepsEntitiesAttachedToNewerOnes() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto a = spawn(world, 1);
    CHECK(buffer.captureTick(world, 1u).ok());
    const uint64_t captured = world.stateHash64();
    const auto vehicle = spawn(world, 9);
    CHECK(world.addRelation<cyorbe::ChildOf>(a, vehicle));
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.isAlive(a) && !world.isAlive(vehicle) && world.entityCount() == 1u);
    CHECK(world.stateHash64() == captured);
}

// B4: flags, relations and overrides are part of the state.
void testRollbackRestoresFlagsRelationsAndOverrides() {
    const auto registry = makeRollbackRegistry();
    cyorbe::World world;
    cyorbe::RollbackBuffer buffer(registry);
    const auto prefab = world.createPrefab();
    world.add<Life>(prefab, 5);
    const auto instance = world.instantiatePrefab(prefab);
    world.add<cyorbe::RollbackStateTag>(instance);
    const auto a = spawn(world, 1);
    const auto b = spawn(world, 2);
    CHECK(world.addRelation<Owns>(a, instance));
    CHECK(world.addRelation<Owns>(a, b));
    CHECK(buffer.captureTick(world, 1u).ok());
    const uint64_t captured = world.stateHash64();

    world.setFlag(a, cyorbe::EntityFlag::IsDisabled);
    CHECK(world.removeRelation<Owns>(a, instance));
    CHECK(world.addRelation<Owns>(b, a));
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.stateHash64() == captured);
    const auto owned = world.relations().targets(a, Owns::id);
    CHECK(owned.size() == 2u && owned[0].identityKey() == instance.identityKey());

    // Restoring a value is not customizing it: the instance still follows its prefab.
    CHECK(!world.prefabs().isOverridden(instance, cyorbe::componentIdOf<Life>()));
    world.set<Life>(prefab, Life{6});
    CHECK(world.get<Life>(instance)->points == 6);
    world.destroyEntity(instance);
    CHECK(buffer.restoreTick(world, 1u).ok());
    CHECK(world.isAlive(instance) && world.prefabOf(instance) == prefab);
}

// B4: what cannot be restored is an error, and the world is left as it was.
void testRollbackThatCannotRestoreSaysSo() {
    const auto registry = makeRollbackRegistry();
    {
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto b = spawn(world, 2);
        CHECK(buffer.captureTick(world, 1u).ok());
        world.destroyEntity(b);
        const auto local = world.createEntity(); // not under rollback: nobody may destroy it
        CHECK(local.index() == b.index());
        world.getMut<Life>(a)->points = 77;
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.isAlive(local) && world.stateHash64() == before);
    }
    {
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto parent = world.createEntity(); // not under rollback
        CHECK(world.addRelation<cyorbe::ChildOf>(a, parent));
        CHECK(buffer.captureTick(world, 1u).ok());
        CHECK(world.removeRelation<cyorbe::ChildOf>(a, parent));
        world.destroyEntity(parent);
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.stateHash64() == before);
    }
    {
        // The parent of a captured entity hangs from an entity that must go.
        cyorbe::World world;
        cyorbe::RollbackBuffer buffer(registry);
        const auto a = spawn(world, 1);
        const auto seat = world.createEntity();
        CHECK(world.addRelation<cyorbe::ChildOf>(a, seat));
        CHECK(buffer.captureTick(world, 1u).ok());
        const auto vehicle = spawn(world, 2);
        CHECK(world.addRelation<cyorbe::ChildOf>(seat, vehicle));
        const uint64_t before = world.stateHash64();
        CHECK(!buffer.restoreTick(world, 1u).ok());
        CHECK(world.stateHash64() == before && world.isAlive(a));
    }
}

struct TestCase {
    const char* name;
    void (*run)();
};

constexpr TestCase kCases[] = {
    {"B4-destroyed", testRollbackRestoresDestroyedEntities},
    {"B4-attached", testRollbackKeepsEntitiesAttachedToNewerOnes},
    {"B4-state", testRollbackRestoresFlagsRelationsAndOverrides},
    {"B4-refused", testRollbackThatCannotRestoreSaysSo},
};

} // namespace

int main(int argc, char** argv) {
    for (const TestCase& test : kCases) {
        bool selected = argc < 2;
        for (int i = 1; i < argc; ++i) {
            selected = selected || std::string_view(argv[i]) == test.name;
        }
        if (!selected) {
            continue;
        }
        const int before = gFailures;
        std::printf("  %-28s", test.name);
        std::fflush(stdout); // a case that crashes is named
        test.run();
        std::printf("%s\n", gFailures == before ? "ok" : "FAILED");
        std::fflush(stdout);
    }
    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.PersistenceSafetyRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.PersistenceSafetyRegression PASSED.\n");
    return EXIT_SUCCESS;
}
