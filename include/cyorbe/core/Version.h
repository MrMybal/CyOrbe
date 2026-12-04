#pragma once

#include <cstdint>
#include <string_view>

namespace cyorbe {

inline constexpr uint32_t kVersionMajor = 0;
inline constexpr uint32_t kVersionMinor = 3;
inline constexpr uint32_t kVersionPatch = 1;

struct Version {
    uint32_t major{kVersionMajor};
    uint32_t minor{kVersionMinor};
    uint32_t patch{kVersionPatch};

    constexpr bool operator==(const Version&) const noexcept = default;
    constexpr auto operator<=>(const Version&) const noexcept = default;
};

[[nodiscard]] Version version() noexcept;
[[nodiscard]] std::string_view versionString() noexcept;

} // namespace cyorbe
