#include "cyorbe/CyOrbe.h"
#if CYORBE_TEST_TRACE
#include <CyInsightLib/CyInsight.hpp>
#endif
#include <cstdio>

extern "C" uint32_t runCyOrbeModule();

int main() {
#if CYORBE_TEST_TRACE
    cyi::Session session;
    cyi::Config config;
    config.background_thread = false;
    std::string error;
    if (!session.Start(config, error)) return 1;
#endif
    if (runCyOrbeModule() != 1u) return 2;
    {
        cyorbe::World world;
        (void)world.createEntity();
        cyorbe::Scheduler scheduler;
        cyorbe::InlineJobSystem jobs;
        scheduler.run(world, jobs, 0.016);
    }
#if CYORBE_TEST_TRACE
    session.Pump();
    const auto snapshot = session.Read();
    session.Stop();
    uint64_t runs = 0;
    for (const auto& scope : snapshot.latest_scopes) {
        if (scope.name == "CyOrbe.Scheduler.Run") runs += scope.count;
    }
    if (runs != 2u || !snapshot.error.empty() || snapshot.dropped != 0u) {
        std::fprintf(stderr, "Host and DLL did not share one collector (%llu runs).\n",
                     static_cast<unsigned long long>(runs));
        return 3;
    }
    std::puts("Installed application and DLL share one CyInsightLib runtime.");
#else
    std::puts("Installed application and DLL run without CyInsightLib.");
#endif
    return 0;
}
