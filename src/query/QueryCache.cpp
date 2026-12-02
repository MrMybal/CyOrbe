#include "diagnostics/Trace.h"
#include "cyorbe/query/QueryCache.h"

#include <algorithm>
#include <mutex>

namespace cyorbe {

void QueryFilter::canonicalize() {
    std::sort(withIds.begin(), withIds.end());
    withIds.erase(std::unique(withIds.begin(), withIds.end()), withIds.end());
    std::sort(withoutIds.begin(), withoutIds.end());
    withoutIds.erase(std::unique(withoutIds.begin(), withoutIds.end()), withoutIds.end());
}

uint64_t QueryFilter::hash() const noexcept {
    uint64_t h = kFnv1aOffsetBasis64;
    for (ComponentId id : withIds) {
        h = hashCombine64(h, id);
    }
    h = hashCombine64(h, 0xA5A5A5A55A5A5A5AULL);
    for (ComponentId id : withoutIds) {
        h = hashCombine64(h, id);
    }
    return h;
}

bool QueryFilter::matches(const Archetype& archetype) const noexcept {
    for (ComponentId id : withIds) {
        if (!archetype.hasComponent(id)) {
            return false;
        }
    }
    for (ComponentId id : withoutIds) {
        if (archetype.hasComponent(id)) {
            return false;
        }
    }
    return true;
}

const std::vector<Archetype*>& QueryCache::matchingArchetypes(
    const QueryFilter& filter,
    const std::vector<std::unique_ptr<Archetype>>& allArchetypes) {
    CYORBE_TRACE_SCOPE("CyOrbe.Query.MatchArchetypes");
    {
        std::shared_lock<std::shared_mutex> readLock(mutex_);
        if (auto it = entries_.find(filter); it != entries_.end()) {
            return it->second.archetypes;
        }
    }

    std::unique_lock<std::shared_mutex> writeLock(mutex_);
    if (auto it = entries_.find(filter); it != entries_.end()) {
        return it->second.archetypes;
    }

    CacheEntry entry{};
    entry.filter = filter;
    for (const auto& arch : allArchetypes) {
        if (filter.matches(*arch)) {
            entry.archetypes.push_back(arch.get());
        }
    }

    auto [it, inserted] = entries_.emplace(filter, std::move(entry));
    return it->second.archetypes;
}

void QueryCache::onArchetypeCreated(Archetype* archetype) {
    if (archetype == nullptr) {
        return;
    }
    std::unique_lock<std::shared_mutex> writeLock(mutex_);
    for (auto& [key, entry] : entries_) {
        if (entry.filter.matches(*archetype)) {
            entry.archetypes.push_back(archetype);
        }
    }
}

void QueryCache::clear() {
    std::unique_lock<std::shared_mutex> writeLock(mutex_);
    entries_.clear();
}

} // namespace cyorbe
