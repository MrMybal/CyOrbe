#pragma once

#include "cyorbe/persistence/WorldSerializer.h"
#include "cyorbe/world/SectorManager.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace cyorbe {

/// Storage backend abstraction for serialized LWC sector payloads (.cykive).
class ISectorStorageBackend {
public:
    virtual ~ISectorStorageBackend() = default;

    [[nodiscard]] virtual Status writeSector(cyskalyr::SectorCoord coord, std::span<const uint8_t> data) = 0;
    [[nodiscard]] virtual Expected<std::vector<uint8_t>> readSector(cyskalyr::SectorCoord coord) = 0;
    [[nodiscard]] virtual bool exists(cyskalyr::SectorCoord coord) const = 0;
};

/// Filesystem backend storing sectors as `<rootDir>/sector_<x>_<y>_<z>.cykive`.
class DiskSectorStorage final : public ISectorStorageBackend {
public:
    explicit DiskSectorStorage(std::filesystem::path rootDir);

    [[nodiscard]] std::filesystem::path sectorFilePath(cyskalyr::SectorCoord coord) const;
    [[nodiscard]] Status writeSector(cyskalyr::SectorCoord coord, std::span<const uint8_t> data) override;
    [[nodiscard]] Expected<std::vector<uint8_t>> readSector(cyskalyr::SectorCoord coord) override;
    [[nodiscard]] bool exists(cyskalyr::SectorCoord coord) const override;

private:
    std::filesystem::path rootDir_;
    mutable std::mutex mutex_;
};

/// Thread-safe in-memory backend (ideal for fast unit tests, benchmarks, and network caches).
class MemorySectorStorage final : public ISectorStorageBackend {
public:
    [[nodiscard]] Status writeSector(cyskalyr::SectorCoord coord, std::span<const uint8_t> data) override;
    [[nodiscard]] Expected<std::vector<uint8_t>> readSector(cyskalyr::SectorCoord coord) override;
    [[nodiscard]] bool exists(cyskalyr::SectorCoord coord) const override;

    void clear();

private:
    mutable std::mutex mutex_;
    std::unordered_map<cyskalyr::SectorCoord, std::vector<uint8_t>, SectorCoordHash> blobs_;
};

/// Asynchronous LWC Sector Streamer:
/// - Background tasks deserialize .cykive sector payloads into isolated StagingWorlds.
/// - Main thread calls mergeReadySectors() for fast sub-millisecond insertion into the live World.
class SectorStreamer {
public:
    SectorStreamer(const PersistenceRegistry& registry, ISectorStorageBackend& backend) noexcept;
    ~SectorStreamer();

    SectorStreamer(const SectorStreamer&) = delete;
    SectorStreamer& operator=(const SectorStreamer&) = delete;

    /// Serializes the hierarchies of `coord` (SectorManager::hierarchiesOfSector: its roots and all
    /// their descendants) to the storage backend: what unloadSector() takes out of the world.
    /// A relation that leaves the sector (InstanceOf always does) is saved with the id of its target:
    /// its PersistentId, or the one `globalRemap` gives it. InvalidState, and nothing is written, when
    /// the target has neither: no later load could find it.
    [[nodiscard]] Status saveSector(
        const World& world,
        const SectorManager& sectors,
        cyskalyr::SectorCoord coord,
        EntityRemapContext* globalRemap = nullptr);

    /// Where a sector load runs. The runner receives the load as a task and must run it exactly
    /// once, on any thread (a host hands in the background threads of its own pool): with a runner,
    /// CyOrbe creates no thread. Without one, each load runs on a thread of CyOrbe's own
    /// (std::async). waitAll() and the destructor wait for every load requested, so a runner must
    /// not drop a task.
    using BackgroundRunner = std::function<void(std::function<void()>)>;
    void setBackgroundRunner(BackgroundRunner runner);

    /// Starts loading `coord` into an isolated StagingWorld, on the background runner (or on a
    /// thread of CyOrbe's own when there is none). A load already in flight is not started again.
    void requestLoadSector(cyskalyr::SectorCoord coord);

    [[nodiscard]] bool isLoadPending(cyskalyr::SectorCoord coord) const;
    [[nodiscard]] bool isSectorReady(cyskalyr::SectorCoord coord) const;
    /// True when at least one load is over and waits for mergeReadySectors().
    [[nodiscard]] bool hasReadySector() const;
    void waitAll();

    /// Merges all ready StagingWorlds into `targetWorld` in canonical cyskalyr::SectorCoord order.
    /// Returns total entities merged into `targetWorld`.
    /// Every ready sector is merged even when one of them cannot be (its file is missing or
    /// damaged): the others used to be dropped, their load request gone. The error of the first
    /// sector that failed is returned once the others are in the world.
    /// A sector whose entities are in it already is not merged over them: AlreadyExists, unload it
    /// first. They are known from this streamer (it merged or saved them), or by their persistent id;
    /// other entities of the sector do not count.
    /// The EntityRef fields of the merged components are resolved once the whole batch is in the
    /// world, from their persistent id: to the entities of the same file first, then with
    /// `globalRemap` to any entity it knows (bind the live entities in it first for references that
    /// leave the batch); without, to the entities of the batch that have a PersistentId, and a reference that leaves it is left null with its persistent id -- it used
    /// to keep the index the entity had in the staging world, which names another entity, or
    /// none, in the target world.
    /// A relation that leaves its sector is made with the live entity that `globalRemap` or a
    /// PersistentId names; while there is none, it waits in pendingRelations().
    /// The observers of the merged components are called last (OnAdd, then OnSet), in the order of the
    /// sectors, when the whole batch is in the world and linked; the total counts the entities merged,
    /// even those that a callback destroyed.
    /// The merged entities are bound in `globalRemap` under the id of their file, except where that id
    /// already names another live entity.
    [[nodiscard]] Expected<uint32_t> mergeReadySectors(
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext* globalRemap = nullptr);

    /// Unloads a sector from `world`, optionally saving it to the backend first. The relations that
    /// entities of other sectors have to one that leaves wait for its return in pendingRelations(),
    /// when it has a PersistentId or `globalRemap` names it.
    [[nodiscard]] Expected<uint32_t> unloadSector(
        World& world,
        SectorManager& sectors,
        cyskalyr::SectorCoord coord,
        bool saveBeforeUnload = false,
        EntityRemapContext* globalRemap = nullptr);

    /// The relations that wait for their target: of merged entities, to an entity that is not in the
    /// world yet; of entities that stayed, to one that left with its sector. Each is made when its
    /// target arrives, and saved with its source until then.
    [[nodiscard]] std::span<const UnresolvedRelation> pendingRelations() const noexcept { return pendingRelations_; }

    /// The component types the merged sectors held and the registry does not know, once each: the
    /// sector saved again would not have them.
    [[nodiscard]] const std::vector<std::string>& unknownTypes() const noexcept { return unknownTypes_; }

private:
    struct StagedSector {
        cyskalyr::SectorCoord coord{};
        std::unique_ptr<World> stagingWorld;
        EntityRemapContext stagingRemap;
        std::vector<UnresolvedRelation> unresolvedRelations; ///< of the staging entities
        std::vector<std::string> unknownTypes;
        Status status{Status::success()};
    };

    /// The entities of one file, in the target world.
    struct MergedSector {
        EntityRemapContext ids; ///< the ids of the file: two files may give the same id to two entities
        std::vector<EntityId> entities;
    };

    /// The entities the file of a sector stands for, as this streamer merged or saved them last.
    struct PresentSector {
        uint64_t contentId{0}; ///< World::contentId() of the world they are in
        std::vector<EntityId> entities;
    };

    [[nodiscard]] bool isPresent(const StagedSector& staged, const World& world, const SectorManager& sectors,
                                 const EntityRemapContext* globalRemap) const;

    Expected<uint32_t> mergeSingleSector(
        StagedSector& staged,
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext& batchRemap,
        bool callersTable,
        MergedSector& merged);

    void resolvePendingRelations(World& world, const EntityRemapContext* globalRemap);

    const PersistenceRegistry* registry_{nullptr};
    ISectorStorageBackend* backend_{nullptr};

    mutable std::mutex mutex_;
    std::unordered_map<cyskalyr::SectorCoord, std::future<StagedSector>, SectorCoordHash> inFlight_;
    BackgroundRunner runner_;
    std::vector<UnresolvedRelation> pendingRelations_;
    std::vector<std::string> unknownTypes_;
    std::unordered_map<cyskalyr::SectorCoord, PresentSector, SectorCoordHash> present_;
    uint64_t pendingContentId_{0}; ///< World::contentId() of the world their sources are in
    std::vector<std::future<void>> loaders_; ///< CyOrbe's own loading threads (no runner), joined
};

} // namespace cyorbe
