#include "cyorbe/CyOrbe.h"

#include <cyskalyr/core/Scalar.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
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

// Roots created after the last change of a ChildOf edge are in no hierarchy level (the levels are
// rebuilt only when a ChildOf edge changes). They must still receive their world transform: a world
// loaded from a save (levels rebuilt) and the running world must agree.
void testRootsBornAfterLastHierarchyChange() {
    cyorbe::World world;
    auto parent = world.createEntity();
    world.add<cyorbe::LocalTransform>(parent, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{10.0, 0.0, 0.0}));
    world.add<cyorbe::WorldTransform>(parent);
    auto child = world.createEntity();
    world.add<cyorbe::LocalTransform>(child, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{0.0, 5.0, 0.0}));
    world.add<cyorbe::WorldTransform>(child);
    CHECK(world.addRelation<cyorbe::ChildOf>(child, parent));
    world.propagateTransforms();
    CHECK(world.get<cyorbe::WorldTransform>(child)->translation == (cyskalyr::DVec3{10.0, 5.0, 0.0}));

    // A lone root, born after the last ChildOf change, with a non-zero local transform.
    auto lone = world.createEntity();
    const cyskalyr::DTransform loneLocal{cyskalyr::DVec3{-3.0, 7.0, 2.5}, cyskalyr::DQuat{0.0, 0.0, 0.6, 0.8},
                                         cyskalyr::DVec3{2.0, 2.0, 2.0}};
    world.add<cyorbe::LocalTransform>(lone, loneLocal);
    world.add<cyorbe::WorldTransform>(lone);
    world.propagateTransforms();
    const auto* loneWorld = world.get<cyorbe::WorldTransform>(lone);
    CHECK(loneWorld != nullptr);
    if (loneWorld != nullptr) {
        CHECK(loneWorld->translation == loneLocal.translation);
        CHECK(loneWorld->rotation == loneLocal.rotation);
        CHECK(loneWorld->scale == loneLocal.scale);
    }
    // The hierarchy itself is still right.
    CHECK(world.get<cyorbe::WorldTransform>(child)->translation == (cyskalyr::DVec3{10.0, 5.0, 0.0}));

    // Many late roots, in parallel: the same result as on one thread, bit for bit.
    std::vector<cyorbe::EntityId> late;
    for (uint32_t i = 0u; i < 6000u; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(
            e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), -1.0, 0.5}));
        world.add<cyorbe::WorldTransform>(e);
        late.push_back(e);
    }
    cyorbe::WorkStealingJobSystem mtJs(4u);
    world.propagateTransforms(&mtJs);
    bool allPlaced = true;
    for (uint32_t i = 0u; i < late.size(); ++i) {
        allPlaced = allPlaced && world.get<cyorbe::WorldTransform>(late[i])->translation ==
                                     (cyskalyr::DVec3{static_cast<double>(i), -1.0, 0.5});
    }
    CHECK(allPlaced);
    const uint64_t parallelHash = world.stateHash64();
    world.query<cyorbe::Write<cyorbe::WorldTransform>>().each([](cyorbe::WorldTransform& wt) {
        wt = cyorbe::WorldTransform{};
    });
    world.propagateTransforms();
    CHECK(world.stateHash64() == parallelHash);
}

// Hierarchy::levelParents, RelationStore::forEachOutgoing / looseEdgeCount, and the unordered
// sources of InSector (a source leaves its target by a swap with the last one).
void testRelationAndHierarchyQueries() {
    cyorbe::World world;
    auto root = world.createEntity();
    world.add<cyorbe::LocalTransform>(root);
    world.add<cyorbe::WorldTransform>(root);
    auto a = world.createEntity();
    world.add<cyorbe::LocalTransform>(a);
    world.add<cyorbe::WorldTransform>(a);
    auto b = world.createEntity();
    world.add<cyorbe::LocalTransform>(b);
    world.add<cyorbe::WorldTransform>(b);
    CHECK(world.addRelation<cyorbe::ChildOf>(a, root));
    CHECK(world.addRelation<cyorbe::ChildOf>(b, a));
    world.propagateTransforms();

    const cyorbe::Hierarchy& h = world.hierarchy();
    CHECK(h.levelParents(0).size() == h.level(0).size());
    for (const cyorbe::EntityId p : h.levelParents(0)) {
        CHECK(!p.isValid());
    }
    CHECK(h.levelParents(1).size() == 1u && h.levelParents(1)[0] == root);
    CHECK(h.levelParents(2).size() == 1u && h.levelParents(2)[0] == a);
    CHECK(h.levelParents(3).empty());

    // ChildOf and InSector are not loose edges; a user relation is.
    CHECK(world.relations().looseEdgeCount() == 0u);
    auto sector = world.createEntity(cyorbe::EntityFlag::IsSector);
    CHECK(world.addRelation<cyorbe::InSector>(b, sector));
    CHECK(world.relations().looseEdgeCount() == 0u);
    constexpr cyorbe::RelationId kLikes = 4000u;
    world.relations().registerRelation(kLikes, cyorbe::RelationPolicy{"test.Likes"});
    CHECK(world.addRelation(a, kLikes, b));
    CHECK(world.addRelation(a, kLikes, root));
    CHECK(world.relations().looseEdgeCount() == 2u);

    uint32_t childOf = 0u;
    uint32_t inSector = 0u;
    uint32_t likes = 0u;
    world.relations().forEachOutgoing([&](uint32_t, cyorbe::RelationId rel, std::span<const cyorbe::EntityId> targets) {
        if (rel == cyorbe::kRelationChildOf) {
            childOf += static_cast<uint32_t>(targets.size());
        } else if (rel == cyorbe::kRelationInSector) {
            inSector += static_cast<uint32_t>(targets.size());
        } else if (rel == kLikes) {
            likes += static_cast<uint32_t>(targets.size());
        }
    });
    CHECK(childOf == 2u && inSector == 1u && likes == 2u);
    CHECK(world.removeRelation(a, kLikes, b));
    CHECK(world.relations().looseEdgeCount() == 1u);
    CHECK(world.destroyEntity(root)); // cascades to a and b
    CHECK(world.relations().looseEdgeCount() == 0u);

    // Entities hop between two sectors: the sources of each sector stay exact.
    auto s0 = world.createEntity(cyorbe::EntityFlag::IsSector);
    auto s1 = world.createEntity(cyorbe::EntityFlag::IsSector);
    std::vector<cyorbe::EntityId> ships;
    for (uint32_t i = 0u; i < 64u; ++i) {
        auto e = world.createEntity();
        world.add<Health>(e);
        CHECK(world.addRelation<cyorbe::InSector>(e, s0));
        ships.push_back(e);
    }
    for (uint32_t i = 0u; i < 64u; i += 3u) {
        CHECK(world.addRelation<cyorbe::InSector>(ships[i], s1));
    }
    for (uint32_t i = 0u; i < 64u; i += 6u) {
        CHECK(world.addRelation<cyorbe::InSector>(ships[i], s0));
    }
    CHECK(world.destroyEntity(ships[1]));
    uint32_t expect0 = 0u;
    uint32_t expect1 = 0u;
    for (uint32_t i = 0u; i < 64u; ++i) {
        if (i == 1u) {
            continue;
        }
        (world.sectorOf(ships[i]) == s0 ? expect0 : expect1) += 1u;
    }
    const auto src0 = world.relations().sources(cyorbe::kRelationInSector, s0);
    const auto src1 = world.relations().sources(cyorbe::kRelationInSector, s1);
    CHECK(src0.size() == expect0 && src1.size() == expect1);
    for (const cyorbe::EntityId e : src0) {
        CHECK(world.sectorOf(e) == s0);
    }
    for (const cyorbe::EntityId e : src1) {
        CHECK(world.sectorOf(e) == s1);
    }
    const auto pair0 = cyorbe::makePairComponentId(cyorbe::kRelationInSector, s0);
    const auto pair1 = cyorbe::makePairComponentId(cyorbe::kRelationInSector, s1);
    CHECK(world.query<cyorbe::Read<Health>>().withId(pair0).count() == expect0);
    CHECK(world.query<cyorbe::Read<Health>>().withId(pair1).count() == expect1);
}

// A handle that outlived its entity names nothing. Relations are stored by index: a stale
// source or target used to remove the relation of whichever entity took the slot since.
void testStaleHandlesLeaveRelationsAlone() {
    cyorbe::World world;
    constexpr cyorbe::RelationId kLikes = 4001u;
    world.relations().registerRelation(kLikes, cyorbe::RelationPolicy{"test.Likes2"});

    const auto keeper = world.createEntity();
    const auto oldTarget = world.createEntity();
    CHECK(world.addRelation(keeper, kLikes, oldTarget));
    CHECK(world.destroyEntity(oldTarget));
    const auto newTarget = world.createEntity(); // takes the slot of oldTarget
    CHECK(newTarget.index() == oldTarget.index());
    CHECK(newTarget.generation() != oldTarget.generation());
    CHECK(world.addRelation(keeper, kLikes, newTarget));

    // The stale target: nothing is removed, by the world or by the store itself.
    CHECK(!world.removeRelation(keeper, kLikes, oldTarget));
    CHECK(!world.relations().remove(keeper, kLikes, oldTarget));
    CHECK(world.hasRelation(keeper, kLikes, newTarget));

    // The stale source: the entity that took its slot keeps its relation.
    const auto oldSource = world.createEntity();
    CHECK(world.addRelation(oldSource, kLikes, keeper));
    CHECK(world.destroyEntity(oldSource));
    const auto newSource = world.createEntity();
    CHECK(newSource.index() == oldSource.index());
    CHECK(world.addRelation(newSource, kLikes, keeper));
    CHECK(!world.removeRelation(oldSource, kLikes, keeper));
    CHECK(world.hasRelation(newSource, kLikes, keeper));

    // The live handles still remove.
    CHECK(world.removeRelation(newSource, kLikes, keeper));
    CHECK(world.removeRelation(keeper, kLikes, newTarget));
    CHECK(world.relations().looseEdgeCount() == 0u);
}

// Propagation marks a WorldTransform column as modified only where a value changed. It
// used to mark every chunk at every step (and, in the level pass, from several workers at once).
void testOnlyMovedTransformsAreMarked() {
    cyorbe::World world;
    constexpr uint32_t kPairs = 1500u; // enough children for the level pass to run on the workers
    std::vector<cyorbe::EntityId> roots;
    std::vector<cyorbe::EntityId> children;
    for (uint32_t i = 0u; i < kPairs; ++i) {
        const auto root = world.createEntity();
        world.add<cyorbe::LocalTransform>(root, cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0},
                                          cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0}, cyskalyr::DVec3{1.0, 1.0, 1.0});
        world.add<cyorbe::WorldTransform>(root);
        const auto child = world.createEntity();
        world.add<cyorbe::LocalTransform>(child, cyskalyr::DVec3{0.0, 1.0, 0.0},
                                          cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0}, cyskalyr::DVec3{1.0, 1.0, 1.0});
        world.add<cyorbe::WorldTransform>(child);
        CHECK(world.addRelation<cyorbe::ChildOf>(child, root));
        roots.push_back(root);
        children.push_back(child);
    }
    cyorbe::WorkStealingJobSystem mtJs(4u);

    struct Seen {
        uint32_t chunks = 0u;
        uint32_t rows = 0u;
    };
    const auto changedSince = [&](uint64_t tick) {
        Seen seen;
        world.query<cyorbe::Read<cyorbe::WorldTransform>, cyorbe::Changed<cyorbe::WorldTransform>>()
            .sinceTick(tick)
            .eachChunk([&](cyorbe::ChunkView& chunk, const cyorbe::WorldTransform*) {
                ++seen.chunks;
                seen.rows += chunk.count();
            });
        return seen;
    };

    world.propagateTransforms(&mtJs);
    const Seen all = changedSince(0u);
    CHECK(all.rows == 2u * kPairs);
    CHECK(all.chunks > 2u);

    // Nothing moves: nothing is marked, on the workers or on one thread.
    uint64_t last = world.currentTick();
    world.advanceTick();
    world.propagateTransforms(&mtJs);
    world.propagateTransforms();
    CHECK(changedSince(last).chunks == 0u);

    // One root moves: its chunk and the chunk of its child, and no other.
    last = world.currentTick();
    world.advanceTick();
    auto* local = world.getMut<cyorbe::LocalTransform>(roots[7]);
    CHECK(local != nullptr);
    if (local != nullptr) {
        local->translation.x = 5000.0;
    }
    world.propagateTransforms(&mtJs);
    const Seen moved = changedSince(last);
    CHECK(moved.chunks >= 1u);
    CHECK(moved.chunks <= 2u);
    CHECK(moved.chunks < all.chunks);
    const auto* childWorld = world.get<cyorbe::WorldTransform>(children[7]);
    CHECK(childWorld != nullptr);
    if (childWorld != nullptr) {
        CHECK(approxEqual(childWorld->translation.x, 5000.0));
        CHECK(approxEqual(childWorld->translation.y, 1.0));
    }
}

} // namespace

int main() {
    testDeepHierarchyAndParallelLwcPropagation();
    testSectorAndLocalGridRelations();
    testPrefabsOverridesAndPropagation();
    testObserversExactTriggering();
    testRootsBornAfterLastHierarchyChange();
    testRelationAndHierarchyQueries();
    testStaleHandlesLeaveRelationsAlone();
    testOnlyMovedTransformsAreMarked();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.RelationsPrefabRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.RelationsPrefabRegression PASSED.\n");
    return EXIT_SUCCESS;
}
