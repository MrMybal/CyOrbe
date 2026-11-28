#include "cyorbe/core/Entity.h"

namespace cyorbe {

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
        alive_[idx] = 1u;
    } else {
        idx = static_cast<uint32_t>(generations_.size());
        generations_.push_back(1u);
        flags_.push_back(rawFlags);
        alive_.push_back(1u);
        gen = 1u;
    }

    ++aliveCount_;
    return EntityId::make(idx, gen, static_cast<EntityFlag>(rawFlags));
}

bool EntityPool::destroy(EntityId id) noexcept {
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
    generations_[idx] = nextGen;
    freeList_.push_back(idx);
    --aliveCount_;
    return true;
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
