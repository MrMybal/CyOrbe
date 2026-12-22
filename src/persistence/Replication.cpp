#include "diagnostics/Trace.h"
#include "cyorbe/persistence/Replication.h"
#include "schedule/ObserverHold.h"

#include <algorithm>
#include <cstring>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cyorbe {

// =============================================================================
// NetworkReplicator (BitStream + DeltaCodec)
// =============================================================================

namespace {

// One bit per codec: whether the entity has the tag.
[[nodiscard]] Status readTags(cykive::BitReader& reader, World& world, EntityId entity,
                              std::span<const ComponentCodec* const> codecs) {
    for (const ComponentCodec* codec : codecs) {
        bool wanted = false;
        if (auto st = reader.readBit(wanted); !st) {
            return Status::error(StatusCode::InvalidState, st.toString());
        }
        if (wanted == world.hasRaw(entity, codec->componentId)) {
            continue;
        }
        if (!wanted) {
            world.removeRaw(entity, codec->componentId);
        } else if (codec->setFromPtr) {
            codec->setFromPtr(world, entity, nullptr);
        } else {
            world.addTagRaw(entity, codec->componentId);
        }
    }
    return Status::success();
}

} // namespace

Expected<std::vector<uint8_t>> NetworkReplicator::buildDeltaSnapshot(
    const World& world,
    ReplicationBaseline& baseline,
    uint64_t serverTick) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Replication.BuildDelta");
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "NetworkReplicator has null PersistenceRegistry");
    }
    if (scope_ == ReplicationScope::WholeWorld) {
        return buildWholeWorld(world, baseline, serverTick);
    }

    // Collect canonical ordered list of replicated data codecs, and of replicated tags
    std::vector<const ComponentCodec*> repCodecs;
    std::vector<const ComponentCodec*> repTags;
    for (const ComponentCodec* codec : registry_->orderedCodecs()) {
        if (codec->replicated && !codec->isTag && codec->writeBitDelta && codec->equals) {
            repCodecs.push_back(codec);
        } else if (codec->replicated && codec->isTag) {
            repTags.push_back(codec);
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
    dOpts.canonicalizeNaN = false; // the value read back has the same bits, and the same hash

    struct DirtyEntityUpdate {
        uint64_t netId;
        EntityId entity;
        bool isSpawn;
        std::vector<uint8_t> dirtyMask; // per repCodecs[i]: 0 = unchanged, 1 = updated, 2 = removed
        std::vector<uint8_t> tags;      // per repTags[i]: 1 when the entity has it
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

        upd.tags.reserve(repTags.size());
        for (const ComponentCodec* codec : repTags) {
            upd.tags.push_back(world.hasRaw(le.entity, codec->componentId) ? uint8_t{1} : uint8_t{0});
        }
        anyChange = anyChange || upd.tags != baseIt->second.tags; // a spawn is a change already

        if (anyChange) {
            updates.push_back(std::move(upd));
        }
    }

    // Encode bit-packed packet using CyKive::BitWriter
    cykive::BitWriter writer;
    if (auto st = writer.writeBits(kReplicationPacketMagic, 32u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeBits(repTags.empty() ? kReplicationProtocolVersion : kReplicationTagsProtocolVersion, 16u); !st) {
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

        for (const uint8_t tag : upd.tags) {
            writer.writeBit(tag != 0u);
        }

        auto& baseSnap = baseline.entities[upd.netId];
        baseSnap.tags = upd.tags;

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

// =============================================================================
// The WholeWorld scope (see ReplicationScope)
// =============================================================================
//
// The same packet as the Tagged one, with the relations (version 3), built the way a server needs it
// built at every step of a large world:
//   - a component is read where its archetype keeps it; nothing is asked entity by entity through
//     the codecs' accessors, and only the components an archetype has are looked at;
//   - no allocation per entity: the masks, the relations and the updates live in a few arrays
//     made once per call, and a baseline value that changes is assigned in place;
//   - the relations of the whole world are filed by source in one counting sort.

Expected<std::vector<uint8_t>> NetworkReplicator::buildWholeWorld(const World& world, ReplicationBaseline& baseline,
                                                                  uint64_t serverTick) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Replication.BuildWholeWorld");

    // Every data codec but the PersistentId, which names the entity, and every tag codec, in the
    // order of the registry (the same in every process).
    const ComponentId persistentIdComponent = componentIdOf<PersistentId>();
    std::vector<const ComponentCodec*> dataCodecs;
    std::vector<const ComponentCodec*> tagCodecs;
    for (const ComponentCodec* codec : registry_->orderedCodecs()) {
        if (codec->isTag) {
            tagCodecs.push_back(codec);
        } else if (codec->componentId != persistentIdComponent && codec->writeBitDelta && codec->equals) {
            dataCodecs.push_back(codec);
        }
    }
    if (dataCodecs.size() > 0xFFFFu) {
        return Status::error(StatusCode::InvalidState, "More component types than a baseline can index");
    }
    const size_t codecCount = dataCodecs.size();

    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;
    dOpts.canonicalizeNaN = false; // the value read back has the same bits, and the same hash
    const uint64_t pass = ++baseline.pass;

    // What an archetype says of all its entities, found once per archetype.
    struct Shape {
        uint32_t idColumn{UINT32_MAX};                      // column of the PersistentId
        std::vector<std::pair<uint16_t, uint32_t>> columns; // (codec, column), by codec
        std::vector<uint8_t> tags;                          // one byte per tag codec
    };
    std::unordered_map<const Archetype*, Shape> shapes;
    const Archetype* lastArchetype = nullptr;
    const Shape* lastShape = nullptr;
    const auto shapeOf = [&](const Archetype* archetype) -> const Shape& {
        if (archetype == lastArchetype) {
            return *lastShape;
        }
        auto [it, inserted] = shapes.try_emplace(archetype);
        if (inserted) {
            Shape& shape = it->second;
            shape.idColumn = archetype->findDataColumn(persistentIdComponent);
            for (size_t c = 0u; c < codecCount; ++c) {
                const uint32_t column = archetype->findDataColumn(dataCodecs[c]->componentId);
                if (column != UINT32_MAX) {
                    shape.columns.emplace_back(static_cast<uint16_t>(c), column);
                }
            }
            shape.tags.assign(tagCodecs.size(), 0u);
            for (size_t t = 0u; t < tagCodecs.size(); ++t) {
                shape.tags[t] = archetype->hasComponent(tagCodecs[t]->componentId) ? 1u : 0u;
            }
        }
        lastArchetype = archetype;
        lastShape = &it->second;
        return it->second;
    };

    // The PersistentId of every slot: an entity without one stays where it is, and a relation
    // names its target without a lookup per edge.
    const uint32_t slotCount = world.entitySlotCount();
    std::vector<uint64_t> idOfSlot(slotCount, 0ULL);
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid()) {
            continue;
        }
        const EntityLocation location = world.entityLocation(e);
        if (!location.isValid()) {
            continue;
        }
        const Shape& shape = shapeOf(location.archetype);
        if (shape.idColumn != UINT32_MAX) {
            idOfSlot[idx] = static_cast<const PersistentId*>(
                                location.archetype->componentPtr(location.chunkIndex, shape.idColumn, location.rowIndex))
                                ->uuid;
        }
    }

    // The relations of the world, filed by source: slot i owns edges [edgeStart[i], edgeStart[i + 1]).
    // A relation to an entity that has no PersistentId cannot be named on the other side and is
    // left out, as a save leaves it out.
    using Edge = std::pair<RelationId, uint64_t>;
    std::vector<uint32_t> edgeStart(static_cast<size_t>(slotCount) + 1u, 0u);
    const auto targetId = [&](EntityId target) -> uint64_t {
        return (world.isAlive(target) && target.index() < slotCount) ? idOfSlot[target.index()] : 0ULL;
    };
    world.relations().forEachOutgoing([&](uint32_t source, RelationId, std::span<const EntityId> targets) {
        if (source >= slotCount || idOfSlot[source] == 0ULL) {
            return;
        }
        for (const EntityId target : targets) {
            edgeStart[source + 1u] += targetId(target) != 0ULL ? 1u : 0u;
        }
    });
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        edgeStart[idx + 1u] += edgeStart[idx];
    }
    std::vector<Edge> edges(edgeStart[slotCount]);
    {
        std::vector<uint32_t> cursor(edgeStart.begin(), edgeStart.end() - 1);
        world.relations().forEachOutgoing([&](uint32_t source, RelationId relation, std::span<const EntityId> targets) {
            if (source >= slotCount || idOfSlot[source] == 0ULL) {
                return;
            }
            for (const EntityId target : targets) {
                if (const uint64_t id = targetId(target); id != 0ULL) {
                    edges[cursor[source]++] = Edge{relation, id};
                }
            }
        });
    }

    // First pass: which entities changed, and how. masks holds, for each of them, one byte per
    // data codec: 0 = unchanged, 1 = updated, 2 = removed.
    struct Update {
        uint64_t id;
        EntityLocation location;
        const Shape* shape;
        ReplicationBaseline::EntitySnapshot* snapshot;
        size_t maskOffset;
        uint32_t edgeBegin;
        uint32_t edgeEnd;
        bool isSpawn;
        bool shapeChanged;
    };
    std::vector<Update> updates;
    std::vector<uint8_t> masks;

    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const uint64_t id = idOfSlot[idx];
        if (id == 0ULL) {
            continue;
        }
        const EntityLocation location = world.entityLocation(world.currentEntity(idx));
        const Shape& shape = shapeOf(location.archetype);
        auto [snapIt, isSpawn] = baseline.entities.try_emplace(id);
        ReplicationBaseline::EntitySnapshot& snapshot = snapIt->second;
        snapshot.seenPass = pass;

        const size_t maskOffset = masks.size();
        masks.resize(maskOffset + codecCount, 0u);
        bool anyChange = isSpawn;

        // What the archetype has against what the baseline has, both in the order of the codecs.
        size_t known = 0u;
        for (const auto& [codecIndex, column] : shape.columns) {
            while (known < snapshot.values.size() && snapshot.values[known].first < codecIndex) {
                masks[maskOffset + snapshot.values[known].first] = 2u; // Removed
                anyChange = true;
                ++known;
            }
            if (known < snapshot.values.size() && snapshot.values[known].first == codecIndex) {
                const void* curPtr = location.archetype->componentPtr(location.chunkIndex, column, location.rowIndex);
                const void* basePtr = snapshot.values[known].second.get();
                const ComponentCodec* codec = dataCodecs[codecIndex];
                // The same bytes are the same value: most of a world is, from one step to the next.
                const bool sameBytes = codec->bitwiseSize != 0u && std::memcmp(basePtr, curPtr, codec->bitwiseSize) == 0;
                if (!sameBytes && !codec->equals(basePtr, curPtr, dOpts)) {
                    masks[maskOffset + codecIndex] = 1u; // Modified
                    anyChange = true;
                }
                ++known;
            } else {
                masks[maskOffset + codecIndex] = 1u; // Added or newly spawned
                anyChange = true;
            }
        }
        for (; known < snapshot.values.size(); ++known) {
            masks[maskOffset + snapshot.values[known].first] = 2u; // Removed
            anyChange = true;
        }

        // Its tags are its archetype's; its relations are its range of edges, put in order.
        const uint32_t edgeBegin = edgeStart[idx];
        const uint32_t edgeEnd = edgeStart[idx + 1u];
        if (edgeEnd - edgeBegin > 1u) {
            std::sort(edges.begin() + edgeBegin, edges.begin() + edgeEnd);
        }
        if (edgeEnd - edgeBegin > 0xFFFFu) {
            return Status::error(StatusCode::InvalidState, "An entity has more relations than a packet can name");
        }
        bool shapeChanged = isSpawn || snapshot.tags != shape.tags ||
                            snapshot.relations.size() != static_cast<size_t>(edgeEnd - edgeBegin);
        if (!shapeChanged && edgeEnd != edgeBegin) {
            shapeChanged = !std::equal(snapshot.relations.begin(), snapshot.relations.end(), edges.begin() + edgeBegin);
        }

        if (anyChange || shapeChanged) {
            updates.push_back(Update{id, location, &shape, &snapshot, maskOffset, edgeBegin, edgeEnd, isSpawn, shapeChanged});
        } else {
            masks.resize(maskOffset);
        }
    }

    // What the baseline has and the world has not any more.
    std::vector<uint64_t> destroyedNetIds;
    for (const auto& [id, snapshot] : baseline.entities) {
        if (snapshot.seenPass != pass) {
            destroyedNetIds.push_back(id);
        }
    }
    std::sort(destroyedNetIds.begin(), destroyedNetIds.end());
    // The packet names the entities in the order of their ids, whatever their slots are.
    std::sort(updates.begin(), updates.end(), [](const Update& a, const Update& b) { return a.id < b.id; });

    cykive::BitWriter writer;
    if (auto st = writer.writeBits(kReplicationPacketMagic, 32u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeBits(kReplicationWholeWorldProtocolVersion, 16u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeBits(serverTick, 64u); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    if (auto st = writer.writeVarUIntAligned(static_cast<uint64_t>(destroyedNetIds.size())); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }
    for (uint64_t id : destroyedNetIds) {
        if (auto st = writer.writeBits(id, 64u); !st) {
            return Status::error(StatusCode::InternalError, st.toString());
        }
    }
    if (auto st = writer.writeVarUIntAligned(static_cast<uint64_t>(updates.size())); !st) {
        return Status::error(StatusCode::InternalError, st.toString());
    }

    std::vector<std::shared_ptr<void>> defaults(codecCount); // made when first needed
    for (const Update& upd : updates) {
        if (auto st = writer.writeBits(upd.id, 64u); !st) {
            return Status::error(StatusCode::InternalError, st.toString());
        }
        writer.writeBit(upd.isSpawn);
        for (size_t c = 0u; c < codecCount; ++c) {
            if (auto st = writer.writeBits(masks[upd.maskOffset + c], 2u); !st) {
                return Status::error(StatusCode::InternalError, st.toString());
            }
        }

        ReplicationBaseline::EntitySnapshot& snapshot = *upd.snapshot;
        writer.writeBit(upd.shapeChanged);
        if (upd.shapeChanged) {
            for (uint8_t tag : upd.shape->tags) {
                writer.writeBit(tag != 0u);
            }
            if (auto st = writer.writeBits(static_cast<uint64_t>(upd.edgeEnd - upd.edgeBegin), 16u); !st) {
                return Status::error(StatusCode::InternalError, st.toString());
            }
            for (uint32_t edge = upd.edgeBegin; edge < upd.edgeEnd; ++edge) {
                if (auto st = writer.writeBits(edges[edge].first, 32u); !st) {
                    return Status::error(StatusCode::InternalError, st.toString());
                }
                if (auto st = writer.writeBits(edges[edge].second, 64u); !st) {
                    return Status::error(StatusCode::InternalError, st.toString());
                }
            }
            snapshot.tags = upd.shape->tags;
            snapshot.relations.assign(edges.begin() + upd.edgeBegin, edges.begin() + upd.edgeEnd);
        }

        size_t present = 0u; // walks upd.shape->columns with the codecs
        for (size_t c = 0u; c < codecCount; ++c) {
            while (present < upd.shape->columns.size() && upd.shape->columns[present].first < c) {
                ++present;
            }
            const uint8_t state = masks[upd.maskOffset + c];
            if (state == 0u) {
                continue;
            }
            const auto known = std::lower_bound(
                snapshot.values.begin(), snapshot.values.end(), c,
                [](const std::pair<uint16_t, std::shared_ptr<void>>& value, size_t codec) { return value.first < codec; });
            const bool inBaseline = known != snapshot.values.end() && known->first == c;
            if (state == 2u) {
                if (inBaseline) {
                    snapshot.values.erase(known);
                }
                continue;
            }

            const ComponentCodec* codec = dataCodecs[c];
            const void* curPtr = upd.location.archetype->componentPtr(upd.location.chunkIndex,
                                                                      upd.shape->columns[present].second,
                                                                      upd.location.rowIndex);
            const void* basePtr = nullptr;
            if (inBaseline) {
                basePtr = known->second.get();
            } else {
                if (defaults[c] == nullptr) {
                    defaults[c] = codec->makeDefault();
                }
                basePtr = defaults[c].get();
            }
            Status st = codec->writeBitDelta(basePtr, curPtr, writer, dOpts);
            if (!st) {
                return st;
            }
            // The baseline moves on to what was written: in place when it already had a value.
            if (inBaseline && codec->assignValue) {
                codec->assignValue(known->second.get(), curPtr);
            } else if (inBaseline) {
                known->second = codec->cloneValue(curPtr);
            } else {
                snapshot.values.emplace(known, static_cast<uint16_t>(c), codec->cloneValue(curPtr));
            }
        }
    }

    for (uint64_t id : destroyedNetIds) {
        baseline.entities.erase(id);
    }
    baseline.lastTick = serverTick;
    return writer.takeBuffer();
}

Status NetworkReplicator::applyDeltaSnapshot(
    World& clientWorld,
    std::span<const uint8_t> packetBytes,
    ReplicationClientState& clientState) const {
    ObserverHold hold(clientWorld);
    const Status st = applyPacket(clientWorld, packetBytes, clientState);
    hold.release(); // after a failure too: what the packet brought is there, and its removal will be told
    return st;
}

Status NetworkReplicator::applyPacket(
    World& clientWorld,
    std::span<const uint8_t> packetBytes,
    ReplicationClientState& clientState) const {
    CYORBE_TRACE_SCOPE("CyOrbe.Replication.ApplyDelta");
    CYORBE_TRACE_VALUE(trace::ReplicationBytes, packetBytes.size());
    if (registry_ == nullptr) {
        return Status::error(StatusCode::InvalidState, "NetworkReplicator has null PersistenceRegistry");
    }

    // The same codecs as the side that built the packet.
    const bool whole = scope_ == ReplicationScope::WholeWorld;
    std::vector<const ComponentCodec*> repCodecs;
    std::vector<const ComponentCodec*> tagCodecs;
    for (const ComponentCodec* codec : registry_->orderedCodecs()) {
        if (whole) {
            if (codec->isTag) {
                tagCodecs.push_back(codec);
            } else if (codec->componentId != kPersistentIdComponentId && codec->writeBitDelta && codec->equals) {
                repCodecs.push_back(codec);
            }
        } else if (codec->replicated && codec->isTag) {
            tagCodecs.push_back(codec);
        } else if (codec->replicated && codec->applyBitDelta) {
            repCodecs.push_back(codec);
        }
    }
    const uint16_t spokenVersion = whole               ? kReplicationWholeWorldProtocolVersion
                                   : tagCodecs.empty() ? kReplicationProtocolVersion
                                                       : kReplicationTagsProtocolVersion;

    // The relations of the packet are set once every entity of the packet exists: an entity may point
    // at one that comes after it.
    struct PendingRelations {
        EntityId entity;
        std::vector<std::pair<RelationId, uint64_t>> relations;
    };
    std::vector<PendingRelations> pendingRelations;

    cykive::BitReader reader(packetBytes);
    cykive::DeltaOptions dOpts{};
    dOpts.deterministic = true;
    dOpts.canonicalizeNaN = false; // the value read back has the same bits, and the same hash

    uint64_t magic = 0ULL;
    uint64_t protocolVersion = 0ULL;
    if (!reader.readBits(32u, magic) || !reader.readBits(16u, protocolVersion) || magic != kReplicationPacketMagic) {
        return Status::error(StatusCode::Unsupported,
                             "Not a CyOrbe 0.2 replication packet: the header is missing (CyOrbe 0.1 packets have none "
                             "and are not read). Server and clients must run the same CyOrbe protocol version.");
    }
    if (protocolVersion != spokenVersion) {
        return Status::error(StatusCode::Unsupported,
                             "Unsupported CyOrbe replication protocol version " + std::to_string(protocolVersion) +
                                 ": this replicator speaks version " + std::to_string(spokenVersion) +
                                 " only. Server and clients must run the same CyOrbe protocol version, with the "
                                 "same replication scope and the same registered types.");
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
            if (whole) { // the same entity as on the other side, under the same PersistentId
                clientWorld.add<PersistentId>(localEnt, nid);
            } else {
                clientWorld.add<ReplicatedTag>(localEnt);
                clientWorld.add<NetworkId>(localEnt, nid);
            }
            clientState.netToLocal[nid] = localEnt;
        }
        (void)isSpawn;

        if (whole) {
            bool shapeChanged = false;
            if (auto st = reader.readBit(shapeChanged); !st) {
                return Status::error(StatusCode::InvalidState, st.toString());
            }
            if (shapeChanged) {
                if (Status st = readTags(reader, clientWorld, localEnt, tagCodecs); !st) {
                    return st;
                }
                uint64_t relationCount = 0ULL;
                if (auto st = reader.readBits(16u, relationCount); !st) {
                    return Status::error(StatusCode::InvalidState, st.toString());
                }
                PendingRelations pending{};
                pending.entity = localEnt;
                for (uint64_t r = 0ULL; r < relationCount; ++r) {
                    uint64_t relation = 0ULL;
                    uint64_t target = 0ULL;
                    if (auto st = reader.readBits(32u, relation); !st) {
                        return Status::error(StatusCode::InvalidState, st.toString());
                    }
                    if (auto st = reader.readBits(64u, target); !st) {
                        return Status::error(StatusCode::InvalidState, st.toString());
                    }
                    pending.relations.emplace_back(static_cast<RelationId>(relation), target);
                }
                pendingRelations.push_back(std::move(pending));
            }
        } else if (Status st = readTags(reader, clientWorld, localEnt, tagCodecs); !st) {
            return st;
        }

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

            const bool isChange = clientWorld.hasRaw(localEnt, codec->componentId);
            void* targetPtr = codec->getOrAddMutPtr(clientWorld, localEnt);
            if (targetPtr == nullptr) {
                return Status::error(StatusCode::InternalError, "Failed to access target replicated component");
            }
            if (isChange) { // the value is written in place; adding the component told both events
                clientWorld.observers().trigger(clientWorld, ObserverEvent::OnSet, codec->componentId, localEnt, targetPtr);
            }
            Status st = codec->applyBitDelta(targetPtr, reader, dOpts);
            if (!st) {
                return st;
            }
        }
    }

    // Everything that is no longer goes before anything new is set: a parent and its child that changed
    // places would be a cycle in between.
    for (PendingRelations& pending : pendingRelations) {
        if (!clientWorld.isAlive(pending.entity)) {
            continue;
        }
        for (const Pair& pair : clientWorld.relations().allOutgoing(pending.entity)) {
            const auto* target = clientWorld.get<PersistentId>(pair.target);
            const auto wanted = target == nullptr ? pending.relations.end()
                                                  : std::find(pending.relations.begin(), pending.relations.end(),
                                                              std::pair<RelationId, uint64_t>{pair.relation, target->uuid});
            if (wanted == pending.relations.end()) {
                clientWorld.removeRelation(pending.entity, pair.relation, pair.target);
            } else {
                pending.relations.erase(wanted); // it is there already
            }
        }
    }
    for (const PendingRelations& pending : pendingRelations) {
        if (!clientWorld.isAlive(pending.entity)) {
            continue;
        }
        for (const auto& [relation, targetId] : pending.relations) {
            const auto target = clientState.netToLocal.find(targetId);
            if (target == clientState.netToLocal.end() || !clientWorld.isAlive(target->second)) {
                return Status::error(StatusCode::InvalidState,
                                     "A replicated relation points at entity " + std::to_string(targetId) +
                                         ", which the replica does not have");
            }
            if (!clientWorld.addRelation(pending.entity, relation, target->second)) {
                return Status::error(StatusCode::InvalidState,
                                     "The replica refuses a relation to entity " + std::to_string(targetId) +
                                         ": it holds something that this replicator did not put there");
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
        rec.relations = world.relations().allOutgoing(e);
        rec.overrides = world.prefabs().overriddenComponents(e);

        for (const ComponentCodec* codec : registry_->orderedCodecs()) {
            if (!codec->rollback) {
                continue;
            }
            if (!world.hasRaw(e, codec->componentId)) {
                continue;
            }
            if (codec->isTag) {
                rec.tags.push_back(codec->componentId);
            } else {
                const void* ptr = world.getRaw(e, codec->componentId);
                if (ptr == nullptr || !codec->cloneValue || !codec->setFromPtr) {
                    return Status::error(StatusCode::Unsupported,
                                         "Component registered for rollback cannot be copied: " + codec->typeName);
                }
                rec.components.emplace_back(codec->componentId, codec->cloneValue(ptr));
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

    // 1. What the restore needs, checked before anything changes.
    std::unordered_map<uint64_t, const EntityRecord*> captured;
    captured.reserve(snap->entities.size());
    for (const auto& rec : snap->entities) {
        captured.emplace(rec.entity.identityKey(), &rec);
    }

    std::vector<EntityId> toDestroy; // RollbackStateTag entities that were not there at `tick`
    const uint32_t slotCount = world.entitySlotCount();
    for (uint32_t idx = 0u; idx < slotCount; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (e.isValid() && world.has<RollbackStateTag>(e) && captured.find(e.identityKey()) == captured.end()) {
            toDestroy.push_back(e);
        }
    }

    // Everything that goes with them. Not the captured entities: a link they have to one that was not
    // there is newer than the capture too, and is removed first.
    std::unordered_set<uint64_t> doomed;
    {
        std::vector<EntityId> stack = toDestroy;
        while (!stack.empty()) {
            const EntityId e = stack.back();
            stack.pop_back();
            if (!doomed.insert(e.identityKey()).second) {
                continue;
            }
            for (const auto& edge : world.relations().allIncoming(e)) {
                if (world.relations().policy(edge.relation).onDeleteTarget == OnDeleteTarget::Cascade &&
                    captured.find(edge.source.identityKey()) == captured.end()) {
                    stack.push_back(edge.source);
                }
            }
        }
    }
    for (const auto& rec : snap->entities) {
        if (!world.isAlive(rec.entity)) {
            const EntityId occupant = world.currentEntity(rec.entity.index());
            if (occupant.isValid() && doomed.find(occupant.identityKey()) == doomed.end()) {
                return Status::error(StatusCode::InvalidState,
                                     "Rollback cannot create a captured entity again: an entity that is not under "
                                     "rollback has taken its place");
            }
        }
        for (const Pair& link : rec.relations) {
            const uint64_t key = link.target.identityKey();
            if (captured.find(key) == captured.end() && (!world.isAlive(link.target) || doomed.find(key) != doomed.end())) {
                return Status::error(StatusCode::InvalidState,
                                     "Rollback cannot restore a relation: its target is not under rollback and is gone");
            }
        }
    }

    // The parents once restored: those of the capture for its entities, the present ones for the others.
    // Together they may close a cycle, which the world refuses.
    const auto restoredParentOf = [&](EntityId e) -> EntityId {
        const auto it = captured.find(e.identityKey());
        if (it == captured.end()) {
            return world.parentOf(e);
        }
        for (const Pair& link : it->second->relations) {
            if (link.relation == kRelationChildOf) {
                return link.target;
            }
        }
        return EntityId::null();
    };
    std::unordered_map<uint64_t, const EntityRecord*> cleared; // entity -> the record whose walk went through it
    for (const auto& rec : snap->entities) {
        for (EntityId e = rec.entity; e.isValid(); e = restoredParentOf(e)) {
            const auto [seen, isNew] = cleared.emplace(e.identityKey(), &rec);
            if (isNew) {
                continue;
            }
            if (seen->second == &rec) {
                return Status::error(StatusCode::InvalidState,
                                     "Rollback cannot restore a parent: an entity that is not under rollback has "
                                     "become its child since");
            }
            break; // an earlier walk went to the root from here
        }
    }

    const auto targetsOf = [](const std::vector<Pair>& links, RelationId rel) {
        std::vector<uint64_t> keys;
        for (const Pair& link : links) {
            if (link.relation == rel) {
                keys.push_back(link.target.identityKey());
            }
        }
        return keys;
    };

    // 2. Relations that changed since are removed before anything is destroyed: an entity attached to
    // one that was not there at `tick` would go with it.
    for (const auto& rec : snap->entities) {
        if (!world.isAlive(rec.entity)) {
            continue;
        }
        const std::vector<Pair> current = world.relations().allOutgoing(rec.entity);
        for (const Pair& link : current) {
            if (targetsOf(current, link.relation) != targetsOf(rec.relations, link.relation)) {
                world.removeRelation(rec.entity, link.relation, link.target);
            }
        }
    }

    // 3. The entities that were not there go, then the ones that are gone come back, all of them
    // before any value or relation that may name them.
    for (EntityId e : toDestroy) {
        world.destroyEntity(e);
    }
    for (const auto& rec : snap->entities) {
        if (!world.isAlive(rec.entity)) {
            (void)world.restoreEntity(rec.entity);
        }
    }

    // 4. Flags, component values and tags.
    for (const auto& rec : snap->entities) {
        if (!world.isAlive(rec.entity)) {
            continue; // reported below
        }
        const EntityFlag flags = world.getFlags(rec.entity);
        if (flags != rec.entity.flags()) {
            world.clearFlag(rec.entity, flags);
            world.setFlag(rec.entity, rec.entity.flags());
        }
        if (!world.has<RollbackStateTag>(rec.entity)) {
            world.add<RollbackStateTag>(rec.entity);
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
    }

    // 5. Relations, now that every target exists, and the list of what is customized: writing the
    // values above marked them.
    for (const auto& rec : snap->entities) {
        for (const Pair& link : rec.relations) {
            if (!world.hasRelation(rec.entity, link.relation, link.target)) {
                world.addRelation(rec.entity, link.relation, link.target);
            }
        }
        if (world.isAlive(rec.entity)) {
            world.prefabs().setOverriddenComponents(rec.entity, rec.overrides);
        }
    }

    // 6. Observers ran during all this. A state that is not the captured one is not a success.
    for (const auto& rec : snap->entities) {
        bool restored = world.isAlive(rec.entity);
        for (const Pair& link : rec.relations) {
            restored = restored && world.hasRelation(rec.entity, link.relation, link.target);
        }
        for (const auto& [cid, value] : rec.components) {
            restored = restored && world.hasRaw(rec.entity, cid);
        }
        if (!restored) {
            return Status::error(StatusCode::InternalError,
                                 "Rollback: an observer changed the state while it was being restored");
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
