#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"
#include "cyorbe/core/Hash.h"
#include "cyorbe/storage/Chunk.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace cyorbe {

/// Sorted list of ComponentIds (components, zero-byte tags, and relation pairs) identifying an Archetype.
struct ArchetypeSignature {
    std::vector<ComponentId> ids;
    uint64_t hash{kFnv1aOffsetBasis64};

    ArchetypeSignature() = default;
    explicit ArchetypeSignature(std::vector<ComponentId> componentIds);

    void recomputeHash() noexcept;
    [[nodiscard]] bool contains(ComponentId id) const noexcept;
    [[nodiscard]] ArchetypeSignature with(ComponentId id) const;
    [[nodiscard]] ArchetypeSignature without(ComponentId id) const;

    bool operator==(const ArchetypeSignature& other) const noexcept {
        return hash == other.hash && ids == other.ids;
    }
};

struct ArchetypeSignatureHash {
    size_t operator()(const ArchetypeSignature& sig) const noexcept {
        return static_cast<size_t>(sig.hash);
    }
};

/// Archetype holding 16 KB SoA Chunks for entities sharing the exact same ArchetypeSignature.
/// Supports O(1) graph edges for add/remove transitions and O(1) swap-with-last row removal.
class Archetype {
public:
    Archetype(uint32_t archetypeId, ArchetypeSignature signature, const ComponentRegistry& registry);

    Archetype(const Archetype&) = delete;
    Archetype& operator=(const Archetype&) = delete;

    [[nodiscard]] uint32_t id() const noexcept { return id_; }
    [[nodiscard]] const ArchetypeSignature& signature() const noexcept { return signature_; }
    [[nodiscard]] bool hasComponent(ComponentId compId) const noexcept { return signature_.contains(compId); }

    [[nodiscard]] uint32_t dataColumnCount() const noexcept {
        return static_cast<uint32_t>(dataColumns_.size());
    }
    [[nodiscard]] const TypeInfo* dataColumnInfo(uint32_t colIdx) const noexcept {
        return dataColumns_[colIdx];
    }
    [[nodiscard]] uint32_t columnOffset(uint32_t colIdx) const noexcept {
        return layout_.columnOffsets[colIdx];
    }
    /// Returns column index in [0, dataColumnCount), or UINT32_MAX if not a data column (e.g., tag or absent).
    [[nodiscard]] uint32_t findDataColumn(ComponentId compId) const noexcept;

    [[nodiscard]] uint32_t chunkCapacity() const noexcept { return layout_.capacity; }
    [[nodiscard]] size_t chunkAllocBytes() const noexcept { return layout_.allocBytes; }
    [[nodiscard]] uint32_t entityCount() const noexcept { return entityCount_; }
    [[nodiscard]] uint32_t chunkCount() const noexcept { return static_cast<uint32_t>(chunks_.size()); }

    [[nodiscard]] std::vector<Chunk>& chunks() noexcept { return chunks_; }
    [[nodiscard]] const std::vector<Chunk>& chunks() const noexcept { return chunks_; }

    /// Allocates a new uninitialized row for `entity`. Caller must construct all data columns!
    void allocateRow(EntityId entity, uint64_t tick, ChunkPool& pool,
                     uint32_t& outChunkIdx, uint32_t& outRowIdx);

    /// Destroys all data components at (chunkIdx, rowIdx) and patches hole with last row in O(1).
    /// Sets `outMovedEntity` to the entity that was moved into (chunkIdx, rowIdx), or EntityId::null().
    void destroyRow(uint32_t chunkIdx, uint32_t rowIdx, uint64_t tick, ChunkPool& pool,
                    EntityId& outMovedEntity) noexcept;

    /// Assumes data components at (chunkIdx, rowIdx) were ALREADY relocated/destroyed (e.g. during transition).
    /// Patches hole with last row in O(1) without double-destroying the vacated slot.
    void fillVacatedRow(uint32_t chunkIdx, uint32_t rowIdx, uint64_t tick, ChunkPool& pool,
                        EntityId& outMovedEntity) noexcept;

    /// Destroys every live component in every chunk and returns all chunks to `pool`.
    void destroyAll(ChunkPool& pool) noexcept;

    [[nodiscard]] void* componentPtr(uint32_t chunkIdx, uint32_t colIdx, uint32_t rowIdx) noexcept {
        const TypeInfo* info = dataColumns_[colIdx];
        return chunks_[chunkIdx].columnBase(layout_.columnOffsets[colIdx]) +
               static_cast<size_t>(rowIdx) * info->size;
    }

    [[nodiscard]] const void* componentPtr(uint32_t chunkIdx, uint32_t colIdx, uint32_t rowIdx) const noexcept {
        const TypeInfo* info = dataColumns_[colIdx];
        return chunks_[chunkIdx].columnBase(layout_.columnOffsets[colIdx]) +
               static_cast<size_t>(rowIdx) * info->size;
    }

    [[nodiscard]] void* columnPtr(uint32_t chunkIdx, uint32_t colIdx) noexcept {
        return chunks_[chunkIdx].columnBase(layout_.columnOffsets[colIdx]);
    }

    [[nodiscard]] const void* columnPtr(uint32_t chunkIdx, uint32_t colIdx) const noexcept {
        return chunks_[chunkIdx].columnBase(layout_.columnOffsets[colIdx]);
    }

    void markColumnModified(uint32_t chunkIdx, uint32_t colIdx, uint64_t tick) noexcept {
        chunks_[chunkIdx].columnModifiedTicks[colIdx] = tick;
    }

    [[nodiscard]] uint64_t columnModifiedTick(uint32_t chunkIdx, uint32_t colIdx) const noexcept {
        return chunks_[chunkIdx].columnModifiedTicks[colIdx];
    }

    // O(1) transition graph edges
    [[nodiscard]] Archetype* getAddEdge(ComponentId compId) const noexcept;
    void setAddEdge(ComponentId compId, Archetype* target);
    [[nodiscard]] Archetype* getRemoveEdge(ComponentId compId) const noexcept;
    void setRemoveEdge(ComponentId compId, Archetype* target);

private:
    uint32_t id_{0};
    ArchetypeSignature signature_;
    std::vector<const TypeInfo*> dataColumns_;
    std::unordered_map<ComponentId, uint32_t> componentToColumn_;
    ChunkLayout layout_;
    std::vector<Chunk> chunks_;
    uint32_t entityCount_{0};

    std::unordered_map<ComponentId, Archetype*> addEdges_;
    std::unordered_map<ComponentId, Archetype*> removeEdges_;
};

} // namespace cyorbe
