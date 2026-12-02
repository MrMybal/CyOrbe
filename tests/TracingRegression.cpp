#include "cyorbe/CyOrbe.h"
#include "diagnostics/Trace.h"

#if CYORBE_TEST_CABI
#include "cyorbe/c_api/cyorbe_c.h"
#endif
#if CYORBE_TEST_CYKIVE
#include "cyorbe/persistence/WorldSerializer.h"
#endif
#if CYORBE_TRACE_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#include <CyInsightLib/Trace.hpp>
#endif

#include <array>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_set>

namespace {
void check(bool value, const char* message) {
    if (!value) {
        std::fprintf(stderr, "Tracing regression: %s\n", message);
        std::exit(1);
    }
}

void exerciseWorld() {
    cyorbe::World world;
    cyorbe::WorkStealingJobSystem jobs(2u);
    for (uint32_t i = 0; i < 32u; ++i) {
        const auto entity = world.createEntity();
        world.add<cyorbe::LocalTransform>(entity);
        world.add<cyorbe::WorldTransform>(entity);
    }
    cyorbe::Scheduler scheduler;
    scheduler.addSystem("TraceMove", cyorbe::Phase::Update)
        .write<cyorbe::LocalTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>>()
                .each([](cyorbe::LocalTransform& transform) { transform.translation.x += 1.0; });
            (void)ctx.cmd().createEntity({ctx.systemOrderId, 0u, 0u, 0u});
        });
    scheduler.addSystem("TraceTransforms", cyorbe::Phase::TransformPropagate)
        .read<cyorbe::LocalTransform>().write<cyorbe::WorldTransform>()
        .run([](cyorbe::SystemContext& ctx) { ctx.world.propagateTransforms(&ctx.jobSystem); });
    scheduler.run(world, jobs, 1.0);
    check(world.entityCount() == 33u, "tracing changed command playback");
    check(world.query<cyorbe::Read<cyorbe::WorldTransform>>().count() == 32u, "tracing changed query results");
    world.query<cyorbe::Read<cyorbe::WorldTransform>>()
        .each([](const cyorbe::WorldTransform& t) { check(t.translation.x == 1.0, "tracing changed transforms"); });

    // Both tasks must run concurrently, so worker scopes cannot all come from the caller.
    std::barrier rendezvous(2);
    const std::array<std::function<void(uint32_t)>, 2> tasks{
        [&](uint32_t) { rendezvous.arrive_and_wait(); },
        [&](uint32_t) { rendezvous.arrive_and_wait(); }};
    jobs.executeBatch(tasks);

#if CYORBE_TEST_CABI
    auto* cworld = cyorbe_world_create();
    check(cworld != nullptr, "C world creation failed");
    CyOrbeQueryDesc query{};
    (void)cyorbe_query_each_chunk(cworld, &query, nullptr, nullptr);
    cyorbe_world_destroy(cworld);
#endif
#if CYORBE_TEST_CYKIVE
    cyorbe::PersistenceRegistry registry;
    cyorbe::WorldSerializer serializer(registry);
    const auto bytes = serializer.saveBinary(world);
    check(bytes.ok(), "traced binary serialization failed");
    cyorbe::World restored;
    check(serializer.loadBinary(bytes.value(), restored).ok(), "traced binary deserialization failed");
    check(restored.entityCount() == world.entityCount(), "tracing changed persisted entity count");
#endif
}

#if CYORBE_TRACE_ENABLED
struct CaptureVisitor final : cyi::TraceVisitor {
    std::unordered_set<std::string> sites;
    std::unordered_set<uint32_t> scopeThreads;
    bool systemLog{false};
    uint32_t frameBegins{0}, frameEnds{0};
    void Site(const cyi::SiteInfo& site) override { sites.insert(site.name); }
    void Event(const cyi::TraceEvent& event) override {
        if (event.kind == cyi::Kind::Scope) scopeThreads.insert(event.thread);
        if (event.kind == cyi::Kind::Log && event.text == "TraceMove") systemLog = true;
        if (event.kind == cyi::Kind::FrameBegin) { ++frameBegins; check(event.frame == 1, "library replaced the host frame ID"); }
        if (event.kind == cyi::Kind::FrameEnd) ++frameEnds;
    }
};
#endif
} // namespace

int main(int argc, char** argv) {
#if CYORBE_TRACE_ENABLED
    check(argc == 2, "expected a capture filename");
    cyi::Session session;
    cyi::Config config;
    config.file = argv[1];
    config.background_thread = false;
    config.max_threads = 8;
    config.events_per_thread = 8192;
    std::string error;
    check(session.Start(config, error), error.c_str());
    CYORBE_TRACE_THREAD("CyOrbe tracing test");
    CYORBE_TRACE_FRAME_BEGIN(1);
    exerciseWorld(); // All producers are joined before reading/stopping the host session.
    CYORBE_TRACE_FRAME_END();
    session.Pump();
    const auto snapshot = session.Read();
    check(snapshot.error.empty(), "live collection failed");
    check(snapshot.dropped == 0 && snapshot.oversized == 0, "capture lost events");
    bool entities = false;
    for (const auto& value : snapshot.values) {
        if (value.name == "CyOrbe.World.Entities") entities = value.value.AsUnsigned() == 33u;
    }
    check(entities, "host session did not receive CyOrbe's entity metric");
    session.Stop();
    CaptureVisitor visitor;
    cyi::TraceSummary summary;
    check(cyi::ReadTrace(config.file, visitor, summary, error, false), error.c_str());
    check(summary.complete && summary.dropped == 0, "trace file is incomplete");
    for (const auto* name : {"CyOrbe.Scheduler.Run", "CyOrbe.Hierarchy.Propagate", "CyOrbe.Commands.Playback"})
        check(visitor.sites.contains(name), name);
    check(visitor.scopeThreads.size() >= 2u, "worker thread scopes are missing");
    check(visitor.systemLog, "dynamic system name was not copied into the trace");
    check(visitor.frameBegins == 1 && visitor.frameEnds == 1, "library emitted its own frame boundaries");
#if CYORBE_TEST_CABI
    check(visitor.sites.contains("CyOrbe.CAbi.QueryChunks"), "C ABI scope is missing");
#endif
#if CYORBE_TEST_CYKIVE
    check(visitor.sites.contains("CyOrbe.Persistence.SaveBinary"), "persistence scope is missing");
#endif
    std::printf("Tracing ON: host session, worker scopes, metrics and complete .cytrace verified.\n");
#else
    (void)argc;
    (void)argv;
    int evaluations = 0;
    CYORBE_TRACE_SCOPE(undefined_scope_expression());
    CYORBE_TRACE_VALUE(undefined_metric, ++evaluations);
    CYORBE_TRACE_LOG(undefined_level, undefined_category(), ++evaluations);
    check(evaluations == 0, "disabled macros evaluated their arguments");
    exerciseWorld();
    std::printf("Tracing OFF: same world results, no SDK and no argument evaluation.\n");
#endif
    return 0;
}
