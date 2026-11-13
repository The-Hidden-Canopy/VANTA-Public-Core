#include "vanta/input/input.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace vanta::input {

namespace {

constexpr std::size_t kMaxActionName = 96U;
constexpr std::size_t kMaxContextName = 96U;

[[nodiscard]] bool valid_mode(BindingMode mode) noexcept {
    return static_cast<std::uint8_t>(mode) <= static_cast<std::uint8_t>(BindingMode::hold);
}

[[nodiscard]] bool is_button_control(ControlKind kind) noexcept {
    return kind == ControlKind::key || kind == ControlKind::mouse_button || kind == ControlKind::gamepad_button;
}

[[nodiscard]] bool is_axis_control(ControlKind kind) noexcept {
    return kind == ControlKind::mouse_axis || kind == ControlKind::gamepad_axis ||
           kind == ControlKind::microphone_feature;
}

[[nodiscard]] bool valid_axis_binding(const Binding& binding) noexcept {
    return binding.mode != BindingMode::axis || is_axis_control(binding.control.kind);
}

} // namespace

bool Binding::valid() const noexcept {
    if (action.empty() || action.size() > kMaxActionName || !control.valid() || !valid_mode(mode) ||
        !std::isfinite(scale) || scale == 0.0F || std::fabs(scale) > 8.0F || !std::isfinite(dead_zone) ||
        dead_zone < 0.0F || dead_zone >= 1.0F || tap_window_nanoseconds == 0U ||
        tap_window_nanoseconds > 5'000'000'000ULL || hold_threshold_nanoseconds == 0U ||
        hold_threshold_nanoseconds > 30'000'000'000ULL || !valid_axis_binding(*this)) {
        return false;
    }
    if (mode == BindingMode::axis && !is_axis_control(control.kind)) return false;
    if (mode != BindingMode::axis && !is_button_control(control.kind)) return false;
    if (chord.size() > kMaxChordControls) return false;
    for (const Control chord_control : chord) {
        if (!chord_control.valid() || !is_button_control(chord_control.kind)) return false;
    }
    return true;
}

bool Context::valid() const noexcept {
    if (name.empty() || name.size() > kMaxContextName || bindings.empty() || bindings.size() > kMaxBindingsPerContext) {
        return false;
    }
    for (const Binding& binding : bindings) {
        if (!binding.valid()) return false;
    }
    return true;
}

Mapper::Mapper(MapperConfig config) : config_(config), valid_(config.valid()) {
    pending_events_.reserve(config_.valid() ? config_.max_pending_events : 0U);
}

bool Mapper::add_context(Context context, std::string* error) {
    if (!valid_ || !context.valid()) {
        if (error != nullptr) *error = "input mapper or context is invalid";
        return false;
    }
    if (contexts_.size() >= config_.max_contexts) {
        if (error != nullptr) *error = "input context budget is exhausted";
        return false;
    }
    if (contexts_.contains(context.name)) {
        if (error != nullptr) *error = "input context already exists";
        return false;
    }
    contexts_.emplace(context.name, std::move(context));
    return true;
}

bool Mapper::remove_context(std::string_view name, std::string* error) {
    const auto found = contexts_.find(name);
    if (found == contexts_.end()) {
        if (error != nullptr) *error = "input context is not present";
        return false;
    }
    contexts_.erase(found);
    return true;
}

bool Mapper::set_context_active(std::string_view name, bool active, std::string* error) {
    const auto found = contexts_.find(name);
    if (found == contexts_.end()) {
        if (error != nullptr) *error = "input context is not present";
        return false;
    }
    found->second.active = active;
    return true;
}

bool Mapper::queue(RawEvent event, std::string* error) {
    if (!event.valid()) {
        ++rejected_events_;
        if (error != nullptr) *error = "raw input event is invalid";
        return false;
    }
    return enqueue_validated(event, error);
}

bool Mapper::ingest(const platform::InputEvent& event, std::string* error) {
    std::vector<RawEvent> translated;
    translated.reserve(2U);
    const auto device_id_fits_mapper = [this, &event, error] {
        if (event.device <= std::numeric_limits<std::uint32_t>::max()) return true;
        if (rejected_events_ < std::numeric_limits<std::size_t>::max()) ++rejected_events_;
        if (error != nullptr) *error = "gamepad device identity exceeds the input mapper's bounded identifier";
        return false;
    };
    const auto add_button = [&](ControlKind kind, std::uint32_t code, bool down) {
        translated.push_back({event.timestamp,
                              {kind, code, static_cast<std::uint32_t>(event.device)},
                              down ? RawEventKind::button_down : RawEventKind::button_up,
                              down ? 1.0F : 0.0F,
                              event.modifiers,
                              false});
    };
    const auto add_axis = [&](ControlKind kind, std::uint32_t code, float value, bool delta) {
        translated.push_back({event.timestamp,
                              {kind, code, static_cast<std::uint32_t>(event.device)},
                              RawEventKind::axis,
                              value,
                              event.modifiers,
                              delta});
    };

    switch (event.type) {
    case platform::InputEventType::key_down:
    case platform::InputEventType::key_up: {
        const auto* payload = std::get_if<platform::KeyInput>(&event.payload);
        if (payload == nullptr || (payload->physical_key == 0U && payload->virtual_key == 0U)) break;
        const std::uint32_t code = payload->physical_key != 0U ? payload->physical_key : payload->virtual_key;
        add_button(ControlKind::key, code, event.type == platform::InputEventType::key_down);
        break;
    }
    case platform::InputEventType::pointer_down:
    case platform::InputEventType::pointer_up: {
        const auto* payload = std::get_if<platform::PointerInput>(&event.payload);
        if (payload == nullptr || payload->button == 0U) break;
        add_button(ControlKind::mouse_button, payload->button,
                   event.type == platform::InputEventType::pointer_down);
        break;
    }
    case platform::InputEventType::pointer_move: {
        const auto* payload = std::get_if<platform::PointerInput>(&event.payload);
        if (payload == nullptr) break;
        add_axis(ControlKind::mouse_axis, 1U, payload->delta_x, true);
        add_axis(ControlKind::mouse_axis, 2U, payload->delta_y, true);
        break;
    }
    case platform::InputEventType::pointer_wheel: {
        const auto* payload = std::get_if<platform::WheelInput>(&event.payload);
        if (payload == nullptr) break;
        add_axis(ControlKind::mouse_axis, 3U, payload->delta, true);
        break;
    }
    case platform::InputEventType::gamepad_button: {
        if (!device_id_fits_mapper()) return false;
        const auto* payload = std::get_if<platform::GamepadInput>(&event.payload);
        if (payload == nullptr || payload->control == 0U) break;
        add_button(ControlKind::gamepad_button, payload->control, payload->pressed);
        break;
    }
    case platform::InputEventType::gamepad_axis: {
        if (!device_id_fits_mapper()) return false;
        const auto* payload = std::get_if<platform::GamepadInput>(&event.payload);
        if (payload == nullptr || payload->control == 0U) break;
        add_axis(ControlKind::gamepad_axis, payload->control, payload->value, false);
        break;
    }
    case platform::InputEventType::window_blur:
        release_all_required_ = true;
        return true;
    case platform::InputEventType::pointer_capture_lost:
        release_mouse_required_ = true;
        return true;
    case platform::InputEventType::gamepad_disconnected: {
        if (!device_id_fits_mapper()) return false;
        const std::uint32_t device = static_cast<std::uint32_t>(event.device);
        const auto belongs_to_disconnected_device = [device](const Control control) {
            return (control.kind == ControlKind::gamepad_button || control.kind == ControlKind::gamepad_axis) &&
                   (device == 0U || control.device == device);
        };
        std::uint64_t release_timestamp = event.timestamp;
        for (const auto& [control, state] : buttons_) {
            if (state.down && belongs_to_disconnected_device(control)) {
                release_timestamp = std::max(release_timestamp, state.press_timestamp);
            }
        }
        for (const RawEvent& pending : pending_events_) {
            if (belongs_to_disconnected_device(pending.control)) {
                release_timestamp = std::max(release_timestamp, pending.timestamp);
            }
        }

        // Include both already-evaluated state and gamepad events still in the
        // queue. A disconnect arriving before evaluate() must not allow an
        // earlier queued press or axis sample to outlive the device.
        std::map<Control, RawEvent> neutral_events;
        const auto add_neutral = [&](const Control control, const RawEventKind kind) {
            neutral_events.insert_or_assign(
                control, RawEvent{release_timestamp, control, kind, 0.0F, event.modifiers, false});
        };
        for (const auto& [control, state] : buttons_) {
            if (state.down && control.kind == ControlKind::gamepad_button && belongs_to_disconnected_device(control))
                add_neutral(control, RawEventKind::button_up);
        }
        for (const auto& [control, value] : axes_) {
            (void)value;
            if (control.kind == ControlKind::gamepad_axis && belongs_to_disconnected_device(control)) {
                add_neutral(control, RawEventKind::axis);
            }
        }
        for (const RawEvent& pending : pending_events_) {
            if (!belongs_to_disconnected_device(pending.control)) continue;
            if (pending.control.kind == ControlKind::gamepad_button && pending.kind != RawEventKind::axis) {
                add_neutral(pending.control, RawEventKind::button_up);
            } else if (pending.control.kind == ControlKind::gamepad_axis && pending.kind == RawEventKind::axis &&
                       !pending.delta) {
                add_neutral(pending.control, RawEventKind::axis);
            }
        }
        translated.reserve(neutral_events.size());
        for (const auto& [control, neutral] : neutral_events) {
            (void)control;
            translated.push_back(neutral);
        }
        if (translated.empty()) return true;
        break;
    }
    default:
        break;
    }

    if (translated.empty()) {
        ++rejected_events_;
        if (error != nullptr) *error = "platform event is not a supported gameplay input";
        return false;
    }
    return ingest_many(translated, error);
}

Frame Mapper::evaluate(std::uint64_t now_timestamp) {
    Frame frame{};
    frame.frame_index = ++frame_index_;
    frame.last_event_timestamp = last_event_timestamp_;
    frame.rejected_events = rejected_events_;
    rejected_events_ = 0U;

    for (const RawEvent& event : pending_events_) {
        frame.last_event_timestamp = std::max(frame.last_event_timestamp, event.timestamp);
        if (apply_event(event)) {
            ++frame.events_applied;
        } else if (frame.rejected_events < std::numeric_limits<std::size_t>::max()) {
            ++frame.rejected_events;
            release_all_required_ = true;
        }
    }
    pending_events_.clear();
    if (release_all_required_ || release_mouse_required_) {
        for (auto& [control, state] : buttons_) {
            (void)control;
            if (release_mouse_required_ && !release_all_required_ && control.kind != ControlKind::mouse_button) continue;
            if (!state.down) continue;
            state.down = false;
            state.released_this_frame = true;
            state.release_timestamp = now_timestamp;
            state.release_duration = now_timestamp >= state.press_timestamp ? now_timestamp - state.press_timestamp : 0U;
        }
        if (release_all_required_) axes_.clear();
        delta_axes_.clear();
        release_all_required_ = false;
        release_mouse_required_ = false;
        frame.input_reset = true;
    }
    last_event_timestamp_ = frame.last_event_timestamp;

    std::vector<const Context*> contexts;
    contexts.reserve(contexts_.size());
    for (const auto& [name, context] : contexts_) {
        (void)name;
        if (context.active) contexts.push_back(&context);
    }
    std::stable_sort(contexts.begin(), contexts.end(), [](const Context* left, const Context* right) {
        if (left->priority != right->priority) return left->priority > right->priority;
        return left->name < right->name;
    });

    std::map<std::string, bool, std::less<>> claimed;
    for (const Context* context : contexts) {
        std::map<std::string, ActionState, std::less<>> candidates;
        for (const Binding& binding : context->bindings) {
            ActionState state{};
            if (!binding_active(binding, now_timestamp, state)) continue;
            auto [found, inserted] = candidates.emplace(binding.action, state);
            if (!inserted) {
                found->second.down = found->second.down || state.down;
                found->second.pressed = found->second.pressed || state.pressed;
                found->second.released = found->second.released || state.released;
                found->second.value = std::clamp(found->second.value + state.value, -1.0F, 1.0F);
                found->second.source_timestamp = std::max(found->second.source_timestamp, state.source_timestamp);
            }
        }
        for (auto& [action, state] : candidates) {
            if (claimed.contains(action)) continue;
            claimed.emplace(action, true);
            const auto previous = previous_down_.find(action);
            const bool was_down = previous != previous_down_.end() && previous->second;
            if (!state.pressed && !state.released) {
                state.pressed = state.down && !was_down;
                state.released = !state.down && was_down;
            }
            frame.actions.emplace(action, state);
        }
    }

    for (const auto& [action, was_down] : previous_down_) {
        if (!was_down || frame.actions.contains(action)) continue;
        frame.actions.emplace(action, ActionState{.down = false, .pressed = false, .released = true});
    }
    previous_down_.clear();
    for (const auto& [action, state] : frame.actions) previous_down_[action] = state.down;
    clear_frame_transitions();
    return frame;
}

bool Mapper::matches(Control binding, Control actual) noexcept {
    return binding.kind == actual.kind && binding.code == actual.code &&
           (binding.device == 0U || binding.device == actual.device);
}

bool Mapper::held(Control control) const noexcept {
    for (const auto& [actual, state] : buttons_) {
        if (state.down && matches(control, actual)) return true;
    }
    return false;
}

bool Mapper::pressed(Control control) const noexcept {
    for (const auto& [actual, state] : buttons_) {
        if (state.pressed_this_frame && matches(control, actual)) return true;
    }
    return false;
}

bool Mapper::released(Control control) const noexcept {
    for (const auto& [actual, state] : buttons_) {
        if (state.released_this_frame && matches(control, actual)) return true;
    }
    return false;
}

std::uint64_t Mapper::press_timestamp(Control control) const noexcept {
    std::uint64_t result = std::numeric_limits<std::uint64_t>::max();
    for (const auto& [actual, state] : buttons_) {
        if (state.down && matches(control, actual)) result = std::min(result, state.press_timestamp);
    }
    return result == std::numeric_limits<std::uint64_t>::max() ? 0U : result;
}

std::uint64_t Mapper::release_duration(Control control) const noexcept {
    std::uint64_t result = std::numeric_limits<std::uint64_t>::max();
    for (const auto& [actual, state] : buttons_) {
        if (state.released_this_frame && matches(control, actual)) result = std::min(result, state.release_duration);
    }
    return result == std::numeric_limits<std::uint64_t>::max() ? std::numeric_limits<std::uint64_t>::max() : result;
}

float Mapper::axis_value(Control control) const noexcept {
    float value = 0.0F;
    const auto& values = control.kind == ControlKind::mouse_axis ? delta_axes_ : axes_;
    for (const auto& [actual, sample] : values) {
        if (matches(control, actual)) value += sample;
    }
    return std::clamp(value, -1.0F, 1.0F);
}

bool Mapper::chord_held(const Binding& binding) const noexcept {
    for (const Control control : binding.chord) {
        if (!held(control)) return false;
    }
    return true;
}

bool Mapper::binding_active(const Binding& binding, std::uint64_t now_timestamp, ActionState& state) const {
    const bool chord_active = chord_held(binding);
    if (binding.mode == BindingMode::axis) {
        float value = axis_value(binding.control);
        if (std::fabs(value) <= binding.dead_zone) value = 0.0F;
        if (value == 0.0F || !chord_active) return false;
        value = (value < 0.0F ? (value + binding.dead_zone) : (value - binding.dead_zone)) /
                (1.0F - binding.dead_zone);
        if (binding.invert) value = -value;
        state.down = true;
        state.value = std::clamp(value * binding.scale, -1.0F, 1.0F);
        state.source_timestamp = last_event_timestamp_;
        return true;
    }

    if (binding.mode == BindingMode::tap) {
        const std::uint64_t duration = release_duration(binding.control);
        if (!chord_active || !released(binding.control) || duration > binding.tap_window_nanoseconds) return false;
        state.pressed = true;
        state.released = true;
        state.value = binding.scale;
        state.source_timestamp = last_event_timestamp_;
        return true;
    }

    if (!chord_active) return false;
    if (!held(binding.control)) {
        if (!released(binding.control)) return false;
        state.released = true;
        state.source_timestamp = last_event_timestamp_;
        return true;
    }
    if (binding.mode == BindingMode::hold) {
        const std::uint64_t started = press_timestamp(binding.control);
        if (started == 0U || now_timestamp < started || now_timestamp - started < binding.hold_threshold_nanoseconds) {
            return false;
        }
    }
    state.down = true;
    state.value = binding.scale;
    state.source_timestamp = press_timestamp(binding.control);
    return true;
}

bool Mapper::enqueue_validated(RawEvent event, std::string* error) {
    if (!valid_ || pending_events_.size() >= config_.max_pending_events) {
        ++rejected_events_;
        release_all_required_ = true;
        if (error != nullptr) *error = !valid_ ? "input mapper is invalid" : "input event queue is full";
        return false;
    }
    pending_events_.push_back(event);
    return true;
}

bool Mapper::ingest_many(const std::vector<RawEvent>& events, std::string* error) {
    if (!valid_ || events.empty() || events.size() > config_.max_pending_events - pending_events_.size()) {
        ++rejected_events_;
        if (valid_ && events.size() > config_.max_pending_events - pending_events_.size()) release_all_required_ = true;
        if (error != nullptr) *error = "input event batch exceeds the bounded queue";
        return false;
    }
    for (const RawEvent event : events) {
        if (!event.valid()) {
            ++rejected_events_;
            if (error != nullptr) *error = "translated platform input is invalid";
            return false;
        }
    }
    pending_events_.insert(pending_events_.end(), events.begin(), events.end());
    return true;
}

bool Mapper::apply_event(const RawEvent& event) {
    if (event.kind == RawEventKind::axis) {
        if (!event.delta && event.value == 0.0F) {
            axes_.erase(event.control);
            return true;
        }
        auto& samples = event.delta ? delta_axes_ : axes_;
        auto found = samples.find(event.control);
        if (event.delta && event.value == 0.0F) return true;
        if (found == samples.end() && buttons_.size() + axes_.size() + delta_axes_.size() >=
                                          config_.max_tracked_controls) {
            return false;
        }
        const float next_value = event.delta ? event.value + (found == samples.end() ? 0.0F : found->second)
                                             : event.value;
        if (!std::isfinite(next_value)) return false;
        if (event.delta && next_value == 0.0F) {
            if (found != samples.end()) samples.erase(found);
        } else if (found == samples.end()) {
            samples.emplace(event.control, next_value);
        } else {
            found->second = next_value;
        }
        return true;
    }
    if (event.kind == RawEventKind::button_down) {
        auto found = buttons_.find(event.control);
        if (found == buttons_.end()) {
            if (buttons_.size() + axes_.size() + delta_axes_.size() >= config_.max_tracked_controls) return false;
            found = buttons_.emplace(event.control, ButtonState{}).first;
        }
        ButtonState& state = found->second;
        if (!state.down) {
            state.down = true;
            state.press_timestamp = event.timestamp;
            state.pressed_this_frame = true;
        }
        return true;
    }
    auto found = buttons_.find(event.control);
    if (found == buttons_.end()) return true;
    ButtonState& state = found->second;
    if (state.down) {
        state.down = false;
        state.released_this_frame = true;
        state.release_timestamp = event.timestamp;
        state.release_duration = event.timestamp >= state.press_timestamp ? event.timestamp - state.press_timestamp : 0U;
    }
    return true;
}

void Mapper::clear_frame_transitions() noexcept {
    for (auto it = buttons_.begin(); it != buttons_.end();) {
        if (!it->second.down && it->second.released_this_frame) {
            it = buttons_.erase(it);
        } else {
            it->second.pressed_this_frame = false;
            it->second.released_this_frame = false;
            ++it;
        }
    }
    delta_axes_.clear();
}

} // namespace vanta::input
