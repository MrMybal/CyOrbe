#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Hash.h"
#include "cyorbe/storage/Archetype.h"

#include <cstdint>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace cyorbe {

struct QueryFilter {
    std::vector<ComponentId> withIds;
    std::vector<ComponentId> withoutIds;

    void canonicalize();
    [[nodiscard]] uint64_t hash() const noexcept;
    [[nodiscard]] bool matches(const Archetype& archetype) const noexcept;

    bool operator==(const QueryFilter& other) const noexcept {
        return withIds == other.withIds && withoutIds == other.withoutIds;
    }
};

struct QueryFilterHash {
    size_t operator()(const QueryFilter& f) const noexcept {
        return static_cast<size_t>(f.hash());
    }
};

/// Incremental cache of matching Archetypes per QueryFilter.
class QueryCache {
public:
    QueryCache() = default;

    /// Returns cached matching archetypes for `filter`, computing and caching on first sight.
    [[nodiscard]] const std::vector<Archetype*>& matchingArchetypes(
        const QueryFilter& filter,
        const std::vector<std::unique_ptr<Archetype>>& allArchetypes);

    /// Incrementally updates all existing cached queries when a new Archetype is created.
    void onArchetypeCreated(Archetype* archetype);

    void clear();

private:
    struct CacheEntry {
        QueryFilter filter;
        std::vector<Archetype*> archetypes;
    };

    mutable std::shared_mutex mutex_;
    std::unordered_map<QueryFilter, CacheEntry, QueryFilterHash> entries_;
};

} // namespace cyorbe
