#include "cyorbe/core/Entity.h"

#include <algorithm>
#include <iterator>

namespace cyorbe {

namespace {
constexpr uint8_t kAlive = 1u;
constexpr uint8_t kBeingDestroyed = 2u; // alive all the same
} // namespace

void EntityPool::reserve(uint32_t capacity) {
    generations_.reserve(capacity);
    flags_.reserve(capacity);
    alive_.reserve(capacity);
    freeList_.reserve(capacity / 4u + 16u);
}

void EntityPool::clear() {
    generations_.clear();
    flags_.clear();
    alive_.clear();
    freeList_.clear();
    resumedGenerations_.clear();
    aliveCount_ = 0;
}

EntityId EntityPool::create(EntityFlag flags) {
    const uint16_t rawFlags = static_cast<uint16_t>(flags) & static_cast<uint16_t>(EntityFlag::AllMask);
    uint32_t idx = 0;
    uint32_t gen = 1;

    if (!freeList_.empty()) {
        idx = freeList_.back();
        freeList_.pop_back();
        gen = generations_[idx];
        flags_[idx] = rawFlags;
        alive_[idx] = kAlive;
    } else {
        idx = static_cast<uint32_t>(generations_.size());
        generations_.push_back(1u);
        flags_.push_back(rawFlags);
        alive_.push_back(kAlive);
        gen = 1u;
    }

    ++aliveCount_;
    return EntityId::make(idx, gen, static_cast<EntityFlag>(rawFlags));
}

EntityId EntityPool::createAt(EntityId id) {
    const uint32_t idx = id.index();
    if (!id.isValid() || isIndexAlive(idx)) {
        return EntityId::null();
    }
    if (idx < generations_.size()) {
        // Most often among the last ones freed.
        const auto it = std::find(freeList_.rbegin(), freeList_.rend(), idx);
        freeList_.erase(std::next(it).base());
        if (generations_[idx] != id.generation()) {
            resumedGenerations_[idx] = generations_[idx];
        }
    } else {
        // A pool that was cleared since: the places before this one are free.
        const uint32_t first = static_cast<uint32_t>(generations_.size());
        generations_.resize(static_cast<size_t>(idx) + 1u, 1u);
        flags_.resize(generations_.size(), uint16_t{0});
        alive_.resize(generations_.size(), uint8_t{0});
        for (uint32_t i = idx; i > first; --i) {
            freeList_.push_back(i - 1u);
        }
    }
    const uint16_t rawFlags = static_cast<uint16_t>(id.flags());
    generations_[idx] = id.generation();
    flags_[idx] = rawFlags;
    alive_[idx] = kAlive;
    ++aliveCount_;
    return EntityId::make(idx, id.generation(), static_cast<EntityFlag>(rawFlags));
}

bool EntityPool::destroy(EntityId id) {
    if (!isAlive(id)) {
        return false;
    }

    const uint32_t idx = id.index();
    alive_[idx] = 0u;
    flags_[idx] = 0u;

    uint32_t nextGen = (generations_[idx] + 1u) & static_cast<uint32_t>(EntityId::kGenerationMask);
    if (nextGen == 0u) {
        nextGen = 1u; // Never allow generation 0 so EntityId::null() stays unambiguous
    }
    if (!resumedGenerations_.empty()) {
        if (const auto it = resumedGenerations_.find(idx); it != resumedGenerations_.end()) {
            nextGen = it->second;
            resumedGenerations_.erase(it);
        }
    }
    generations_[idx] = nextGen;
    freeList_.push_back(idx);
    --aliveCount_;
    return true;
}

bool EntityPool::beginDestroy(EntityId id) noexcept {
    if (!isAlive(id) || alive_[id.index()] == kBeingDestroyed) {
        return false;
    }
    alive_[id.index()] = kBeingDestroyed;
    return true;
}

void EntityPool::endDestroy(EntityId id) noexcept {
    if (isAlive(id)) {
        alive_[id.index()] = kAlive;
    }
}

bool EntityPool::isBeingDestroyed(EntityId id) const noexcept {
    return isAlive(id) && alive_[id.index()] == kBeingDestroyed;
}

bool EntityPool::isAlive(EntityId id) const noexcept {
    if (!id.isValid()) {
        return false;
    }
    const uint32_t idx = id.index();
    if (idx >= generations_.size()) {
        return false;
    }
    return alive_[idx] != 0u && generations_[idx] == id.generation();
}

bool EntityPool::isIndexAlive(uint32_t index) const noexcept {
    return index < alive_.size() && alive_[index] != 0u;
}

EntityId EntityPool::currentEntity(uint32_t index) const noexcept {
    if (index >= alive_.size() || alive_[index] == 0u) {
        return EntityId::null();
    }
    return EntityId::make(index, generations_[index], static_cast<EntityFlag>(flags_[index]));
}

EntityFlag EntityPool::getFlags(EntityId id) const noexcept {
    if (!isAlive(id)) {
        return EntityFlag::None;
    }
    return static_cast<EntityFlag>(flags_[id.index()]);
}

bool EntityPool::setFlag(EntityId id, EntityFlag flag) noexcept {
    if (!isAlive(id)) {
        return false;
    }
    const uint16_t raw = static_cast<uint16_t>(flag) & static_cast<uint16_t>(EntityFlag::AllMask);
    flags_[id.index()] = static_cast<uint16_t>(flags_[id.index()] | raw);
    return true;
}

bool EntityPool::clearFlag(EntityId id, EntityFlag flag) noexcept {
    if (!isAlive(id)) {
        return false;
    }
    const uint16_t raw = static_cast<uint16_t>(flag) & static_cast<uint16_t>(EntityFlag::AllMask);
    flags_[id.index()] = static_cast<uint16_t>(flags_[id.index()] & (~raw));
    return true;
}

} // namespace cyorbe
