#include "diagnostics/Trace.h"
#include "cyorbe/world/SectorManager.h"

#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/World.h"

#include <cyskalyr/lwc/Sectors.h>

#include <algorithm>

namespace cyorbe {

SectorManager::SectorManager(double sectorSize) noexcept
    : sectorSize_(sectorSize > 0.0 ? sectorSize : cyskalyr::kDefaultSectorSize) {}

// cyskalyr::sectorOf: floor(position / size) as i64, saturated at the ends of the range, 0 for NaN.
cyskalyr::SectorCoord SectorManager::worldToSector(const cyskalyr::DVec3& worldPos) const noexcept {
    return cyskalyr::sectorOf(worldPos, sectorSize_);
}

cyskalyr::DVec3 SectorManager::sectorOrigin(cyskalyr::SectorCoord coord) const noexcept {
    return cyskalyr::sectorOrigin(coord, sectorSize_);
}

EntityId SectorManager::getOrCreateSector(World& world, cyskalyr::SectorCoord coord) {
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

EntityId SectorManager::findSector(cyskalyr::SectorCoord coord) const noexcept {
    if (auto it = sectors_.find(coord); it != sectors_.end()) {
        return it->second;
    }
    return EntityId::null();
}

bool SectorManager::assignEntity(World& world, EntityId entity, cyskalyr::SectorCoord coord) {
    if (!world.isAlive(entity)) {
        return false;
    }
    EntityId sectorEnt = getOrCreateSector(world, coord);
    return world.addRelation<InSector>(entity, sectorEnt);
}

uint32_t SectorManager::syncEntitySectors(World& world) {
    CYORBE_TRACE_SCOPE("CyOrbe.Sectors.Sync");
    struct MoveReq {
        EntityId entity;
        cyskalyr::SectorCoord coord;
    };
    std::vector<MoveReq> moves;

    // Collect entities with WorldTransform (avoid mutating archetypes during query iteration)
    world.query<Read<WorldTransform>>().without<PrefabTag>().each(
        [&](EntityId e, const WorldTransform& wt) {
            const cyskalyr::SectorCoord targetCoord = worldToSector(wt.translation);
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
            const cyskalyr::SectorCoord targetCoord = worldToSector(lt.translation);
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

std::vector<EntityId> SectorManager::entitiesInSector(const World& world, cyskalyr::SectorCoord coord) const {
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

std::vector<EntityId> SectorManager::hierarchiesOfSector(const World& world, cyskalyr::SectorCoord coord) const {
    const EntityId sectorEnt = findSector(coord);
    if (!sectorEnt.isValid() || !world.isAlive(sectorEnt)) {
        return {};
    }
    std::vector<EntityId> result;
    std::vector<EntityId> pending;
    for (const EntityId member : world.relations().sources(kRelationInSector, sectorEnt)) {
        const EntityId parent = world.parentOf(member);
        if (parent.isValid() && world.isAlive(parent)) {
            continue; // it goes with its root, from this sector or from another
        }
        // The root and everything under it. ChildOf gives one parent to a child: subtrees of two
        // roots share nothing, and no entity is met twice.
        pending.push_back(member);
        while (!pending.empty()) {
            const EntityId entity = pending.back();
            pending.pop_back();
            result.push_back(entity);
            for (const EntityId child : world.childrenOf(entity)) {
                pending.push_back(child);
            }
        }
    }
    std::sort(result.begin(), result.end(), [](EntityId a, EntityId b) {
        return a.index() < b.index();
    });
    return result;
}

uint32_t SectorManager::unloadSector(World& world, cyskalyr::SectorCoord coord, bool destroyEntities) {
    CYORBE_TRACE_SCOPE("CyOrbe.Sectors.Unload");
    auto it = sectors_.find(coord);
    if (it == sectors_.end()) {
        return 0u;
    }
    const EntityId sectorEnt = it->second;
    if (!world.isAlive(sectorEnt)) {
        sectors_.erase(it);
        return 0u;
    }
    // Before the sector is forgotten: the hierarchies are found through it.
    const std::vector<EntityId> leaving = destroyEntities ? hierarchiesOfSector(world, coord) : std::vector<EntityId>{};
    sectors_.erase(it);

    uint32_t count = 0u;
    if (destroyEntities) {
        for (const EntityId e : leaving) {
            // A child may already have gone with its parent.
            if (world.isAlive(e)) {
                world.destroyEntity(e);
            }
            ++count;
        }
    }
    // What is still filed under the sector stays in the world, without a sector.
    auto members = world.relations().sources(kRelationInSector, sectorEnt);
    std::vector<EntityId> copy(members.begin(), members.end());
    std::sort(copy.begin(), copy.end(), [](EntityId a, EntityId b) {
        return a.index() < b.index();
    });
    for (const EntityId e : copy) {
        if (world.removeRelation<InSector>(e, sectorEnt) && !destroyEntities) {
            ++count;
        }
    }

    world.destroyEntity(sectorEnt);
    return count;
}

void SectorManager::rebuild(const World& world) {
    sectors_.clear();
    const ComponentId infoId = world.registry().idOf<SectorInfo>();
    for (const auto& archetype : world.archetypes()) {
        const uint32_t column = archetype->findDataColumn(infoId);
        if (column == UINT32_MAX) {
            continue;
        }
        for (uint32_t c = 0u; c < archetype->chunkCount(); ++c) {
            const Chunk& chunk = archetype->chunks()[c];
            const auto* infos = static_cast<const SectorInfo*>(archetype->columnPtr(c, column));
            for (uint32_t row = 0u; row < chunk.count; ++row) {
                sectors_[infos[row].coord] = world.currentEntity(chunk.entities()[row].index());
            }
        }
    }
}

std::vector<cyskalyr::SectorCoord> SectorManager::activeSectors() const {
    std::vector<cyskalyr::SectorCoord> coords;
    coords.reserve(sectors_.size());
    for (const auto& [coord, ent] : sectors_) {
        coords.push_back(coord);
    }
    std::sort(coords.begin(), coords.end());
    return coords;
}

} // namespace cyorbe
