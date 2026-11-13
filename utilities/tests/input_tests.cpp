#include "vanta/input/input.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace vanta;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

input::Binding button_binding(std::string action, std::uint32_t code, input::BindingMode mode = input::BindingMode::level) {
    return {.action = std::move(action),
            .control = {input::ControlKind::key, code, 0U},
            .mode = mode,
            .scale = 1.0F};
}

void test_context_priority_and_edges() {
    input::Mapper mapper;
    std::string error;
    input::Context gameplay{.name = "gameplay",
                            .priority = 0,
                            .bindings = {button_binding("jump", 32U),
                                         {.action = "look_x",
                                          .control = {input::ControlKind::mouse_axis, 1U, 0U},
                                          .mode = input::BindingMode::axis,
                                          .scale = 2.0F}}};
    input::Context console{.name = "console", .priority = 10, .bindings = {button_binding("jump", 67U)}};
    require(mapper.add_context(std::move(gameplay), &error) && mapper.add_context(std::move(console), &error),
            "valid contexts must be admitted: " + error);
    require(mapper.queue({.timestamp = 10U,
                          .control = {input::ControlKind::key, 32U, 1U},
                          .kind = input::RawEventKind::button_down,
                          .value = 1.0F},
                         &error),
            "a key-down event must queue: " + error);
    require(mapper.queue({.timestamp = 10U,
                          .control = {input::ControlKind::mouse_axis, 1U, 1U},
                          .kind = input::RawEventKind::axis,
                          .value = 0.25F,
                          .delta = true},
                         &error),
            "a mouse delta must queue: " + error);
    const input::Frame frame = mapper.evaluate(10U);
    require(frame.find("jump") != nullptr && frame.find("jump")->down && frame.find("jump")->pressed,
            "a level binding must expose its first-frame pressed edge");
    require(frame.find("look_x") != nullptr && std::fabs(frame.find("look_x")->value - 0.5F) < 1.0e-6F,
            "mouse axis dead-zone/scaling must produce a named axis");
    require(mapper.set_context_active("gameplay", false, &error), "context deactivation must succeed: " + error);
    require(mapper.queue({.timestamp = 20U,
                          .control = {input::ControlKind::key, 32U, 1U},
                          .kind = input::RawEventKind::button_up,
                          .value = 0.0F},
                         &error),
            "a key-up event must queue: " + error);
    const input::Frame inactive = mapper.evaluate(20U);
    require(inactive.find("jump") != nullptr && inactive.find("jump")->released,
            "deactivating a context must preserve the release edge for its prior action");
}

void test_chords_tap_hold_and_gamepad_ingest() {
    input::Mapper mapper;
    std::string error;
    input::Context context{.name = "controls",
                           .bindings = {button_binding("tap", 84U, input::BindingMode::tap),
                                        button_binding("hold", 72U, input::BindingMode::hold),
                                        {.action = "chord",
                                         .control = {input::ControlKind::key, 75U, 0U},
                                         .chord = {{input::ControlKind::key, 17U, 0U}},
                                         .mode = input::BindingMode::level}}};
    context.bindings[1].hold_threshold_nanoseconds = 100U;
    require(mapper.add_context(std::move(context), &error), "control context must be admitted: " + error);
    require(mapper.ingest({.timestamp = 100U,
                           .device = 2U,
                           .type = platform::InputEventType::gamepad_button,
                           .payload = platform::GamepadInput{1U, 1.0F, true}},
                          &error),
            "gamepad button input must translate: " + error);
    require(mapper.queue({.timestamp = 100U,
                          .control = {input::ControlKind::key, 17U, 1U},
                          .kind = input::RawEventKind::button_down,
                          .value = 1.0F},
                         &error) &&
                mapper.queue({.timestamp = 100U,
                              .control = {input::ControlKind::key, 75U, 1U},
                              .kind = input::RawEventKind::button_down,
                              .value = 1.0F},
                             &error) &&
                mapper.queue({.timestamp = 100U,
                              .control = {input::ControlKind::key, 72U, 1U},
                              .kind = input::RawEventKind::button_down,
                              .value = 1.0F},
                             &error),
            "chord controls must queue: " + error);
    require(mapper.queue({.timestamp = 100U,
                          .control = {input::ControlKind::key, 84U, 1U},
                          .kind = input::RawEventKind::button_down,
                          .value = 1.0F},
                         &error) &&
                mapper.queue({.timestamp = 150U,
                              .control = {input::ControlKind::key, 84U, 1U},
                              .kind = input::RawEventKind::button_up,
                              .value = 0.0F},
                             &error),
            "tap controls must queue: " + error);
    const input::Frame frame = mapper.evaluate(200U);
    require(frame.find("tap") != nullptr && frame.find("tap")->pressed && frame.find("tap")->released,
            "a short press must generate a tap pulse");
    require(frame.find("chord") != nullptr && frame.find("chord")->down,
            "all chord controls must be held before a chord action fires");
    require(frame.find("hold") != nullptr && frame.find("hold")->down,
            "a held control must fire after its threshold");
}

void test_fail_closed_bounds_and_invalid_platform_events() {
    input::Mapper mapper({.max_contexts = 1U, .max_pending_events = 1U});
    std::string error;
    input::Context invalid{.name = "invalid", .bindings = {button_binding("bad", 0U)}};
    require(!mapper.add_context(std::move(invalid), &error), "invalid bindings must fail closed");
    require(!mapper.queue({.control = {input::ControlKind::key, 1U, 1U},
                           .kind = input::RawEventKind::axis,
                           .value = NAN},
                          &error),
            "non-finite raw input must fail closed");
    require(!mapper.ingest({.type = platform::InputEventType::text_input,
                            .payload = platform::TextInput{U'A'}},
                           &error),
            "text input must not be mistaken for gameplay intent");
    require(mapper.queue({.timestamp = 1U,
                          .control = {input::ControlKind::key, 1U, 1U},
                          .kind = input::RawEventKind::button_down,
                          .value = 1.0F},
                         &error),
            "the bounded queue must accept its one event");
    require(!mapper.queue({.timestamp = 2U,
                           .control = {input::ControlKind::key, 2U, 1U},
                           .kind = input::RawEventKind::button_down,
                           .value = 1.0F},
                          &error),
            "the bounded queue must reject overflow instead of dropping silently");
    const input::Frame frame = mapper.evaluate(1U);
    require(frame.events_applied == 1U && frame.rejected_events >= 3U,
            "the frame receipt must expose rejected input rather than hiding it");
}

void test_lost_key_release_fails_safe_to_neutral() {
    input::Mapper mapper({.max_contexts = 1U, .max_pending_events = 1U});
    std::string error;
    require(mapper.add_context({.name = "gameplay", .bindings = {button_binding("move", 87U)}}, &error),
            "bounded input mapper must accept a valid gameplay context");
    require(mapper.ingest({.timestamp = 10U,
                           .device = 1U,
                           .type = platform::InputEventType::key_down,
                           .payload = platform::KeyInput{.virtual_key = 87U}},
                          &error),
            "key-down must be admitted before the pending queue fills");
    require(!mapper.ingest({.timestamp = 11U,
                            .device = 1U,
                            .type = platform::InputEventType::key_up,
                            .payload = platform::KeyInput{.virtual_key = 87U}},
                           &error),
            "key-up must report backpressure rather than silently claim acceptance");
    const input::Frame recovered = mapper.evaluate(12U);
    const input::ActionState* move = recovered.find("move");
    require(recovered.input_reset && move != nullptr && !move->down && move->released,
            "a dropped release must force a visible neutral-state recovery instead of a stuck held action");

    input::Mapper focused;
    require(focused.add_context({.name = "gameplay",
                                 .bindings = {button_binding("move", 87U),
                                              {.action = "look",
                                               .control = {input::ControlKind::gamepad_axis, 1U, 1U},
                                               .mode = input::BindingMode::axis}}},
                                &error),
            "focus recovery mapper must accept a valid context");
    require(focused.ingest({.timestamp = 20U,
                            .device = 1U,
                            .type = platform::InputEventType::key_down,
                            .payload = platform::KeyInput{.virtual_key = 87U}},
                           &error),
            "focused key-down must be accepted");
    require(focused.ingest({.timestamp = 20U,
                            .device = 1U,
                            .type = platform::InputEventType::gamepad_axis,
                            .payload = platform::GamepadInput{.control = 1U, .value = 0.5F}},
                           &error),
            "focused axis input must be accepted");
    const input::Frame before_blur = focused.evaluate(21U);
    require(before_blur.find("move")->down && before_blur.find("look") != nullptr,
            "button and axis actions must be active before focus loss");
    require(focused.ingest({.timestamp = 22U, .type = platform::InputEventType::window_blur}, &error),
            "window blur must release controls through the normalized input mapper");
    const input::Frame blurred = focused.evaluate(22U);
    const input::ActionState* released = blurred.find("move");
    require(released != nullptr && !released->down && released->released,
            "focus loss must create a release edge for previously held keys");
    const input::ActionState* look = blurred.find("look");
    require(look == nullptr || look->value == 0.0F,
            "focus loss must neutralize persistent axes as well as release buttons");
}

void test_gamepad_disconnect_neutralizes_queued_state_and_preserves_other_devices() {
    input::Mapper mapper;
    std::string error;
    input::Context context{
        .name = "gameplay",
        .bindings = {{.action = "fire_device_3",
                      .control = {input::ControlKind::gamepad_button, 1U, 3U},
                      .mode = input::BindingMode::level},
                     {.action = "fire_device_4",
                      .control = {input::ControlKind::gamepad_button, 1U, 4U},
                      .mode = input::BindingMode::level},
                     {.action = "steer_device_3",
                      .control = {input::ControlKind::gamepad_axis, 2U, 3U},
                      .mode = input::BindingMode::axis}}};
    require(mapper.add_context(std::move(context), &error), "gamepad disconnect context must be admitted: " + error);
    require(mapper.ingest({.timestamp = 10U,
                           .device = 3U,
                           .type = platform::InputEventType::gamepad_button,
                           .payload = platform::GamepadInput{.control = 1U, .value = 1.0F, .pressed = true}},
                          &error),
            "gamepad 3 button-down must queue before evaluation");
    require(mapper.ingest({.timestamp = 11U,
                           .device = 3U,
                           .type = platform::InputEventType::gamepad_axis,
                           .payload = platform::GamepadInput{.control = 2U, .value = 0.75F}},
                          &error),
            "gamepad 3 axis sample must queue before evaluation");
    require(mapper.ingest({.timestamp = 12U,
                           .device = 4U,
                           .type = platform::InputEventType::gamepad_button,
                           .payload = platform::GamepadInput{.control = 1U, .value = 1.0F, .pressed = true}},
                          &error),
            "gamepad 4 button-down must queue before evaluation");
    require(mapper.ingest({.timestamp = 13U, .device = 3U,
                           .type = platform::InputEventType::gamepad_disconnected},
                          &error),
            "disconnect must append neutralization behind already queued device events");

    const input::Frame disconnected = mapper.evaluate(14U);
    const input::ActionState* removed_button = disconnected.find("fire_device_3");
    const input::ActionState* retained_button = disconnected.find("fire_device_4");
    const input::ActionState* removed_axis = disconnected.find("steer_device_3");
    require(removed_button != nullptr && !removed_button->down && removed_button->released,
            "disconnect before evaluate must release a queued button press from that device");
    require(retained_button != nullptr && retained_button->down,
            "a device-specific disconnect must not release another controller");
    require(removed_axis == nullptr || removed_axis->value == 0.0F,
            "disconnect before evaluate must neutralize a queued axis sample");
    const input::Frame next = mapper.evaluate(15U);
    const input::ActionState* stale_axis = next.find("steer_device_3");
    require(stale_axis == nullptr || stale_axis->value == 0.0F,
            "the disconnected controller axis must remain neutral on subsequent frames");
    require(!mapper.ingest({.timestamp = 16U,
                            .device = (std::uint64_t{1U} << 32U) + 3U,
                            .type = platform::InputEventType::gamepad_button,
                            .payload = platform::GamepadInput{.control = 1U, .value = 1.0F, .pressed = true}},
                           &error) && error.find("identity") != std::string::npos,
            "device IDs must not truncate and alias another controller's input state");
}

void test_mapper_bounds_tracked_control_state_and_resets_axes_on_overflow() {
    input::Mapper mapper({.max_contexts = 1U, .max_pending_events = 4U, .max_tracked_controls = 1U});
    std::string error;
    input::Context context{
        .name = "axes",
        .bindings = {{.action = "first",
                      .control = {input::ControlKind::gamepad_axis, 1U, 1U},
                      .mode = input::BindingMode::axis},
                     {.action = "second",
                      .control = {input::ControlKind::gamepad_axis, 2U, 1U},
                      .mode = input::BindingMode::axis}}};
    require(mapper.add_context(std::move(context), &error), "bounded axis context must be admitted: " + error);
    require(mapper.ingest({.timestamp = 20U,
                           .device = 1U,
                           .type = platform::InputEventType::gamepad_axis,
                           .payload = platform::GamepadInput{.control = 1U, .value = 0.5F}},
                          &error),
            "the first persistent control must be admitted");
    require(mapper.evaluate(21U).find("first") != nullptr, "the admitted axis must be visible");
    require(mapper.ingest({.timestamp = 22U,
                           .device = 1U,
                           .type = platform::InputEventType::gamepad_axis,
                           .payload = platform::GamepadInput{.control = 2U, .value = 0.75F}},
                          &error),
            "the second raw axis event is bounded in the pending queue");
    const input::Frame over_budget = mapper.evaluate(23U);
    require(over_budget.input_reset && over_budget.rejected_events == 1U,
            "persistent control-state exhaustion must be visible and trigger neutral recovery");
    const input::ActionState* first = over_budget.find("first");
    const input::ActionState* second = over_budget.find("second");
    require((first == nullptr || first->value == 0.0F) && (second == nullptr || second->value == 0.0F),
            "a tracked-state overflow must not leave prior or rejected axes active");
}

} // namespace

int main() {
    try {
        test_context_priority_and_edges();
        test_chords_tap_hold_and_gamepad_ingest();
        test_fail_closed_bounds_and_invalid_platform_events();
        test_lost_key_release_fails_safe_to_neutral();
        test_gamepad_disconnect_neutralizes_queued_state_and_preserves_other_devices();
        test_mapper_bounds_tracked_control_state_and_resets_axes_on_overflow();
        std::cout << "VANTA input tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA input test failure: " << error.what() << '\n';
        return 1;
    }
}
