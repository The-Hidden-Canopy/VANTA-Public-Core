#include "vanta/input/mapping.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace vanta::input {
namespace {
bool name_valid(std::string_view value) {
    return !value.empty() && value.size() <= 96 &&
           std::none_of(value.begin(), value.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
bool axis(DeviceControlKind kind) {
    return kind == DeviceControlKind::gamepad_axis || kind == DeviceControlKind::pointer_axis;
}
}

bool ControlReference::valid() const noexcept {
    return static_cast<unsigned>(kind) <= static_cast<unsigned>(DeviceControlKind::pointer_axis) && code != 0;
}

bool ActionBinding::valid() const noexcept {
    constexpr auto modifiers_mask = platform::modifier_shift | platform::modifier_control |
                                    platform::modifier_alt | platform::modifier_super;
    if (!ControlReference{kind, code, device}.valid() || !name_valid(action) ||
        !std::isfinite(scale) || std::fabs(scale) > 8 ||
        !std::isfinite(axis_threshold) || axis_threshold < 0 || axis_threshold >= 1 ||
        static_cast<unsigned>(gesture) > static_cast<unsigned>(Gesture::toggle) ||
        (axis(kind) && gesture != Gesture::level) || (modifiers & ~modifiers_mask) != 0 || chord.size() > 4 ||
        !std::isfinite(dead_zone) || dead_zone < 0 || !std::isfinite(saturation) || saturation > 1 ||
        saturation <= dead_zone || !std::isfinite(exponent) || exponent < 0.1F || exponent > 8 ||
        tap_ns == 0 || tap_ns > 5'000'000'000ULL || hold_ns == 0 || hold_ns > 30'000'000'000ULL ||
        double_tap_ns == 0 || double_tap_ns > 5'000'000'000ULL) return false;
    for (std::size_t i = 0; i < chord.size(); ++i) {
        const auto& c = chord[i];
        if (!c.valid() || axis(c.kind) || (c.kind == kind && c.code == code &&
            (c.device == 0 || device == 0 || c.device == device))) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (c.kind == chord[j].kind && c.code == chord[j].code &&
                (!c.device || !chord[j].device || c.device == chord[j].device)) return false;
    }
    return true;
}

bool MappingSet::valid() const noexcept {
    if (!name_valid(name) || bindings.size() > kMaxMappingBindings) return false;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const auto& b = bindings[i];
        if (!b.valid()) return false;
        for (std::size_t j = 0; j < i; ++j) {
            const auto& a = bindings[j];
            // Same primary is legal only with distinct chord/modifier predicates.
            if (a.kind == b.kind && a.code == b.code && (a.device == 0 || b.device == 0 || a.device == b.device) &&
                a.modifiers == b.modifiers && std::is_permutation(a.chord.begin(),a.chord.end(),b.chord.begin(),b.chord.end())) return false;
        }
    }
    return true;
}

bool AccessibilityPreferences::valid() const noexcept {
    const auto sensitivity = [](float v) { return std::isfinite(v) && v >= 0.05F && v <= 8; };
    if (!sensitivity(pointer_sensitivity) || !sensitivity(gamepad_sensitivity) ||
        toggle_actions.size() > kMaxMappingBindings) return false;
    for (std::size_t i = 0; i < toggle_actions.size(); ++i) {
        if (!name_valid(toggle_actions[i])) return false;
        for (std::size_t j = 0; j < i; ++j) if (toggle_actions[i] == toggle_actions[j]) return false;
    }
    return true;
}

bool AccessibilityPreferences::toggles(std::string_view action) const noexcept {
    return std::find(toggle_actions.begin(), toggle_actions.end(), action) != toggle_actions.end();
}

bool UserProfile::valid(std::string* error) const {
    const auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (version != 1 || !name_valid(name) || contexts.empty() || contexts.size() > kMaxMappingContexts ||
        !accessibility.valid()) return fail("input profile version, name, context budget, or preferences are invalid");
    std::set<std::string> names;
    for (const auto& context : contexts) if (!context.valid() || !names.insert(context.name).second)
        return fail("input profile context is invalid or duplicated");
    if (error) error->clear();
    return true;
}

} // namespace vanta::input
