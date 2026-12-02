#include "cyorbe/CyOrbe.h"

#if defined(_WIN32)
#define CYORBE_TEST_EXPORT __declspec(dllexport)
#else
#define CYORBE_TEST_EXPORT __attribute__((visibility("default")))
#endif

extern "C" CYORBE_TEST_EXPORT uint32_t runCyOrbeModule() {
    cyorbe::World world;
    (void)world.createEntity();
    cyorbe::Scheduler scheduler;
    cyorbe::InlineJobSystem jobs;
    scheduler.run(world, jobs, 0.016);
    return world.entityCount();
}
