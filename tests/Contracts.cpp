#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>
#include "cyorbe/c_api/cyorbe_c.h"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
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

// Position component (f64, cm) built on CySkalyr's vector.
struct Position : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr Position() noexcept = default;
};

struct TagStatic {};

struct NonTrivialPayload {
    static inline int sAliveInstances = 0;
    std::string label;
    std::vector<int> values;

    NonTrivialPayload() : label("default"), values{1, 2, 3} { ++sAliveInstances; }
    NonTrivialPayload(std::string l, std::vector<int> v) : label(std::move(l)), values(std::move(v)) {
        ++sAliveInstances;
    }
    NonTrivialPayload(const NonTrivialPayload& o) : label(o.label), values(o.values) {
        ++sAliveInstances;
    }
    NonTrivialPayload(NonTrivialPayload&& o) noexcept
        : label(std::move(o.label)), values(std::move(o.values)) {
        ++sAliveInstances;
    }
    NonTrivialPayload& operator=(const NonTrivialPayload& o) = default;
    NonTrivialPayload& operator=(NonTrivialPayload&& o) noexcept = default;
    ~NonTrivialPayload() { --sAliveInstances; }
};

struct CustomNamedComponent {
    uint32_t value{42};
};

} // namespace

namespace cyorbe {
template <>
struct ComponentTraits<CustomNamedComponent> {
    static constexpr std::string_view kCustomName = "cyorbe.test.CustomNamedComponent";
};
} // namespace cyorbe

namespace {

void testVersionAndStatus() {
    const auto v = cyorbe::version();
    CHECK(v.major == 0 && v.minor == 5 && v.patch == 0);
    CHECK(cyorbe::versionString() == "0.5.0");

    const auto ok = cyorbe::Status::success();
    CHECK(ok.ok());
    CHECK(static_cast<bool>(ok));

    const auto err = cyorbe::Status::error(cyorbe::StatusCode::NotFound, "missing");
    CHECK(!err.ok());
    CHECK(err.code == cyorbe::StatusCode::NotFound);
    CHECK(err.message == "missing");

    cyorbe::Expected<int> e1(123);
    CHECK(e1.ok() && e1.value() == 123);

    cyorbe::Expected<int> e2(err);
    CHECK(!e2.ok() && e2.status().code == cyorbe::StatusCode::NotFound);
}

void testEntityIdLayoutAndPool() {
    static_assert(sizeof(cyorbe::EntityId) == 8);
    static_assert(alignof(cyorbe::EntityId) == 8);

    const auto nullId = cyorbe::EntityId::null();
    CHECK(nullId.isNull());
    CHECK(!nullId.isValid());
    CHECK(!static_cast<bool>(nullId));

    const auto crafted = cyorbe::EntityId::make(
        0x12345678u, 0xABCDEu, cyorbe::EntityFlag::IsPrefab | cyorbe::EntityFlag::IsDisabled);
    CHECK(crafted.index() == 0x12345678u);
    CHECK(crafted.generation() == 0xABCDEu);
    CHECK(crafted.hasFlag(cyorbe::EntityFlag::IsPrefab));
    CHECK(crafted.hasFlag(cyorbe::EntityFlag::IsDisabled));
    CHECK(!crafted.hasFlag(cyorbe::EntityFlag::IsPair));

    cyorbe::EntityPool pool;
    pool.reserve(64);
    const auto e0 = pool.create();
    const auto e1 = pool.create(cyorbe::EntityFlag::IsPrefab);
    CHECK(e0.isValid() && e1.isValid());
    CHECK(e0.index() == 0 && e0.generation() == 1);
    CHECK(e1.index() == 1 && e1.generation() == 1);
    CHECK(e1.hasFlag(cyorbe::EntityFlag::IsPrefab));
    CHECK(pool.aliveCount() == 2);
    CHECK(pool.isAlive(e0) && pool.isAlive(e1));

    // Destroy e0 and verify stale handle detection + O(1) slot recycling
    CHECK(pool.destroy(e0));
    CHECK(!pool.destroy(e0)); // Double destroy must fail cleanly
    CHECK(!pool.isAlive(e0));
    CHECK(pool.aliveCount() == 1);

    const auto e0Recycled = pool.create();
    CHECK(e0Recycled.index() == e0.index());
    CHECK(e0Recycled.generation() == e0.generation() + 1u);
    CHECK(pool.isAlive(e0Recycled));
    CHECK(!pool.isAlive(e0)); // Stale handle rejected!
    CHECK(pool.aliveCount() == 2);

    // Flag mutation
    CHECK(pool.setFlag(e0Recycled, cyorbe::EntityFlag::IsDisabled));
    CHECK(pool.currentEntity(e0Recycled.index()).hasFlag(cyorbe::EntityFlag::IsDisabled));
    CHECK(pool.clearFlag(e0Recycled, cyorbe::EntityFlag::IsDisabled));
    CHECK(!pool.currentEntity(e0Recycled.index()).hasFlag(cyorbe::EntityFlag::IsDisabled));
}

void testComponentIdsAndNonTrivialLifecycle() {
    const auto id1 = cyorbe::componentIdOf<Position>();
    const auto id2 = cyorbe::componentIdOf<Position>();
    const auto customId = cyorbe::componentIdOf<CustomNamedComponent>();
    CHECK(id1 == id2);
    CHECK(id1 != cyorbe::kInvalidComponentId);
    CHECK(!cyorbe::isPairComponentId(id1));
    CHECK(customId == cyorbe::stableComponentId("cyorbe.test.CustomNamedComponent"));

    cyorbe::ComponentRegistry registry;
    const auto& posInfo = registry.registerComponent<Position>();
    const auto& tagInfo = registry.registerComponent<TagStatic>();
    const auto& ntInfo = registry.registerComponent<NonTrivialPayload>();
    const auto& dynInfo = registry.registerDynamic("script.Health", 16, 8);

    CHECK(posInfo.size == sizeof(Position) && !posInfo.isTag && posInfo.isTriviallyCopyable);
    CHECK(tagInfo.size == 0 && tagInfo.isTag);
    CHECK(ntInfo.size == sizeof(NonTrivialPayload) && !ntInfo.isTag && !ntInfo.isTriviallyCopyable);
    CHECK(dynInfo.size == 16 && dynInfo.alignment == 8 && dynInfo.isTriviallyCopyable);
    CHECK(registry.findByName("script.Health") == &dynInfo);

    // Verify strict std::construct_at / relocate / std::destroy_at lifecycle on raw aligned storage
    alignas(NonTrivialPayload) unsigned char bufA[sizeof(NonTrivialPayload)];
    alignas(NonTrivialPayload) unsigned char bufB[sizeof(NonTrivialPayload)];

    CHECK(NonTrivialPayload::sAliveInstances == 0);
    ntInfo.constructDefaultAt(bufA);
    CHECK(NonTrivialPayload::sAliveInstances == 1);
    auto* ptrA = std::launder(reinterpret_cast<NonTrivialPayload*>(bufA));
    ptrA->label = "hello_cyorbe";
    ptrA->values.push_back(99);

    ntInfo.relocateAt(bufB, bufA);
    CHECK(NonTrivialPayload::sAliveInstances == 1);
    auto* ptrB = std::launder(reinterpret_cast<NonTrivialPayload*>(bufB));
    CHECK(ptrB->label == "hello_cyorbe");
    CHECK(ptrB->values.size() == 4 && ptrB->values.back() == 99);

    ntInfo.destroyAt(bufB);
    CHECK(NonTrivialPayload::sAliveInstances == 0);
}

void testJobSystems() {
    constexpr uint32_t kCount = 4096;
    std::vector<uint32_t> inlineOut(kCount, 0u);
    std::vector<uint32_t> mtOut(kCount, 0u);

    cyorbe::InlineJobSystem inlineJs;
    CHECK(inlineJs.workerCount() == 1u);
    inlineJs.parallelFor(kCount, 64u, [&](uint32_t begin, uint32_t end, uint32_t workerIdx) {
        CHECK(workerIdx == 0u);
        for (uint32_t i = begin; i < end; ++i) {
            inlineOut[i] = i * 3u + 7u;
        }
    });

    cyorbe::WorkStealingJobSystem mtJs(4u);
    CHECK(mtJs.workerCount() == 4u);
    std::atomic<uint32_t> maxWorkerSeen{0u};
    mtJs.parallelFor(kCount, 64u, [&](uint32_t begin, uint32_t end, uint32_t workerIdx) {
        CHECK(workerIdx < 4u);
        uint32_t cur = maxWorkerSeen.load(std::memory_order_relaxed);
        while (workerIdx > cur && !maxWorkerSeen.compare_exchange_weak(cur, workerIdx)) {}
        for (uint32_t i = begin; i < end; ++i) {
            mtOut[i] = i * 3u + 7u;
        }
    });

    CHECK(inlineOut == mtOut);

    std::atomic<uint32_t> batchSum{0u};
    std::vector<std::function<void(uint32_t)>> batch;
    for (uint32_t i = 1u; i <= 100u; ++i) {
        batch.emplace_back([&batchSum, i](uint32_t) {
            batchSum.fetch_add(i, std::memory_order_relaxed);
        });
    }
    mtJs.executeBatch(batch);
    CHECK(batchSum.load() == 5050u);
}

void testChunkAndCAbiContracts() {
    static_assert(cyorbe::kChunkSizeBytes == 16384u);
    static_assert(cyorbe::kChunkAlignment == 64u);
    static_assert(sizeof(CyOrbeEntityId) == sizeof(cyorbe::EntityId));
    static_assert(sizeof(CyOrbeComponentId) == sizeof(cyorbe::ComponentId));
    static_assert(sizeof(CyOrbeRelationId) == sizeof(cyorbe::RelationId));

    CHECK(cyorbe_version_major() == cyorbe::kVersionMajor);
    CHECK(cyorbe_version_minor() == cyorbe::kVersionMinor);
    CHECK(cyorbe_version_patch() == cyorbe::kVersionPatch);
}

} // namespace

int main() {
    testVersionAndStatus();
    testEntityIdLayoutAndPool();
    testComponentIdsAndNonTrivialLifecycle();
    testJobSystems();
    testChunkAndCAbiContracts();

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.Contracts FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.Contracts PASSED.\n");
    return EXIT_SUCCESS;
}
