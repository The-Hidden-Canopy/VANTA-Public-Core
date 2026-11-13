#include "vanta/platform/gamepad.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_normalization() {
    require(vanta::platform::normalize_gamepad_stick(0, 7849) == 0.0F, "stick center must be zero");
    require(vanta::platform::normalize_gamepad_stick(7849, 7849) == 0.0F,
            "stick dead-zone edge must be zero");
    require(vanta::platform::normalize_gamepad_stick(32767, 0) > 0.999F,
            "positive full stick must normalize to one");
    require(vanta::platform::normalize_gamepad_stick(-32768, 0) < -0.999F,
            "negative full stick must normalize to minus one");
    require(vanta::platform::normalize_gamepad_trigger(30U, 30U) == 0.0F,
            "trigger threshold edge must be zero");
    require(vanta::platform::normalize_gamepad_trigger(255U, 30U) > 0.999F,
            "full trigger must normalize to one");
}

void test_poller_contract() {
    vanta::platform::GamepadPoller poller;
    const auto events = poller.poll(7U, 100U);
    std::uint64_t previous_sequence = 0U;
    for (const auto& event : events) {
        require(event.window == 7U && event.timestamp == 100U && event.device != 0U,
                "gamepad events must retain bounded window/device identity");
        require(event.sequence > previous_sequence, "gamepad event sequence must be monotonic");
        previous_sequence = event.sequence;
        require(event.type == vanta::platform::InputEventType::gamepad_connected ||
                    event.type == vanta::platform::InputEventType::gamepad_disconnected ||
                    event.type == vanta::platform::InputEventType::gamepad_button ||
                    event.type == vanta::platform::InputEventType::gamepad_axis,
                "poller must emit only controller lifecycle/control events");
    }
    require(poller.connected_count() <= 4U, "poller connected count must respect XInput's four-device bound");
    require(std::isfinite(vanta::platform::normalize_gamepad_stick(1234, 7849)),
            "normalization must stay finite");
}

void test_haptics_contract_is_bounded_and_identity_scoped() {
    using namespace vanta::platform;
    GamepadPoller poller;
    bool duration_clamped = false;
    const GamepadVibration bounded = clamp_gamepad_vibration(
        GamepadVibration{.left_motor = 0.25F, .right_motor = 1.0F, .duration_ns = kMaxGamepadVibrationDurationNs * 2U},
        duration_clamped);
    require(valid_gamepad_vibration(bounded), "bounded vibration must retain finite unit amplitudes");
    require(duration_clamped && bounded.duration_ns == kMaxGamepadVibrationDurationNs,
            "haptic duration must be capped by the watchdog limit");
    require(!valid_gamepad_vibration(GamepadVibration{.left_motor = -0.1F, .right_motor = 0.5F}),
            "negative motor commands must fail closed");

    const GamepadDeviceIdentity invalid_identity{};
    const GamepadHapticsReceipt receipt = poller.set_vibration(
        invalid_identity, GamepadVibration{.left_motor = 1.0F, .right_motor = 1.0F, .duration_ns = 100U}, 10U);
    require(receipt.result == GamepadHapticsResult::invalid_identity && !receipt.succeeded(),
            "haptics must reject an identity that is not owned by a connected device");
    require(!poller.device_identity(1U).has_value(),
            "the current host must not manufacture a device identity without a connected controller");
}

} // namespace

int main() {
    try {
        test_normalization();
        test_poller_contract();
        test_haptics_contract_is_bounded_and_identity_scoped();
        std::cout << "VANTA gamepad tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA gamepad tests failed: " << error.what() << '\n';
        return 1;
    }
}
