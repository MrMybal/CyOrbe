#include "diagnostics/Trace.h"
#include "cyorbe/query/Hierarchy.h"

#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <limits>

namespace cyorbe {

void Hierarchy::sync(const World& world) {
    const uint64_t ver = world.relations().hierarchyVersion();
    if (cachedVersion_ == ver && !levels_.empty()) {
        return;
    }
    rebuild(world);
}

void Hierarchy::rebuild(const World& world) {
    CYORBE_TRACE_SCOPE("CyOrbe.Hierarchy.Rebuild");
    levels_.clear();
    depths_.clear();
    cachedVersion_ = world.relations().hierarchyVersion();

    const uint32_t maxSlots = world.entitySlotCount();
    constexpr uint32_t kUnvisited = std::numeric_limits<uint32_t>::max();
    constexpr uint32_t kVisiting  = kUnvisited - 1u;
    depths_.assign(maxSlots, kUnvisited);

    // Collect all live entities that participate in transforms or ChildOf relations
    auto computeDepth = [&](auto&& self, EntityId e) -> uint32_t {
        if (!world.isAlive(e)) {
            return 0u;
        }
        const uint32_t idx = e.index();
        if (idx >= depths_.size()) {
            return 0u;
        }
        if (depths_[idx] != kUnvisited) {
            return depths_[idx] == kVisiting ? 0u : depths_[idx];
        }
        depths_[idx] = kVisiting; // Cycle guard

        const EntityId parent = world.parentOf(e);
        uint32_t d = 0u;
        if (parent.isValid() && world.isAlive(parent)) {
            d = self(self, parent) + 1u;
        }
        depths_[idx] = d;
        return d;
    };

    for (uint32_t idx = 0u; idx < maxSlots; ++idx) {
        const EntityId e = world.currentEntity(idx);
        if (!e.isValid()) {
            continue;
        }
        // Include entities that have LocalTransform or a ChildOf relation
        if (!world.has<LocalTransform>(e) && !world.parentOf(e).isValid() &&
            world.childrenOf(e).empty()) {
            continue;
        }
        const uint32_t d = computeDepth(computeDepth, e);
        if (d >= levels_.size()) {
            levels_.resize(static_cast<size_t>(d) + 1u);
        }
        levels_[d].push_back(e);
    }

    // Entities are already added in ascending EntityId::index() order -> strictly canonical & deterministic!
}

uint32_t Hierarchy::depthOf(EntityId entity) const noexcept {
    if (!entity.isValid()) {
        return 0u;
    }
    const uint32_t idx = entity.index();
    if (idx >= depths_.size()) {
        return 0u;
    }
    return depths_[idx] >= std::numeric_limits<uint32_t>::max() - 1u ? 0u : depths_[idx];
}

void Hierarchy::propagateTransforms(World& world, IJobSystem* jobSystem) {
    CYORBE_TRACE_SCOPE("CyOrbe.Hierarchy.Propagate");
    sync(world);
    CYORBE_TRACE_VALUE(trace::HierarchyLevels, levels_.size());
    if (levels_.empty()) {
        return;
    }

    // Pre-resolve direct raw component pointers for each entity in a level so parallel workers
    // perform zero structural mutations and zero hash lookups.
    const ComponentId localCid = world.registry().idOf<LocalTransform>();
    const ComponentId worldCid = world.registry().idOf<WorldTransform>();

    // Level 0: roots (LocalTransform -> WorldTransform)
    {
        const auto& roots = levels_[0];
        auto processRoots = [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
            for (uint32_t i = begin; i < end; ++i) {
                const EntityId e = roots[i];
                const auto* local = static_cast<const LocalTransform*>(world.getRaw(e, localCid));
                auto* wt = static_cast<WorldTransform*>(world.getMutRawNoOverride(e, worldCid));
                if (local != nullptr && wt != nullptr) {
                    *wt = WorldTransform{*local}; // a root's local transform is its world transform
                }
            }
        };

        if (jobSystem != nullptr && jobSystem->workerCount() > 1u && roots.size() >= 64u) {
            jobSystem->parallelFor(static_cast<uint32_t>(roots.size()), 64u, processRoots);
        } else {
            processRoots(0u, static_cast<uint32_t>(roots.size()), 0u);
        }
    }

    // Levels 1..maxDepth: parents at depth-1 are completely finalized and read-only!
    for (uint32_t depth = 1u; depth < levels_.size(); ++depth) {
        const auto& nodes = levels_[depth];
        if (nodes.empty()) {
            continue;
        }

        auto processLevel = [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
            for (uint32_t i = begin; i < end; ++i) {
                const EntityId e = nodes[i];
                const auto* local = static_cast<const LocalTransform*>(world.getRaw(e, localCid));
                auto* wt = static_cast<WorldTransform*>(world.getMutRawNoOverride(e, worldCid));
                if (local == nullptr || wt == nullptr) {
                    continue;
                }

                const EntityId parent = world.parentOf(e);
                const auto* parentWt = parent.isValid()
                                           ? static_cast<const WorldTransform*>(world.getRaw(parent, worldCid))
                                           : nullptr;
                if (parentWt != nullptr) {
                    *wt = WorldTransform{*parentWt * *local}; // cyskalyr::DTransform: applies local first
                } else {
                    *wt = WorldTransform{*local};
                }
            }
        };

        if (jobSystem != nullptr && jobSystem->workerCount() > 1u && nodes.size() >= 64u) {
            jobSystem->parallelFor(static_cast<uint32_t>(nodes.size()), 64u, processLevel);
        } else {
            processLevel(0u, static_cast<uint32_t>(nodes.size()), 0u);
        }
    }
}

} // namespace cyorbe
