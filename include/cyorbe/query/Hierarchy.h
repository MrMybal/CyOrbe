#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/JobSystem.h"

#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace cyorbe {

class World;

/// Double-precision Large World Coordinates (LWC) 3D vector.
struct Double3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};

    constexpr bool operator==(const Double3&) const noexcept = default;
};

/// Double-precision unit quaternion (x, y, z, w).
struct Quat {
    double x{0.0};
    double y{0.0};
    double z{0.0};
    double w{1.0};

    constexpr bool operator==(const Quat&) const noexcept = default;
};

/// Standard LWC local transform component.
struct LocalTransform {
    Double3 position{0.0, 0.0, 0.0};
    Quat rotation{0.0, 0.0, 0.0, 1.0};
    Double3 scale{1.0, 1.0, 1.0};
};

/// Standard LWC propagated world transform component.
struct WorldTransform {
    Double3 position{0.0, 0.0, 0.0};
    Quat rotation{0.0, 0.0, 0.0, 1.0};
    Double3 scale{1.0, 1.0, 1.0};
};

template <>
struct ComponentTraits<LocalTransform> {
    static constexpr std::string_view kCustomName = "cyorbe.LocalTransform";
};

template <>
struct ComponentTraits<WorldTransform> {
    static constexpr std::string_view kCustomName = "cyorbe.WorldTransform";
};

/// Deterministic quaternion multiplication.
[[nodiscard]] inline Quat quatMul(const Quat& a, const Quat& b) noexcept {
    return Quat{
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
}

/// Deterministic vector rotation by unit quaternion.
[[nodiscard]] inline Double3 quatRotate(const Quat& q, const Double3& v) noexcept {
    const double tx = 2.0 * (q.y * v.z - q.z * v.y);
    const double ty = 2.0 * (q.z * v.x - q.x * v.z);
    const double tz = 2.0 * (q.x * v.y - q.y * v.x);
    return Double3{
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx)
    };
}

/// Composes parent WorldTransform with child LocalTransform in LWC double precision.
[[nodiscard]] inline WorldTransform composeTransform(const WorldTransform& parent,
                                                     const LocalTransform& local) noexcept {
    const Double3 scaled{
        local.position.x * parent.scale.x,
        local.position.y * parent.scale.y,
        local.position.z * parent.scale.z
    };
    const Double3 rotated = quatRotate(parent.rotation, scaled);
    return WorldTransform{
        Double3{parent.position.x + rotated.x, parent.position.y + rotated.y, parent.position.z + rotated.z},
        quatMul(parent.rotation, local.rotation),
        Double3{parent.scale.x * local.scale.x, parent.scale.y * local.scale.y, parent.scale.z * local.scale.z}
    };
}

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
    std::vector<uint32_t> depths_;
};

} // namespace cyorbe
