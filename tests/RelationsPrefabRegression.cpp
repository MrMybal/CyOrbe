#include "cyorbe/CyOrbe.h"

#include <cyskalyr/core/Scalar.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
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

struct Health {
    int current{100};
    int max{100};
};

struct MeshComponent {
    uint32_t meshId{0};
    std::string material;
};

struct EnemyTag {};

bool approxEqual(double a, double b, double eps = 1e-9) {
    return cyskalyr::abs(a - b) <= eps;
}

void testDeepHierarchyAndParallelLwcPropagation() {
    cyorbe::World world;
    constexpr uint32_t kDepthLevels = 10u; // 10-level deep hierarchy

    // Build 100 independent 10-level chains (1000 nodes total)
    std::vector<std::vector<cyorbe::EntityId>> chains(100u);
    for (uint32_t c = 0u; c < 100u; ++c) {
        cyorbe::EntityId prev = cyorbe::EntityId::null();
        for (uint32_t d = 0u; d < kDepthLevels; ++d) {
            auto e = world.createEntity();
            // Use large LWC offsets (1e9 cm = 10,000 km) on roots to test double precision!
            const double px = (d == 0u) ? (1.0e9 + static_cast<double>(c) * 100.0) : 10.0;
            const double py = (d == 0u) ? -5.0e8 : 2.5;
            const double pz = (d == 0u) ? 2.5e8 : -1.0;
            world.add<cyorbe::LocalTransform>(e, cyskalyr::DVec3{px, py, pz},
                                              cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0},
                                              cyskalyr::DVec3{1.0, 1.0, 1.0});
            world.add<cyorbe::WorldTransform>(e);
            if (prev.isValid()) {
                CHECK(world.addRelation<cyorbe::ChildOf>(e, prev));
            }
            chains[c].push_back(e);
            prev = e;
        }
    }

    // Propagate single-threaded first
    cyorbe::InlineJobSystem inlineJs;
    world.propagateTransforms(&inlineJs);
    CHECK(world.hierarchy().levelCount() == kDepthLevels);
    CHECK(world.hierarchy().maxDepth() == kDepthLevels - 1u);

    const uint64_t hashSingle = world.stateHash64();

    // Check exact accumulated LWC coordinates at depth 9
    for (uint32_t c = 0u; c < 100u; ++c) {
        const auto leaf = chains[c].back();
        CHECK(world.hierarchy().depthOf(leaf) == kDepthLevels - 1u);
        const auto* wt = world.get<cyorbe::WorldTransform>(leaf);
        CHECK(wt != nullptr);
        if (wt != nullptr) {
            const double expectedX = 1.0e9 + static_cast<double>(c) * 100.0 + 9.0 * 10.0;
            const double expectedY = -5.0e8 + 9.0 * 2.5;
            const double expectedZ = 2.5e8 - 9.0 * 1.0;
            CHECK(approxEqual(wt->translation.x, expectedX));
            CHECK(approxEqual(wt->translation.y, expectedY));
            CHECK(approxEqual(wt->translation.z, expectedZ));
        }
    }

    // Reset WorldTransforms and re-propagate in parallel with 4 threads -> must be bit-identical!
    world.query<cyorbe::Write<cyorbe::WorldTransform>>().each([](cyorbe::WorldTransform& wt) {
        wt = cyorbe::WorldTransform{};
    });

    cyorbe::WorkStealingJobSystem mtJs(4u);
    world.propagateTransforms(&mtJs);
    const uint64_t hashParallel = world.stateHash64();
    CHECK(hashSingle == hashParallel);

    // Cascade deletion: destroying root of chain 0 must destroy all 10 descendants!
    CHECK(world.destroyEntity(chains[0][0]));
    for (uint32_t d = 0u; d < kDepthLevels; ++d) {
        CHECK(!world.isAlive(chains[0][d]));
    }
    // Other chains remain untouched
    CHECK(world.isAlive(chains[1][0]));
    CHECK(world.isAlive(chains[1].back()));
    CHECK(world.entityCount() == 990u);
}

void testSectorAndLocalGridRelations() {
    cyorbe::World world;
    auto sectorA = world.createEntity(cyorbe::EntityFlag::IsSector);
    auto sectorB = world.createEntity(cyorbe::EntityFlag::IsSector);
    auto shipGrid = world.createEntity();

    auto player = world.createEntity();
    world.add<Health>(player, 100, 100);
    CHECK(world.addRelation<cyorbe::InSector>(player, sectorA));
    CHECK(world.addRelation<cyorbe::InLocalGrid>(player, shipGrid));
    CHECK(world.sectorOf(player) == sectorA);
    CHECK(world.localGridOf(player) == shipGrid);

    // Fragmenting pair query matches sectorA via archetype Pair tag!
    const auto pairA = cyorbe::makePairComponentId(cyorbe::kRelationInSector, sectorA);
    const auto pairB = cyorbe::makePairComponentId(cyorbe::kRelationInSector, sectorB);
    CHECK(world.query<cyorbe::Read<Health>>().withId(pairA).count() == 1u);
    CHECK(world.query<cyorbe::Read<Health>>().withId(pairB).count() == 0u);

    // Exclusive relation: moving to sectorB replaces sectorA cleanly
    CHECK(world.addRelation<cyorbe::InSector>(player, sectorB));
    CHECK(world.sectorOf(player) == sectorB);
    CHECK(!world.hasRelation<cyorbe::InSector>(player, sectorA));
    CHECK(world.query<cyorbe::Read<Health>>().withId(pairA).count() == 0u);
    CHECK(world.query<cyorbe::Read<Health>>().withId(pairB).count() == 1u);

    // Destroying sectorB uses OnDeleteTarget::Remove -> player stays alive, relation removed!
    CHECK(world.destroyEntity(sectorB));
    CHECK(world.isAlive(player));
    CHECK(!world.sectorOf(player).isValid());
    CHECK(world.query<cyorbe::Read<Health>>().withId(pairB).count() == 0u);
}

void testPrefabsOverridesAndPropagation() {
    cyorbe::World world;

    // Create a hierarchical Prefab (ship hull + turret child)
    auto shipPrefab = world.createPrefab();
    world.add<Health>(shipPrefab, 500, 500);
    world.add<MeshComponent>(shipPrefab, 10u, std::string("steel_hull"));
    world.add<EnemyTag>(shipPrefab);

    auto turretPrefab = world.createPrefab();
    world.add<Health>(turretPrefab, 100, 100);
    world.add<MeshComponent>(turretPrefab, 20u, std::string("laser_turret"));
    CHECK(world.addRelation<cyorbe::ChildOf>(turretPrefab, shipPrefab));

    // Instantiate two ships
    auto ship1 = world.instantiatePrefab(shipPrefab);
    auto ship2 = world.instantiatePrefab(shipPrefab);
    CHECK(world.isAlive(ship1) && world.isAlive(ship2));
    CHECK(world.prefabOf(ship1) == shipPrefab);
    CHECK(world.prefabOf(ship2) == shipPrefab);
    CHECK(!world.has<cyorbe::PrefabTag>(ship1));
    CHECK(world.has<EnemyTag>(ship1));
    CHECK(world.childrenOf(ship1).size() == 1u);
    CHECK(world.childrenOf(ship2).size() == 1u);

    // Queries excluding PrefabTag see only live instances
    const uint32_t liveEnemies = world.query<cyorbe::Read<Health>, cyorbe::With<EnemyTag>>()
                                     .without<cyorbe::PrefabTag>()
                                     .count();
    CHECK(liveEnemies == 2u);

    // Override Health on ship1 locally
    world.set<Health>(ship1, Health{250, 500});
    CHECK(world.isOverridden<Health>(ship1));
    CHECK(!world.isOverridden<Health>(ship2));
    CHECK(!world.isOverridden<MeshComponent>(ship1));

    // Modify Prefab Health and MeshComponent -> propagates ONLY to non-overridden fields!
    world.set<Health>(shipPrefab, Health{800, 800});
    world.set<MeshComponent>(shipPrefab, MeshComponent{15u, "titanium_hull"});

    // ship1 kept its Health override (250/500) but received new MeshComponent (15 / titanium_hull)!
    CHECK(world.get<Health>(ship1)->current == 250 && world.get<Health>(ship1)->max == 500);
    CHECK(world.get<MeshComponent>(ship1)->meshId == 15u);
    CHECK(world.get<MeshComponent>(ship1)->material == "titanium_hull");

    // ship2 received BOTH updates (800/800 and 15 / titanium_hull)!
    CHECK(world.get<Health>(ship2)->current == 800 && world.get<Health>(ship2)->max == 800);
    CHECK(world.get<MeshComponent>(ship2)->meshId == 15u);

    // Revert ship1 Health override -> syncs back to Prefab's 800/800
    CHECK(world.revertOverride<Health>(ship1));
    CHECK(!world.isOverridden<Health>(ship1));
    CHECK(world.get<Health>(ship1)->current == 800 && world.get<Health>(ship1)->max == 800);
}

void testObserversExactTriggering() {
    cyorbe::World world;

    int addCount = 0;
    int setCount = 0;
    int removeCount = 0;
    uint32_t lastRemovedMeshId = 0u;
    int tagAddCount = 0;
    int tagRemoveCount = 0;

    auto hAdd = world.onAdd<MeshComponent>([&](cyorbe::World&, cyorbe::EntityId, MeshComponent& mc) {
        ++addCount;
        CHECK(mc.meshId > 0u);
    });
    auto hSet = world.onSet<MeshComponent>([&](cyorbe::World&, cyorbe::EntityId, MeshComponent&) {
        ++setCount;
    });
    auto hRem = world.onRemove<MeshComponent>([&](cyorbe::World&, cyorbe::EntityId, const MeshComponent& mc) {
        ++removeCount;
        lastRemovedMeshId = mc.meshId;
    });
    auto hTagAdd = world.onAdd<EnemyTag>([&](cyorbe::World&, cyorbe::EntityId) { ++tagAddCount; });
    auto hTagRem = world.onRemove<EnemyTag>([&](cyorbe::World&, cyorbe::EntityId) { ++tagRemoveCount; });

    auto e = world.createEntity();
    world.add<MeshComponent>(e, 77u, std::string("pbr_default"));
    CHECK(addCount == 1 && setCount == 1 && removeCount == 0);

    // Overwriting existing component fires OnSet, NOT OnAdd
    world.set<MeshComponent>(e, MeshComponent{88u, "pbr_gold"});
    CHECK(addCount == 1 && setCount == 2 && removeCount == 0);

    world.add<EnemyTag>(e);
    CHECK(tagAddCount == 1 && tagRemoveCount == 0);

    // Destroying entity fires OnRemove BEFORE data is destroyed!
    CHECK(world.destroyEntity(e));
    CHECK(removeCount == 1);
    CHECK(lastRemovedMeshId == 88u);
    CHECK(tagRemoveCount == 1);

    // Test deferred observer flushing at sync point
    world.observers().setDeferred(true);
    auto e2 = world.createEntity();
    world.add<MeshComponent>(e2, 99u, std::string("deferred_mat"));
    CHECK(addCount == 1 && setCount == 2); // Queued, not fired yet
    world.flushObservers();
    CHECK(addCount == 2 && setCount == 3); // Fired at sync point!

    // Unsubscribe cleanly
    CHECK(world.removeObserver(hAdd));
    CHECK(world.removeObserver(hSet));
    CHECK(world.removeObserver(hRem));
    CHECK(world.removeObserver(hTagAdd));
    CHECK(world.removeObserver(hTagRem));

    world.observers().setDeferred(false);
    auto e3 = world.createEntity();
    world.add<MeshComponent>(e3, 123u, std::string("silent"));
    world.destroyEntity(e3);
    CHECK(addCount == 2 && setCount == 3 && removeCount == 1);
}

} // namespace

int main() {
    testDeepHierarchyAndParallelLwcPropagation();
    testSectorAndLocalGridRelations();
    testPrefabsOverridesAndPropagation();
    testObserversExactTriggering();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.RelationsPrefabRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.RelationsPrefabRegression PASSED.\n");
    return EXIT_SUCCESS;
}
