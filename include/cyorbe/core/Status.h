#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace cyorbe {

enum class StatusCode : uint32_t {
    Ok = 0,
    InvalidArgument = 1,
    NotFound = 2,
    AlreadyExists = 3,
    OutOfCapacity = 4,
    StaleEntity = 5,
    InvalidState = 6,
    Unsupported = 7,
    InternalError = 8
};

struct Status {
    StatusCode code{StatusCode::Ok};
    std::string message{};

    [[nodiscard]] constexpr bool ok() const noexcept { return code == StatusCode::Ok; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return ok(); }

    [[nodiscard]] static Status success() noexcept { return Status{StatusCode::Ok, {}}; }
    [[nodiscard]] static Status error(StatusCode c, std::string_view msg = {}) {
        return Status{c, std::string(msg)};
    }
};

template <typename T>
class Expected {
public:
    Expected(T value) : value_(std::move(value)), status_(Status::success()), hasValue_(true) {}
    Expected(Status err) : status_(std::move(err)), hasValue_(false) {}

    [[nodiscard]] bool ok() const noexcept { return hasValue_; }
    [[nodiscard]] explicit operator bool() const noexcept { return hasValue_; }
    [[nodiscard]] const Status& status() const noexcept { return status_; }

    [[nodiscard]] T& value() & noexcept { return value_; }
    [[nodiscard]] const T& value() const& noexcept { return value_; }
    [[nodiscard]] T&& value() && noexcept { return std::move(value_); }

private:
    T value_{};
    Status status_{};
    bool hasValue_{false};
};

} // namespace cyorbe
