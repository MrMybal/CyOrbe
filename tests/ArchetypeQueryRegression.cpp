#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>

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

// Test-local components (not cyorbe::LocalTransform): distinct ECS types built on CySkalyr's vectors.
struct LocalTransform : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr LocalTransform() noexcept = default;
};

// Velocity in cm/s (f32).
struct Velocity : cyskalyr::Vec3 {
    using TVec3::TVec3;
    constexpr Velocity() noexcept = default;
};

// World position of the test (f64).
struct WorldTransform : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr WorldTransform() noexcept = default;
};

struct StaticTag {};
struct DisabledTag {};

struct NonTrivialRecord {
    static inline int64_t sLiveCount = 0;
    std::string name;
    std::vector<int> history;

    NonTrivialRecord() : name("empty"), history{1, 2} { ++sLiveCount; }
    NonTrivialRecord(std::string n, std::vector<int> h)
        : name(std::move(n)), history(std::move(h)) {
        ++sLiveCount;
    }
    NonTrivialRecord(const NonTrivialRecord& o) : name(o.name), history(o.history) {
        ++sLiveCount;
    }
    NonTrivialRecord(NonTrivialRecord&& o) noexcept
        : name(std::move(o.name)), history(std::move(o.history)) {
        ++sLiveCount;
    }
    NonTrivialRecord& operator=(const NonTrivialRecord&) = default;
    NonTrivialRecord& operator=(NonTrivialRecord&&) noexcept = default;
    ~NonTrivialRecord() { --sLiveCount; }
};

void testChunkAlignmentAndTags() {
    cyorbe::World world;
    auto e = world.createEntity();
    world.add<LocalTransform>(e, 1.0, 2.0, 3.0);
    world.add<Velocity>(e, 4.0f, 5.0f, 6.0f);
    world.add<StaticTag>(e);

    const auto loc = world.entityLocation(e);
    CHECK(loc.isValid());
    CHECK(loc.archetype->chunkAllocBytes() == cyorbe::kChunkSizeBytes);
    CHECK(cyorbe::kChunkSizeBytes == 16384u);
    // StaticTag is zero-byte and must NOT create a data column!
    CHECK(loc.archetype->dataColumnCount() == 2u);
    CHECK(world.has<StaticTag>(e));
    CHECK(!world.has<DisabledTag>(e));

    // Verify every column base pointer in the chunk is 64-byte aligned
    world.query<cyorbe::Read<LocalTransform>, cyorbe::Read<Velocity>, cyorbe::With<StaticTag>>()
        .without<DisabledTag>()
        .eachChunk([](cyorbe::ChunkView& chunk, const LocalTransform* pos, const Velocity* vel) {
            CHECK(chunk.count() == 1u);
            CHECK((reinterpret_cast<uintptr_t>(chunk.entities().data()) % 64u) == 0u);
            CHECK((reinterpret_cast<uintptr_t>(pos) % 64u) == 0u);
            CHECK((reinterpret_cast<uintptr_t>(vel) % 64u) == 0u);
            CHECK(pos[0].x == 1.0 && pos[0].y == 2.0 && pos[0].z == 3.0);
            CHECK(vel[0].x == 4.0f && vel[0].y == 5.0f && vel[0].z == 6.0f);
        });
}

void testNonTrivialLifecycleAndTransitions() {
    CHECK(NonTrivialRecord::sLiveCount == 0);
    {
        cyorbe::World world;
        constexpr uint32_t kCount = 1500u; // Spans multiple 16 KB chunks
        std::vector<cyorbe::EntityId> entities;
        entities.reserve(kCount);

        for (uint32_t i = 0u; i < kCount; ++i) {
            auto e = world.createEntity();
            world.add<NonTrivialRecord>(e, "entity_" + std::to_string(i),
                                        std::vector<int>{static_cast<int>(i), static_cast<int>(i * 2u)});
            world.add<LocalTransform>(e, static_cast<double>(i), 0.0, 0.0);
            entities.push_back(e);
        }

        CHECK(NonTrivialRecord::sLiveCount == static_cast<int64_t>(kCount));

        // Transition half to add Velocity + StaticTag (triggers cross-archetype move + swap-with-last!)
        for (uint32_t i = 0u; i < kCount; i += 2u) {
            world.add<Velocity>(entities[i], 1.0f, 2.0f, 3.0f);
            world.add<StaticTag>(entities[i]);
        }
        CHECK(NonTrivialRecord::sLiveCount == static_cast<int64_t>(kCount));

        // Verify data integrity after transitions
        for (uint32_t i = 0u; i < kCount; ++i) {
            const auto* rec = world.get<NonTrivialRecord>(entities[i]);
            CHECK(rec != nullptr);
            if (rec != nullptr) {
                CHECK(rec->name == "entity_" + std::to_string(i));
                CHECK(rec->history.size() == 2u && rec->history[0] == static_cast<int>(i));
            }
        }

        // Remove NonTrivialRecord from every 3rd entity
        uint32_t removedCount = 0u;
        for (uint32_t i = 0u; i < kCount; i += 3u) {
            CHECK(world.remove<NonTrivialRecord>(entities[i]));
            ++removedCount;
        }
        CHECK(NonTrivialRecord::sLiveCount == static_cast<int64_t>(kCount - removedCount));

        // Destroy every 5th entity (cross-chunk swap-with-last!)
        for (uint32_t i = 0u; i < kCount; i += 5u) {
            CHECK(world.destroyEntity(entities[i]));
        }

        // Verify remaining live entities still have intact strings & vectors
        uint32_t checked = 0u;
        world.query<cyorbe::Read<NonTrivialRecord>, cyorbe::Read<LocalTransform>>().each(
            [&](cyorbe::EntityId e, const NonTrivialRecord& rec, const LocalTransform& lt) {
                CHECK(world.isAlive(e));
                const uint32_t id = static_cast<uint32_t>(lt.x);
                CHECK(rec.name == "entity_" + std::to_string(id));
                CHECK(rec.history.size() == 2u && rec.history[1] == static_cast<int>(id * 2u));
                ++checked;
            });
        CHECK(checked == static_cast<uint32_t>(NonTrivialRecord::sLiveCount));
    }
    // World destructor must destroy every remaining NonTrivialRecord with zero leaks
    CHECK(NonTrivialRecord::sLiveCount == 0);
}

void testChangeDetection() {
    cyorbe::World world;
    constexpr uint32_t kCount = 2000u; // Multiple 16 KB chunks
    std::vector<cyorbe::EntityId> entities;
    entities.reserve(kCount);

    for (uint32_t i = 0u; i < kCount; ++i) {
        auto e = world.createEntity();
        world.add<LocalTransform>(e, static_cast<double>(i), 0.0, 0.0);
        world.add<WorldTransform>(e, 0.0, 0.0, 0.0);
        entities.push_back(e);
    }

    // Initial tick: all chunks should be detected as changed since tick 0
    uint64_t lastSystemTick = 0u;
    uint32_t processedChunks = 0u;
    uint32_t processedEntities = 0u;

    world.query<cyorbe::Read<LocalTransform>, cyorbe::Write<WorldTransform>, cyorbe::Changed<LocalTransform>>()
        .sinceTick(lastSystemTick)
        .eachChunk([&](cyorbe::ChunkView& chunk, const LocalTransform* local, WorldTransform* worldT) {
            ++processedChunks;
            for (uint32_t i = 0u; i < chunk.count(); ++i) {
                worldT[i].x = local[i].x * 2.0;
                ++processedEntities;
            }
        });
    CHECK(processedEntities == kCount);
    CHECK(processedChunks > 1u);

    lastSystemTick = world.currentTick();
    world.advanceTick();

    // Const reads MUST NOT dirty any chunk
    for (auto e : entities) {
        const auto* lt = world.get<LocalTransform>(e);
        CHECK(lt != nullptr);
    }

    // No modifications: Changed<LocalTransform> must skip 100% of chunks!
    processedChunks = 0u;
    processedEntities = 0u;
    world.query<cyorbe::Read<LocalTransform>, cyorbe::Write<WorldTransform>, cyorbe::Changed<LocalTransform>>()
        .sinceTick(lastSystemTick)
        .eachChunk([&](cyorbe::ChunkView& chunk, const LocalTransform*, WorldTransform*) {
            ++processedChunks;
            processedEntities += chunk.count();
        });
    CHECK(processedChunks == 0u);
    CHECK(processedEntities == 0u);

    // Mutate exactly ONE entity via getMut<LocalTransform>
    auto* mutLt = world.getMut<LocalTransform>(entities[0]);
    CHECK(mutLt != nullptr);
    mutLt->x = 999.0;

    processedChunks = 0u;
    processedEntities = 0u;
    world.query<cyorbe::Read<LocalTransform>, cyorbe::Write<WorldTransform>, cyorbe::Changed<LocalTransform>>()
        .sinceTick(lastSystemTick)
        .eachChunk([&](cyorbe::ChunkView& chunk, const LocalTransform* local, WorldTransform* worldT) {
            ++processedChunks;
            for (uint32_t i = 0u; i < chunk.count(); ++i) {
                worldT[i].x = local[i].x * 2.0;
                ++processedEntities;
            }
        });

    // Only the single dirty chunk should have been visited!
    CHECK(processedChunks == 1u);
    CHECK(processedEntities < kCount);
    CHECK(world.get<WorldTransform>(entities[0])->x == 1998.0);
}

void testOneMillionEntities() {
    cyorbe::World world;
    constexpr uint32_t kOneMillion = 1'000'000u;
    world.reserveEntities(kOneMillion);

    std::vector<cyorbe::EntityId> entities;
    entities.reserve(kOneMillion);

    for (uint32_t i = 0u; i < kOneMillion; ++i) {
        auto e = world.createEntity();
        world.add<LocalTransform>(e, static_cast<double>(i), 1.0, 2.0);
        world.add<Velocity>(e, 0.5f, -0.5f, 1.0f);
        if ((i & 1u) == 0u) {
            world.add<StaticTag>(e);
        }
        entities.push_back(e);
    }

    CHECK(world.entityCount() == kOneMillion);

    // Query movable entities (Without<StaticTag>) -> exactly 500,000
    uint32_t movedCount = 0u;
    double sumX = 0.0;
    world.query<cyorbe::Write<LocalTransform>, cyorbe::Read<Velocity>>()
        .without<StaticTag>()
        .eachChunk([&](cyorbe::ChunkView& chunk, LocalTransform* pos, const Velocity* vel) {
            CHECK((reinterpret_cast<uintptr_t>(pos) % 64u) == 0u);
            CHECK((reinterpret_cast<uintptr_t>(vel) % 64u) == 0u);
            const uint32_t n = chunk.count();
            for (uint32_t i = 0u; i < n; ++i) {
                pos[i].x += static_cast<double>(vel[i].x);
                sumX += pos[i].x;
            }
            movedCount += n;
        });

    CHECK(movedCount == kOneMillion / 2u);
    CHECK(sumX > 0.0);

    // Transition 100,000 entities and destroy 250,000 entities (chunk pool reuse)
    for (uint32_t i = 0u; i < 100'000u; ++i) {
        world.add<DisabledTag>(entities[i]);
    }
    CHECK(world.query<cyorbe::With<DisabledTag>>().count() == 100'000u);

    for (uint32_t i = 0u; i < 250'000u; ++i) {
        CHECK(world.destroyEntity(entities[i * 4u]));
    }
    CHECK(world.entityCount() == 750'000u);
    CHECK(world.chunkPool().pooledCount() > 0u);
}

} // namespace

int main() {
    testChunkAlignmentAndTags();
    testNonTrivialLifecycleAndTransitions();
    testChangeDetection();
    testOneMillionEntities();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.ArchetypeQueryRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.ArchetypeQueryRegression PASSED.\n");
    return EXIT_SUCCESS;
}
