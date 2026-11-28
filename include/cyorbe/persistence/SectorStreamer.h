#pragma once

#include "cyorbe/persistence/WorldSerializer.h"
#include "cyorbe/world/SectorManager.h"

#include <cstdint>
#include <filesystem>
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

    [[nodiscard]] virtual Status writeSector(SectorCoord coord, std::span<const uint8_t> data) = 0;
    [[nodiscard]] virtual Expected<std::vector<uint8_t>> readSector(SectorCoord coord) = 0;
    [[nodiscard]] virtual bool exists(SectorCoord coord) const = 0;
};

/// Filesystem backend storing sectors as `<rootDir>/sector_<x>_<y>_<z>.cykive`.
class DiskSectorStorage final : public ISectorStorageBackend {
public:
    explicit DiskSectorStorage(std::filesystem::path rootDir);

    [[nodiscard]] std::filesystem::path sectorFilePath(SectorCoord coord) const;
    [[nodiscard]] Status writeSector(SectorCoord coord, std::span<const uint8_t> data) override;
    [[nodiscard]] Expected<std::vector<uint8_t>> readSector(SectorCoord coord) override;
    [[nodiscard]] bool exists(SectorCoord coord) const override;

private:
    std::filesystem::path rootDir_;
    mutable std::mutex mutex_;
};

/// Thread-safe in-memory backend (ideal for fast unit tests, benchmarks, and network caches).
class MemorySectorStorage final : public ISectorStorageBackend {
public:
    [[nodiscard]] Status writeSector(SectorCoord coord, std::span<const uint8_t> data) override;
    [[nodiscard]] Expected<std::vector<uint8_t>> readSector(SectorCoord coord) override;
    [[nodiscard]] bool exists(SectorCoord coord) const override;

    void clear();

private:
    mutable std::mutex mutex_;
    std::unordered_map<SectorCoord, std::vector<uint8_t>, SectorCoordHash> blobs_;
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

    /// Serializes all entities currently belonging to `coord` to the storage backend.
    [[nodiscard]] Status saveSector(
        const World& world,
        const SectorManager& sectors,
        SectorCoord coord,
        EntityRemapContext* globalRemap = nullptr);

    /// Starts asynchronous background loading of `coord` into an isolated StagingWorld.
    void requestLoadSector(SectorCoord coord);

    [[nodiscard]] bool isLoadPending(SectorCoord coord) const;
    [[nodiscard]] bool isSectorReady(SectorCoord coord) const;
    void waitAll();

    /// Merges all ready StagingWorlds into `targetWorld` in canonical SectorCoord order.
    /// Returns total entities merged into `targetWorld`.
    [[nodiscard]] Expected<uint32_t> mergeReadySectors(
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext* globalRemap = nullptr);

    /// Unloads a sector from `world`, optionally saving it to the backend first.
    [[nodiscard]] Expected<uint32_t> unloadSector(
        World& world,
        SectorManager& sectors,
        SectorCoord coord,
        bool saveBeforeUnload = false,
        EntityRemapContext* globalRemap = nullptr);

private:
    struct StagedSector {
        SectorCoord coord{};
        std::unique_ptr<World> stagingWorld;
        EntityRemapContext stagingRemap;
        Status status{Status::success()};
    };

    Expected<uint32_t> mergeSingleSector(
        StagedSector& staged,
        World& targetWorld,
        SectorManager& sectors,
        EntityRemapContext* globalRemap);

    const PersistenceRegistry* registry_{nullptr};
    ISectorStorageBackend* backend_{nullptr};

    mutable std::mutex mutex_;
    std::unordered_map<SectorCoord, std::future<StagedSector>, SectorCoordHash> inFlight_;
};

} // namespace cyorbe
