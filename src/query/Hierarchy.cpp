#include "diagnostics/Trace.h"
#include "cyorbe/query/Hierarchy.h"

#include "cyorbe/storage/Relations.h"
#include "cyorbe/world/World.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace cyorbe {

namespace {

// A world transform is written, and its column marked as modified, only when its value changes.
// Every chunk used to be marked at every step, so a query on Changed<WorldTransform> saw the whole
// world as moving. The comparison is on the bits (a transform is ten doubles with no padding), so
// that what is stored is exactly what a fresh computation gives.
static_assert(sizeof(WorldTransform) == 10u * sizeof(double));

[[nodiscard]] inline bool sameBits(const WorldTransform& a, const WorldTransform& b) noexcept {
    return std::memcmp(&a, &b, sizeof(WorldTransform)) == 0;
}

} // namespace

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
    parents_.clear();
    depths_.clear();
    cachedVersion_ = world.relations().hierarchyVersion();

    const uint32_t maxSlots = world.entitySlotCount();
    constexpr uint32_t kUnvisited = std::numeric_limits<uint32_t>::max();
    constexpr uint32_t kVisiting  = kUnvisited - 1u;
    depths_.assign(maxSlots, kUnvisited);

    // Collect all live entities that participate in transforms or ChildOf relations
    std::vector<uint32_t> path; // the slots from an entity up to the first one whose depth is known
    auto computeDepth = [&](EntityId entity) -> uint32_t {
        path.clear();
        uint32_t depth = 0u; // of the last slot of the path
        for (EntityId e = entity; e.isValid() && world.isAlive(e); e = world.parentOf(e)) {
            const uint32_t known = depths_[e.index()];
            if (known != kUnvisited) {
                depth = known == kVisiting ? 0u : known + 1u; // kVisiting: a cycle, which addRelation refuses
                break;
            }
            depths_[e.index()] = kVisiting;
            path.push_back(e.index());
        }
        for (size_t i = path.size(); i > 0u; --i) {
            depths_[path[i - 1u]] = depth++;
        }
        return depths_[entity.index()];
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
        const uint32_t d = computeDepth(e);
        if (d >= levels_.size()) {
            levels_.resize(static_cast<size_t>(d) + 1u);
            parents_.resize(static_cast<size_t>(d) + 1u);
        }
        levels_[d].push_back(e);
        parents_[d].push_back(d == 0u ? EntityId::null() : world.parentOf(e));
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
    // Pre-resolve direct raw component pointers for each entity in a level so parallel workers
    // perform zero structural mutations and zero hash lookups.
    const ComponentId localCid = world.registry().idOf<LocalTransform>();
    const ComponentId worldCid = world.registry().idOf<WorldTransform>();

    // Roots (LocalTransform -> WorldTransform).
    //
    // The roots are found in the chunks, not in levels_[0]. levels_ is rebuilt only when
    // a ChildOf edge changes, so an entity created since then was in no level and never received
    // its world transform (found by the engine's save test: a world loaded back, whose levels
    // had just been rebuilt, moved entities that the running world left at the origin). Every
    // entity that is a child is in depths_ with a depth of 1 or more, because becoming or
    // ceasing to be a child changes the version; whatever is not is a root. Reading the columns
    // chunk by chunk also removes two lookups per root.
    {
        struct RootChunk {
            Archetype* archetype;
            uint32_t chunk;
            uint32_t localColumn;
            uint32_t worldColumn;
        };
        std::vector<RootChunk> chunks;
        uint64_t rootRows = 0u;
        for (const auto& archetype : world.archetypes()) {
            const uint32_t localColumn = archetype->findDataColumn(localCid);
            const uint32_t worldColumn = archetype->findDataColumn(worldCid);
            if (localColumn == UINT32_MAX || worldColumn == UINT32_MAX) {
                continue;
            }
            for (uint32_t c = 0u; c < archetype->chunkCount(); ++c) {
                if (archetype->chunks()[c].count != 0u) {
                    chunks.push_back(RootChunk{archetype.get(), c, localColumn, worldColumn});
                    rootRows += archetype->chunks()[c].count;
                }
            }
        }
        const uint64_t tick = world.currentTick();
        constexpr uint32_t kNoDepth = std::numeric_limits<uint32_t>::max() - 1u; // kVisiting and above
        auto processRoots = [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
            for (uint32_t i = begin; i < end; ++i) {
                const RootChunk& rc = chunks[i];
                const Chunk& chunk = rc.archetype->chunks()[rc.chunk];
                const EntityId* entities = chunk.entities();
                const auto* local = static_cast<const LocalTransform*>(rc.archetype->columnPtr(rc.chunk, rc.localColumn));
                auto* wt = static_cast<WorldTransform*>(rc.archetype->columnPtr(rc.chunk, rc.worldColumn));
                bool changed = false;
                for (uint32_t row = 0u; row < chunk.count; ++row) {
                    const uint32_t idx = entities[row].index();
                    if (idx < depths_.size() && depths_[idx] != 0u && depths_[idx] < kNoDepth) {
                        continue; // a child: its level writes it
                    }
                    const WorldTransform next{local[row]}; // a root's local transform is its world transform
                    if (!sameBits(wt[row], next)) {
                        wt[row] = next;
                        changed = true;
                    }
                }
                if (changed) {
                    rc.archetype->markColumnModified(rc.chunk, rc.worldColumn, tick); // one worker per chunk
                }
            }
        };

        const uint32_t chunkCount = static_cast<uint32_t>(chunks.size());
        if (jobSystem != nullptr && jobSystem->workerCount() > 1u && rootRows >= 4096u) {
            // Batches of about a thousand rows, however full the chunks are.
            const uint32_t grain = std::max<uint32_t>(1u, static_cast<uint32_t>(uint64_t{chunkCount} * 1024u / rootRows));
            jobSystem->parallelFor(chunkCount, grain, processRoots);
        } else {
            processRoots(0u, chunkCount, 0u);
        }
    }

    // Levels 1..maxDepth: parents at depth-1 are completely finalized and read-only!
    //
    // A child and its parent are reached through their location (an array indexed by the
    // entity) and a table of the two transform columns of each archetype, built once here. The
    // parent comes from the list recorded at the last rebuild (any change of a ChildOf edge
    // rebuilds). Before, each child cost a lookup in the relation store and three in
    // per-archetype hash maps: it was the first cost of a step on large worlds.
    if (levels_.size() <= 1u) {
        return;
    }
    struct Columns {
        uint32_t local{UINT32_MAX};
        uint32_t world{UINT32_MAX};
    };
    std::vector<Columns> columns(world.archetypes().size());
    for (const auto& archetype : world.archetypes()) {
        if (archetype->id() < columns.size()) {
            columns[archetype->id()] = Columns{archetype->findDataColumn(localCid), archetype->findDataColumn(worldCid)};
        }
    }
    const uint64_t tick = world.currentTick();
    // One byte per node of the level, set by the worker that changed it. The columns are marked
    // afterwards on this thread: two workers on two rows of one chunk used to write the same tick
    // word at the same time.
    std::vector<uint8_t> moved;

    for (uint32_t depth = 1u; depth < levels_.size(); ++depth) {
        const auto& nodes = levels_[depth];
        const auto& parents = parents_[depth];
        if (nodes.empty()) {
            continue;
        }
        moved.assign(nodes.size(), uint8_t{0});

        auto processLevel = [&](uint32_t begin, uint32_t end, uint32_t /*workerIdx*/) {
            for (uint32_t i = begin; i < end; ++i) {
                const EntityLocation loc = world.entityLocation(nodes[i]);
                if (!loc.isValid() || loc.archetype->id() >= columns.size()) {
                    continue;
                }
                const Columns cols = columns[loc.archetype->id()];
                if (cols.local == UINT32_MAX || cols.world == UINT32_MAX) {
                    continue;
                }
                const auto* local = static_cast<const LocalTransform*>(
                    loc.archetype->componentPtr(loc.chunkIndex, cols.local, loc.rowIndex));
                auto* wt = static_cast<WorldTransform*>(
                    loc.archetype->componentPtr(loc.chunkIndex, cols.world, loc.rowIndex));

                const WorldTransform* parentWt = nullptr;
                const EntityLocation parentLoc = world.entityLocation(parents[i]);
                if (parentLoc.isValid() && parentLoc.archetype->id() < columns.size()) {
                    const uint32_t parentColumn = columns[parentLoc.archetype->id()].world;
                    if (parentColumn != UINT32_MAX) {
                        parentWt = static_cast<const WorldTransform*>(
                            parentLoc.archetype->componentPtr(parentLoc.chunkIndex, parentColumn, parentLoc.rowIndex));
                    }
                }
                // cyskalyr::DTransform: applies local first
                const WorldTransform next = parentWt != nullptr ? WorldTransform{*parentWt * *local}
                                                                : WorldTransform{*local};
                if (!sameBits(*wt, next)) {
                    *wt = next;
                    moved[i] = uint8_t{1};
                }
            }
        };

        if (jobSystem != nullptr && jobSystem->workerCount() > 1u && nodes.size() >= 1024u) {
            jobSystem->parallelFor(static_cast<uint32_t>(nodes.size()), 256u, processLevel);
        } else {
            processLevel(0u, static_cast<uint32_t>(nodes.size()), 0u);
        }

        for (size_t i = 0u; i < nodes.size(); ++i) {
            if (moved[i] == 0u) {
                continue;
            }
            const EntityLocation loc = world.entityLocation(nodes[i]);
            const uint32_t column = columns[loc.archetype->id()].world; // checked by the worker
            if (loc.archetype->columnModifiedTick(loc.chunkIndex, column) != tick) {
                loc.archetype->markColumnModified(loc.chunkIndex, column, tick);
            }
        }
    }
}

} // namespace cyorbe
