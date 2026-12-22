#include "diagnostics/Trace.h"
#include "cyorbe/persistence/SectorStreamer.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cyorbe {

// =============================================================================
// DiskSectorStorage
// =============================================================================

DiskSectorStorage::DiskSectorStorage(std::filesystem::path rootDir) : rootDir_(std::move(rootDir)) {}

std::filesystem::path DiskSectorStorage::sectorFilePath(cyskalyr::SectorCoord coord) const {
    const std::string name = "sector_" + std::to_string(coord.x) + "_" + std::to_string(coord.y) +
                             "_" + std::to_string(coord.z) + ".cykive";
    return rootDir_ / name;
}

Status DiskSectorStorage::writeSector(cyskalyr::SectorCoord coord, std::span<const uint8_t> data) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    std::filesystem::create_directories(rootDir_, ec);
    if (ec) {
        return Status::error(StatusCode::InternalError, "Failed to create sector directory: " + ec.message());
    }
    // Written beside the file, then put in its place. The file itself used to be opened with trunc:
    // a write that failed or a process that stopped left a partial sector where the last good one
    // had been. The stream is closed before it is asked how it went, since the last bytes only
    // leave for the disk then.
    const auto path = sectorFilePath(coord);
    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream ofs(temporary, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return Status::error(StatusCode::InternalError, "Failed to open sector file for writing");
        }
        if (!data.empty()) {
            ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        }
        ofs.close();
        if (ofs.fail()) {
            std::filesystem::remove(temporary, ec);
            return Status::error(StatusCode::InternalError, "I/O error writing sector file");
        }
    }
    std::filesystem::rename(temporary, path, ec); // replaces the file in one step
    if (ec) {
        const std::string reason = ec.message();
        std::filesystem::remove(temporary, ec);
        return Status::error(StatusCode::InternalError, "Failed to put the sector file in place: " + reason);
    }
    return Status::success();
}

Expected<std::vector<uint8_t>> DiskSectorStorage::readSector(cyskalyr::SectorCoord coord) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto path = sectorFilePath(coord);
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        return Status::error(StatusCode::NotFound, "Sector file not found");
    }
    const auto fileSize = ifs.tellg();
    if (fileSize < 0) {
        return Status::error(StatusCode::InternalError, "Failed to determine sector file size");
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    ifs.seekg(0, std::ios::beg);
    if (!bytes.empty()) {
        ifs.read(reinterpret_cast<char*>(bytes.data()), fileSize);
        if (!ifs.good()) {
            return Status::error(StatusCode::InternalError, "I/O error reading sector file");
        }
    }
    return bytes;
}

bool DiskSectorStorage::exists(cyskalyr::SectorCoord coord) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    return std::filesystem::exists(sectorFilePath(coord), ec);
}

// =============================================================================
// MemorySectorStorage
// =============================================================================

Status MemorySectorStorage::writeSector(cyskalyr::SectorCoord coord, std::span<const uint8_t> data) {
    std::lock_guard<std::mutex> lock(mutex_);
    blobs_[coord].assign(data.begin(), data.end());
    return Status::success();
}

Expected<std::vector<uint8_t>> MemorySectorStorage::readSector(cyskalyr::SectorCoord coord) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = blobs_.find(coord);
    if (it == blobs_.end()) {
        return Status::error(StatusCode::NotFound, "Sector not found in MemorySectorStorage");
    }
    return it->second;
}

bool MemorySectorStorage::exists(cyskalyr::SectorCoord coord) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return blobs_.find(coord) != blobs_.end();
}

void MemorySectorStorage::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    blobs_.clear();
}

// =============================================================================
// SectorStreamer
// =============================================================================

SectorStreamer::SectorStreamer(const PersistenceRegistry& registry,
                               ISectorStorageBackend& backend) noexcept
    : registry_(&registry), backend_(&backend) {}

SectorStreamer::~SectorStreamer() {
    waitAll();
}

Status SectorStreamer::saveSector(
    const World& world,
    const SectorManager& sectors,
    cyskalyr::SectorCoord coord,
    EntityRemapContext* globalRemap) {
    CYORBE_TRACE_SCOPE("CyOrbe.Streaming.Save");
    // The hierarchies of the sector (what unloadSector() destroys), handed to the serializer as a
    // list: the filter it used to be given made it look at every slot of the world.
    const std::vector<EntityId> members = sectors.hierarchiesOfSector(world, coord);

    WorldSaveOptions opts{};
    opts.deterministic = true;
    opts.embedSchema = false; // Fast compact sector chunks
    if (members.empty()) {
        opts.entityFilter = [](EntityId) { return false; }; // an empty list means the whole world
    } else {
        opts.entities = members;
    }
    if (pendingContentId_ == world.contentId()) {
        opts.unresolvedRelations = pendingRelations_;
    }
    std::vector<UnsavedRelation> unsaved;
    opts.unsavedRelations = &unsaved;

    WorldSerializer serializer(*registry_);
    auto bytesRes = serializer.saveBinary(world, opts, globalRemap);
    if (!bytesRes) {
        return bytesRes.status();
    }
    for (const UnsavedRelation& link : unsaved) {
        if (link.relation != kRelationInSector) { // made again by the merge
            const std::string& name = world.relations().policy(link.relation).name;
            return Status::error(StatusCode::InvalidState,
                                 "Sector not saved: relation " +
                                     (name.empty() ? std::to_string(link.relation) : name) + " of entity " +
                                     std::to_string(link.source.index()) + " leaves the sector, and its target (entity " +
                                     std::to_string(link.target.index()) +
                                     ") has no PersistentId: give it one, or pass an EntityRemapContext");
        }
    }
    const Status written = backend_->writeSector(coord, bytesRes.value());
    if (written.ok()) {
        present_[coord] = PresentSector{world.contentId(), members};
    }
    return written;
}

void SectorStreamer::requestLoadSector(cyskalyr::SectorCoord coord) {
    CYORBE_TRACE_SCOPE("CyOrbe.Streaming.Request");
    const PersistenceRegistry* reg = registry_;
    ISectorStorageBackend* backend = backend_;

    // The load is a task. With a background runner (setBackgroundRunner) it is handed to whoever
    // owns the threads, and CyOrbe creates none; without one, CyOrbe runs it on a thread of its own.
    auto load = std::make_shared<std::packaged_task<StagedSector()>>([reg, backend, coord]() -> StagedSector {
        CYORBE_TRACE_SCOPE("CyOrbe.Streaming.LoadAsync");
        StagedSector staged{};
        staged.coord = coord;
        staged.stagingWorld = std::make_unique<World>();

        auto bytesRes = backend->readSector(coord);
        if (!bytesRes) {
            CYORBE_TRACE_LOG(Error, "CyOrbe.Streaming", "Sector storage read failed");
            staged.status = bytesRes.status();
            return staged;
        }

        WorldSerializer serializer(*reg);
        WorldLoadOptions loadOpts{};
        loadOpts.clearWorldBeforeLoad = true;
        loadOpts.unresolvedRelations = &staged.unresolvedRelations;
        loadOpts.unknownTypes = &staged.unknownTypes;
        staged.status = serializer.loadBinary(
            bytesRes.value(), *staged.stagingWorld, loadOpts, &staged.stagingRemap);
        return staged;
    });

    BackgroundRunner runner;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (inFlight_.find(coord) != inFlight_.end()) {
            return;
        }
        inFlight_.emplace(coord, load->get_future());
        runner = runner_;
    }
    if (runner) {
        runner([load]() { (*load)(); });
    } else {
        // The result goes through the packaged task's future (inFlight_). The future of std::async
        // is kept only to join the thread: dropped at once, it would wait for the load here.
        std::lock_guard<std::mutex> lock(mutex_);
        std::erase_if(loaders_, [](const std::future<void>& f) {
            return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        });
        loaders_.push_back(std::async(std::launch::async, [load]() {
            CYORBE_TRACE_THREAD("CyOrbe sector loader");
            (*load)();
        }));
    }
}

void SectorStreamer::setBackgroundRunner(BackgroundRunner runner) {
    std::lock_guard<std::mutex> lock(mutex_);
    runner_ = std::move(runner);
}

bool SectorStreamer::isLoadPending(cyskalyr::SectorCoord coord) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return inFlight_.find(coord) != inFlight_.end();
}

bool SectorStreamer::isSectorReady(cyskalyr::SectorCoord coord) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = inFlight_.find(coord);
    if (it == inFlight_.end()) {
        return false;
    }
    return it->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void SectorStreamer::waitAll() {
    CYORBE_TRACE_SCOPE("CyOrbe.Streaming.Wait");
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [coord, fut] : inFlight_) {
        if (fut.valid()) {
            fut.wait();
        }
    }
    loaders_.clear(); // joins CyOrbe's own loading threads, whose loads are done
}

bool SectorStreamer::hasReadySector() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [coord, fut] : inFlight_) {
        if (fut.valid() && fut.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            return true;
        }
    }
    return false;
}

bool SectorStreamer::isPresent(
    const StagedSector& staged,
    const World& world,
    const SectorManager& sectors,
    const EntityRemapContext* globalRemap) const {
    const std::vector<EntityId> members = sectors.hierarchiesOfSector(world, staged.coord);
    if (members.empty()) {
        return false;
    }
    if (const auto it = present_.find(staged.coord); it != present_.end() && it->second.contentId == world.contentId()) {
        const std::unordered_set<EntityId> known(it->second.entities.begin(), it->second.entities.end());
        if (std::any_of(members.begin(), members.end(), [&known](EntityId e) { return known.contains(e); })) {
            return true;
        }
    }
    return std::any_of(members.begin(), members.end(), [&](EntityId e) {
        const auto* id = world.get<PersistentId>(e);
        const uint64_t name = id != nullptr && id->uuid != 0ULL ? id->uuid
                              : globalRemap != nullptr          ? globalRemap->findPersistentId(e)
                                                                : 0ULL;
        const EntityId same = name != 0ULL ? staged.stagingRemap.findEntity(name) : EntityId::null();
        if (!same.isValid()) {
            return false;
        }
        // Without a caller's table, a number given to an entity that has no PersistentId means nothing
        // outside of its file.
        const auto* explicitId = staged.stagingWorld->get<PersistentId>(same);
        return globalRemap != nullptr || (explicitId != nullptr && explicitId->uuid == name);
    });
}

Expected<uint32_t> SectorStreamer::mergeSingleSector(
    StagedSector& staged,
    World& targetWorld,
    SectorManager& sectors,
    EntityRemapContext& batchRemap,
    bool callersTable,
    MergedSector& merged) {
    if (!staged.status.ok()) {
        return staged.status;
    }
    if (!staged.stagingWorld) {
        return uint32_t{0};
    }

    if (isPresent(staged, targetWorld, sectors, callersTable ? &batchRemap : nullptr)) {
        return Status::error(StatusCode::AlreadyExists,
                             "Sector (" + std::to_string(staged.coord.x) + ", " + std::to_string(staged.coord.y) + ", " +
                                 std::to_string(staged.coord.z) +
                                 ") not merged: its entities are in the world already. Unload it first");
    }

    World& src = *staged.stagingWorld;
    const EntityId liveSectorEntity = sectors.getOrCreateSector(targetWorld, staged.coord);
    const ComponentId sectorPairId = makePairComponentId(kRelationInSector, liveSectorEntity);

    targetWorld.reserveEntities(targetWorld.entityCount() + src.entityCount());

    // Map staging EntityId::index() -> live EntityId in targetWorld
    std::unordered_map<uint32_t, EntityId> stagingToLive;
    const uint32_t srcSlots = src.entitySlotCount();
    stagingToLive.reserve(src.entityCount());

    std::vector<std::pair<EntityId, EntityId>> mergedPairs;
    mergedPairs.reserve(src.entityCount());

    // Pass 1: single-shot archetype clone (zero intermediate archetype transitions!)
    for (uint32_t idx = 0u; idx < srcSlots; ++idx) {
        const EntityId srcEnt = src.currentEntity(idx);
        if (!srcEnt.isValid()) {
            continue;
        }
        const EntityId dstEnt = targetWorld.cloneEntityFrom(src, srcEnt, sectorPairId);
        stagingToLive[srcEnt.index()] = dstEnt;
        mergedPairs.emplace_back(srcEnt, dstEnt);

        // Register InSector edge in RelationStore (pair tag is already in dstEnt's Archetype!)
        EntityId dummyReplaced = EntityId::null();
        targetWorld.relations().add(dstEnt, kRelationInSector, liveSectorEntity, dummyReplaced);

        // The persistent id names the entity of the target world from now on: what the references
        // of the batch are resolved with (mergeReadySectors).
        const uint64_t pid = staged.stagingRemap.findPersistentId(srcEnt);
        if (pid != 0ULL) {
            merged.ids.bind(dstEnt, pid);
            // For the other files. Without a table the numbers given to the entities that have no
            // PersistentId start from 1 in each of them, and mean nothing outside.
            const auto* explicitId = targetWorld.get<PersistentId>(dstEnt);
            const EntityId holder = batchRemap.findEntity(pid);
            if ((callersTable || (explicitId != nullptr && explicitId->uuid == pid)) && !targetWorld.isAlive(holder)) {
                batchRemap.bind(dstEnt, pid);
            }
        }
        merged.entities.push_back(dstEnt);
    }

    for (std::string& name : staged.unknownTypes) {
        if (std::find(unknownTypes_.begin(), unknownTypes_.end(), name) == unknownTypes_.end()) {
            unknownTypes_.push_back(std::move(name));
        }
    }

    // Pass 2: transfer intra-sector relations (ChildOf, InstanceOf, custom)
    for (const auto& [srcEnt, dstEnt] : mergedPairs) {
        const auto outgoing = src.relations().allOutgoing(srcEnt);
        for (const Pair& p : outgoing) {
            if (p.relation == kRelationInSector) {
                continue;
            }
            if (auto it = stagingToLive.find(p.target.index()); it != stagingToLive.end()) {
                targetWorld.addRelation(dstEnt, p.relation, it->second);
            }
        }
    }

    // What is customized on the prefab instances (noted by the loader; pass 3 keeps it).
    for (const auto& [srcEnt, dstEnt] : mergedPairs) {
        if (const auto overrides = src.prefabs().overriddenComponents(srcEnt); !overrides.empty()) {
            targetWorld.prefabs().setOverriddenComponents(dstEnt, overrides);
        }
    }

    // The relations that leave the sector: their target is known once the whole batch is merged
    // (resolvePendingRelations).
    for (const UnresolvedRelation& link : staged.unresolvedRelations) {
        if (auto it = stagingToLive.find(link.source.index()); it != stagingToLive.end() && link.relation != kRelationInSector) {
            pendingRelations_.push_back(UnresolvedRelation{it->second, link.relation, link.targetPersistentId});
        }
    }

    present_[staged.coord] = PresentSector{targetWorld.contentId(), merged.entities};
    return static_cast<uint32_t>(mergedPairs.size());
}

// Makes the pending relations whose target is now in `world`, and forgets those that no longer mean
// anything: their source is gone, or it was given another target of an exclusive relation since.
void SectorStreamer::resolvePendingRelations(World& world, const EntityRemapContext* globalRemap) {
    std::erase_if(pendingRelations_, [&world](const UnresolvedRelation& link) {
        return !world.isAlive(link.source) ||
               (world.relations().policy(link.relation).exclusive &&
                !world.relations().targets(link.source, link.relation).empty());
    });
    if (pendingRelations_.empty()) {
        return;
    }

    std::unordered_map<uint64_t, EntityId> targets;
    size_t missing = 0u;
    for (const UnresolvedRelation& link : pendingRelations_) {
        const auto [it, isNew] = targets.try_emplace(link.targetPersistentId, EntityId::null());
        if (isNew) {
            if (globalRemap != nullptr) {
                const EntityId known = globalRemap->findEntity(link.targetPersistentId);
                it->second = world.isAlive(known) ? known : EntityId::null();
            }
            missing += it->second.isValid() ? 0u : 1u;
        }
    }
    // The others by the PersistentId of the live entities: one pass over that column.
    const ComponentId idColumn = componentIdOf<PersistentId>();
    for (const auto& archetype : world.archetypes()) {
        const uint32_t column = missing != 0u ? archetype->findDataColumn(idColumn) : UINT32_MAX;
        if (column == UINT32_MAX) {
            continue;
        }
        for (uint32_t c = 0u; c < archetype->chunkCount() && missing != 0u; ++c) {
            const Chunk& chunk = archetype->chunks()[c];
            const auto* ids = static_cast<const PersistentId*>(std::as_const(*archetype).columnPtr(c, column));
            for (uint32_t row = 0u; row < chunk.count; ++row) {
                if (auto it = targets.find(ids[row].uuid); it != targets.end() && !it->second.isValid()) {
                    it->second = world.currentEntity(chunk.entities()[row].index());
                    --missing;
                }
            }
        }
    }
    std::erase_if(pendingRelations_, [&](const UnresolvedRelation& link) {
        const EntityId target = targets.at(link.targetPersistentId);
        if (!target.isValid()) {
            return false;
        }
        (void)world.addRelation(link.source, link.relation, target);
        return true;
    });
}

Expected<uint32_t> SectorStreamer::mergeReadySectors(
    World& targetWorld,
    SectorManager& sectors,
    EntityRemapContext* globalRemap) {
    CYORBE_TRACE_SCOPE("CyOrbe.Streaming.Merge");
    std::vector<cyskalyr::SectorCoord> readyCoords;
    std::vector<StagedSector> readySectors;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [coord, fut] : inFlight_) {
            if (fut.valid() && fut.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                readyCoords.push_back(coord);
            }
        }
        // Canonical sort by cyskalyr::SectorCoord for strict determinism!
        std::sort(readyCoords.begin(), readyCoords.end());

        readySectors.reserve(readyCoords.size());
        for (const cyskalyr::SectorCoord& coord : readyCoords) {
            auto it = inFlight_.find(coord);
            readySectors.push_back(it->second.get());
            inFlight_.erase(it);
        }
    }

    // Without a caller's table, one for the batch: the references between its entities are still
    // repaired (see the header).
    EntityRemapContext ownRemap;
    EntityRemapContext& batchRemap = globalRemap != nullptr ? *globalRemap : ownRemap;
    std::vector<MergedSector> mergedSectors(readySectors.size());
    if (pendingContentId_ != targetWorld.contentId()) {
        pendingRelations_.clear(); // their sources went with the former content
        pendingContentId_ = targetWorld.contentId();
    }

    uint32_t totalMerged = 0u;
    Status firstError = Status::success();
    for (size_t i = 0u; i < readySectors.size(); ++i) {
        auto res = mergeSingleSector(readySectors[i], targetWorld, sectors, batchRemap, globalRemap != nullptr,
                                     mergedSectors[i]);
        if (!res) {
            // The sectors after this one were taken out of the queue with it: they are merged all
            // the same, and the error is returned at the end.
            CYORBE_TRACE_LOG(Error, "CyOrbe.Streaming", "Staged sector merge failed");
            if (firstError.ok()) {
                firstError = res.status();
            }
            continue;
        }
        totalMerged += res.value();
    }

    if (totalMerged != 0u) {
        resolvePendingRelations(targetWorld, globalRemap);
    }

    // Pass 3: the EntityRef fields, once every sector of the batch is in the world: a reference to
    // an entity of a sector merged after its own resolves too. The ids of the file come first.
    for (MergedSector& merged : mergedSectors) {
        merged.ids.setFallback(&batchRemap);
        for (const EntityId dstEnt : merged.entities) {
            const EntityLocation dstLoc = targetWorld.entityLocation(dstEnt);
            if (!dstLoc.isValid()) {
                continue;
            }
            const std::vector<ComponentId> overrides = targetWorld.prefabs().overriddenComponents(dstEnt);
            for (ComponentId cid : dstLoc.archetype->signature().ids) {
                if (isPairComponentId(cid)) {
                    continue;
                }
                if (const ComponentCodec* codec = registry_->findById(cid);
                    codec != nullptr && codec->remapAfterLoad) {
                    codec->remapAfterLoad(targetWorld, dstEnt, merged.ids);
                }
            }
            // Repairing a reference is not customizing it.
            targetWorld.prefabs().setOverriddenComponents(dstEnt, overrides);
        }
    }
    CYORBE_TRACE_VALUE(trace::MergedEntities, totalMerged);
    // Last: the callbacks find every sector of the batch in the world, its links and references made.
    std::vector<EntityId> arrived;
    arrived.reserve(totalMerged);
    for (const MergedSector& merged : mergedSectors) {
        arrived.insert(arrived.end(), merged.entities.begin(), merged.entities.end());
    }
    targetWorld.notifyArrived(arrived);
    if (!firstError.ok()) {
        return firstError;
    }
    return totalMerged;
}

Expected<uint32_t> SectorStreamer::unloadSector(
    World& world,
    SectorManager& sectors,
    cyskalyr::SectorCoord coord,
    bool saveBeforeUnload,
    EntityRemapContext* globalRemap) {
    CYORBE_TRACE_SCOPE("CyOrbe.Streaming.Unload");
    if (saveBeforeUnload) {
        Status st = saveSector(world, sectors, coord, globalRemap);
        if (!st) {
            return st;
        }
    }
    // Relations of entities that stay, to entities that leave: the world removes them with their
    // target, and they are made again when it comes back.
    std::vector<UnresolvedRelation> waiting;
    const std::vector<EntityId> leaving = sectors.hierarchiesOfSector(world, coord);
    for (const EntityId target : leaving) {
        uint64_t name = globalRemap != nullptr ? globalRemap->findPersistentId(target) : 0ULL;
        if (const auto* id = world.get<PersistentId>(target); name == 0ULL && id != nullptr) {
            name = id->uuid;
        }
        if (name == 0ULL) {
            continue;
        }
        for (const auto& edge : world.relations().allIncoming(target)) {
            if (world.relations().policy(edge.relation).onDeleteTarget == OnDeleteTarget::Remove) {
                waiting.push_back(UnresolvedRelation{edge.source, edge.relation, name});
            }
        }
    }
    const uint32_t count = sectors.unloadSector(world, coord, true);
    present_.erase(coord);
    if (pendingContentId_ != world.contentId()) {
        pendingRelations_.clear();
        pendingContentId_ = world.contentId();
    }
    pendingRelations_.insert(pendingRelations_.end(), waiting.begin(), waiting.end());
    std::erase_if(pendingRelations_, [&world](const UnresolvedRelation& link) { return !world.isAlive(link.source); });
    return count;
}

} // namespace cyorbe
