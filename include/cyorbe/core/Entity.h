#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace cyorbe {

/// Fast 12-bit flags embedded in the top bits of EntityId.
enum class EntityFlag : uint16_t {
    None       = 0u,
    IsPrefab   = 1u << 0,
    IsPair     = 1u << 1,
    IsDisabled = 1u << 2,
    IsRelation = 1u << 3,
    IsTag      = 1u << 4,
    IsSector   = 1u << 5,
    AllMask    = 0x0FFFu
};

[[nodiscard]] constexpr EntityFlag operator|(EntityFlag a, EntityFlag b) noexcept {
    return static_cast<EntityFlag>(static_cast<uint16_t>(a) | static_cast<uint16_t>(b));
}

[[nodiscard]] constexpr EntityFlag operator&(EntityFlag a, EntityFlag b) noexcept {
    return static_cast<EntityFlag>(static_cast<uint16_t>(a) & static_cast<uint16_t>(b));
}

[[nodiscard]] constexpr EntityFlag operator~(EntityFlag a) noexcept {
    return static_cast<EntityFlag>((~static_cast<uint16_t>(a)) & 0x0FFFu);
}

/// 64-bit generational EntityId:
/// - bits [0..31]  : 32-bit index (up to 4 billion addressable entities)
/// - bits [32..51] : 20-bit generation (starts at 1; 0 reserved for null/invalid)
/// - bits [52..63] : 12-bit fast flags
struct EntityId {
    static constexpr uint32_t kIndexBits      = 32u;
    static constexpr uint32_t kGenerationBits = 20u;
    static constexpr uint32_t kFlagsBits      = 12u;

    static constexpr uint64_t kIndexMask      = 0x00000000FFFFFFFFULL;
    static constexpr uint64_t kGenerationMask = 0x000FFFFFULL;
    static constexpr uint64_t kFlagsMask      = 0x00000FFFULL;

    static constexpr uint32_t kGenerationShift = 32u;
    static constexpr uint32_t kFlagsShift      = 52u;

    uint64_t raw{0};

    constexpr EntityId() noexcept = default;
    explicit constexpr EntityId(uint64_t rawValue) noexcept : raw(rawValue) {}

    [[nodiscard]] static constexpr EntityId null() noexcept { return EntityId{0}; }

    [[nodiscard]] static constexpr EntityId make(uint32_t index, uint32_t generation,
                                                 EntityFlag flags = EntityFlag::None) noexcept {
        const uint64_t idxPart = static_cast<uint64_t>(index) & kIndexMask;
        const uint64_t genPart = (static_cast<uint64_t>(generation) & kGenerationMask) << kGenerationShift;
        const uint64_t flgPart = (static_cast<uint64_t>(flags) & kFlagsMask) << kFlagsShift;
        return EntityId{idxPart | genPart | flgPart};
    }

    [[nodiscard]] constexpr uint32_t index() const noexcept {
        return static_cast<uint32_t>(raw & kIndexMask);
    }

    [[nodiscard]] constexpr uint32_t generation() const noexcept {
        return static_cast<uint32_t>((raw >> kGenerationShift) & kGenerationMask);
    }

    [[nodiscard]] constexpr EntityFlag flags() const noexcept {
        return static_cast<EntityFlag>((raw >> kFlagsShift) & kFlagsMask);
    }

    [[nodiscard]] constexpr bool isNull() const noexcept { return raw == 0; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return raw != 0 && generation() != 0; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return isValid(); }

    [[nodiscard]] constexpr bool hasFlag(EntityFlag f) const noexcept {
        return (static_cast<uint16_t>(flags()) & static_cast<uint16_t>(f)) != 0;
    }

    [[nodiscard]] constexpr EntityId withFlag(EntityFlag f) const noexcept {
        return make(index(), generation(), flags() | f);
    }

    [[nodiscard]] constexpr EntityId withoutFlag(EntityFlag f) const noexcept {
        return make(index(), generation(), flags() & (~f));
    }

    /// Identity comparison ignoring transient flags (index + generation).
    [[nodiscard]] constexpr uint64_t identityKey() const noexcept {
        return raw & ((kGenerationMask << kGenerationShift) | kIndexMask);
    }

    constexpr bool operator==(const EntityId& other) const noexcept = default;
    constexpr auto operator<=>(const EntityId& other) const noexcept = default;
};

static_assert(sizeof(EntityId) == 8, "EntityId must be exactly 64 bits");
static_assert(alignof(EntityId) == 8, "EntityId must be 8-byte aligned");

/// O(1) generational entity allocator with deterministic free-list recycling.
class EntityPool {
public:
    EntityPool() = default;

    void reserve(uint32_t capacity);
    void clear();

    [[nodiscard]] EntityId create(EntityFlag flags = EntityFlag::None);
    /// Makes `id` (index, generation and flags) alive again. Null when its index is in use. The
    /// generations given at this index since are not given again when it is destroyed.
    [[nodiscard]] EntityId createAt(EntityId id);
    bool destroy(EntityId id);

    /// Notes that an alive entity is being destroyed: it stays alive until destroy(). False when it is
    /// not alive, or noted already. endDestroy() takes the note back (a destruction that threw).
    bool beginDestroy(EntityId id) noexcept;
    void endDestroy(EntityId id) noexcept;
    [[nodiscard]] bool isBeingDestroyed(EntityId id) const noexcept;

    [[nodiscard]] bool isAlive(EntityId id) const noexcept;
    [[nodiscard]] bool isIndexAlive(uint32_t index) const noexcept;

    /// Returns the live EntityId (including current flags) at `index`, or EntityId::null().
    [[nodiscard]] EntityId currentEntity(uint32_t index) const noexcept;

    [[nodiscard]] EntityFlag getFlags(EntityId id) const noexcept;
    bool setFlag(EntityId id, EntityFlag flag) noexcept;
    bool clearFlag(EntityId id, EntityFlag flag) noexcept;

    [[nodiscard]] uint32_t aliveCount() const noexcept { return aliveCount_; }
    [[nodiscard]] uint32_t slotCount() const noexcept {
        return static_cast<uint32_t>(generations_.size());
    }
    [[nodiscard]] uint32_t freeCount() const noexcept {
        return static_cast<uint32_t>(freeList_.size());
    }

private:
    std::vector<uint32_t> generations_;
    std::vector<uint16_t> flags_;
    std::vector<uint8_t> alive_; // 0, kAlive or kBeingDestroyed
    std::vector<uint32_t> freeList_;
    /// index -> the generation that comes next, for the entities made alive again by createAt().
    std::unordered_map<uint32_t, uint32_t> resumedGenerations_;
    uint32_t aliveCount_{0};
};

} // namespace cyorbe

namespace std {
template <>
struct hash<cyorbe::EntityId> {
    size_t operator()(cyorbe::EntityId id) const noexcept {
        return static_cast<size_t>(id.raw ^ (id.raw >> 33));
    }
};
} // namespace std
