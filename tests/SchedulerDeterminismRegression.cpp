#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>

#include <atomic>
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

// Velocity in cm/s (f64), built on CySkalyr's vector.
struct Velocity : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr Velocity() noexcept = default;
};

struct Energy {
    double value{100.0};
};

struct Health {
    int hp{100};
};

struct SpawnNote {
    std::string tag;
    std::vector<uint32_t> trace;
};

struct SpawnedTag {};

void populateInitialWorld(cyorbe::World& world, uint32_t count) {
    world.reserveEntities(count * 2u);
    for (uint32_t i = 0u; i < count; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(
            e,
            cyskalyr::DVec3{static_cast<double>(i) * 1.5, static_cast<double>(i % 17u), -2.0},
            cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0},
            cyskalyr::DVec3{1.0, 1.0, 1.0});
        world.add<cyorbe::WorldTransform>(e);
        world.add<Velocity>(e, 1.25, -0.5, 0.25);
        world.add<Energy>(e, 50.0 + static_cast<double>(i % 40u));
        world.add<Health>(e, 100 - static_cast<int>(i % 25u));
    }
}

cyorbe::Scheduler buildSimulationScheduler() {
    cyorbe::Scheduler sched;

    // System 0: reads Velocity, writes LocalTransform
    sched.addSystem("IntegrateMotion", cyorbe::Phase::Update)
        .read<Velocity>()
        .write<cyorbe::LocalTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>()
                .parallelEachChunk(
                    ctx.jobSystem,
                    [&](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* lt, const Velocity* vel) {
                        const uint32_t n = chunk.count();
                        for (uint32_t i = 0u; i < n; ++i) {
                            lt[i].translation.x += vel[i].x * ctx.deltaTime;
                            lt[i].translation.y += vel[i].y * ctx.deltaTime;
                            lt[i].translation.z += vel[i].z * ctx.deltaTime;
                        }
                    });
        });

    // System 1: reads Velocity, writes Energy -> NO CONFLICT with System 0 (runs in SAME parallel stage!)
    sched.addSystem("DrainEnergy", cyorbe::Phase::Update)
        .read<Velocity>()
        .write<Energy>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<Energy>, cyorbe::Read<Velocity>>()
                .parallelEachChunk(
                    ctx.jobSystem,
                    [&](cyorbe::ChunkView& chunk, Energy* energy, const Velocity* vel) {
                        const uint32_t n = chunk.count();
                        for (uint32_t i = 0u; i < n; ++i) {
                            energy[i].value -= (vel[i].x + vel[i].z) * ctx.deltaTime;
                        }
                    });
        });

    // System 2: reads Energy, writes Health -> CONFLICTS with System 1 (scheduled in stage 1!)
    // Emits deferred structural mutations (create + non-trivial component + destroy) into per-worker CommandBuffers!
    sched.addSystem("HealthAndSpawns", cyorbe::Phase::Update)
        .read<Energy>()
        .write<Health>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<Health>, cyorbe::Read<Energy>>()
                .without<SpawnedTag>()
                .parallelEachChunk(
                    ctx.jobSystem,
                    [&](cyorbe::ChunkView& chunk, Health* health, const Energy* energy) {
                        const uint32_t wIdx = ctx.jobSystem.currentWorkerIndex();
                        auto& cmd = ctx.cmd(wIdx);
                        const uint32_t n = chunk.count();
                        for (uint32_t row = 0u; row < n; ++row) {
                            const auto e = chunk.entity(row);
                            if (energy[row].value < 55.0) {
                                health[row].hp -= 10;
                            }
                            if (health[row].hp <= 70) {
                                // Emit deterministic deferred create + non-trivial component + destroy
                                const cyorbe::CommandSortKey k0{ctx.systemOrderId, chunk.chunkIndex(), row, 0u};
                                const cyorbe::CommandSortKey k1{ctx.systemOrderId, chunk.chunkIndex(), row, 1u};
                                const cyorbe::CommandSortKey k2{ctx.systemOrderId, chunk.chunkIndex(), row, 2u};
                                const cyorbe::CommandSortKey k3{ctx.systemOrderId, chunk.chunkIndex(), row, 3u};

                                auto spawned = cmd.createEntity(k0);
                                cmd.addComponent<cyorbe::LocalTransform>(
                                    k1, spawned, cyskalyr::DVec3{static_cast<double>(e.index()), 0.0, 0.0},
                                    cyskalyr::DQuat{0.0, 0.0, 0.0, 1.0}, cyskalyr::DVec3{1.0, 1.0, 1.0});
                                cmd.addComponent<SpawnNote>(
                                    k2, spawned,
                                    "spawned_from_" + std::to_string(e.index()),
                                    std::vector<uint32_t>{e.index(), row});
                                cmd.addComponent<SpawnedTag>(k2, spawned);
                                cmd.destroyEntity(k3, e);
                            }
                        }
                    });
        });

    // System 3: Transform propagation phase
    sched.addSystem("PropagateTransforms", cyorbe::Phase::TransformPropagate)
        .read<cyorbe::LocalTransform>()
        .write<cyorbe::WorldTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.propagateTransforms(&ctx.jobSystem);
        });

    sched.compile();
    return sched;
}

void testDagStageConstruction() {
    auto sched = buildSimulationScheduler();

    // Update phase: System 0 (Read Vel, Write LocalT) & System 1 (Read Vel, Write Energy) MUST be in stage 0!
    // System 2 (Read Energy, Write Health) conflicts with System 1 -> MUST be in stage 1!
    CHECK(sched.stageCount(cyorbe::Phase::Update) == 2u);
    const auto& stages = sched.stages(cyorbe::Phase::Update);
    CHECK(stages[0].size() == 2u);
    CHECK(stages[1].size() == 1u);
    CHECK(!sched.systemsConflict(0u, 1u));
    CHECK(sched.systemsConflict(1u, 2u));
    CHECK(!sched.systemsConflict(0u, 2u));
}

struct RunResult {
    uint64_t finalHash{0};
    uint32_t entityCount{0};
    uint32_t spawnedCount{0};
    std::vector<std::string> spawnedNotes;
};

RunResult runSimulationWithWorkers(uint32_t numWorkers) {
    cyorbe::World world;
    populateInitialWorld(world, 4096u);
    auto sched = buildSimulationScheduler();

    cyorbe::InlineJobSystem inlineJs;
    std::unique_ptr<cyorbe::WorkStealingJobSystem> mtJs;
    cyorbe::IJobSystem* js = &inlineJs;
    if (numWorkers > 1u) {
        mtJs = std::make_unique<cyorbe::WorkStealingJobSystem>(numWorkers);
        js = mtJs.get();
    }

    for (int frame = 0; frame < 12; ++frame) {
        sched.run(world, *js, 1.0 / 60.0);
    }

    RunResult res{};
    res.finalHash = world.stateHash64();
    res.entityCount = world.entityCount();
    res.spawnedCount = world.query<cyorbe::With<SpawnedTag>>().count();

    // Collect non-trivial SpawnNote strings in canonical EntityId::index() order
    for (uint32_t idx = 0u; idx < world.entitySlotCount(); ++idx) {
        const auto e = world.currentEntity(idx);
        if (!e.isValid()) {
            continue;
        }
        if (const auto* note = world.get<SpawnNote>(e)) {
            res.spawnedNotes.push_back(std::to_string(e.raw) + ":" + note->tag);
        }
    }
    return res;
}

void testDeterminismOneThreadEqualsNThreads() {
    const RunResult ref1 = runSimulationWithWorkers(1u);
    const RunResult run2 = runSimulationWithWorkers(2u);
    const RunResult run4 = runSimulationWithWorkers(4u);
    const RunResult run8 = runSimulationWithWorkers(8u);

    CHECK(ref1.spawnedCount > 0u);
    CHECK(ref1.finalHash == run2.finalHash);
    CHECK(ref1.finalHash == run4.finalHash);
    CHECK(ref1.finalHash == run8.finalHash);

    CHECK(ref1.entityCount == run2.entityCount);
    CHECK(ref1.entityCount == run4.entityCount);
    CHECK(ref1.entityCount == run8.entityCount);

    CHECK(ref1.spawnedNotes == run2.spawnedNotes);
    CHECK(ref1.spawnedNotes == run4.spawnedNotes);
    CHECK(ref1.spawnedNotes == run8.spawnedNotes);
}

void testSectorManagerLwc() {
    cyorbe::World world;
    cyorbe::SectorManager sectors(1000.0);

    auto e1 = world.createEntity();
    world.add<cyorbe::WorldTransform>(e1, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{1500.0, -250.0, 1000000000.0}));
    auto e2 = world.createEntity();
    world.add<cyorbe::WorldTransform>(e2, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{-10.0, 0.0, 10.0}));

    CHECK(sectors.syncEntitySectors(world) == 2u);
    CHECK(sectors.sectorCount() == 2u);

    const cyskalyr::SectorCoord c1{1, -1, 1000000};
    const cyskalyr::SectorCoord c2{-1, 0, 0};
    CHECK(sectors.entitiesInSector(world, c1).size() == 1u);
    CHECK(sectors.entitiesInSector(world, c2).size() == 1u);

    // Move e2 across sector boundary into c1
    world.getMut<cyorbe::WorldTransform>(e2)->translation = cyskalyr::DVec3{1200.0, -50.0, 1000000500.0};
    CHECK(sectors.syncEntitySectors(world) == 1u);
    CHECK(sectors.entitiesInSector(world, c1).size() == 2u);
    CHECK(sectors.entitiesInSector(world, c2).empty());

    // Unload sector c1 destroying its 2 entities
    CHECK(sectors.unloadSector(world, c1, true) == 2u);
    CHECK(!world.isAlive(e1));
    CHECK(!world.isAlive(e2));
}

} // namespace

int main() {
    testDagStageConstruction();
    testDeterminismOneThreadEqualsNThreads();
    testSectorManagerLwc();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.SchedulerDeterminismRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.SchedulerDeterminismRegression PASSED (1 thread == 2/4/8 threads).\n");
    return EXIT_SUCCESS;
}
