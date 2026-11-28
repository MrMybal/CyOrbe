#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/Hash.h"
#include "cyorbe/query/Hierarchy.h"

#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace cyorbe {

class World;

/// 3D 64-bit integer coordinates identifying an LWC world sector.
struct SectorCoord {
    int64_t x{0};
    int64_t y{0};
    int64_t z{0};

    constexpr bool operator==(const SectorCoord&) const noexcept = default;
    constexpr auto operator<=>(const SectorCoord&) const noexcept = default;
};

struct SectorCoordHash {
    size_t operator()(const SectorCoord& c) const noexcept {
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
    SectorCoord coord{};
    SectorState state{SectorState::Active};
};

template <>
struct ComponentTraits<SectorInfo> {
    static constexpr std::string_view kCustomName = "cyorbe.SectorInfo";
};

/// In-memory Large World Coordinates (LWC) spatial Sector Manager.
/// Maps int64x3 sector coordinates to live sector entities and manages InSector relations.
class SectorManager {
public:
    explicit SectorManager(double sectorSize = 1024.0) noexcept;

    [[nodiscard]] double sectorSize() const noexcept { return sectorSize_; }

    [[nodiscard]] SectorCoord worldToSector(const Double3& worldPos) const noexcept;
    [[nodiscard]] Double3 sectorOrigin(SectorCoord coord) const noexcept;

    /// Returns existing sector entity for `coord`, or creates one with EntityFlag::IsSector + SectorInfo.
    [[nodiscard]] EntityId getOrCreateSector(World& world, SectorCoord coord);
    [[nodiscard]] EntityId findSector(SectorCoord coord) const noexcept;

    /// Assigns `entity` to sector `coord` via the fragmenting InSector relation.
    bool assignEntity(World& world, EntityId entity, SectorCoord coord);

    /// Updates InSector assignment for all entities having WorldTransform (or LocalTransform if no WorldTransform).
    /// Returns number of entities that crossed sector boundaries.
    uint32_t syncEntitySectors(World& world);

    /// Returns all entities currently belonging to `coord`.
    [[nodiscard]] std::vector<EntityId> entitiesInSector(const World& world, SectorCoord coord) const;

    /// Unloads a sector; optionally destroys all entities inside it. Returns number of affected entities.
    uint32_t unloadSector(World& world, SectorCoord coord, bool destroyEntities = true);

    /// Returns all active sector coordinates in canonical sorted order.
    [[nodiscard]] std::vector<SectorCoord> activeSectors() const;

    [[nodiscard]] size_t sectorCount() const noexcept { return sectors_.size(); }
    void clear() { sectors_.clear(); }

private:
    double sectorSize_{1024.0};
    std::unordered_map<SectorCoord, EntityId, SectorCoordHash> sectors_;
};

} // namespace cyorbe
