#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/Hash.h"
#include "cyorbe/query/Hierarchy.h"

#include <cyskalyr/lwc/Sectors.h>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace cyorbe {

class World;

/// std::unordered_map hasher for cyskalyr::SectorCoord (the i64 x 3 name of a sector).
struct SectorCoordHash {
    size_t operator()(const cyskalyr::SectorCoord& c) const noexcept {
        uint64_t h = hashCombine64(kFnv1aOffsetBasis64, static_cast<uint64_t>(c.x));
        h = hashCombine64(h, static_cast<uint64_t>(c.y));
        h = hashCombine64(h, static_cast<uint64_t>(c.z));
        return static_cast<size_t>(h);
    }
};

enum class SectorState : uint8_t {
    Unloaded  = 0,
    Loading   = 1,
    Active    = 2,
    Unloading = 3
};

/// Component attached to each sector entity in the World.
struct SectorInfo {
    cyskalyr::SectorCoord coord{};
    SectorState state{SectorState::Active};
};

template <>
struct ComponentTraits<SectorInfo> {
    static constexpr std::string_view kCustomName = "cyorbe.SectorInfo";
};

/// In-memory Large World Coordinates (LWC) spatial Sector Manager.
/// Maps int64x3 sector coordinates to live sector entities and manages InSector relations.
/// Sectors follow cyskalyr/lwc/Sectors.h: cubes of `sectorSize` centimetres, coordinate
/// floor(position / sectorSize), lower faces included. The default size is CySkalyr's
/// (kDefaultSectorSize, 2^16 cm = 655.36 m); a power of two keeps every conversion exact.
class SectorManager {
public:
    /// A size that is not positive (or NaN) falls back to the default.
    explicit SectorManager(double sectorSize = cyskalyr::kDefaultSectorSize) noexcept;

    [[nodiscard]] double sectorSize() const noexcept { return sectorSize_; }

    /// cyskalyr::sectorOf with this manager's size.
    [[nodiscard]] cyskalyr::SectorCoord worldToSector(const cyskalyr::DVec3& worldPos) const noexcept;
    /// cyskalyr::sectorOrigin with this manager's size: the lower corner of the sector.
    [[nodiscard]] cyskalyr::DVec3 sectorOrigin(cyskalyr::SectorCoord coord) const noexcept;

    /// Returns existing sector entity for `coord`, or creates one with EntityFlag::IsSector + SectorInfo.
    [[nodiscard]] EntityId getOrCreateSector(World& world, cyskalyr::SectorCoord coord);
    [[nodiscard]] EntityId findSector(cyskalyr::SectorCoord coord) const noexcept;

    /// Assigns `entity` to sector `coord` via the fragmenting InSector relation.
    bool assignEntity(World& world, EntityId entity, cyskalyr::SectorCoord coord);

    /// Updates InSector assignment for all entities having WorldTransform (or LocalTransform if no WorldTransform).
    /// Returns number of entities that crossed sector boundaries.
    uint32_t syncEntitySectors(World& world);

    /// Returns all entities currently belonging to `coord`.
    [[nodiscard]] std::vector<EntityId> entitiesInSector(const World& world, cyskalyr::SectorCoord coord) const;

    /// What leaves the world with sector `coord`, and what its file holds. A hierarchy goes with its
    /// root: the entities filed under `coord` that have no parent, and all their descendants
    /// wherever those are filed (a child is filed by its own position, which can be in another
    /// sector). An entity filed under `coord` whose root is filed elsewhere is not part of it: it
    /// stays with its parent. Sorted by entity index.
    [[nodiscard]] std::vector<EntityId> hierarchiesOfSector(const World& world, cyskalyr::SectorCoord coord) const;

    /// Unloads a sector. With `destroyEntities`, destroys hierarchiesOfSector(coord) and returns
    /// how many entities that was; the entities filed under `coord` that stay with a parent of
    /// another sector lose their sector until the next sync files them again. Without, the
    /// entities only lose their sector, and their number is returned.
    /// (Destroying every entity filed under `coord`, as before 0.4.0, took with it the children of
    /// its hierarchies filed under a loaded sector, through the ChildOf cascade, and they were in
    /// no file.)
    uint32_t unloadSector(World& world, cyskalyr::SectorCoord coord, bool destroyEntities = true);

    /// Returns all active sector coordinates in canonical sorted order.
    [[nodiscard]] std::vector<cyskalyr::SectorCoord> activeSectors() const;

    [[nodiscard]] size_t sectorCount() const noexcept { return sectors_.size(); }
    void clear() { sectors_.clear(); }

    /// Forgets what it knew and learns the sectors of `world` again from its entities
    /// that carry a SectorInfo. For a world that was just loaded from a save: the sector
    /// entities are in it, and the manager has to find them.
    void rebuild(const World& world);

private:
    double sectorSize_{cyskalyr::kDefaultSectorSize};
    std::unordered_map<cyskalyr::SectorCoord, EntityId, SectorCoordHash> sectors_;
};

} // namespace cyorbe
