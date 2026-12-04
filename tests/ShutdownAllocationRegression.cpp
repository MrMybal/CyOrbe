// CyOrbe.ShutdownAllocationRegression: nothing CyOrbe allocates outlives what owns it.
//
// A host that counts its memory at exit (Cyngine stops in error on a single byte) must find the
// heap as it was once every World, Scheduler, command buffer and job system is gone. This program
// replaces the global operator new / delete, counts the live blocks, exercises the library and
// checks that the count comes back to where it was. A function-local static or a thread_local that
// keeps an allocation (a TypeInfo and its name, a discarded component) shows up as blocks left.

#include "cyorbe/CyOrbe.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

namespace {

std::atomic<int64_t> gLiveBlocks{0};
std::atomic<int64_t> gLiveBytes{0};

// Each block carries its size and the size of its header in the 16 bytes just before the
// pointer handed out; the header is at least 16 bytes and a multiple of the alignment asked.
void* countedAlloc(std::size_t size, std::size_t alignment) {
    const std::size_t header = alignment > 16u ? alignment : 16u;
    void* raw = nullptr;
#if defined(_MSC_VER)
    raw = _aligned_malloc(size + header, header);
#else
    if (posix_memalign(&raw, header, size + header) != 0) {
        raw = nullptr;
    }
#endif
    if (raw == nullptr) {
        throw std::bad_alloc();
    }
    std::byte* user = static_cast<std::byte*>(raw) + header;
    reinterpret_cast<std::size_t*>(user)[-2] = size;
    reinterpret_cast<std::size_t*>(user)[-1] = header;
    gLiveBlocks.fetch_add(1, std::memory_order_relaxed);
    gLiveBytes.fetch_add(static_cast<int64_t>(size), std::memory_order_relaxed);
    return user;
}

void countedFree(void* ptr) noexcept {
    if (ptr == nullptr) {
        return;
    }
    std::byte* user = static_cast<std::byte*>(ptr);
    const std::size_t size = reinterpret_cast<std::size_t*>(user)[-2];
    const std::size_t header = reinterpret_cast<std::size_t*>(user)[-1];
    gLiveBlocks.fetch_sub(1, std::memory_order_relaxed);
    gLiveBytes.fetch_sub(static_cast<int64_t>(size), std::memory_order_relaxed);
#if defined(_MSC_VER)
    _aligned_free(user - header);
#else
    std::free(user - header);
#endif
}

} // namespace

void* operator new(std::size_t size) { return countedAlloc(size, sizeof(std::max_align_t)); }
void* operator new[](std::size_t size) { return countedAlloc(size, sizeof(std::max_align_t)); }
void* operator new(std::size_t size, std::align_val_t a) { return countedAlloc(size, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t size, std::align_val_t a) { return countedAlloc(size, static_cast<std::size_t>(a)); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return countedAlloc(size, sizeof(std::max_align_t));
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return countedAlloc(size, sizeof(std::max_align_t));
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p) noexcept { countedFree(p); }
void operator delete[](void* p) noexcept { countedFree(p); }
void operator delete(void* p, std::size_t) noexcept { countedFree(p); }
void operator delete[](void* p, std::size_t) noexcept { countedFree(p); }
void operator delete(void* p, std::align_val_t) noexcept { countedFree(p); }
void operator delete[](void* p, std::align_val_t) noexcept { countedFree(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { countedFree(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { countedFree(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { countedFree(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { countedFree(p); }

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

// Names longer than any small-string buffer, so that a description kept somewhere allocates.
struct LongNamedPayload {
    std::string text;
    std::vector<uint32_t> values;
};

struct LongNamedTag {};

struct Speed {
    double value{1.0};
};

} // namespace

namespace cyorbe {
template <>
struct ComponentTraits<LongNamedPayload> {
    static constexpr std::string_view kCustomName =
        "cyorbe.test.shutdown.ALongComponentNameThatNoSmallStringBufferHolds.Payload";
};
template <>
struct ComponentTraits<LongNamedTag> {
    static constexpr std::string_view kCustomName =
        "cyorbe.test.shutdown.ALongComponentNameThatNoSmallStringBufferHolds.Tag";
};
template <>
struct ComponentTraits<Speed> {
    static constexpr std::string_view kCustomName =
        "cyorbe.test.shutdown.ALongComponentNameThatNoSmallStringBufferHolds.Speed";
};
} // namespace cyorbe

namespace {

void exerciseLibrary() {
    cyorbe::World world;
    for (uint32_t i = 0u; i < 3000u; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(
            e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), 0.0, 1.0}));
        world.add<cyorbe::WorldTransform>(e);
        world.add<Speed>(e, 0.5 + static_cast<double>(i % 7u));
        if (i > 0u && i % 3u == 0u) {
            world.addRelation<cyorbe::ChildOf>(e, world.currentEntity(i - 1u));
        }
    }

    cyorbe::Scheduler sched;
    sched.addSystem("Move", cyorbe::Phase::Update)
        .read<Speed>()
        .write<cyorbe::LocalTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Speed>>().parallelEachChunk(
                ctx.jobSystem, [&](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* lt, const Speed* speed) {
                    for (uint32_t row = 0u; row < chunk.count(); ++row) {
                        lt[row].translation.x += speed[row].value * ctx.deltaTime;
                    }
                });
        });
    sched.addSystem("Spawn", cyorbe::Phase::Update)
        .read<Speed>()
        .run([](cyorbe::SystemContext& ctx) {
            // Deferred commands with long-named component types: the buffer describes each type.
            auto& cmd = ctx.cmd(0u);
            for (uint32_t i = 0u; i < 4u; ++i) {
                const cyorbe::CommandSortKey k0{ctx.systemOrderId, 0u, i, 0u};
                const cyorbe::CommandSortKey k1{ctx.systemOrderId, 0u, i, 1u};
                auto spawned = cmd.createEntity(k0);
                cmd.addComponent<LongNamedPayload>(
                    k1, spawned, std::string("a payload long enough to live on the heap, not inline"),
                    std::vector<uint32_t>{i, i + 1u, i + 2u});
                cmd.addComponent<LongNamedTag>(k1, spawned);
                cmd.addComponent<Speed>(k1, spawned, 2.0);
            }
        });
    sched.addSystem("Propagate", cyorbe::Phase::TransformPropagate)
        .read<cyorbe::LocalTransform>()
        .write<cyorbe::WorldTransform>()
        .run([](cyorbe::SystemContext& ctx) { ctx.world.propagateTransforms(&ctx.jobSystem); });
    sched.compile();

    {
        cyorbe::WorkStealingJobSystem jobs(4u);
        for (int step = 0; step < 4; ++step) {
            sched.run(world, jobs, 1.0 / 60.0);
            world.advanceTick();
        }
    }
    cyorbe::InlineJobSystem inlineJobs;
    sched.run(world, inlineJobs, 1.0 / 60.0);
    CHECK(world.query<cyorbe::Read<LongNamedPayload>>().count() == 20u);

    // add<T>() on a dead entity: the value written goes nowhere, and must not outlive the world.
    auto dead = world.createEntity();
    CHECK(world.destroyEntity(dead));
    world.add<LongNamedPayload>(dead).text = "written to a discarded slot, long enough to allocate";
    world.add<LongNamedPayload>(dead).values.assign(64u, 7u);

    world.clear();
}

} // namespace

int main() {
    // Warm up what the C++ runtime allocates once for itself (thread start-up, locale), outside CyOrbe.
    { cyorbe::WorkStealingJobSystem warm(2u); }

    const int64_t blocksBefore = gLiveBlocks.load();
    const int64_t bytesBefore = gLiveBytes.load();
    exerciseLibrary();
    exerciseLibrary(); // the second time finds nothing cached that the first left behind
    const int64_t blocksLeft = gLiveBlocks.load() - blocksBefore;
    const int64_t bytesLeft = gLiveBytes.load() - bytesBefore;

    std::printf("  heap blocks left: %lld (%lld bytes)\n", static_cast<long long>(blocksLeft),
                static_cast<long long>(bytesLeft));
    CHECK(blocksLeft == 0);
    CHECK(bytesLeft == 0);

    if (gFailures != 0) {
        std::fprintf(stderr, "CyOrbe.ShutdownAllocationRegression FAILED with %d error(s).\n", gFailures);
        return EXIT_FAILURE;
    }
    std::printf("CyOrbe.ShutdownAllocationRegression PASSED.\n");
    return EXIT_SUCCESS;
}
