#pragma once
#include <compare>
#include <cstdint>
#include <string_view>

// Release identity only. ABI and service-schema versions are independent.
#define VANTA_PUBLIC_CORE_VERSION_MAJOR 0
#define VANTA_PUBLIC_CORE_VERSION_MINOR 1
#define VANTA_PUBLIC_CORE_VERSION_PATCH 0

namespace vanta::public_core {
struct ReleaseVersion {
    std::uint32_t major{}, minor{}, patch{};
    auto operator<=>(const ReleaseVersion&) const noexcept = default;
};
constexpr ReleaseVersion release_version{
    VANTA_PUBLIC_CORE_VERSION_MAJOR, VANTA_PUBLIC_CORE_VERSION_MINOR,
    VANTA_PUBLIC_CORE_VERSION_PATCH};
#define VANTA_PUBLIC_CORE_DETAIL_STRINGIFY_INNER(value) #value
#define VANTA_PUBLIC_CORE_DETAIL_STRINGIFY(value) VANTA_PUBLIC_CORE_DETAIL_STRINGIFY_INNER(value)
constexpr std::string_view release_version_string =
    VANTA_PUBLIC_CORE_DETAIL_STRINGIFY(VANTA_PUBLIC_CORE_VERSION_MAJOR) "."
    VANTA_PUBLIC_CORE_DETAIL_STRINGIFY(VANTA_PUBLIC_CORE_VERSION_MINOR) "."
    VANTA_PUBLIC_CORE_DETAIL_STRINGIFY(VANTA_PUBLIC_CORE_VERSION_PATCH);
#undef VANTA_PUBLIC_CORE_DETAIL_STRINGIFY
#undef VANTA_PUBLIC_CORE_DETAIL_STRINGIFY_INNER

// Identity compiled into Foundation, not proof of ABI compatibility or release
// approval. Compare with the header constants when diagnosing mixed installs.
[[nodiscard]] ReleaseVersion library_release_version() noexcept;
[[nodiscard]] std::string_view library_release_version_string() noexcept;
} // namespace vanta::public_core
