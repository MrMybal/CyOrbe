#pragma once

#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cyorbe {

/// Tag marking entities replicated over the network via bit-packed Delta-Snapshots.
struct ReplicatedTag {};

template <>
struct ComponentTraits<ReplicatedTag> {
    static constexpr std::string_view kCustomName = "cyorbe.ReplicatedTag";
};

/// Tag marking entities whose state is captured & restored by RollbackBuffer for predictive netcode.
struct RollbackStateTag {};

template <>
struct ComponentTraits<RollbackStateTag> {
    static constexpr std::string_view kCustomName = "cyorbe.RollbackStateTag";
};

/// Stable network entity identifier attached to replicated entities (or assigned automatically).
struct NetworkId {
    uint64_t id{0};
    constexpr bool operator==(const NetworkId&) const noexcept = default;
};

template <>
struct ComponentTraits<NetworkId> {
    static constexpr std::string_view kCustomName = "cyorbe.NetworkId";
};

} // namespace cyorbe

namespace cykive {

template <>
struct TypeSchema<cyorbe::NetworkId> {
    static constexpr std::string_view kTypeName = "cyorbe.NetworkId";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("id", &cyorbe::NetworkId::id).defaultValue(uint64_t{0});
    }
};

} // namespace cykive

namespace cyorbe {

/// Every delta packet starts with this 32-bit tag ('C' 'O' 'R' 'B') and a 16-bit protocol version.
inline constexpr uint32_t kReplicationPacketMagic = 0x42524F43u;
/// Version 2 (CyOrbe 0.2): CySkalyr types, centimetres, +X forward, +Y right, +Z up. A packet of any
/// other version, and the header-less packets of CyOrbe 0.1, are refused (StatusCode::Unsupported).
inline constexpr uint16_t kReplicationProtocolVersion = 2u;

/// The version written instead when at least one tag is registered as replicated: one bit per replicated
/// tag follows the two bits per component of each entity. A registry without such a tag writes and reads
/// version 2 as before, and either side refuses the version of the other.
inline constexpr uint16_t kReplicationTagsProtocolVersion = 4u;

/// What a replicator carries.
enum class ReplicationScope : uint8_t {
    /// The entities that carry ReplicatedTag, named by their NetworkId, with the components and the tags
    /// registered as replicated. The replica is a view of the world: its entities carry ReplicatedTag and
    /// NetworkId, and no relations.
    Tagged,
    /// What a save carries, as deltas: every entity that has a PersistentId, named by it, with every
    /// registered component, every registered tag and every relation (ChildOf, InSector, InstanceOf,
    /// the host's own) to an entity that has a PersistentId. The replica is the same world: same stable
    /// ids, same components, same tags, same relations. Nothing is added to its entities to say that
    /// they came over the network.
    /// What a packet does not carry, unlike a save: the flags of the entities, and which components are
    /// customized on a prefab instance. The values are right, for the server propagates its prefabs
    /// itself and a replica, whose prefabs do not have EntityFlag::IsPrefab, does not; but a replica
    /// cannot take over from its server where prefabs are concerned. The live entity of an EntityRef
    /// is not carried either: it arrives with its persistentId only.
    WholeWorld,
};

/// The version written in the packets of the WholeWorld scope. After the two bits per component of an
/// entity comes one bit, set when its tags or its relations changed, then, when it is set: one bit per
/// registered tag, the number of relations on 16 bits, and each relation as its id on 32 bits and the
/// PersistentId of its target on 64 bits. A replicator reads the packets of its own scope only.
inline constexpr uint16_t kReplicationWholeWorldProtocolVersion = 3u;

/// Per-client acknowledged baseline used by NetworkReplicator to compute compact bit-packed deltas.
struct ReplicationBaseline {
    struct EntitySnapshot {
        std::unordered_map<ComponentId, std::shared_ptr<void>> components;
        // One byte per tag the scope carries, in the order of the codecs.
        std::vector<uint8_t> tags;
        // The WholeWorld scope, which does not use `components`. The values as (index of the codec
        // among the data codecs of the registry, value), by index; the relations as (relation, PersistentId of the target), sorted; the
        // pass that last saw the entity alive.
        std::vector<std::pair<uint16_t, std::shared_ptr<void>>> values;
        std::vector<std::pair<RelationId, uint64_t>> relations;
        uint64_t seenPass{0};
    };

    uint64_t lastTick{0};
    uint64_t pass{0}; ///< Counts the packets built with the WholeWorld scope.
    std::unordered_map<uint64_t, EntitySnapshot> entities; // netId -> last acknowledged component values

    void clear() {
        lastTick = 0;
        pass = 0;
        entities.clear();
    }
};

/// Client-side mapping from server NetworkId -> local client EntityId.
struct ReplicationClientState {
    uint64_t lastReceivedTick{0};
    std::unordered_map<uint64_t, EntityId> netToLocal;

    void clear() {
        lastReceivedTick = 0;
        netToLocal.clear();
    }
};

/// Bit-packed Network Delta-Snapshot encoder/decoder built on CyKive::BitStream + CyKive::DeltaCodec.
class NetworkReplicator {
public:
    explicit NetworkReplicator(const PersistenceRegistry& registry,
                               ReplicationScope scope = ReplicationScope::Tagged) noexcept
        : registry_(&registry), scope_(scope) {}

    [[nodiscard]] ReplicationScope scope() const noexcept { return scope_; }

    /// Builds a bit-packed delta packet for all entities carrying ReplicatedTag (or a PersistentId, with
    /// the WholeWorld scope) relative to `baseline`, and advances `baseline` to the emitted state: the
    /// packets of one baseline must all reach the replica, in order.
    [[nodiscard]] Expected<std::vector<uint8_t>> buildDeltaSnapshot(
        const World& world,
        ReplicationBaseline& baseline,
        uint64_t serverTick) const;

    /// Applies a bit-packed delta packet onto `clientWorld`, spawning/destroying entities and
    /// patching changed fields via CyKive::DeltaCodec. With the WholeWorld scope the world must hold
    /// nothing but what this replicator put in it.
    /// OnAdd and OnSet are called once the whole packet is in the world, with the received values: OnSet
    /// for every component the packet changes. OnRemove is called at once.
    /// After a failure part of the packet may be in the world, and `clientState` no longer tells what it
    /// holds: empty both, and ask for a packet built from an empty baseline.
    [[nodiscard]] Status applyDeltaSnapshot(
        World& clientWorld,
        std::span<const uint8_t> packetBytes,
        ReplicationClientState& clientState) const;

private:
    [[nodiscard]] Status applyPacket(World& clientWorld, std::span<const uint8_t> packetBytes,
                                     ReplicationClientState& clientState) const;
    /// buildDeltaSnapshot for the WholeWorld scope.
    [[nodiscard]] Expected<std::vector<uint8_t>> buildWholeWorld(const World& world, ReplicationBaseline& baseline,
                                                                 uint64_t serverTick) const;

    const PersistenceRegistry* registry_{nullptr};
    ReplicationScope scope_{ReplicationScope::Tagged};
};

/// Deterministic World Rollback ring buffer for predictive netcode (e.g. paired with Cyphys).
/// Captures & restores all entities tagged with RollbackStateTag: which ones exist and under which
/// id, their flags, the relations they have (ChildOf, InstanceOf, those of the host), the components
/// registered for rollback and which of those are customized on a prefab instance.
///
/// Not part of the state: the components that are not registered for rollback (an entity that is
/// created again does not have them), the order in which a parent lists its children, and the ids
/// that createEntity gives after a restore: peers that did not roll back at the same moments compare
/// spawned entities by NetworkId, not by EntityId.
class RollbackBuffer {
public:
    explicit RollbackBuffer(const PersistenceRegistry& registry, size_t maxHistoryTicks = 128u) noexcept;

    /// Captures a deterministic snapshot of all RollbackStateTag entities at `tick`.
    /// Unsupported when an entity has a component registered for rollback whose codec cannot copy it.
    [[nodiscard]] Status captureTick(const World& world, uint64_t tick);

    /// Restores RollbackStateTag entities in `world` to the exact captured state at `tick`: destroys
    /// the ones that were not captured, creates again under their id the ones that are gone.
    /// InvalidState, with the world left as it is, when that cannot be done: the place of a captured
    /// entity is held by an entity that is not under rollback, or the target of a captured relation
    /// (a parent) was not under rollback and is gone. InternalError when an observer undid the work.
    [[nodiscard]] Status restoreTick(World& world, uint64_t tick) const;

    [[nodiscard]] bool hasTick(uint64_t tick) const noexcept;
    [[nodiscard]] size_t snapshotCount() const noexcept { return history_.size(); }
    void clear() { history_.clear(); }

private:
    struct EntityRecord {
        EntityId entity{EntityId::null()};
        std::vector<Pair> relations;
        std::vector<std::pair<ComponentId, std::shared_ptr<void>>> components;
        std::vector<ComponentId> tags;
        std::vector<ComponentId> overrides;
    };

    struct TickSnapshot {
        uint64_t tick{0};
        std::vector<EntityRecord> entities;
    };

    const PersistenceRegistry* registry_{nullptr};
    size_t maxHistoryTicks_{128u};
    std::deque<TickSnapshot> history_;
};

} // namespace cyorbe
