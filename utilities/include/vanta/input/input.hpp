#pragma once

#include <algorithm>
#include <compare>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "vanta/platform/types.hpp"

namespace vanta::input {

inline constexpr std::size_t kMaxContexts = 64U;
inline constexpr std::size_t kMaxBindingsPerContext = 256U;
inline constexpr std::size_t kMaxChordControls = 4U;
inline constexpr std::size_t kMaxPendingEvents = 4'096U;
inline constexpr std::size_t kMaxTrackedControls = 4'096U;
inline constexpr std::uint64_t kDefaultTapWindowNanoseconds = 250'000'000ULL;
inline constexpr std::uint64_t kDefaultHoldThresholdNanoseconds = 500'000'000ULL;

enum class ControlKind : std::uint8_t {
    key,
    mouse_button,
    mouse_axis,
    gamepad_button,
    gamepad_axis,
    microphone_feature,
};

struct Control {
    ControlKind kind{ControlKind::key};
    std::uint32_t code{0};
    // Zero is a wildcard in a binding and means any device of the same kind.
    std::uint32_t device{0};

    [[nodiscard]] bool valid() const noexcept {
        return static_cast<std::uint8_t>(kind) <= static_cast<std::uint8_t>(ControlKind::microphone_feature) &&
               code != 0U;
    }

    friend constexpr bool operator==(const Control&, const Control&) noexcept = default;
    friend constexpr auto operator<=>(const Control&, const Control&) noexcept = default;
};

enum class RawEventKind : std::uint8_t {
    button_down,
    button_up,
    axis,
};

struct RawEvent {
    std::uint64_t timestamp{0};
    Control control{};
    RawEventKind kind{RawEventKind::button_down};
    float value{0.0F};
    platform::ModifierMask modifiers{0};
    // Axis events for mouse motion/wheel are per-frame deltas. Device axes
    // and microphone features remain sampled values until replaced.
    bool delta{false};

    [[nodiscard]] bool valid() const noexcept {
        const bool kind_valid = static_cast<std::uint8_t>(kind) <= static_cast<std::uint8_t>(RawEventKind::axis);
        const bool button_value_valid = kind == RawEventKind::axis || value >= 0.0F;
        return control.valid() && kind_valid && std::isfinite(value) && button_value_valid;
    }
};

enum class BindingMode : std::uint8_t {
    level,
    axis,
    tap,
    hold,
};

struct Binding {
    std::string action{};
    Control control{};
    std::vector<Control> chord{};
    BindingMode mode{BindingMode::level};
    float scale{1.0F};
    float dead_zone{0.0F};
    std::uint64_t tap_window_nanoseconds{kDefaultTapWindowNanoseconds};
    std::uint64_t hold_threshold_nanoseconds{kDefaultHoldThresholdNanoseconds};
    bool invert{false};

    [[nodiscard]] bool valid() const noexcept;
};

struct Context {
    std::string name{};
    std::int32_t priority{0};
    bool active{true};
    std::vector<Binding> bindings{};

    [[nodiscard]] bool valid() const noexcept;
};

struct MapperConfig {
    std::size_t max_contexts{kMaxContexts};
    std::size_t max_pending_events{kMaxPendingEvents};
    std::size_t max_tracked_controls{kMaxTrackedControls};

    [[nodiscard]] bool valid() const noexcept {
        return max_contexts > 0U && max_contexts <= kMaxContexts && max_pending_events > 0U &&
               max_pending_events <= kMaxPendingEvents && max_tracked_controls > 0U &&
               max_tracked_controls <= kMaxTrackedControls;
    }
};

struct ActionState {
    bool down{false};
    bool pressed{false};
    bool released{false};
    float value{0.0F};
    std::uint64_t source_timestamp{0};

    friend constexpr bool operator==(const ActionState&, const ActionState&) noexcept = default;
};

struct Frame {
    std::uint64_t frame_index{0};
    std::uint64_t last_event_timestamp{0};
    std::size_t events_applied{0};
    std::size_t rejected_events{0};
    bool input_reset{false};
    std::map<std::string, ActionState, std::less<>> actions{};

    [[nodiscard]] const ActionState* find(std::string_view action) const noexcept {
        const auto found = actions.find(action);
        return found == actions.end() ? nullptr : &found->second;
    }
};

// Input is an intent surface. It retains physical control state and produces
// named action edges/axes; it never creates a World mutation or command.
class Mapper {
public:
    explicit Mapper(MapperConfig config = {});

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] const MapperConfig& config() const noexcept { return config_; }

    [[nodiscard]] bool add_context(Context context, std::string* error = nullptr);
    [[nodiscard]] bool remove_context(std::string_view name, std::string* error = nullptr);
    [[nodiscard]] bool set_context_active(std::string_view name, bool active, std::string* error = nullptr);
    [[nodiscard]] bool queue(RawEvent event, std::string* error = nullptr);
    [[nodiscard]] bool ingest(const platform::InputEvent& event, std::string* error = nullptr);

    [[nodiscard]] Frame evaluate(std::uint64_t now_timestamp);
    [[nodiscard]] std::uint64_t frame_index() const noexcept { return frame_index_; }
    [[nodiscard]] std::size_t context_count() const noexcept { return contexts_.size(); }

private:
    struct ButtonState {
        bool down{false};
        bool pressed_this_frame{false};
        bool released_this_frame{false};
        std::uint64_t press_timestamp{0};
        std::uint64_t release_timestamp{0};
        std::uint64_t release_duration{0};
    };

    [[nodiscard]] static bool matches(Control binding, Control actual) noexcept;
    [[nodiscard]] bool held(Control control) const noexcept;
    [[nodiscard]] bool pressed(Control control) const noexcept;
    [[nodiscard]] bool released(Control control) const noexcept;
    [[nodiscard]] std::uint64_t press_timestamp(Control control) const noexcept;
    [[nodiscard]] std::uint64_t release_duration(Control control) const noexcept;
    [[nodiscard]] float axis_value(Control control) const noexcept;
    [[nodiscard]] bool chord_held(const Binding& binding) const noexcept;
    [[nodiscard]] bool binding_active(const Binding& binding, std::uint64_t now_timestamp, ActionState& state) const;
    [[nodiscard]] bool enqueue_validated(RawEvent event, std::string* error);
    [[nodiscard]] bool ingest_many(const std::vector<RawEvent>& events, std::string* error);
    [[nodiscard]] bool apply_event(const RawEvent& event);
    void clear_frame_transitions() noexcept;

    MapperConfig config_{};
    bool valid_{false};
    std::map<std::string, Context, std::less<>> contexts_{};
    std::vector<RawEvent> pending_events_{};
    std::map<Control, ButtonState> buttons_{};
    std::map<Control, float> axes_{};
    std::map<Control, float> delta_axes_{};
    std::map<std::string, bool, std::less<>> previous_down_{};
    std::uint64_t frame_index_{0};
    std::uint64_t last_event_timestamp_{0};
    std::size_t rejected_events_{0};
    bool release_all_required_{false};
    bool release_mouse_required_{false};
};

} // namespace vanta::input
