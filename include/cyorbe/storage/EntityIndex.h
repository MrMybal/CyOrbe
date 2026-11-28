#pragma once

#include "cyorbe/core/Entity.h"

#include <cstdint>
#include <vector>

namespace cyorbe {

class Archetype;

struct EntityLocation {
    Archetype* archetype{nullptr};
    uint32_t chunkIndex{0};
    uint32_t rowIndex{0};

    [[nodiscard]] bool isValid() const noexcept { return archetype != nullptr; }
};

/// O(1) dense lookup mapping EntityId::index() -> (Archetype*, chunkIndex, rowIndex).
class EntityIndex {
public:
    EntityIndex() = default;

    void reserve(uint32_t capacity) { locations_.reserve(capacity); }
    void clear() { locations_.clear(); }

    void set(EntityId id, EntityLocation loc) {
        const uint32_t idx = id.index();
        if (idx >= locations_.size()) {
            locations_.resize(static_cast<size_t>(idx) + 1u);
        }
        locations_[idx] = loc;
    }

    void remove(EntityId id) noexcept {
        const uint32_t idx = id.index();
        if (idx < locations_.size()) {
            locations_[idx] = EntityLocation{};
        }
    }

    [[nodiscard]] EntityLocation get(EntityId id) const noexcept {
        const uint32_t idx = id.index();
        if (idx >= locations_.size()) {
            return EntityLocation{};
        }
        return locations_[idx];
    }

private:
    std::vector<EntityLocation> locations_;
};

} // namespace cyorbe
