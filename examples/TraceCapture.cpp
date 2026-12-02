#include "cyorbe/CyOrbe.h"
#include "diagnostics/Trace.h"
#if CYORBE_TRACE_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
#if CYORBE_TRACE_ENABLED
    cyi::Session session;
    cyi::Config config;
    config.file = argc > 1 ? argv[1] : "cyorbe.cytrace";
    config.events_per_thread = 8192;
    std::string error;
    const bool tracing = session.Start(config, error);
    if (!tracing) std::fprintf(stderr, "Tracing unavailable: %s\n", error.c_str());
#endif
    CYORBE_TRACE_THREAD("CyOrbe example main");
    uint32_t entityCount = 0;
    {
        cyorbe::World world;
        cyorbe::WorkStealingJobSystem jobs(4u);
        for (uint32_t i = 0; i < 1024u; ++i) {
            const auto entity = world.createEntity();
            world.add<cyorbe::LocalTransform>(entity);
            world.add<cyorbe::WorldTransform>(entity);
        }
        cyorbe::Scheduler scheduler;
        scheduler.addSystem("Move", cyorbe::Phase::Update)
            .write<cyorbe::LocalTransform>()
            .run([](cyorbe::SystemContext& ctx) {
                ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>>()
                    .parallelEachChunk(ctx.jobSystem,
                        [&](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* transforms) {
                            for (uint32_t i = 0; i < chunk.count(); ++i)
                                transforms[i].translation.x += ctx.deltaTime;
                        });
            });
        scheduler.addSystem("Transforms", cyorbe::Phase::TransformPropagate)
            .read<cyorbe::LocalTransform>().write<cyorbe::WorldTransform>()
            .run([](cyorbe::SystemContext& ctx) { ctx.world.propagateTransforms(&ctx.jobSystem); });
        for (uint64_t frame = 0; frame < 4; ++frame) {
            CYORBE_TRACE_FRAME_BEGIN(frame);
            scheduler.run(world, jobs, 1.0 / 60.0);
            CYORBE_TRACE_FRAME_END();
        }
        entityCount = world.entityCount();
    } // Join producers and close all library scopes before stopping the session.
#if CYORBE_TRACE_ENABLED
    if (tracing) {
        session.Pump();
        const auto snapshot = session.Read();
        session.Stop();
        std::printf("Capture: %s (%llu events, %llu dropped)\n", config.file.c_str(),
                    static_cast<unsigned long long>(snapshot.events),
                    static_cast<unsigned long long>(snapshot.dropped));
    }
#endif
    std::printf("Simulation completed: %u entities.\n", entityCount);
    return entityCount == 1024u ? 0 : 1;
}
