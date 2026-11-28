#pragma once

#include <cstdint>
#include <string_view>

namespace cyorbe {

/// Built-in ordered execution phases in the CyOrbe Scheduler.
enum class Phase : uint8_t {
    PreUpdate          = 0,
    FixedPhysics       = 1,
    Update             = 2,
    TransformPropagate = 3,
    PostUpdate         = 4,
    RenderExtract      = 5,
    Count              = 6
};

[[nodiscard]] constexpr std::string_view phaseName(Phase phase) noexcept {
    switch (phase) {
        case Phase::PreUpdate:          return "PreUpdate";
        case Phase::FixedPhysics:       return "FixedPhysics";
        case Phase::Update:             return "Update";
        case Phase::TransformPropagate: return "TransformPropagate";
        case Phase::PostUpdate:         return "PostUpdate";
        case Phase::RenderExtract:      return "RenderExtract";
        default:                        return "Unknown";
    }
}

} // namespace cyorbe
