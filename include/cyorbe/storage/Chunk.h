#pragma once

#include "cyorbe/core/Component.h"
#include "cyorbe/core/Entity.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace cyorbe {

inline constexpr size_t kChunkSizeBytes = 16384u; // 16 KB SoA chunks
inline constexpr size_t kChunkAlignment = 64u;    // 64-byte SIMD / cache-line alignment

[[nodiscard]] constexpr size_t alignUp(size_t value, size_t alignment) noexcept {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

/// Reusable pool of 64-byte aligned 16 KB chunk blocks (zero allocations on steady-state loop).
class ChunkPool {
public:
    ChunkPool() = default;
    ~ChunkPool();

    ChunkPool(const ChunkPool&) = delete;
    ChunkPool& operator=(const ChunkPool&) = delete;

    [[nodiscard]] std::byte* acquire(size_t bytes = kChunkSizeBytes);
    void release(std::byte* ptr, size_t bytes = kChunkSizeBytes) noexcept;

    void shrinkToFit();

    [[nodiscard]] size_t pooledCount() const noexcept { return freeBlocks_.size(); }
    [[nodiscard]] size_t totalAllocatedBlocks() const noexcept { return totalAllocated_; }

private:
    std::vector<std::byte*> freeBlocks_;
    size_t totalAllocated_{0};
};

/// Single 16 KB 64-byte aligned SoA chunk inside an Archetype.
/// Column 0 (offset 0) stores EntityId[capacity].
/// Data component columns start at precomputed 64-byte aligned offsets.
/// Zero-byte tags occupy zero bytes and no columns.
struct Chunk {
    std::byte* data{nullptr};
    size_t allocatedBytes{kChunkSizeBytes};
    uint32_t count{0};
    uint32_t capacity{0};
    uint64_t structureModifiedTick{0};
    std::vector<uint64_t> columnModifiedTicks;

    [[nodiscard]] EntityId* entities() noexcept {
        return reinterpret_cast<EntityId*>(data);
    }

    [[nodiscard]] const EntityId* entities() const noexcept {
        return reinterpret_cast<const EntityId*>(data);
    }

    [[nodiscard]] std::byte* columnBase(uint32_t byteOffset) noexcept {
        return data + byteOffset;
    }

    [[nodiscard]] const std::byte* columnBase(uint32_t byteOffset) const noexcept {
        return data + byteOffset;
    }

    [[nodiscard]] bool isFull() const noexcept { return count >= capacity; }
    [[nodiscard]] bool isEmpty() const noexcept { return count == 0u; }
};

/// Layout computed once per Archetype to guarantee 64-byte alignment on every SoA column.
struct ChunkLayout {
    uint32_t capacity{0};
    size_t allocBytes{kChunkSizeBytes};
    std::vector<uint32_t> columnOffsets; // Byte offsets (each a multiple of 64)
};

[[nodiscard]] ChunkLayout computeChunkLayout(std::span<const TypeInfo* const> dataColumns);

} // namespace cyorbe
