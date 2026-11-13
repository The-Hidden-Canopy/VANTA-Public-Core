#pragma once

#include "vanta/platform/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::input {

inline constexpr std::size_t kMaxMappingContexts = 64;
inline constexpr std::size_t kMaxMappingBindings = 256;
inline constexpr std::size_t kMaxProfileBytes = 1024 * 1024;

enum class DeviceControlKind : std::uint8_t { key, gamepad_button, gamepad_axis, pointer_button, pointer_axis };
enum class Gesture : std::uint8_t { level, tap, hold, double_tap, toggle };

struct ControlReference {
    DeviceControlKind kind{DeviceControlKind::key};
    std::uint32_t code{0};
    platform::DeviceId device{0}; // zero matches any device
    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const ControlReference&, const ControlReference&) = default;
};

struct ActionBinding {
    DeviceControlKind kind{DeviceControlKind::key};
    std::uint32_t code{0};
    std::string action{};
    float scale{1.0F};
    float axis_threshold{0.2F};
    Gesture gesture{Gesture::level};
    platform::DeviceId device{0};
    platform::ModifierMask modifiers{0};
    std::vector<ControlReference> chord{};
    float dead_zone{0.0F};
    float saturation{1.0F};
    float exponent{1.0F};
    bool invert{false};
    std::uint64_t tap_ns{250'000'000};
    std::uint64_t hold_ns{500'000'000};
    std::uint64_t double_tap_ns{300'000'000};
    [[nodiscard]] bool valid() const noexcept;
};

struct MappingSet {
    std::string name{};
    std::int32_t priority{0};
    bool modal{false};
    std::vector<ActionBinding> bindings{};
    [[nodiscard]] bool valid() const noexcept;
};

struct AccessibilityPreferences {
    float pointer_sensitivity{1.0F};
    float gamepad_sensitivity{1.0F};
    // Toggle behavior applies only to the action names explicitly listed.
    std::vector<std::string> toggle_actions{};
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool toggles(std::string_view action) const noexcept;
};

struct UserProfile {
    std::uint32_t version{1};
    std::string name{"default"};
    std::vector<MappingSet> contexts{};
    AccessibilityPreferences accessibility{};
    [[nodiscard]] bool valid(std::string* error = nullptr) const;
};

} // namespace vanta::input
