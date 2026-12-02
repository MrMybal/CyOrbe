#include "diagnostics/Trace.h"
#include "cyorbe/persistence/Replication.h"

#include <algorithm>
#include <string>
#include <unordered_set>

namespace cyorbe {

// =============================================================================
// NetworkReplicator (BitStream + DeltaCodec)
// =============================================================================

Expected<std::vector<uint8_t>> NetworkReplicator::buildDeltaSnapshot(
    const World& world,
    ReplicationBaseline& baseline,
    uint64_t serverTick) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Replication.BuildDelta");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "NetworkReplicator has null PersistenceRegistry");
    }

    // Collect canonical ordered list of replicated data codecs
    std::vector<const ComponentCodec*> repCodecs;
    for (const ComponentCodec* codec : registry_->orderedCodecs()) {
        if (codec->replicated && !codec->isTag && codec->writeBitDelta && codec->equals) {
            repCodecs.push_back(codec);
        }
    }

    // Collect all live entities with ReplicatedTag in canonical NetworkId order
    struct LiveRepEntity {
        uint64_t netId;
        EntityId entity;
    };
    std::vector<LiveRepEntity> liveEntities;
    std::unordered_set<uint64_t> liveNetIds;

    const uint32_t slotCount = world.entitySlotCount();
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid() || !world.has<ReplicatedTag>(e)) {
            continue;
        }
        uint64_t nid = e.identityKey();
        if (const auto* netComp = world.get<NetworkId>(e); netComp != nullptr && netComp->id != 0ULL) {
            nid = netComp->id;
        }
        liveEntities.push_back(LiveRepEntity{nid, e});
        liveNetIds.insert(nid);
    }
    std::sort(liveEntities.begin(), liveEntities.end(),
              [](const LiveRepEntity& a, const LiveRepEntity& b) { return a.netId < b.netId; });

    // Determine destroyed entities (present in baseline, absent from live world)
    std::vector<uint64_t> destroyedNetIds;
    for (const auto& [nid, _] : baseline.entities) {
        if (liveNetIds.find(nid) == liveNetIds.end()) {
            destroyedNetIds.push_back(nid);
        }
    }
    std::sort(destroyedNetIds.begin(), destroyedNetIds.end());

    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;

    struct DirtyEntityUpdate {
        uint64_t netId;
        EntityId entity;
        bool isSpawn;
        std::vector<uint8_t> dirtyMask; // per repCodecs[i]: 0 = unchanged, 1 = updated, 2 = removed
    };
    std::vector<DirtyEntityUpdate> updates;

    for (const auto& le : liveEntities) {
        auto baseIt = baseline.entities.find(le.netId);
        const bool isSpawn = (baseIt == baseline.entities.end());

        DirtyEntityUpdate upd{};
        upd.netId = le.netId;
        upd.entity = le.entity;
        upd.isSpawn = isSpawn;
        upd.dirtyMask.assign(repCodecs.size(), 0u);

        bool anyChange = isSpawn;
        for (size_t c = 0u; c < repCodecs.size(); ++c) {
            const ComponentCodec* codec = repCodecs[c];
            const void* curPtr = codec->getConstPtr(world, le.entity);
            const void* basePtr = nullptr;
            if (!isSpawn) {
                if (auto cit = baseIt->second.components.find(codec->componentId);
                    cit != baseIt->second.components.end()) {
                    basePtr = cit->second.get();
                }
            }

            if (curPtr != nullptr && basePtr == nullptr) {
                upd.dirtyMask[c] = 1u; // Added or newly spawned
                anyChange = true;
            } else if (curPtr == nullptr && basePtr != nullptr) {
                upd.dirtyMask[c] = 2u; // Removed
                anyChange = true;
            } else if (curPtr != nullptr && basePtr != nullptr) {
                if (!codec->equals(basePtr, curPtr, dOpts)) {
                    upd.dirtyMask[c] = 1u; // Modified
                    anyChange = true;
                }
            }
        }

        if (anyChange) {
            updates.push_back(std::move(upd));
        }
    }

    // Encode bit-packed packet using CyKive::BitWriter
    cykive::BitWriter writer;
    if (auto st = writer.writeBits(kReplicationPacketMagic, 32u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeBits(kReplicationProtocolVersion, 16u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeBits(serverTick, 64u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeVarUIntAligned(static_cast<uint64_t>(destroyedNetIds.size())); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    for (uint64_t nid : destroyedNetIds) {
        if (auto st = writer.writeBits(nid, 64u); !st) {
            return Status::error(StatusCode::InternalError, st.toString());
        }
    }

    if (auto st = writer.writeVarUIntAligned(static_cast<uint64_t>(updates.size())); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }

    for (const auto& upd : updates) {
        if (auto st = writer.writeBits(upd.netId, 64u); !st) {
            return Status::error(StatusCode::InternalError, st.toString());
        }
        writer.writeBit(upd.isSpawn);

        // 2-bit state per replicated codec: 0=unchanged, 1=delta-update, 2=removed
        for (uint8_t state : upd.dirtyMask) {
            if (auto st = writer.writeBits(state, 2u); !st) {
                return Status::error(StatusCode::InternalError, st.toString());
            }
        }

        auto& baseSnap = baseline.entities[upd.netId];

        for (size_t c = 0u; c < repCodecs.size(); ++c) {
            const uint8_t state = upd.dirtyMask[c];
            if (state == 0u) {
                continue;
            }
            const ComponentCodec* codec = repCodecs[c];
            if (state == 2u) {
                baseSnap.components.erase(codec->componentId);
                continue;
            }

            const void* curPtr = codec->getConstPtr(world, upd.entity);
            std::shared_ptr<void> defaultBase;
            const void* basePtr = nullptr;
            if (auto cit = baseSnap.components.find(codec->componentId); cit != baseSnap.components.end()) {
                basePtr = cit->second.get();
            } else {
                defaultBase = codec->makeDefault();
                basePtr = defaultBase.get();
            }

            Status st = codec->writeBitDelta(basePtr, curPtr, writer, dOpts);
            if (!st) {
                return st;
            }
            // Advance baseline snapshot to emitted value
            baseSnap.components[codec->componentId] = codec->cloneValue(curPtr);
        }
    }

    // Remove destroyed entities from baseline
    for (uint64_t nid : destroyedNetIds) {
        baseline.entities.erase(nid);
    }
    baseline.lastTick = serverTick;

    return writer.takeBuffer();
}

Status NetworkReplicator::applyDeltaSnapshot(
    World& clientWorld,
    std::span<const uint8_t> packetBytes,
    ReplicationClientState& clientState) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Replication.ApplyDelta");
    CYORBE_TRACE_VALUE(trace::ReplicationBytes, packetBytes.size());
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "NetworkReplicator has null PersistenceRegistry");
    }

    std::vector<const ComponentCodec*> repCodecs;
    for (const ComponentCodec* codec : registry_->orderedCodecs()) {
        if (codec->replicated && !codec->isTag && codec->applyBitDelta) {
            repCodecs.push_back(codec);
        }
    }

    cykive::BitReader reader(packetBytes);
    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;

    uint64_t magic = 0ULL;
    uint64_t protocolVersion = 0ULL;
    if (!reader.readBits(32u, magic) || !reader.readBits(16u, protocolVersion) || magic != kReplicationPacketMagic) {
        return Status::error(StatusCode::Unsupported,
                             "Not a CyOrbe 0.2 replication packet: the header is missing (CyOrbe 0.1 packets have none "
                             "and are not read). Server and clients must run the same CyOrbe protocol version.");
    }
    if (protocolVersion != kReplicationProtocolVersion) {
        return Status::error(StatusCode::Unsupported,
                             "Unsupported CyOrbe replication protocol version " + std::to_string(protocolVersion) +
                                 ": this CyOrbe speaks version " + std::to_string(kReplicationProtocolVersion) +
                                 " only. Server and clients must run the same CyOrbe protocol version.");
    }

    uint64_t serverTick = 0ULL;
    if (auto st = reader.readBits(64u, serverTick); !st) {
        return Status::error(StatusCode::InvalidState, st.toString());
    }

    uint64_t destroyedCount = 0ULL;
    if (auto st = reader.readVarUIntAligned(destroyedCount); !st) {
        return Status::error(StatusCode::InvalidState, st.toString());
    }
    for (uint64_t i = 0ULL; i < destroyedCount; ++i) {
        uint64_t nid = 0ULL;
        if (auto st = reader.readBits(64u, nid); !st) {
            return Status::error(StatusCode::InvalidState, st.toString());
        }
        if (auto it = clientState.netToLocal.find(nid); it != clientState.netToLocal.end()) {
            if (clientWorld.isAlive(it->second)) {
                clientWorld.destroyEntity(it->second);
            }
            clientState.netToLocal.erase(it);
        }
    }

    uint64_t updateCount = 0ULL;
    if (auto st = reader.readVarUIntAligned(updateCount); !st) {
        return Status::error(StatusCode::InvalidState, st.toString());
    }

    std::vector<uint8_t> dirtyMask(repCodecs.size(), 0u);

    for (uint64_t i = 0ULL; i < updateCount; ++i) {
        uint64_t nid = 0ULL;
        if (auto st = reader.readBits(64u, nid); !st) {
            return Status::error(StatusCode::InvalidState, st.toString());
        }
        bool isSpawn = false;
        if (auto st = reader.readBit(isSpawn); !st) {
            return Status::error(StatusCode::InvalidState, st.toString());
        }

        for (size_t c = 0u; c < repCodecs.size(); ++c) {
            uint64_t stateVal = 0ULL;
            if (auto st = reader.readBits(2u, stateVal); !st) {
                return Status::error(StatusCode::InvalidState, st.toString());
            }
            dirtyMask[c] = static_cast<uint8_t>(stateVal);
        }

        EntityId localEnt = EntityId::null();
        if (auto it = clientState.netToLocal.find(nid); it != clientState.netToLocal.end() &&
                                                        clientWorld.isAlive(it->second)) {
            localEnt = it->second;
        } else {
            localEnt = clientWorld.createEntity();
            clientWorld.add<ReplicatedTag>(localEnt);
            clientWorld.add<NetworkId>(localEnt, nid);
            clientState.netToLocal[nid] = localEnt;
        }
        (void)isSpawn;

        for (size_t c = 0u; c < repCodecs.size(); ++c) {
            const uint8_t state = dirtyMask[c];
            if (state == 0u) {
                continue;
            }
            const ComponentCodec* codec = repCodecs[c];
            if (state == 2u) {
                clientWorld.removeRaw(localEnt, codec->componentId);
                continue;
            }

            void* targetPtr = codec->getOrAddMutPtr(clientWorld, localEnt);
            if (targetPtr == nullptr) {
                return Status::error(StatusCode::InternalError, "Failed to access target replicated component");
            }
            Status st = codec->applyBitDelta(targetPtr, reader, dOpts);
            if (!st) {
                return st;
            }
        }
    }

    clientState.lastReceivedTick = serverTick;
    return Status::success();
}

// =============================================================================
// RollbackBuffer (Deterministic Predictive Netcode Rollback)
// =============================================================================

RollbackBuffer::RollbackBuffer(const PersistenceRegistry& registry, size_t maxHistoryTicks) noexcept
    : registry_(&registry), maxHistoryTicks_(maxHistoryTicks > 0u ? maxHistoryTicks : 1u) {}

Status RollbackBuffer::captureTick(const World& world, uint64_t tick) {
    CYORBE_TRACE_SCOPE("CyOrbe.Rollback.Capture");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "RollbackBuffer has null PersistenceRegistry");
    }

    // Overwrite if tick already exists
    for (auto it = history_.begin(); it != history_.end(); ++it) {
        if (it->tick == tick) {
            history_.erase(it);
            break;
        }
    }

    TickSnapshot snap{};
    snap.tick = tick;

    const uint32_t slotCount = world.entitySlotCount();
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid() || !world.has<RollbackStateTag>(e)) {
            continue;
        }

        EntityRecord rec{};
        rec.entity = e;
        rec.parent = world.parentOf(e);

        for (const ComponentCodec* codec : registry_->orderedCodecs()) {
            if (!codec->rollback) {
                continue;
            }
            if (!world.hasRaw(e, codec->componentId)) {
                continue;
            }
            if (codec->isTag) {
                rec.tags.push_back(codec->componentId);
            } else if (codec->getConstPtr && codec->cloneValue) {
                const void* ptr = codec->getConstPtr(world, e);
                if (ptr != nullptr) {
                    rec.components.emplace_back(codec->componentId, codec->cloneValue(ptr));
                }
            }
        }

        snap.entities.push_back(std::move(rec));
    }

    history_.push_back(std::move(snap));
    while (history_.size() > maxHistoryTicks_) {
        history_.pop_front();
    }
    return Status::success();
}

Status RollbackBuffer::restoreTick(World& world, uint64_t tick) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Rollback.Restore");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "RollbackBuffer has null PersistenceRegistry");
    }

    const TickSnapshot* snap = nullptr;
    for (const auto& s : history_) {
        if (s.tick == tick) {
            snap = &s;
            break;
        }
    }
    if (snap == nullptr) {
        return Status::error(StatusCode::NotFound, "Requested rollback tick not found in buffer");
    }

    std::unordered_set<uint64_t> snapshotEntityKeys;
    snapshotEntityKeys.reserve(snap->entities.size());
    for (const auto& rec : snap->entities) {
        snapshotEntityKeys.insert(rec.entity.identityKey());
    }

    // Destroy RollbackStateTag entities spawned after `tick`
    std::vector<EntityId> toDestroy;
    const uint32_t slotCount = world.entitySlotCount();
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid() || !world.has<RollbackStateTag>(e)) {
            continue;
        }
        if (snapshotEntityKeys.find(e.identityKey()) == snapshotEntityKeys.end()) {
            toDestroy.push_back(e);
        }
    }
    for (EntityId e : toDestroy) {
        world.destroyEntity(e);
    }

    // Restore captured component states and hierarchy links for each entity
    for (const auto& rec : snap->entities) {
        if (!world.isAlive(rec.entity)) {
            continue;
        }

        // Remove rollback components/tags that were not present at `tick`
        for (const ComponentCodec* codec : registry_->orderedCodecs()) {
            if (!codec->rollback) {
                continue;
            }
            if (!world.hasRaw(rec.entity, codec->componentId)) {
                continue;
            }
            bool wasPresent = false;
            if (codec->isTag) {
                wasPresent = std::find(rec.tags.begin(), rec.tags.end(), codec->componentId) != rec.tags.end();
            } else {
                for (const auto& [cid, _] : rec.components) {
                    if (cid == codec->componentId) {
                        wasPresent = true;
                        break;
                    }
                }
            }
            if (!wasPresent) {
                world.removeRaw(rec.entity, codec->componentId);
            }
        }

        // Restore exact component values & tags
        for (ComponentId tid : rec.tags) {
            if (const ComponentCodec* codec = registry_->findById(tid)) {
                if (codec->setFromPtr) {
                    codec->setFromPtr(world, rec.entity, nullptr);
                } else {
                    world.addTagRaw(rec.entity, tid);
                }
            }
        }
        for (const auto& [cid, ptr] : rec.components) {
            if (const ComponentCodec* codec = registry_->findById(cid);
                codec != nullptr && codec->setFromPtr) {
                codec->setFromPtr(world, rec.entity, ptr.get());
            }
        }

        // Restore parent relation
        const EntityId curParent = world.parentOf(rec.entity);
        if (curParent != rec.parent) {
            if (curParent.isValid()) {
                world.removeRelation<ChildOf>(rec.entity, curParent);
            }
            if (rec.parent.isValid() && world.isAlive(rec.parent)) {
                world.addRelation<ChildOf>(rec.entity, rec.parent);
            }
        }
    }

    return Status::success();
}

bool RollbackBuffer::hasTick(uint64_t tick) const noexcept {
    for (const auto& s : history_) {
        if (s.tick == tick) {
            return true;
        }
    }
    return false;
}

} // namespace cyorbe
