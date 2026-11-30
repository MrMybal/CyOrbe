#include "cyorbe/CyOrbe.h"

#include <cstdio>

struct Health {
    int hp{100};
};

int main() {
    cyorbe::World world;
    cyorbe::SectorManager sectors; // CySkalyr's default sector: 65536 cm (655.36 m)

    // Define a Prefab template
    auto shipPrefab = world.createPrefab();
    world.add<Health>(shipPrefab, 500);
    world.add<cyorbe::WorldTransform>(shipPrefab, cyskalyr::DTransform::fromTranslation(cyskalyr::DVec3{0.0, 0.0, 0.0}));

    // Instantiate into two LWC sectors
    auto shipA = world.instantiatePrefab(shipPrefab);
    auto shipB = world.instantiatePrefab(shipPrefab);

    world.getMut<cyorbe::WorldTransform>(shipA)->translation = cyskalyr::DVec3{500.0, 0.0, 0.0};
    world.getMut<cyorbe::WorldTransform>(shipB)->translation = cyskalyr::DVec3{50000.0, 0.0, -2500.0};

    // Local override on shipA only
    world.set<Health>(shipA, Health{250});

    // Update Prefab -> propagates to shipB (500 -> 750), leaves shipA override untouched (250)
    world.set<Health>(shipPrefab, Health{750});

    sectors.syncEntitySectors(world);

    std::printf("shipA HP=%d (overridden=%d), shipB HP=%d (overridden=%d), active sectors=%zu\n",
                world.get<Health>(shipA)->hp,
                world.isOverridden<Health>(shipA) ? 1 : 0,
                world.get<Health>(shipB)->hp,
                world.isOverridden<Health>(shipB) ? 1 : 0,
                sectors.sectorCount());
    return 0;
}
