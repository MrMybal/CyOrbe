#pragma once

#include "cyorbe/persistence/WorldSerializer.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <unordered_map>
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

/// Per-client acknowledged baseline used by NetworkReplicator to compute compact bit-packed deltas.
struct ReplicationBaseline {
    struct EntitySnapshot {
        std::unordered_map<ComponentId, std::shared_ptr<void>> components;
    };

    uint64_t lastTick{0};
    std::unordered_map<uint64_t, EntitySnapshot> entities; // netId -> last acknowledged component values

    void clear() {
        lastTick = 0;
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
    explicit NetworkReplicator(const PersistenceRegistry& registry) noexcept : registry_(&registry) {}

    /// Builds a bit-packed delta packet for all entities carrying ReplicatedTag relative to `baseline`,
    /// and advances `baseline` to the emitted state.
    [[nodiscard]] Expected<std::vector<uint8_t>> buildDeltaSnapshot(
        const World& world,
        ReplicationBaseline& baseline,
        uint64_t serverTick) const;

    /// Applies a bit-packed delta packet onto `clientWorld`, spawning/destroying entities and
    /// patching changed fields via CyKive::DeltaCodec.
    [[nodiscard]] Status applyDeltaSnapshot(
        World& clientWorld,
        std::span<const uint8_t> packetBytes,
        ReplicationClientState& clientState) const;

private:
    const PersistenceRegistry* registry_{nullptr};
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
