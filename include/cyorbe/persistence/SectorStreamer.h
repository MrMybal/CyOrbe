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
    /// The EntityRef fields of the merged components are resolved once the whole batch is in the
    /// world, from their persistent id: with `globalRemap`, to any entity it knows (bind the live
    /// entities in it first for references that leave the batch); without, to the entities of the
    /// batch only, and a reference that leaves it is left null with its persistent id -- it used
    /// to keep the index the entity had in the staging world, which names another entity, or
    /// none, in the target world.
    [[nodiscard]] Expected<uint32_t> mergeReadySectors(
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext* globalRemap = nullptr);

    /// Unloads a sector from `world`, optionally saving it to the backend first.
    [[nodiscard]] Expected<uint32_t> unloadSector(
        World& world,
        SectorManager& sectors,
        cyskalyr::SectorCoord coord,
        bool saveBeforeUnload = false,
        EntityRemapContext* globalRemap = nullptr);

private:
    struct StagedSector {
        cyskalyr::SectorCoord coord{};
        std::unique_ptr<World> stagingWorld;
        EntityRemapContext stagingRemap;
        Status status{Status::success()};
    };

    Expected<uint32_t> mergeSingleSector(
        StagedSector& staged,
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext& remap,
        std::vector<EntityId>& mergedEntities);

    const PersistenceRegistry* registry_{nullptr};
    ISectorStorageBackend* backend_{nullptr};

    mutable std::mutex mutex_;
    std::unordered_map<cyskalyr::SectorCoord, std::future<StagedSector>, SectorCoordHash> inFlight_;
    BackgroundRunner runner_;
    std::vector<std::future<void>> loaders_; ///< CyOrbe's own loading threads (no runner), joined
};

} // namespace cyorbe
