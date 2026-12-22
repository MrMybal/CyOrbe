#pragma once

#include <array>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>

namespace cyorbe::detail {

#if defined(__has_builtin)
#if __has_builtin(__builtin_clear_padding)
#define CYORBE_DETAIL_CLEAR_PADDING(ptr) __builtin_clear_padding(ptr)
#endif
#endif
#if !defined(CYORBE_DETAIL_CLEAR_PADDING) && defined(_MSC_VER) && _MSC_VER >= 1928 && !defined(__clang__)
#define CYORBE_DETAIL_CLEAR_PADDING(ptr) __builtin_zero_non_value_bits(ptr)
#endif

#if !defined(CYORBE_DETAIL_CLEAR_PADDING)
// Clang has no such builtin (the NDK's 18 does not). What it has is the rule on constant expressions: a
// byte of padding of a T{} seen as bytes has no value, and reading it is not constant.
template <typename T>
using ValueBytes = std::array<unsigned char, sizeof(T)>;

template <typename T>
concept HasConstantBytes = sizeof(T) <= 1024u && // one instantiation per byte
    requires { typename std::integral_constant<bool, (static_cast<void>(__builtin_bit_cast(ValueBytes<T>, T{})), true)>; };

template <typename T, size_t I>
concept IsValueByte = requires { typename std::integral_constant<int, __builtin_bit_cast(ValueBytes<T>, T{})[I]>; };

template <typename T, size_t... I>
constexpr void keepValueBytes(unsigned char* bytes, std::index_sequence<I...>) noexcept {
    ((bytes[I] = IsValueByte<T, I> ? bytes[I] : static_cast<unsigned char>(0u)), ...);
}
#endif

/// Whether clearPadding<T> knows where the padding is. False for a compiler without a builtin and a type
/// without a constexpr default value.
template <typename T>
inline constexpr bool kCanClearPadding =
#if defined(CYORBE_DETAIL_CLEAR_PADDING)
    true;
#else
    std::has_unique_object_representations_v<T> || HasConstantBytes<T>;
#endif

/// Zeroes the bytes of a trivially copyable T that belong to none of its fields.
template <typename T>
void clearPadding(T* value) noexcept {
    static_assert(std::is_trivially_copyable_v<T>);
    if constexpr (!std::has_unique_object_representations_v<T>) {
#if defined(CYORBE_DETAIL_CLEAR_PADDING)
        CYORBE_DETAIL_CLEAR_PADDING(value);
#else
        if constexpr (HasConstantBytes<T>) {
            keepValueBytes<T>(reinterpret_cast<unsigned char*>(value), std::make_index_sequence<sizeof(T)>{});
        }
#endif
    }
}

#undef CYORBE_DETAIL_CLEAR_PADDING

} // namespace cyorbe::detail
