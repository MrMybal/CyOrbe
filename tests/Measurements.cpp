#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>

#ifdef CYORBE_HAS_CYKIVE
#    include "cyorbe/persistence/Replication.h"
#    include "cyorbe/persistence/SectorStreamer.h"
#endif

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double elapsedMs(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// Velocity in cm/s (f32), built on CySkalyr's vector.
struct Velocity : cyskalyr::Vec3 {
    using TVec3::TVec3;
    constexpr Velocity() noexcept = default;
};

struct ActiveTag {};
struct DirtyTag {};

void benchOneMillionIteration() {
    cyorbe::World world;
    constexpr uint32_t kCount = 1'000'000u;
    world.reserveEntities(kCount);

    const auto tCreate0 = Clock::now();
    for (uint32_t i = 0u; i < kCount; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(
            e, cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0},
            cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0}, cyskalyr::DVec3{1.0, 1.0, 1.0});
        world.add<Velocity>(e, 1.0f, 0.5f, -0.25f);
    }
    const auto tCreate1 = Clock::now();

    // Warmup query cache
    double sink = 0.0;
    auto runSingle = [&]() {
        world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>().eachChunk(
            [&](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* lt, const Velocity* vel) {
                const uint32_t n = chunk.count();
                for (uint32_t i = 0u; i < n; ++i) {
                    lt[i].translation.x += static_cast<double>(vel[i].x) * 0.016;
                    lt[i].translation.y += static_cast<double>(vel[i].y) * 0.016;
                    lt[i].translation.z += static_cast<double>(vel[i].z) * 0.016;
                }
                sink += lt[0].translation.x;
            });
    };

    runSingle();
    constexpr int kIters = 10;
    const auto tIter0 = Clock::now();
    for (int it = 0; it < kIters; ++it) {
        runSingle();
    }
    const auto tIter1 = Clock::now();
    const double avgSingleMs = elapsedMs(tIter0, tIter1) / static_cast<double>(kIters);

    cyorbe::WorkStealingJobSystem mtJs(0u);
    const auto tPar0 = Clock::now();
    for (int it = 0; it < kIters; ++it) {
        world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>().parallelEachChunk(
            mtJs,
            [](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* lt, const Velocity* vel) {
                const uint32_t n = chunk.count();
                for (uint32_t i = 0u; i < n; ++i) {
                    lt[i].translation.x += static_cast<double>(vel[i].x) * 0.016;
                    lt[i].translation.y += static_cast<double>(vel[i].y) * 0.016;
                    lt[i].translation.z += static_cast<double>(vel[i].z) * 0.016;
                }
            });
    }
    const auto tPar1 = Clock::now();
    const double avgParMs = elapsedMs(tPar0, tPar1) / static_cast<double>(kIters);

    std::printf("[Bench] 1M entities create (2 components): %.2f ms\n", elapsedMs(tCreate0, tCreate1));
    std::printf("[Bench] 1M entities eachChunk (1 thread):  %.3f ms (%.1f M ent/s) [sink=%.1f]\n",
                avgSingleMs, (1.0 / (avgSingleMs / 1000.0)), sink * 0.0);
    std::printf("[Bench] 1M entities parallel (%u workers): %.3f ms (%.1f M ent/s)\n",
                mtJs.workerCount(), avgParMs, (1.0 / (avgParMs / 1000.0)));
}

void benchArchetypeTransitions() {
    cyorbe::World world;
    constexpr uint32_t kCount = 200'000u;
    world.reserveEntities(kCount);
    std::vector<cyorbe::EntityId> entities;
    entities.reserve(kCount);

    for (uint32_t i = 0u; i < kCount; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(e);
        entities.push_back(e);
    }

    const auto t0 = Clock::now();
    for (auto e : entities) {
        world.add<ActiveTag>(e);
    }
    for (auto e : entities) {
        world.add<Velocity>(e, 1.0f, 2.0f, 3.0f);
    }
    for (auto e : entities) {
        world.remove<ActiveTag>(e);
    }
    const auto t1 = Clock::now();

    const double ms = elapsedMs(t0, t1);
    const double totalTransitions = static_cast<double>(kCount) * 3.0;
    std::printf("[Bench] Archetype transitions (600k ops):  %.2f ms (%.2f M transitions/s)\n",
                ms, (totalTransitions / 1.0e6) / (ms / 1000.0));
}

void benchHierarchy100kNodes() {
    cyorbe::World world;
    constexpr uint32_t kTrees = 10'000u;
    constexpr uint32_t kDepth = 10u; // 100,000 nodes total!
    world.reserveEntities(kTrees * kDepth);

    for (uint32_t t = 0u; t < kTrees; ++t) {
        cyorbe::EntityId prev = cyorbe::EntityId::null();
        for (uint32_t d = 0u; d < kDepth; ++d) {
            auto e = world.createEntity();
            world.add<cyorbe::LocalTransform>(
                e, cyskalyr::DVec3{1.0, 0.5, -0.25},
                cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0}, cyskalyr::DVec3{1.0, 1.0, 1.0});
            world.add<cyorbe::WorldTransform>(e);
            if (prev.isValid()) {
                world.addRelation<cyorbe::ChildOf>(e, prev);
            }
            prev = e;
        }
    }

    // Build topological index once
    const auto tSync0 = Clock::now();
    world.hierarchy().sync(world);
    const auto tSync1 = Clock::now();

    cyorbe::InlineJobSystem inlineJs;
    cyorbe::WorkStealingJobSystem mtJs(0u);

    const auto t1s0 = Clock::now();
    world.propagateTransforms(&inlineJs);
    const auto t1s1 = Clock::now();

    const auto tMt0 = Clock::now();
    world.propagateTransforms(&mtJs);
    const auto tMt1 = Clock::now();

    std::printf("[Bench] Hierarchy 100k nodes rebuild:      %.2f ms\n", elapsedMs(tSync0, tSync1));
    std::printf("[Bench] Hierarchy 100k propagate (1 thr):  %.3f ms\n", elapsedMs(t1s0, t1s1));
    std::printf("[Bench] Hierarchy 100k propagate (%u thr):  %.3f ms\n",
                mtJs.workerCount(), elapsedMs(tMt0, tMt1));
}

void benchChangeDetectionSkip() {
    cyorbe::World world;
    constexpr uint32_t kCount = 500'000u;
    world.reserveEntities(kCount);
    std::vector<cyorbe::EntityId> entities;
    entities.reserve(kCount);

    for (uint32_t i = 0u; i < kCount; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0}));
        world.add<cyorbe::WorldTransform>(e);
        entities.push_back(e);
    }

    const uint64_t baselineTick = world.currentTick();
    world.advanceTick();

    // Dirty only 1 entity out of 500,000
    world.getMut<cyorbe::LocalTransform>(entities[0])->translation.x += 1.0;

    uint32_t visited = 0u;
    const auto t0 = Clock::now();
    world.query<cyorbe::Read<cyorbe::LocalTransform>, cyorbe::Write<cyorbe::WorldTransform>,
                cyorbe::Changed<cyorbe::LocalTransform>>()
        .sinceTick(baselineTick)
        .eachChunk([&](cyorbe::ChunkView& chunk, const cyorbe::LocalTransform* lt, cyorbe::WorldTransform* wt) {
            for (uint32_t i = 0u; i < chunk.count(); ++i) {
                wt[i].translation = lt[i].translation;
            }
            visited += chunk.count();
        });
    const auto t1 = Clock::now();

    std::printf("[Bench] ChangeDetection (500k, 1 dirty):   %.4f ms (visited %u/%u entities)\n",
                elapsedMs(t0, t1), visited, kCount);
}

#ifdef CYORBE_HAS_CYKIVE
void benchCyKiveSectorMergeAndNetDelta() {
    cyorbe::PersistenceRegistry reg;
    cyorbe::MemorySectorStorage storage;
    cyorbe::SectorStreamer streamer(reg, storage);

    // 1. Sector merge benchmark (1,000 entities staged -> merged into live World)
    cyorbe::World srcWorld;
    cyorbe::SectorManager srcSectors; // default size, 65536 cm
    const cyskalyr::SectorCoord coord{3, 0, -2};
    const cyskalyr::DVec3 origin = srcSectors.sectorOrigin(coord); // entities placed inside `coord`
    constexpr uint32_t kSectorEntities = 1000u;
    for (uint32_t i = 0u; i < kSectorEntities; ++i) {
        auto e = srcWorld.createEntity();
        const cyskalyr::DVec3 p{origin.x + 100.0 + i, origin.y, origin.z + 500.0};
        srcWorld.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(p));
        srcWorld.add<cyorbe::WorldTransform>(e, cyskalyr::DTransform::fromTranslation(p));
        srcSectors.assignEntity(srcWorld, e, coord);
    }
    (void)streamer.saveSector(srcWorld, srcSectors, coord);
    streamer.requestLoadSector(coord);
    streamer.waitAll();

    cyorbe::World liveWorld;
    cyorbe::SectorManager liveSectors;
    const auto tMerge0 = Clock::now();
    auto mergedRes = streamer.mergeReadySectors(liveWorld, liveSectors);
    const auto tMerge1 = Clock::now();
    std::printf("[Bench] Sector merge (1,000 entities):     %.3f ms (merged=%u)\n",
                elapsedMs(tMerge0, tMerge1), mergedRes.ok() ? mergedRes.value() : 0u);

    // 2. Network Delta-Snapshot size (200 replicated entities: full vs 5 moving)
    cyorbe::NetworkReplicator replicator(reg);
    cyorbe::ReplicationBaseline baseline;
    cyorbe::World netWorld;
    std::vector<cyorbe::EntityId> repEnts;
    for (uint32_t i = 0u; i < 200u; ++i) {
        auto e = netWorld.createEntity();
        netWorld.add<cyorbe::ReplicatedTag>(e);
        netWorld.add<cyorbe::NetworkId>(e, 1ULL + i);
        netWorld.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0}));
        repEnts.push_back(e);
    }
    auto fullPkt = replicator.buildDeltaSnapshot(netWorld, baseline, 1ULL);
    for (uint32_t i = 0u; i < 5u; ++i) {
        netWorld.getMut<cyorbe::LocalTransform>(repEnts[i])->translation.x += 1.5;
    }
    const auto tNet0 = Clock::now();
    auto deltaPkt = replicator.buildDeltaSnapshot(netWorld, baseline, 2ULL);
    const auto tNet1 = Clock::now();

    std::printf("[Bench] Net Delta-Snapshot (200 ent, 5 mov): %.3f ms | full=%zu B -> delta=%zu B (%.1f%% reduction)\n",
                elapsedMs(tNet0, tNet1),
                fullPkt.value().size(),
                deltaPkt.value().size(),
                100.0 * (1.0 - static_cast<double>(deltaPkt.value().size()) /
                                   static_cast<double>(fullPkt.value().size())));
}
#endif

} // namespace

int main() {
    std::printf("=== CyOrbe %s Core Measurements ===\n", cyorbe::versionString().data());
    benchOneMillionIteration();
    benchArchetypeTransitions();
    benchHierarchy100kNodes();
    benchChangeDetectionSkip();
#ifdef CYORBE_HAS_CYKIVE
    benchCyKiveSectorMergeAndNetDelta();
#endif
    return 0;
}
