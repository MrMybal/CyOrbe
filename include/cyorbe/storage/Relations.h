#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/Hash.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cyorbe {

/// 31-bit deterministic Relation identifier packed into bits [32..62] of Pair ComponentIds.
using RelationId = uint32_t;

inline constexpr RelationId kInvalidRelationId = 0u;
inline constexpr uint32_t kRelationIdMask      = 0x7FFFFFFFu;

/// Built-in first-class CyOrbe relations.
inline constexpr RelationId kRelationChildOf     = 1u;
inline constexpr RelationId kRelationInstanceOf  = 2u;
inline constexpr RelationId kRelationInSector    = 3u;
inline constexpr RelationId kRelationInLocalGrid = 4u;

/// Tag types for ergonomic compile-time relation APIs (world.addRelation<ChildOf>(child, parent)).
struct ChildOf {
    static constexpr RelationId id = kRelationChildOf;
    static constexpr std::string_view name = "cyorbe.ChildOf";
};

struct InstanceOf {
    static constexpr RelationId id = kRelationInstanceOf;
    static constexpr std::string_view name = "cyorbe.InstanceOf";
};

struct InSector {
    static constexpr RelationId id = kRelationInSector;
    static constexpr std::string_view name = "cyorbe.InSector";
};

struct InLocalGrid {
    static constexpr RelationId id = kRelationInLocalGrid;
    static constexpr std::string_view name = "cyorbe.InLocalGrid";
};

/// Computes a deterministic 31-bit RelationId for user-defined relations (reserved range >= 1024).
[[nodiscard]] constexpr RelationId stableRelationId(std::string_view name) noexcept {
    uint32_t h = static_cast<uint32_t>(hash64(name) & kRelationIdMask);
    if (h < 1024u) {
        h += 1024u;
    }
    return h;
}

/// Policy applied when the target entity of a relation is destroyed.
enum class OnDeleteTarget : uint8_t {
    Remove  = 0, ///< Remove the relation from all source entities referencing the target.
    Cascade = 1, ///< Recursively destroy all source entities referencing the target (default for ChildOf).
    Keep    = 2  ///< Detach internal reverse tracking without destroying sources.
};

struct RelationPolicy {
    std::string name{};
    OnDeleteTarget onDeleteTarget{OnDeleteTarget::Remove};
    bool exclusive{false};       ///< If true, each source entity has at most one target for this relation.
    bool fragmentByTarget{false}; ///< If true, adds Pair(rel, target) tag to archetype signature for O(1) chunk filtering.
};

/// First-class relation pair Pair(RelationId, TargetEntity).
struct Pair {
    RelationId relation{kInvalidRelationId};
    EntityId target{EntityId::null()};

    [[nodiscard]] constexpr ComponentId toComponentId() const noexcept {
        return kPairComponentBit |
               (static_cast<uint64_t>(relation & kRelationIdMask) << 32u) |
               static_cast<uint64_t>(target.index());
    }

    constexpr bool operator==(const Pair&) const noexcept = default;
};

[[nodiscard]] constexpr ComponentId makePairComponentId(RelationId rel, EntityId target) noexcept {
    return Pair{rel, target}.toComponentId();
}

[[nodiscard]] constexpr RelationId pairRelationId(ComponentId pairCompId) noexcept {
    return static_cast<RelationId>((pairCompId >> 32u) & kRelationIdMask);
}

[[nodiscard]] constexpr uint32_t pairTargetIndex(ComponentId pairCompId) noexcept {
    return static_cast<uint32_t>(pairCompId & 0xFFFFFFFFULL);
}

/// Bidirectional indexed relation graph storing forward (source -> targets) and reverse (target -> sources) edges.
class RelationStore {
public:
    RelationStore();

    void clear();

    void registerRelation(RelationId id, RelationPolicy policy);
    [[nodiscard]] const RelationPolicy& policy(RelationId id) const noexcept;

    /// Adds relation (source, rel, target). Returns previous target if exclusive relation replaced one.
    bool add(EntityId source, RelationId rel, EntityId target, EntityId& outReplacedTarget);
    bool remove(EntityId source, RelationId rel, EntityId target);

    [[nodiscard]] bool has(EntityId source, RelationId rel, EntityId target) const noexcept;
    [[nodiscard]] EntityId firstTarget(EntityId source, RelationId rel) const noexcept;
    [[nodiscard]] std::span<const EntityId> targets(EntityId source, RelationId rel) const noexcept;
    [[nodiscard]] std::span<const EntityId> sources(RelationId rel, EntityId target) const noexcept;

    /// Returns all outgoing (RelationId, target) pairs for `source`.
    [[nodiscard]] std::vector<Pair> allOutgoing(EntityId source) const;

    /// Returns all incoming (RelationId, source) edges pointing to `target`.
    struct IncomingEdge {
        RelationId relation;
        EntityId source;
    };
    [[nodiscard]] std::vector<IncomingEdge> allIncoming(EntityId target) const;

    /// Removes all outgoing edges from `source` (and updates reverse indices).
    void clearOutgoing(EntityId source);

    /// Removes reverse index bucket for `target` after cascade/remove handling.
    void clearIncoming(EntityId target);

    [[nodiscard]] uint64_t hierarchyVersion() const noexcept { return hierarchyVersion_; }

private:
    struct Key {
        uint32_t entityIndex;
        RelationId relation;
        bool operator==(const Key&) const noexcept = default;
    };

    struct KeyHash {
        size_t operator()(const Key& k) const noexcept {
            return static_cast<size_t>(hashCombine64(k.entityIndex, k.relation));
        }
    };

    std::unordered_map<RelationId, RelationPolicy> policies_;
    RelationPolicy defaultPolicy_{};

    std::unordered_map<Key, std::vector<EntityId>, KeyHash> forward_;
    std::unordered_map<Key, std::vector<EntityId>, KeyHash> reverse_;
    std::unordered_map<uint32_t, std::vector<RelationId>> outgoingRelations_;
    std::unordered_map<uint32_t, std::vector<RelationId>> incomingRelations_;

    uint64_t hierarchyVersion_{1};
};

} // namespace cyorbe
