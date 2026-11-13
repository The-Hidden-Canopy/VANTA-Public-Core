#pragma once

#include "vanta/platform/types.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace vanta::platform {

// Stable, backend-neutral controls emitted by the native gamepad adapter.
// Button codes occupy the low range; analog controls are deliberately kept
// separate so a binding cannot accidentally treat an axis as a button.
enum class GamepadControl : std::uint32_t {
    dpad_up = 1U,
    dpad_down = 2U,
    dpad_left = 3U,
    dpad_right = 4U,
    start = 5U,
    back = 6U,
    left_thumb = 7U,
    right_thumb = 8U,
    left_shoulder = 9U,
    right_shoulder = 10U,
    a = 11U,
    b = 12U,
    x = 13U,
    y = 14U,
    left_x = 0x1001U,
    left_y = 0x1002U,
    right_x = 0x1003U,
    right_y = 0x1004U,
    left_trigger = 0x1005U,
    right_trigger = 0x1006U,
};

[[nodiscard]] constexpr std::uint32_t gamepad_control_code(GamepadControl control) noexcept {
    return static_cast<std::uint32_t>(control);
}

// Backend-independent normalization helpers used by the XInput adapter and
// its deterministic tests. Dead-zone values are in the same signed-16-bit
// domain as XInput stick samples and are applied symmetrically.
[[nodiscard]] float normalize_gamepad_stick(std::int16_t raw, std::int16_t dead_zone) noexcept;
[[nodiscard]] float normalize_gamepad_trigger(std::uint8_t raw, std::uint8_t threshold) noexcept;

struct GamepadDeviceIdentity {
    DeviceId device{0U};
    std::uint32_t generation{0U};

    [[nodiscard]] bool valid() const noexcept { return device != 0U && generation != 0U; }
    friend constexpr bool operator==(const GamepadDeviceIdentity&, const GamepadDeviceIdentity&) noexcept = default;
};

struct GamepadVibration {
    float left_motor{0.0F};
    float right_motor{0.0F};
    // The watchdog deadline is bounded by the adapter. A zero duration is an
    // explicit stop command, never an unbounded vibration.
    InputTimestamp duration_ns{0U};
};

enum class GamepadHapticsResult : std::uint8_t {
    applied,
    stopped,
    invalid_identity,
    disconnected,
    unsupported,
    invalid_command,
    backend_failure,
};

struct GamepadHapticsReceipt {
    GamepadHapticsResult result{GamepadHapticsResult::invalid_identity};
    GamepadDeviceIdentity identity{};
    GamepadVibration applied{};
    InputTimestamp expires_at_ns{0U};
    bool duration_clamped{false};

    [[nodiscard]] bool succeeded() const noexcept {
        return result == GamepadHapticsResult::applied || result == GamepadHapticsResult::stopped;
    }
};

inline constexpr InputTimestamp kMaxGamepadVibrationDurationNs = 500'000'000ULL;

[[nodiscard]] bool valid_gamepad_vibration(const GamepadVibration& command) noexcept;
[[nodiscard]] GamepadVibration clamp_gamepad_vibration(GamepadVibration command, bool& duration_clamped) noexcept;

// Polls the native controller backend and emits only state transitions. The
// poller owns device lifecycle identity.
// Non-Windows builds retain the same contract and report no devices.
class GamepadPoller final {
public:
    GamepadPoller();
    ~GamepadPoller();

    GamepadPoller(const GamepadPoller&) = delete;
    GamepadPoller& operator=(const GamepadPoller&) = delete;

    [[nodiscard]] std::vector<InputEvent> poll(WindowId window, InputTimestamp timestamp);
    [[nodiscard]] std::size_t connected_count() const noexcept;
    [[nodiscard]] std::optional<GamepadDeviceIdentity> device_identity(DeviceId device) const noexcept;
    [[nodiscard]] GamepadHapticsReceipt set_vibration(GamepadDeviceIdentity identity, GamepadVibration command,
                                                       InputTimestamp now_ns);
    [[nodiscard]] GamepadHapticsReceipt stop_vibration(GamepadDeviceIdentity identity, InputTimestamp now_ns);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_{};
};

} // namespace vanta::platform
