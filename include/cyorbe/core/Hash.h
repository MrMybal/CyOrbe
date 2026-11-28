#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cyorbe {

inline constexpr uint64_t kFnv1aOffsetBasis64 = 14695981039346656037ULL;
inline constexpr uint64_t kFnv1aPrime64 = 1099511628211ULL;

/// Deterministic 64-bit FNV-1a hash over a string_view (compile-time capable).
[[nodiscard]] constexpr uint64_t hash64(std::string_view text) noexcept {
    uint64_t h = kFnv1aOffsetBasis64;
    for (unsigned char c : text) {
        h ^= static_cast<uint64_t>(c);
        h *= kFnv1aPrime64;
    }
    return h;
}

/// Deterministic 64-bit hash over raw bytes.
[[nodiscard]] inline uint64_t hashBytes64(const void* data, size_t size,
                                          uint64_t seed = kFnv1aOffsetBasis64) noexcept {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < size; ++i) {
        h ^= static_cast<uint64_t>(bytes[i]);
        h *= kFnv1aPrime64;
    }
    return h;
}

/// SplitMix64 avalanche finalizer.
[[nodiscard]] constexpr uint64_t splitMix64(uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

/// Deterministic 64-bit hash combination.
[[nodiscard]] constexpr uint64_t hashCombine64(uint64_t seed, uint64_t value) noexcept {
    return seed ^ (splitMix64(value) + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2));
}

} // namespace cyorbe
