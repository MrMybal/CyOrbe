#include "cyorbe/storage/Chunk.h"

#include <new>

namespace cyorbe {

ChunkPool::~ChunkPool() {
    shrinkToFit();
}

std::byte* ChunkPool::acquire(size_t bytes) {
    if (bytes == kChunkSizeBytes && !freeBlocks_.empty()) {
        std::byte* ptr = freeBlocks_.back();
        freeBlocks_.pop_back();
        return ptr;
    }
    ++totalAllocated_;
    return static_cast<std::byte*>(::operator new(bytes, std::align_val_t{kChunkAlignment}));
}

void ChunkPool::release(std::byte* ptr, size_t bytes) noexcept {
    if (ptr == nullptr) {
        return;
    }
    if (bytes == kChunkSizeBytes) {
        freeBlocks_.push_back(ptr);
    } else {
        ::operator delete(ptr, std::align_val_t{kChunkAlignment});
    }
}

void ChunkPool::shrinkToFit() {
    for (std::byte* ptr : freeBlocks_) {
        ::operator delete(ptr, std::align_val_t{kChunkAlignment});
    }
    freeBlocks_.clear();
}

ChunkLayout computeChunkLayout(std::span<const TypeInfo* const> dataColumns) {
    ChunkLayout layout{};
    layout.columnOffsets.resize(dataColumns.size(), 0u);

    auto requiredBytesFor = [&](uint32_t cap) -> size_t {
        size_t offset = alignUp(static_cast<size_t>(cap) * sizeof(EntityId), kChunkAlignment);
        for (const TypeInfo* info : dataColumns) {
            offset = alignUp(offset, kChunkAlignment);
            offset += static_cast<size_t>(cap) * info->size;
        }
        return alignUp(offset, kChunkAlignment);
    };

    // Upper bound estimate ignoring alignment padding
    size_t bytesPerEntity = sizeof(EntityId);
    for (const TypeInfo* info : dataColumns) {
        bytesPerEntity += info->size;
    }

    uint32_t maxCap = static_cast<uint32_t>(kChunkSizeBytes / bytesPerEntity);
    if (maxCap == 0u) {
        maxCap = 1u;
    }

    // Binary search for the exact maximum capacity fitting in kChunkSizeBytes with 64B column alignment
    uint32_t lo = 0u;
    uint32_t hi = maxCap;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo + 1u) / 2u;
        if (requiredBytesFor(mid) <= kChunkSizeBytes) {
            lo = mid;
        } else {
            hi = mid - 1u;
        }
    }

    if (lo == 0u) {
        // Degenerate oversized single-entity component: allocate an exact 64B-aligned overflow block
        layout.capacity = 1u;
        layout.allocBytes = requiredBytesFor(1u);
    } else {
        layout.capacity = lo;
        layout.allocBytes = kChunkSizeBytes;
    }

    size_t offset = alignUp(static_cast<size_t>(layout.capacity) * sizeof(EntityId), kChunkAlignment);
    for (size_t i = 0; i < dataColumns.size(); ++i) {
        offset = alignUp(offset, kChunkAlignment);
        layout.columnOffsets[i] = static_cast<uint32_t>(offset);
        offset += static_cast<size_t>(layout.capacity) * dataColumns[i]->size;
    }

    return layout;
}

} // namespace cyorbe
