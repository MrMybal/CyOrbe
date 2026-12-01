#include "cyorbe/core/Version.h"

namespace cyorbe {

Version version() noexcept {
    return Version{kVersionMajor, kVersionMinor, kVersionPatch};
}

std::string_view versionString() noexcept {
    return "0.2.1";
}

} // namespace cyorbe
