#include "vanta/ui/theme.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace vanta::ui {

namespace {

[[nodiscard]] bool finite(float value) noexcept { return std::isfinite(value); }

[[nodiscard]] bool valid_role(UiRole role) noexcept {
    return static_cast<std::uint8_t>(role) <= static_cast<std::uint8_t>(UiRole::overlay);
}

[[nodiscard]] bool valid_state(UiVisualState state) noexcept {
    return static_cast<std::uint8_t>(state) <= static_cast<std::uint8_t>(UiVisualState::disabled);
}

[[nodiscard]] UiVisualState choose_state(const UiNode& node, const UiInteractionState* state) noexcept {
    if (node.accessibility.disabled) return UiVisualState::disabled;
    if (state == nullptr) return UiVisualState::normal;
    if (state->pressed) return UiVisualState::pressed;
    if (state->focused) return UiVisualState::focused;
    if (state->hovered) return UiVisualState::hovered;
    if (state->selected) return UiVisualState::selected;
    return UiVisualState::normal;
}

[[nodiscard]] float interpolate(float from, float to, float amount) noexcept {
    return std::lerp(from, to, amount);
}

[[nodiscard]] UiColor interpolate(UiColor from, UiColor to, float amount) noexcept {
    return {interpolate(from.r, to.r, amount), interpolate(from.g, to.g, amount),
            interpolate(from.b, to.b, amount), interpolate(from.a, to.a, amount)};
}

[[nodiscard]] UiStyle interpolate(UiStyle from, UiStyle to, float amount) noexcept {
    return {interpolate(from.background, to.background, amount),
            interpolate(from.foreground, to.foreground, amount),
            interpolate(from.border, to.border, amount),
            interpolate(from.border_width, to.border_width, amount),
            interpolate(from.corner_radius, to.corner_radius, amount),
            interpolate(from.opacity, to.opacity, amount)};
}

void set_error(std::string* error, const char* message) {
    if (error != nullptr) *error = message;
}

} // namespace

bool UiStyle::valid() const noexcept {
    return background.finite() && foreground.finite() && border.finite() && finite(border_width) &&
           finite(corner_radius) && finite(opacity) && border_width >= 0.0F && border_width <= 4096.0F &&
           corner_radius >= 0.0F && corner_radius <= 1.0e6F && opacity >= 0.0F && opacity <= 1.0F;
}

bool UiStylePatch::valid() const noexcept {
    return (!background.has_value() || background->finite()) && (!foreground.has_value() || foreground->finite()) &&
           (!border.has_value() || border->finite()) &&
           (!border_width.has_value() || (finite(*border_width) && *border_width >= 0.0F && *border_width <= 4096.0F)) &&
           (!corner_radius.has_value() ||
            (finite(*corner_radius) && *corner_radius >= 0.0F && *corner_radius <= 1.0e6F)) &&
           (!opacity.has_value() || (finite(*opacity) && *opacity >= 0.0F && *opacity <= 1.0F));
}

void UiStylePatch::apply(UiStyle& style) const noexcept {
    if (background.has_value()) style.background = *background;
    if (foreground.has_value()) style.foreground = *foreground;
    if (border.has_value()) style.border = *border;
    if (border_width.has_value()) style.border_width = *border_width;
    if (corner_radius.has_value()) style.corner_radius = *corner_radius;
    if (opacity.has_value()) style.opacity = *opacity;
}

bool UiThemeRule::valid() const noexcept {
    return (!role.has_value() || valid_role(*role)) && (!state.has_value() || valid_state(*state)) &&
           (!widget.has_value() || *widget != kInvalidWidgetId) && patch.valid();
}

bool UiTheme::advance_revision() noexcept {
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return false;
    ++revision_;
    return true;
}

bool UiTheme::set_base(UiStyle style) noexcept {
    if (!style.valid()) return false;
    if (base_ == style) return true;
    if (!advance_revision()) return false;
    base_ = style;
    return true;
}

bool UiTheme::set_transition_seconds(float seconds) noexcept {
    if (!finite(seconds) || seconds < 0.0F || seconds > kMaxUiThemeTransitionSeconds) return false;
    if (transition_seconds_ == seconds) return true;
    if (!advance_revision()) return false;
    transition_seconds_ = seconds;
    return true;
}

bool UiTheme::make_key(std::optional<UiRole> role, std::optional<UiVisualState> state,
                       std::optional<WidgetId> widget, RuleKey& key) noexcept {
    if ((role.has_value() && !valid_role(*role)) || (state.has_value() && !valid_state(*state)) ||
        (widget.has_value() && *widget == kInvalidWidgetId)) return false;
    key = {widget.value_or(kInvalidWidgetId),
           role.has_value() ? static_cast<std::uint16_t>(static_cast<std::uint8_t>(*role) + 1U) : 0U,
           state.has_value() ? static_cast<std::uint16_t>(static_cast<std::uint8_t>(*state) + 1U) : 0U};
    return true;
}

bool UiTheme::set_rule(UiThemeRule rule) {
    if (!rule.valid()) return false;
    RuleKey key{};
    if (!make_key(rule.role, rule.state, rule.widget, key)) return false;
    const auto existing = rules_.find(key);
    if (existing != rules_.end() && existing->second == rule.patch) return true;
    if (existing == rules_.end() && rules_.size() >= kMaxUiThemeRules) return false;
    if (revision_ == std::numeric_limits<std::uint64_t>::max()) return false;
    rules_.insert_or_assign(key, std::move(rule.patch));
    return advance_revision();
}

bool UiTheme::erase_rule(std::optional<UiRole> role, std::optional<UiVisualState> state,
                         std::optional<WidgetId> widget) noexcept {
    RuleKey key{};
    if (!make_key(role, state, widget, key)) return false;
    const auto found = rules_.find(key);
    if (found == rules_.end() || revision_ == std::numeric_limits<std::uint64_t>::max()) return false;
    rules_.erase(found);
    return advance_revision();
}

bool UiTheme::valid() const noexcept {
    if (!base_.valid() || !finite(transition_seconds_) || transition_seconds_ < 0.0F ||
        transition_seconds_ > kMaxUiThemeTransitionSeconds || rules_.size() > kMaxUiThemeRules) {
        return false;
    }
    for (const auto& [key, patch] : rules_) {
        const bool role_valid = std::get<1>(key) == 0U ||
                                std::get<1>(key) <= static_cast<std::uint16_t>(UiRole::overlay) + 1U;
        const bool state_valid = std::get<2>(key) == 0U ||
                                 std::get<2>(key) <= static_cast<std::uint16_t>(UiVisualState::disabled) + 1U;
        if (!role_valid || !state_valid || !patch.valid()) return false;
    }
    return true;
}

void UiTheme::apply_rule(UiStyle& style, RuleKey key) const noexcept {
    const auto found = rules_.find(key);
    if (found != rules_.end()) found->second.apply(style);
}

UiStyle UiTheme::resolve(WidgetId widget, UiRole role, UiVisualState state) const noexcept {
    UiStyle style = base_;
    if (!valid_role(role) || !valid_state(state)) return style;
    const auto role_key = static_cast<std::uint16_t>(static_cast<std::uint8_t>(role) + 1U);
    const auto state_key = static_cast<std::uint16_t>(static_cast<std::uint8_t>(state) + 1U);
    // Cascade order: base, global, state, role, role/state, widget, widget/state.
    apply_rule(style, {0U, 0U, 0U});
    apply_rule(style, {0U, 0U, state_key});
    apply_rule(style, {0U, role_key, 0U});
    apply_rule(style, {0U, role_key, state_key});
    if (widget != kInvalidWidgetId) {
        apply_rule(style, {widget, 0U, 0U});
        apply_rule(style, {widget, 0U, state_key});
    }
    return style;
}

bool UiThemeAnimator::resolve(const UiTree& tree, const UiTheme& theme,
                              std::span<const UiInteractionState> states, float delta_seconds,
                              std::vector<UiResolvedStyle>& output, std::string* error) {
    if (error != nullptr) error->clear();
    if (!tree.valid() || !theme.valid() || !finite(delta_seconds) || delta_seconds < 0.0F || delta_seconds > 1.0F ||
        states.size() > kMaxUiStyleStates) {
        set_error(error, "UI theme resolution requires a valid tree/theme, bounded states, and finite delta time");
        return false;
    }

    std::vector<const UiNode*> nodes;
    std::set<WidgetId> widget_ids;
    std::vector<const UiNode*> pending{&tree.root};
    while (!pending.empty()) {
        const UiNode* node = pending.back();
        pending.pop_back();
        nodes.push_back(node);
        widget_ids.insert(node->id);
        for (auto child = node->children.rbegin(); child != node->children.rend(); ++child) {
            pending.push_back(&*child);
        }
    }

    std::map<WidgetId, const UiInteractionState*> indexed_states;
    for (const UiInteractionState& state : states) {
        if (!state.valid() || widget_ids.find(state.widget) == widget_ids.end() ||
            !indexed_states.emplace(state.widget, &state).second) {
            set_error(error, "UI theme state is invalid, duplicated, or names an unknown widget");
            return false;
        }
    }

    std::map<WidgetId, Transition> next_tracked;
    std::vector<UiResolvedStyle> next_output;
    next_output.reserve(nodes.size());
    for (const UiNode* node : nodes) {
        const auto state_entry = indexed_states.find(node->id);
        const UiVisualState visual_state = choose_state(
            *node, state_entry == indexed_states.end() ? nullptr : state_entry->second);
        const UiStyle target = theme.resolve(node->id, node->role, visual_state);
        const auto previous = tracked_.find(node->id);
        Transition transition{};
        if (previous == tracked_.end()) {
            transition = {visual_state, target, target, target, theme.transition_seconds(), theme.revision()};
        } else {
            transition = previous->second;
            if (transition.state != visual_state || transition.theme_revision != theme.revision() ||
                transition.target != target) {
                transition.state = visual_state;
                transition.from = transition.current;
                transition.target = target;
                transition.elapsed_seconds = 0.0F;
                transition.theme_revision = theme.revision();
            }
            const float duration = theme.transition_seconds();
            if (duration <= 0.0F) {
                transition.elapsed_seconds = duration;
                transition.current = transition.target;
            } else {
                transition.elapsed_seconds = std::min(duration, transition.elapsed_seconds + delta_seconds);
                transition.current = interpolate(transition.from, transition.target,
                                                 transition.elapsed_seconds / duration);
            }
        }
        if (!transition.current.valid()) {
            set_error(error, "UI theme interpolation produced an invalid style");
            return false;
        }
        next_tracked.emplace(node->id, transition);
        next_output.push_back({node->id, visual_state, transition.current});
    }

    tracked_.swap(next_tracked);
    output.swap(next_output);
    return true;
}

} // namespace vanta::ui
