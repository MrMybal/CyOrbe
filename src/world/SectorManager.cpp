#include "cyorbe/world/SectorManager.h"

#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <cmath>

namespace cyorbe {

SectorManager::SectorManager(double sectorSize) noexcept
    : sectorSize_(sectorSize > 0.0 ? sectorSize : 1024.0) {}

SectorCoord SectorManager::worldToSector(const Double3& worldPos) const noexcept {
    return SectorCoord{
        static_cast<int64_t>(std::floor(worldPos.x / sectorSize_)),
        static_cast<int64_t>(std::floor(worldPos.y / sectorSize_)),
        static_cast<int64_t>(std::floor(worldPos.z / sectorSize_))
    };
}

Double3 SectorManager::sectorOrigin(SectorCoord coord) const noexcept {
    return Double3{
        static_cast<double>(coord.x) * sectorSize_,
        static_cast<double>(coord.y) * sectorSize_,
        static_cast<double>(coord.z) * sectorSize_
    };
}

EntityId SectorManager::getOrCreateSector(World& world, SectorCoord coord) {
    if (auto it = sectors_.find(coord); it != sectors_.end()) {
        if (world.isAlive(it->second)) {
            return it->second;
        }
        sectors_.erase(it);
    }

    EntityId sectorEnt = world.createEntity(EntityFlag::IsSector);
    world.add<SectorInfo>(sectorEnt, coord, SectorState::Active);
    sectors_.emplace(coord, sectorEnt);
    return sectorEnt;
}

EntityId SectorManager::findSector(SectorCoord coord) const noexcept {
    if (auto it = sectors_.find(coord); it != sectors_.end()) {
        return it->second;
    }
    return EntityId::null();
}

bool SectorManager::assignEntity(World& world, EntityId entity, SectorCoord coord) {
    if (!world.isAlive(entity)) {
        return false;
    }
    EntityId sectorEnt = getOrCreateSector(world, coord);
    return world.addRelation<InSector>(entity, sectorEnt);
}

uint32_t SectorManager::syncEntitySectors(World& world) {
    struct MoveReq {
        EntityId entity;
        SectorCoord coord;
    };
    std::vector<MoveReq> moves;

    // Collect entities with WorldTransform (avoid mutating archetypes during query iteration)
    world.query<Read<WorldTransform>>().without<PrefabTag>().each(
        [&](EntityId e, const WorldTransform& wt) {
            const SectorCoord targetCoord = worldToSector(wt.position);
            const EntityId curSector = world.sectorOf(e);
            if (curSector.isValid()) {
                const auto* info = world.get<SectorInfo>(curSector);
                if (info != nullptr && info->coord == targetCoord) {
                    return;
                }
            }
            moves.push_back(MoveReq{e, targetCoord});
        });

    // Also handle entities that have LocalTransform but no WorldTransform
    world.query<Read<LocalTransform>>().without<WorldTransform>().without<PrefabTag>().each(
        [&](EntityId e, const LocalTransform& lt) {
            const SectorCoord targetCoord = worldToSector(lt.position);
            const EntityId curSector = world.sectorOf(e);
            if (curSector.isValid()) {
                const auto* info = world.get<SectorInfo>(curSector);
                if (info != nullptr && info->coord == targetCoord) {
                    return;
                }
            }
            moves.push_back(MoveReq{e, targetCoord});
        });

    // Sort canonically by entity index for strict determinism
    std::sort(moves.begin(), moves.end(), [](const MoveReq& a, const MoveReq& b) {
        return a.entity.index() < b.entity.index();
    });

    uint32_t moved = 0u;
    for (const auto& m : moves) {
        if (assignEntity(world, m.entity, m.coord)) {
            ++moved;
        }
    }
    return moved;
}

std::vector<EntityId> SectorManager::entitiesInSector(const World& world, SectorCoord coord) const {
    const EntityId sectorEnt = findSector(coord);
    if (!sectorEnt.isValid() || !world.isAlive(sectorEnt)) {
        return {};
    }
    const auto span = world.relations().sources(kRelationInSector, sectorEnt);
    std::vector<EntityId> result(span.begin(), span.end());
    std::sort(result.begin(), result.end(), [](EntityId a, EntityId b) {
        return a.index() < b.index();
    });
    return result;
}

uint32_t SectorManager::unloadSector(World& world, SectorCoord coord, bool destroyEntities) {
    auto it = sectors_.find(coord);
    if (it == sectors_.end()) {
        return 0u;
    }
    const EntityId sectorEnt = it->second;
    sectors_.erase(it);

    if (!world.isAlive(sectorEnt)) {
        return 0u;
    }

    auto members = world.relations().sources(kRelationInSector, sectorEnt);
    std::vector<EntityId> copy(members.begin(), members.end());
    std::sort(copy.begin(), copy.end(), [](EntityId a, EntityId b) {
        return a.index() < b.index();
    });

    uint32_t count = 0u;
    if (destroyEntities) {
        for (EntityId e : copy) {
            if (world.destroyEntity(e)) {
                ++count;
            }
        }
    } else {
        for (EntityId e : copy) {
            if (world.removeRelation<InSector>(e, sectorEnt)) {
                ++count;
            }
        }
    }

    world.destroyEntity(sectorEnt);
    return count;
}

std::vector<SectorCoord> SectorManager::activeSectors() const {
    std::vector<SectorCoord> coords;
    coords.reserve(sectors_.size());
    for (const auto& [coord, ent] : sectors_) {
        coords.push_back(coord);
    }
    std::sort(coords.begin(), coords.end());
    return coords;
}

} // namespace cyorbe
