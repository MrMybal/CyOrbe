#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/JobSystem.h"

#include <cyskalyr/linear/Quat.h>
#include <cyskalyr/linear/Transform.h>
#include <cyskalyr/linear/Vec3.h>

#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>

namespace cyorbe {

class World;

/// Local transform of an entity, relative to its ChildOf parent (to the world for a root).
///
/// A cyskalyr::DTransform: f64 translation, rotation and scale, so that a root placed anywhere in a
/// large world keeps its precision. Cyngine's frame: +X forward, +Y right, +Z up, left-handed,
/// 1 unit = 1 cm. A point is scaled, then rotated, then translated:
/// transformPoint(t, p) = rotate(t.rotation, p * t.scale) + t.translation.
struct LocalTransform : cyskalyr::DTransform {
    using TTransform::TTransform; // (translation, rotation, scale = one)
    constexpr LocalTransform() noexcept = default;
    constexpr explicit LocalTransform(const cyskalyr::DTransform& transform) noexcept : cyskalyr::DTransform(transform) {}
};

/// World transform of an entity, written by Hierarchy::propagateTransforms:
/// world = parentWorld * local (cyskalyr::DTransform composition, applies `local` first).
/// A non-uniform parent scale with a rotated child would need shear, which a transform cannot hold.
struct WorldTransform : cyskalyr::DTransform {
    using TTransform::TTransform; // (translation, rotation, scale = one)
    constexpr WorldTransform() noexcept = default;
    constexpr explicit WorldTransform(const cyskalyr::DTransform& transform) noexcept : cyskalyr::DTransform(transform) {}
};

static_assert(sizeof(LocalTransform) == sizeof(cyskalyr::DTransform) && sizeof(WorldTransform) == sizeof(cyskalyr::DTransform));
static_assert(std::is_trivially_copyable_v<LocalTransform> && std::is_standard_layout_v<LocalTransform>);
static_assert(std::is_trivially_copyable_v<WorldTransform> && std::is_standard_layout_v<WorldTransform>);

template <>
struct ComponentTraits<LocalTransform> {
    static constexpr std::string_view kCustomName = "cyorbe.LocalTransform";
};

template <>
struct ComponentTraits<WorldTransform> {
    static constexpr std::string_view kCustomName = "cyorbe.WorldTransform";
};

/// Topological depth-sorted hierarchy index for parallel level-by-level LWC transform propagation.
class Hierarchy {
public:
    Hierarchy() = default;

    /// Rebuilds depth buckets from ChildOf relations if hierarchy changed.
    void sync(const World& world);

    /// Forces full rebuild of depth buckets.
    void rebuild(const World& world);

    [[nodiscard]] uint32_t levelCount() const noexcept { return static_cast<uint32_t>(levels_.size()); }
    [[nodiscard]] uint32_t maxDepth() const noexcept {
        return levels_.empty() ? 0u : static_cast<uint32_t>(levels_.size() - 1u);
    }

    [[nodiscard]] std::span<const EntityId> level(uint32_t depth) const noexcept {
        if (depth >= levels_.size()) {
            return {};
        }
        return levels_[depth];
    }

    /// The parent of each entity of level(depth), in the same order (null at depth 0),
    /// as it was at the last rebuild; a rebuild follows every change of a ChildOf edge.
    [[nodiscard]] std::span<const EntityId> levelParents(uint32_t depth) const noexcept {
        if (depth >= parents_.size()) {
            return {};
        }
        return parents_[depth];
    }

    [[nodiscard]] uint32_t depthOf(EntityId entity) const noexcept;

    /// Propagates LocalTransform -> WorldTransform across all depth levels.
    /// When jobSystem != nullptr, each depth level is processed in parallel (100% deterministic).
    void propagateTransforms(World& world, IJobSystem* jobSystem = nullptr);

    /// Generic parallel level-by-level traversal over all entities in the hierarchy.
    template <typename Fn>
    void forEachLevel(const World& world, IJobSystem* jobSystem, Fn&& fn) {
        sync(world);
        for (uint32_t depth = 0u; depth < levels_.size(); ++depth) {
            const auto& nodes = levels_[depth];
            if (nodes.empty()) {
                continue;
            }
            if (jobSystem != nullptr && jobSystem->workerCount() > 1u && nodes.size() >= 64u) {
                jobSystem->parallelFor(static_cast<uint32_t>(nodes.size()), 64u,
                                       [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
                                           for (uint32_t i = begin; i < end; ++i) {
                                               fn(nodes[i], depth);
                                           }
                                       });
            } else {
                for (EntityId e : nodes) {
                    fn(e, depth);
                }
            }
        }
    }

private:
    uint64_t cachedVersion_{0};
    std::vector<std::vector<EntityId>> levels_;
    std::vector<std::vector<EntityId>> parents_;
    std::vector<uint32_t> depths_;
};

} // namespace cyorbe
