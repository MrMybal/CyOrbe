#include "cyorbe/storage/Archetype.h"

#include <algorithm>
#include <cassert>

namespace cyorbe {

ArchetypeSignature::ArchetypeSignature(std::vector<ComponentId> componentIds)
    : ids(std::move(componentIds)) {
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    recomputeHash();
}

void ArchetypeSignature::recomputeHash() noexcept {
    uint64_t h = kFnv1aOffsetBasis64;
    for (ComponentId id : ids) {
        h = hashCombine64(h, id);
    }
    hash = h;
}

bool ArchetypeSignature::contains(ComponentId id) const noexcept {
    return std::binary_search(ids.begin(), ids.end(), id);
}

ArchetypeSignature ArchetypeSignature::with(ComponentId id) const {
    if (contains(id)) {
        return *this;
    }
    std::vector<ComponentId> next;
    next.reserve(ids.size() + 1u);
    auto it = std::lower_bound(ids.begin(), ids.end(), id);
    next.insert(next.end(), ids.begin(), it);
    next.push_back(id);
    next.insert(next.end(), it, ids.end());
    ArchetypeSignature sig;
    sig.ids = std::move(next);
    sig.recomputeHash();
    return sig;
}

ArchetypeSignature ArchetypeSignature::without(ComponentId id) const {
    auto it = std::lower_bound(ids.begin(), ids.end(), id);
    if (it == ids.end() || *it != id) {
        return *this;
    }
    std::vector<ComponentId> next;
    next.reserve(ids.size() - 1u);
    next.insert(next.end(), ids.begin(), it);
    next.insert(next.end(), it + 1, ids.end());
    ArchetypeSignature sig;
    sig.ids = std::move(next);
    sig.recomputeHash();
    return sig;
}

Archetype::Archetype(uint32_t archetypeId, ArchetypeSignature signature, const ComponentRegistry& registry)
    : id_(archetypeId), signature_(std::move(signature)) {
    for (ComponentId cid : signature_.ids) {
        const TypeInfo* info = registry.find(cid);
        if (info != nullptr && !info->isTag && info->size > 0u) {
            const uint32_t colIdx = static_cast<uint32_t>(dataColumns_.size());
            dataColumns_.push_back(info);
            componentToColumn_.emplace(cid, colIdx);
        }
    }
    layout_ = computeChunkLayout(dataColumns_);
}

uint32_t Archetype::findDataColumn(ComponentId compId) const noexcept {
    if (auto it = componentToColumn_.find(compId); it != componentToColumn_.end()) {
        return it->second;
    }
    return UINT32_MAX;
}

void Archetype::allocateRow(EntityId entity, uint64_t tick, ChunkPool& pool,
                            uint32_t& outChunkIdx, uint32_t& outRowIdx) {
    if (chunks_.empty() || chunks_.back().isFull()) {
        Chunk chunk{};
        chunk.data = pool.acquire(layout_.allocBytes);
        chunk.allocatedBytes = layout_.allocBytes;
        chunk.count = 0u;
        chunk.capacity = layout_.capacity;
        chunk.structureModifiedTick = tick;
        chunk.columnModifiedTicks.assign(dataColumns_.size(), tick);
        chunks_.push_back(std::move(chunk));
    }

    outChunkIdx = static_cast<uint32_t>(chunks_.size() - 1u);
    Chunk& chunk = chunks_[outChunkIdx];
    outRowIdx = chunk.count;
    chunk.entities()[outRowIdx] = entity;
    ++chunk.count;
    chunk.structureModifiedTick = tick;
    ++entityCount_;
}

void Archetype::destroyRow(uint32_t chunkIdx, uint32_t rowIdx, uint64_t tick, ChunkPool& pool,
                           EntityId& outMovedEntity) noexcept {
    assert(chunkIdx < chunks_.size());
    assert(rowIdx < chunks_[chunkIdx].count);

    // Destroy all live components at (chunkIdx, rowIdx)
    for (uint32_t col = 0u; col < dataColumns_.size(); ++col) {
        const TypeInfo* info = dataColumns_[col];
        void* dst = componentPtr(chunkIdx, col, rowIdx);
        info->destroyAt(dst);
    }

    fillVacatedRow(chunkIdx, rowIdx, tick, pool, outMovedEntity);
}

void Archetype::fillVacatedRow(uint32_t chunkIdx, uint32_t rowIdx, uint64_t tick, ChunkPool& pool,
                               EntityId& outMovedEntity) noexcept {
    assert(chunkIdx < chunks_.size());
    assert(!chunks_.empty());

    const uint32_t lastChunkIdx = static_cast<uint32_t>(chunks_.size() - 1u);
    Chunk& lastChunk = chunks_[lastChunkIdx];
    assert(lastChunk.count > 0u);
    const uint32_t lastRowIdx = lastChunk.count - 1u;

    outMovedEntity = EntityId::null();

    if (chunkIdx != lastChunkIdx || rowIdx != lastRowIdx) {
        // Relocate lastRow into vacated (chunkIdx, rowIdx)
        Chunk& dstChunk = chunks_[chunkIdx];
        outMovedEntity = lastChunk.entities()[lastRowIdx];
        dstChunk.entities()[rowIdx] = outMovedEntity;

        for (uint32_t col = 0u; col < dataColumns_.size(); ++col) {
            const TypeInfo* info = dataColumns_[col];
            void* dst = componentPtr(chunkIdx, col, rowIdx);
            void* src = componentPtr(lastChunkIdx, col, lastRowIdx);
            info->relocateAt(dst, src);
            // Preserve change visibility if the relocated row came from a fresher chunk
            if (lastChunk.columnModifiedTicks[col] > dstChunk.columnModifiedTicks[col]) {
                dstChunk.columnModifiedTicks[col] = lastChunk.columnModifiedTicks[col];
            }
        }
        dstChunk.structureModifiedTick = tick;
    }

    --lastChunk.count;
    lastChunk.structureModifiedTick = tick;
    --entityCount_;

    if (lastChunk.count == 0u) {
        pool.release(lastChunk.data, lastChunk.allocatedBytes);
        chunks_.pop_back();
    }
}

void Archetype::destroyAll(ChunkPool& pool) noexcept {
    for (uint32_t c = 0u; c < chunks_.size(); ++c) {
        Chunk& chunk = chunks_[c];
        for (uint32_t col = 0u; col < dataColumns_.size(); ++col) {
            const TypeInfo* info = dataColumns_[col];
            if (!info->isTriviallyDestructible) {
                for (uint32_t row = 0u; row < chunk.count; ++row) {
                    info->destroyAt(componentPtr(c, col, row));
                }
            }
        }
        pool.release(chunk.data, chunk.allocatedBytes);
    }
    chunks_.clear();
    entityCount_ = 0u;
}

Archetype* Archetype::getAddEdge(ComponentId compId) const noexcept {
    if (auto it = addEdges_.find(compId); it != addEdges_.end()) {
        return it->second;
    }
    return nullptr;
}

void Archetype::setAddEdge(ComponentId compId, Archetype* target) {
    addEdges_[compId] = target;
}

Archetype* Archetype::getRemoveEdge(ComponentId compId) const noexcept {
    if (auto it = removeEdges_.find(compId); it != removeEdges_.end()) {
        return it->second;
    }
    return nullptr;
}

void Archetype::setRemoveEdge(ComponentId compId, Archetype* target) {
    removeEdges_[compId] = target;
}

} // namespace cyorbe
