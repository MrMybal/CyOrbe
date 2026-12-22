#pragma once

#include "cyorbe/core/Hash.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cyorbe {

/// Stable 64-bit component/tag/pair identifier.
/// Bit 63 == 0: regular component or zero-byte tag.
/// Bit 63 == 1: relation pair Pair(RelationId, TargetEntity).
using ComponentId = uint64_t;

inline constexpr ComponentId kInvalidComponentId = 0ULL;
inline constexpr ComponentId kPairComponentBit   = (1ULL << 63);

[[nodiscard]] constexpr bool isPairComponentId(ComponentId id) noexcept {
    return (id & kPairComponentBit) != 0;
}

/// Computes a deterministic non-zero regular ComponentId from a stable name.
[[nodiscard]] constexpr ComponentId stableComponentId(std::string_view name) noexcept {
    uint64_t h = hash64(name) & (~kPairComponentBit);
    if (h == 0) {
        h = 1;
    }
    return h;
}

/// Optional specialization point to assign a cross-compiler / cross-version stable name.
template <typename T>
struct ComponentTraits {
    static constexpr std::string_view kCustomName{};
};

namespace detail {

template <typename T>
[[nodiscard]] constexpr std::string_view rawTypeName() noexcept {
#if defined(_MSC_VER)
    constexpr std::string_view sig = __FUNCSIG__;
    constexpr std::string_view prefix = "rawTypeName<";
    constexpr std::string_view suffix = ">(void) noexcept";
    const size_t start = sig.find(prefix);
    const size_t end = sig.rfind(suffix);
    if (start != std::string_view::npos && end != std::string_view::npos && end > start + prefix.size()) {
        std::string_view name = sig.substr(start + prefix.size(), end - (start + prefix.size()));
        if (name.starts_with("struct ")) {
            name.remove_prefix(7);
        } else if (name.starts_with("class ")) {
            name.remove_prefix(6);
        } else if (name.starts_with("enum ")) {
            name.remove_prefix(5);
        }
        return name;
    }
    return sig;
#elif defined(__clang__) || defined(__GNUC__)
    constexpr std::string_view sig = __PRETTY_FUNCTION__;
    constexpr std::string_view prefix = "T = ";
    const size_t start = sig.find(prefix);
    if (start != std::string_view::npos) {
        size_t end = sig.find(';', start + prefix.size());
        if (end == std::string_view::npos) {
            end = sig.find(']', start + prefix.size());
        }
        if (end != std::string_view::npos && end > start + prefix.size()) {
            return sig.substr(start + prefix.size(), end - (start + prefix.size()));
        }
    }
    return sig;
#else
    return "unknown";
#endif
}

template <typename T>
[[nodiscard]] constexpr std::string_view resolvedTypeName() noexcept {
    using CleanT = std::remove_cvref_t<T>;
    if constexpr (!ComponentTraits<CleanT>::kCustomName.empty()) {
        return ComponentTraits<CleanT>::kCustomName;
    } else {
        return rawTypeName<CleanT>();
    }
}

} // namespace detail

template <typename T>
[[nodiscard]] constexpr std::string_view componentNameOf() noexcept {
    return detail::resolvedTypeName<std::remove_cvref_t<T>>();
}

template <typename T>
[[nodiscard]] constexpr ComponentId componentIdOf() noexcept {
    return stableComponentId(componentNameOf<T>());
}

/// Zero-byte tag concept (empty structs/classes occupy zero column bytes in Chunks).
template <typename T>
concept TagType = std::is_empty_v<std::remove_cvref_t<T>>;

/// Runtime type descriptor supporting trivial, non-trivial, move-only, and C ABI dynamic components.
struct TypeInfo {
    using DefaultConstructFn = void (*)(void* dst);
    using CopyConstructFn    = void (*)(void* dst, const void* src);
    using MoveConstructFn    = void (*)(void* dst, void* src) noexcept;
    using MoveAssignFn       = void (*)(void* dst, void* src) noexcept;
    using DestructFn         = void (*)(void* ptr) noexcept;
    using RelocateFn         = void (*)(void* dst, void* src) noexcept;
    using HashValueFn        = void (*)(const void* ptr, uint64_t& seed) noexcept;

    ComponentId id{kInvalidComponentId};
    std::string name{};
    uint32_t size{0};
    uint32_t alignment{1};
    bool isTag{false};
    bool isTriviallyCopyable{true};
    bool isTriviallyDestructible{true};

    DefaultConstructFn defaultConstruct{nullptr};
    CopyConstructFn copyConstruct{nullptr};
    MoveConstructFn moveConstruct{nullptr};
    MoveAssignFn moveAssign{nullptr};
    DestructFn destruct{nullptr};
    RelocateFn relocate{nullptr};
    HashValueFn hashValue{nullptr};

    template <typename T>
    [[nodiscard]] static TypeInfo make(std::string_view customName = {}) {
        using CleanT = std::remove_cvref_t<T>;
        const std::string_view finalName = customName.empty() ? componentNameOf<CleanT>() : customName;

        TypeInfo info{};
        info.id = stableComponentId(finalName);
        info.name = std::string(finalName);

        if constexpr (std::is_empty_v<CleanT>) {
            info.size = 0;
            info.alignment = 1;
            info.isTag = true;
            info.isTriviallyCopyable = true;
            info.isTriviallyDestructible = true;
            return info;
        } else {
            info.size = static_cast<uint32_t>(sizeof(CleanT));
            info.alignment = static_cast<uint32_t>(alignof(CleanT));
            info.isTag = false;
            info.isTriviallyCopyable = std::is_trivially_copyable_v<CleanT>;
            info.isTriviallyDestructible = std::is_trivially_destructible_v<CleanT>;

            if constexpr (std::is_default_constructible_v<CleanT>) {
                info.defaultConstruct = [](void* dst) {
                    std::construct_at(static_cast<CleanT*>(dst));
                };
            }

            if constexpr (std::is_copy_constructible_v<CleanT>) {
                info.copyConstruct = [](void* dst, const void* src) {
                    std::construct_at(static_cast<CleanT*>(dst), *static_cast<const CleanT*>(src));
                };
            }

            if constexpr (std::is_move_constructible_v<CleanT>) {
                info.moveConstruct = [](void* dst, void* src) noexcept {
                    std::construct_at(static_cast<CleanT*>(dst), std::move(*static_cast<CleanT*>(src)));
                };
            }

            if constexpr (std::is_move_assignable_v<CleanT>) {
                info.moveAssign = [](void* dst, void* src) noexcept {
                    *static_cast<CleanT*>(dst) = std::move(*static_cast<CleanT*>(src));
                };
            }

            info.destruct = [](void* ptr) noexcept {
                std::destroy_at(static_cast<CleanT*>(ptr));
            };

            info.relocate = [](void* dst, void* src) noexcept {
                if constexpr (std::is_trivially_copyable_v<CleanT>) {
                    std::memcpy(dst, src, sizeof(CleanT));
                } else {
                    static_assert(std::is_move_constructible_v<CleanT>,
                                  "CyOrbe components must be move-constructible");
                    auto* s = static_cast<CleanT*>(src);
                    std::construct_at(static_cast<CleanT*>(dst), std::move(*s));
                    std::destroy_at(s);
                }
            };

            if constexpr (std::is_trivially_copyable_v<CleanT>) {
                info.hashValue = [](const void* ptr, uint64_t& seed) noexcept {
                    seed = hashBytes64(ptr, sizeof(CleanT), seed);
                };
            }

            return info;
        }
    }

    /// Creates a dynamic POD/byte-array TypeInfo for C ABI / scripting registration.
    [[nodiscard]] static TypeInfo makeDynamic(std::string_view name, uint32_t size, uint32_t alignment);

    /// Whether constructDefaultAt / copyConstructAt can make a value. Ask before a slot is reserved: a
    /// slot left unconstructed is destroyed later all the same.
    [[nodiscard]] bool canConstructDefault() const noexcept {
        return isTag || size == 0 || defaultConstruct != nullptr || isTriviallyCopyable;
    }
    [[nodiscard]] bool canCopy() const noexcept {
        return isTag || size == 0 || isTriviallyCopyable || copyConstruct != nullptr;
    }

    /// Requires canConstructDefault().
    void constructDefaultAt(void* dst) const {
        if (isTag || size == 0) {
            return;
        }
        assert(canConstructDefault());
        if (defaultConstruct != nullptr) {
            defaultConstruct(dst);
        } else if (isTriviallyCopyable) {
            std::memset(dst, 0, size);
        }
    }

    /// Requires canCopy(): a movable type may not be copyable.
    void copyConstructAt(void* dst, const void* src) const {
        if (isTag || size == 0) {
            return;
        }
        assert(canCopy());
        if (isTriviallyCopyable) {
            std::memcpy(dst, src, size);
        } else if (copyConstruct != nullptr) {
            copyConstruct(dst, src);
        }
    }

    void moveConstructAt(void* dst, void* src) const noexcept {
        if (isTag || size == 0) {
            return;
        }
        if (isTriviallyCopyable) {
            std::memcpy(dst, src, size);
        } else if (moveConstruct != nullptr) {
            moveConstruct(dst, src);
        }
    }

    void relocateAt(void* dst, void* src) const noexcept {
        if (isTag || size == 0 || dst == src) {
            return;
        }
        if (isTriviallyCopyable) {
            std::memcpy(dst, src, size);
        } else if (relocate != nullptr) {
            relocate(dst, src);
        }
    }

    void destroyAt(void* ptr) const noexcept {
        if (isTag || size == 0 || isTriviallyDestructible) {
            return;
        }
        if (destruct != nullptr) {
            destruct(ptr);
        }
    }

    void hashAt(const void* ptr, uint64_t& seed) const noexcept {
        if (isTag || size == 0) {
            return;
        }
        if (hashValue != nullptr) {
            hashValue(ptr, seed);
        } else if (isTriviallyCopyable) {
            seed = hashBytes64(ptr, size, seed);
        }
    }
};

/// Registry mapping C++ types, dynamic C ABI names, and ComponentIds to TypeInfo.
class ComponentRegistry {
public:
    ComponentRegistry() = default;

    template <typename T>
    const TypeInfo& registerComponent(std::string_view customName = {}) {
        using CleanT = std::remove_cvref_t<T>;
        const std::type_index tid(typeid(CleanT));
        if (auto it = typeIndexToId_.find(tid); it != typeIndexToId_.end()) {
            return *find(it->second);
        }
        TypeInfo info = TypeInfo::make<CleanT>(customName);
        const ComponentId id = info.id;
        typeIndexToId_.emplace(tid, id);
        return registerTypeInfo(std::move(info));
    }

    template <typename T>
    const TypeInfo& ensureRegistered() {
        return registerComponent<T>();
    }

    template <typename T>
    [[nodiscard]] ComponentId idOf() const noexcept {
        using CleanT = std::remove_cvref_t<T>;
        const std::type_index tid(typeid(CleanT));
        if (auto it = typeIndexToId_.find(tid); it != typeIndexToId_.end()) {
            return it->second;
        }
        return componentIdOf<CleanT>();
    }

    const TypeInfo& registerDynamic(std::string_view name, uint32_t size, uint32_t alignment);
    const TypeInfo& registerPairTag(ComponentId pairId, std::string_view debugName = {});
    const TypeInfo& registerTypeInfo(TypeInfo info);

    [[nodiscard]] const TypeInfo* find(ComponentId id) const noexcept;
    [[nodiscard]] const TypeInfo* findByName(std::string_view name) const noexcept;
    [[nodiscard]] size_t count() const noexcept { return types_.size(); }

    void clear();

private:
    std::unordered_map<ComponentId, TypeInfo> types_;
    std::unordered_map<std::type_index, ComponentId> typeIndexToId_;
    std::unordered_map<std::string, ComponentId> nameToId_;
};

} // namespace cyorbe
