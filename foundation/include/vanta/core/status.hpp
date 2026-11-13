#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace vanta::core {

// Typed subsystem status families. Modules report failures through a family
// plus a family-local code instead of comparing free-form strings across
// module boundaries. The message is diagnostic only and never parsed.
enum class StatusFamily : std::uint8_t {
    none,
    core,
    capability,
    service,
    world,
    rhi,
    render,
    physics,
    animation,
    audio,
    network,
    navigation,
    gameplay,
    scripting,
    assets,
    package,
    plugin,
    ml,
    persistence,
    platform,
};

enum class StatusCode : std::uint16_t {
    ok = 0,
    invalid_argument,
    not_found,
    stale_handle,
    capacity_exhausted,
    unavailable,
    not_compiled,
    disabled,
    dependency_missing,
    dependency_cycle,
    layering_violation,
    version_mismatch,
    corrupt_data,
    device_lost,
    out_of_memory,
    timeout,
    denied,
    conflict,
    internal,
};

struct Status {
    StatusFamily family{StatusFamily::none};
    StatusCode code{StatusCode::ok};
    std::string message{};

    [[nodiscard]] bool ok() const noexcept { return code == StatusCode::ok; }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] static Status success() { return {}; }
    [[nodiscard]] static Status failure(StatusFamily family, StatusCode code, std::string message) {
        return {family, code, std::move(message)};
    }
};

[[nodiscard]] std::string_view to_string(StatusFamily family) noexcept;
[[nodiscard]] std::string_view to_string(StatusCode code) noexcept;
[[nodiscard]] std::string describe(const Status& status);

template <typename T>
struct Result {
    T value{};
    Status status{};

    [[nodiscard]] bool ok() const noexcept { return status.ok(); }
    explicit operator bool() const noexcept { return ok(); }
};

} // namespace vanta::core
