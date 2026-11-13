#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "vanta/ui/primitives.hpp"

namespace vanta::ui {

inline constexpr std::size_t kMaxUiThemeRules = 4096U;
inline constexpr std::size_t kMaxUiStyleStates = kMaxUiTreeNodes;
inline constexpr float kMaxUiThemeTransitionSeconds = 10.0F;

enum class UiVisualState : std::uint8_t {
    normal,
    hovered,
    pressed,
    focused,
    selected,
    disabled,
};

struct UiStyle {
    UiColor background{0.0F, 0.0F, 0.0F, 0.0F};
    UiColor foreground{0.0F, 0.0F, 0.0F, 1.0F};
    UiColor border{0.0F, 0.0F, 0.0F, 0.0F};
    float border_width{0.0F};
    float corner_radius{0.0F};
    float opacity{1.0F};

    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const UiStyle&, const UiStyle&) noexcept = default;
};

struct UiStylePatch {
    std::optional<UiColor> background{};
    std::optional<UiColor> foreground{};
    std::optional<UiColor> border{};
    std::optional<float> border_width{};
    std::optional<float> corner_radius{};
    std::optional<float> opacity{};

    [[nodiscard]] bool valid() const noexcept;
    void apply(UiStyle& style) const noexcept;
    friend bool operator==(const UiStylePatch&, const UiStylePatch&) noexcept = default;
};

struct UiThemeRule {
    // An absent selector matches every role/state at that cascade level.
    std::optional<UiRole> role{};
    std::optional<UiVisualState> state{};
    std::optional<WidgetId> widget{};
    UiStylePatch patch{};

    [[nodiscard]] bool valid() const noexcept;
};

class UiTheme {
public:
    [[nodiscard]] bool set_base(UiStyle style) noexcept;
    [[nodiscard]] bool set_transition_seconds(float seconds) noexcept;
    [[nodiscard]] bool set_rule(UiThemeRule rule);
    [[nodiscard]] bool erase_rule(std::optional<UiRole> role, std::optional<UiVisualState> state,
                                  std::optional<WidgetId> widget = std::nullopt) noexcept;
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] UiStyle resolve(WidgetId widget, UiRole role, UiVisualState state) const noexcept;

    [[nodiscard]] const UiStyle& base() const noexcept { return base_; }
    [[nodiscard]] float transition_seconds() const noexcept { return transition_seconds_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::size_t rule_count() const noexcept { return rules_.size(); }

private:
    using RuleKey = std::tuple<WidgetId, std::uint16_t, std::uint16_t>;

    [[nodiscard]] static bool make_key(std::optional<UiRole> role, std::optional<UiVisualState> state,
                                       std::optional<WidgetId> widget, RuleKey& key) noexcept;
    [[nodiscard]] bool advance_revision() noexcept;
    void apply_rule(UiStyle& style, RuleKey key) const noexcept;

    UiStyle base_{};
    // Animation is opt-in; the caller chooses any transition duration.
    float transition_seconds_{0.0F};
    std::uint64_t revision_{1U};
    std::map<RuleKey, UiStylePatch> rules_{};
};

struct UiInteractionState {
    WidgetId widget{kInvalidWidgetId};
    bool hovered{false};
    bool pressed{false};
    bool focused{false};
    bool selected{false};

    [[nodiscard]] bool valid() const noexcept { return widget != kInvalidWidgetId; }
};

struct UiResolvedStyle {
    WidgetId widget{kInvalidWidgetId};
    UiVisualState state{UiVisualState::normal};
    UiStyle style{};

    [[nodiscard]] bool valid() const noexcept { return widget != kInvalidWidgetId && style.valid(); }
};

// Produces deterministic, bounded style snapshots. A disabled semantic node
// always overrides caller-provided hover/press/focus state. Transitions are
// presentation state only and never invoke application callbacks.
class UiThemeAnimator {
public:
    [[nodiscard]] bool resolve(const UiTree& tree, const UiTheme& theme,
                               std::span<const UiInteractionState> states, float delta_seconds,
                               std::vector<UiResolvedStyle>& output, std::string* error = nullptr);
    void reset() noexcept { tracked_.clear(); }
    [[nodiscard]] std::size_t tracked_widgets() const noexcept { return tracked_.size(); }

private:
    struct Transition {
        UiVisualState state{UiVisualState::normal};
        UiStyle from{};
        UiStyle target{};
        UiStyle current{};
        float elapsed_seconds{0.0F};
        std::uint64_t theme_revision{0U};
    };

    std::map<WidgetId, Transition> tracked_{};
};

} // namespace vanta::ui
