#include "cyorbe/CyOrbe.h"

#include <cyskalyr/linear/Vec3.h>

#include <cstdio>

// Velocity in cm per tick, built on CySkalyr's vector.
struct Velocity : cyskalyr::DVec3 {
    using TVec3::TVec3;
    constexpr Velocity() noexcept = default;
};

struct StaticTag {};

int main() {
    cyorbe::World world;

    for (int i = 0; i < 1000; ++i) {
        auto e = world.createEntity();
        world.add<cyorbe::LocalTransform>(e, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{static_cast<double>(i), 0.0, 0.0}));
        world.add<Velocity>(e, 1.5, 0.0, -0.5);
        if ((i % 4) == 0) {
            world.add<StaticTag>(e);
        }
    }

    const uint64_t lastTick = world.currentTick();
    world.advanceTick();

    uint32_t updated = 0u;
    world.query<cyorbe::Write<cyorbe::LocalTransform>, cyorbe::Read<Velocity>>()
        .without<StaticTag>()
        .eachChunk([&](cyorbe::ChunkView& chunk, cyorbe::LocalTransform* lt, const Velocity* vel) {
            for (uint32_t i = 0u; i < chunk.count(); ++i) {
                lt[i].translation.x += vel[i].x;
                lt[i].translation.z += vel[i].z;
            }
            updated += chunk.count();
        });

    const uint32_t changedCount =
        world.query<cyorbe::Read<cyorbe::LocalTransform>, cyorbe::Changed<cyorbe::LocalTransform>>()
            .sinceTick(lastTick)
            .count();

    std::printf("Updated %u movable entities; %u entities detected by Changed<LocalTransform>.\n",
                updated, changedCount);
    return 0;
}
