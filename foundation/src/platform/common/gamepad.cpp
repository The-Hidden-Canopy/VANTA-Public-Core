#include "vanta/platform/gamepad.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

#if defined(_WIN32)
#    include <windows.h>
#    include <xinput.h> // lower case: the file name MinGW-w64 ships; Windows file systems are case-insensitive
#endif

namespace vanta::platform {

float normalize_gamepad_stick(const std::int16_t raw, const std::int16_t dead_zone) noexcept {
    const float signed_value = raw < 0 ? static_cast<float>(raw) / 32768.0F : static_cast<float>(raw) / 32767.0F;
    const float magnitude = std::fabs(signed_value);
    const float normalized_dead_zone = std::clamp(static_cast<float>(std::max<std::int16_t>(dead_zone, 0)) / 32767.0F,
                                                   0.0F, 0.99F);
    if (magnitude <= normalized_dead_zone) return 0.0F;
    const float remapped = (magnitude - normalized_dead_zone) / (1.0F - normalized_dead_zone);
    return std::copysign(std::clamp(remapped, 0.0F, 1.0F), signed_value);
}

float normalize_gamepad_trigger(const std::uint8_t raw, const std::uint8_t threshold) noexcept {
    if (raw <= threshold || threshold >= 255U) return 0.0F;
    return std::clamp(static_cast<float>(raw - threshold) / static_cast<float>(255U - threshold), 0.0F, 1.0F);
}

bool valid_gamepad_vibration(const GamepadVibration& command) noexcept {
    return std::isfinite(command.left_motor) && std::isfinite(command.right_motor) &&
           command.left_motor >= 0.0F && command.left_motor <= 1.0F && command.right_motor >= 0.0F &&
           command.right_motor <= 1.0F;
}

GamepadVibration clamp_gamepad_vibration(GamepadVibration command, bool& duration_clamped) noexcept {
    duration_clamped = false;
    if (std::isfinite(command.left_motor)) command.left_motor = std::clamp(command.left_motor, 0.0F, 1.0F);
    if (std::isfinite(command.right_motor)) command.right_motor = std::clamp(command.right_motor, 0.0F, 1.0F);
    if (command.duration_ns > kMaxGamepadVibrationDurationNs) {
        command.duration_ns = kMaxGamepadVibrationDurationNs;
        duration_clamped = true;
    }
    return command;
}

struct GamepadPoller::Impl {
    struct State {
        bool connected{false};
        std::uint32_t generation{0U};
        GamepadVibration vibration{};
        InputTimestamp vibration_expires_at_ns{0U};
#if defined(_WIN32)
        XINPUT_STATE sample{};
#endif
    };

    std::array<State, 4U> states{};
    std::uint64_t next_sequence{1U};
    std::size_t connected{0U};

    [[nodiscard]] static bool finite_unit(const float value) noexcept {
        return std::isfinite(value) && value >= 0.0F && value <= 1.0F;
    }

    [[nodiscard]] static InputTimestamp saturating_add(const InputTimestamp left,
                                                       const InputTimestamp right) noexcept {
        if (right > std::numeric_limits<InputTimestamp>::max() - left) {
            return std::numeric_limits<InputTimestamp>::max();
        }
        return left + right;
    }

    [[nodiscard]] static bool same_identity(const State& state, const GamepadDeviceIdentity identity) noexcept {
        return state.connected && state.generation == identity.generation;
    }

    [[nodiscard]] std::uint64_t device_id(const std::size_t index) const noexcept {
        return static_cast<std::uint64_t>(index + 1U);
    }

    [[nodiscard]] std::optional<GamepadDeviceIdentity> identity(const DeviceId device) const noexcept {
        if (device == 0U || device > states.size()) return std::nullopt;
        const State& state = states[static_cast<std::size_t>(device - 1U)];
        if (!state.connected || state.generation == 0U) return std::nullopt;
        return GamepadDeviceIdentity{device, state.generation};
    }

    [[nodiscard]] InputEvent make_event(const WindowId window, const DeviceId device, const InputTimestamp timestamp,
                                        const InputEventType type, InputPayload payload = {}) {
        InputEvent event{.timestamp = timestamp,
                         .window = window,
                         .device = device,
                         .type = type,
                         .payload = std::move(payload),
                         .sequence = next_sequence};
        if (next_sequence != std::numeric_limits<std::uint64_t>::max()) ++next_sequence;
        return event;
    }

#if defined(_WIN32)
    static bool write_vibration(const std::size_t index, const GamepadVibration vibration) noexcept {
        XINPUT_VIBRATION output{};
        output.wLeftMotorSpeed = static_cast<WORD>(std::clamp(vibration.left_motor, 0.0F, 1.0F) * 65535.0F);
        output.wRightMotorSpeed = static_cast<WORD>(std::clamp(vibration.right_motor, 0.0F, 1.0F) * 65535.0F);
        return XInputSetState(static_cast<DWORD>(index), &output) == ERROR_SUCCESS;
    }

    static constexpr std::array<std::pair<WORD, GamepadControl>, 14U> kButtons{{
        {static_cast<WORD>(XINPUT_GAMEPAD_DPAD_UP), GamepadControl::dpad_up},
        {static_cast<WORD>(XINPUT_GAMEPAD_DPAD_DOWN), GamepadControl::dpad_down},
        {static_cast<WORD>(XINPUT_GAMEPAD_DPAD_LEFT), GamepadControl::dpad_left},
        {static_cast<WORD>(XINPUT_GAMEPAD_DPAD_RIGHT), GamepadControl::dpad_right},
        {static_cast<WORD>(XINPUT_GAMEPAD_START), GamepadControl::start},
        {static_cast<WORD>(XINPUT_GAMEPAD_BACK), GamepadControl::back},
        {static_cast<WORD>(XINPUT_GAMEPAD_LEFT_THUMB), GamepadControl::left_thumb},
        {static_cast<WORD>(XINPUT_GAMEPAD_RIGHT_THUMB), GamepadControl::right_thumb},
        {static_cast<WORD>(XINPUT_GAMEPAD_LEFT_SHOULDER), GamepadControl::left_shoulder},
        {static_cast<WORD>(XINPUT_GAMEPAD_RIGHT_SHOULDER), GamepadControl::right_shoulder},
        {static_cast<WORD>(XINPUT_GAMEPAD_A), GamepadControl::a},
        {static_cast<WORD>(XINPUT_GAMEPAD_B), GamepadControl::b},
        {static_cast<WORD>(XINPUT_GAMEPAD_X), GamepadControl::x},
        {static_cast<WORD>(XINPUT_GAMEPAD_Y), GamepadControl::y},
    }};

    static void add_button_events(const WindowId window, const DeviceId device, const InputTimestamp timestamp,
                                  const XINPUT_STATE& previous, const XINPUT_STATE& current, Impl& owner,
                                  std::vector<InputEvent>& events) {
        const WORD changed = previous.Gamepad.wButtons ^ current.Gamepad.wButtons;
        for (const auto [mask, control] : kButtons) {
            if ((changed & mask) == 0U) continue;
            const bool pressed = (current.Gamepad.wButtons & mask) != 0U;
            events.push_back(owner.make_event(window, device, timestamp, InputEventType::gamepad_button,
                                              GamepadInput{gamepad_control_code(control), pressed ? 1.0F : 0.0F,
                                                           pressed}));
        }
    }

    static void add_axis_event(const WindowId window, const DeviceId device, const InputTimestamp timestamp,
                               const GamepadControl control, const float previous, const float current, Impl& owner,
                               std::vector<InputEvent>& events) {
        if (std::fabs(previous - current) < 0.0005F) return;
        events.push_back(owner.make_event(window, device, timestamp, InputEventType::gamepad_axis,
                                          GamepadInput{gamepad_control_code(control), current, false}));
    }
#endif

    [[nodiscard]] GamepadHapticsReceipt set_vibration(const GamepadDeviceIdentity identity,
                                                       GamepadVibration command,
                                                       const InputTimestamp now_ns) {
        GamepadHapticsReceipt receipt{.identity = identity};
        if (!identity.valid() || identity.device > states.size()) {
            receipt.result = GamepadHapticsResult::invalid_identity;
            return receipt;
        }
        State& state = states[static_cast<std::size_t>(identity.device - 1U)];
        if (!same_identity(state, identity)) {
            receipt.result = state.generation == identity.generation ? GamepadHapticsResult::disconnected
                                                                      : GamepadHapticsResult::invalid_identity;
            return receipt;
        }
        if (!finite_unit(command.left_motor) || !finite_unit(command.right_motor)) {
            receipt.result = GamepadHapticsResult::invalid_command;
            return receipt;
        }
        command = clamp_gamepad_vibration(command, receipt.duration_clamped);
        receipt.applied = command;
        if (command.duration_ns == 0U || (command.left_motor == 0.0F && command.right_motor == 0.0F)) {
            state.vibration = {};
            state.vibration_expires_at_ns = 0U;
#if defined(_WIN32)
            if (!write_vibration(static_cast<std::size_t>(identity.device - 1U), {})) {
                receipt.result = GamepadHapticsResult::backend_failure;
                return receipt;
            }
#else
            receipt.result = GamepadHapticsResult::unsupported;
            return receipt;
#endif
            receipt.result = GamepadHapticsResult::stopped;
            return receipt;
        }
        state.vibration = command;
        state.vibration_expires_at_ns = saturating_add(now_ns, command.duration_ns);
        receipt.expires_at_ns = state.vibration_expires_at_ns;
#if defined(_WIN32)
        if (!write_vibration(static_cast<std::size_t>(identity.device - 1U), command)) {
            state.vibration = {};
            state.vibration_expires_at_ns = 0U;
            receipt.result = GamepadHapticsResult::backend_failure;
            return receipt;
        }
        receipt.result = GamepadHapticsResult::applied;
#else
        receipt.result = GamepadHapticsResult::unsupported;
#endif
        return receipt;
    }

    void expire_vibration(const std::size_t index, const InputTimestamp now_ns) noexcept {
        State& state = states[index];
        if (state.vibration_expires_at_ns == 0U || now_ns < state.vibration_expires_at_ns) return;
#if defined(_WIN32)
        (void)write_vibration(index, {});
#endif
        state.vibration = {};
        state.vibration_expires_at_ns = 0U;
    }

    [[nodiscard]] std::vector<InputEvent> poll(const WindowId window, const InputTimestamp timestamp) {
        std::vector<InputEvent> events;
#if defined(_WIN32)
        for (std::size_t index = 0U; index < states.size(); ++index) {
            XINPUT_STATE current{};
            const bool is_connected = XInputGetState(static_cast<DWORD>(index), &current) == ERROR_SUCCESS;
            State& previous = states[index];
            const DeviceId device = device_id(index);
            if (is_connected != previous.connected) {
                events.push_back(make_event(window, device, timestamp,
                                            is_connected ? InputEventType::gamepad_connected
                                                         : InputEventType::gamepad_disconnected));
                previous.connected = is_connected;
                if (is_connected) {
                    if (previous.generation == std::numeric_limits<std::uint32_t>::max()) {
                        previous.generation = 1U;
                    } else {
                        ++previous.generation;
                    }
                    ++connected;
                } else if (connected != 0U) {
                    --connected;
#if defined(_WIN32)
                    // A later device in the same XInput slot must start from
                    // neutral state; stale samples cannot leak across a
                    // disconnect/reconnect boundary.
                    previous.sample = {};
#endif
                    previous.vibration = {};
                    previous.vibration_expires_at_ns = 0U;
                }
            }
            if (!is_connected) continue;

            expire_vibration(index, timestamp);

            add_button_events(window, device, timestamp, previous.sample, current, *this, events);
            const float old_left_x = normalize_gamepad_stick(previous.sample.Gamepad.sThumbLX,
                                                              XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
            const float old_left_y = normalize_gamepad_stick(previous.sample.Gamepad.sThumbLY,
                                                              XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
            const float old_right_x = normalize_gamepad_stick(previous.sample.Gamepad.sThumbRX,
                                                               XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
            const float old_right_y = normalize_gamepad_stick(previous.sample.Gamepad.sThumbRY,
                                                               XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
            const float old_left_trigger = normalize_gamepad_trigger(previous.sample.Gamepad.bLeftTrigger,
                                                                      XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
            const float old_right_trigger = normalize_gamepad_trigger(previous.sample.Gamepad.bRightTrigger,
                                                                       XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
            const float left_x = normalize_gamepad_stick(current.Gamepad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
            const float left_y = normalize_gamepad_stick(current.Gamepad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
            const float right_x = normalize_gamepad_stick(current.Gamepad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
            const float right_y = normalize_gamepad_stick(current.Gamepad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
            const float left_trigger = normalize_gamepad_trigger(current.Gamepad.bLeftTrigger,
                                                                  XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
            const float right_trigger = normalize_gamepad_trigger(current.Gamepad.bRightTrigger,
                                                                   XINPUT_GAMEPAD_TRIGGER_THRESHOLD);
            add_axis_event(window, device, timestamp, GamepadControl::left_x, old_left_x, left_x, *this, events);
            add_axis_event(window, device, timestamp, GamepadControl::left_y, old_left_y, left_y, *this, events);
            add_axis_event(window, device, timestamp, GamepadControl::right_x, old_right_x, right_x, *this, events);
            add_axis_event(window, device, timestamp, GamepadControl::right_y, old_right_y, right_y, *this, events);
            add_axis_event(window, device, timestamp, GamepadControl::left_trigger, old_left_trigger, left_trigger,
                           *this, events);
            add_axis_event(window, device, timestamp, GamepadControl::right_trigger, old_right_trigger, right_trigger,
                           *this, events);
            previous.sample = current;
        }
#else
        (void)window;
        (void)timestamp;
#endif
        return events;
    }
};

GamepadPoller::GamepadPoller() : impl_(std::make_unique<Impl>()) {}
GamepadPoller::~GamepadPoller() = default;

std::vector<InputEvent> GamepadPoller::poll(const WindowId window, const InputTimestamp timestamp) {
    return impl_ == nullptr ? std::vector<InputEvent>{} : impl_->poll(window, timestamp);
}

std::size_t GamepadPoller::connected_count() const noexcept {
    return impl_ == nullptr ? 0U : impl_->connected;
}

std::optional<GamepadDeviceIdentity> GamepadPoller::device_identity(const DeviceId device) const noexcept {
    return impl_ == nullptr ? std::nullopt : impl_->identity(device);
}

GamepadHapticsReceipt GamepadPoller::set_vibration(const GamepadDeviceIdentity identity,
                                                   const GamepadVibration command, const InputTimestamp now_ns) {
    return impl_ == nullptr ? GamepadHapticsReceipt{.result = GamepadHapticsResult::unsupported, .identity = identity}
                            : impl_->set_vibration(identity, command, now_ns);
}

GamepadHapticsReceipt GamepadPoller::stop_vibration(const GamepadDeviceIdentity identity,
                                                    const InputTimestamp now_ns) {
    return set_vibration(identity, GamepadVibration{}, now_ns);
}

} // namespace vanta::platform
