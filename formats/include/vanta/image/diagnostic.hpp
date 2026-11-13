#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>

namespace vanta::image {

// 128-bit identifier. The nil value is forbidden for required identities.
struct Uuid {
    std::array<std::uint8_t, 16> bytes{};

    [[nodiscard]] bool is_nil() const noexcept {
        for (const auto b : bytes) {
            if (b != 0) {
                return false;
            }
        }
        return true;
    }
    friend bool operator==(const Uuid&, const Uuid&) = default;
    friend auto operator<=>(const Uuid&, const Uuid&) = default;
};

enum class ImageStatusV1 : std::uint8_t {
    accepted,
    rejected,
    conflict,
    unsupported,
    cancelled,
    not_run,
};

enum class FailureClass : std::uint8_t {
    invalid_input,
    unsupported_feature,
    stale_basis,
    access_denied,
    capacity_exceeded,
    dependency_missing,
    cancelled,
    device_unavailable,
    io_failure,
    corrupt_source,
    internal_error,
};

struct ImageDiagnosticV1 {
    FailureClass code{FailureClass::internal_error};
    std::string message{};
    std::optional<Uuid> offending_entity{};
    std::optional<std::string> offending_field{};
    bool retryable{false};
};

} // namespace vanta::image
