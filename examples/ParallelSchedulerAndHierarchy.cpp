#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>

#include <cstdio>

// Velocity in cm/s, built on CySkalyr's vector.
struct Velocity : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr Velocity() noexcept = default;
};

int main() {
    cyorbe::World world;
    cyorbe::WorkStealingJobSystem jobSystem(4u);

    auto root = world.createEntity();
    world.add<cyorbe::LocalTransform>(root, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{1000000.0, 0.0, 0.0}));
    world.add<cyorbe::WorldTransform>(root);
    world.add<Velocity>(root, 10.0, 0.0, 0.0);

    auto child = world.createEntity();
    world.add<cyorbe::LocalTransform>(child, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{5.0, 2.0, 0.0}));
    world.add<cyorbe::WorldTransform>(child);
    world.addRelation<cyorbe::ChildOf>(child, root);

    cyorbe::Scheduler scheduler;
    scheduler.addSystem("MoveRoots", cyorbe::Phase::Update)
        .read<Velocity>()
        .write<cyorbe::LocalTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>().each(
                [&](cyorbe::LocalTransform& lt, const Velocity& vel) {
                    lt.translation.x += vel.x * ctx.deltaTime;
                });
        });

    scheduler.addSystem("PropagateHierarchy", cyorbe::Phase::TransformPropagate)
        .read<cyorbe::LocalTransform>()
        .write<cyorbe::WorldTransform>()
        .run([](cyorbe::SystemContext& ctx) {
            ctx.world.propagateTransforms(&ctx.jobSystem);
        });

    for (int frame = 0; frame < 5; ++frame) {
        scheduler.run(world, jobSystem, 0.1);
    }

    const auto* wt = world.get<cyorbe::WorldTransform>(child);
    std::printf("Child WorldTransform LWC position: (%.2f, %.2f, %.2f), stateHash=0x%016llx\n",
                wt->translation.x, wt->translation.y, wt->translation.z,
                static_cast<unsigned long long>(world.stateHash64()));
    return 0;
}
