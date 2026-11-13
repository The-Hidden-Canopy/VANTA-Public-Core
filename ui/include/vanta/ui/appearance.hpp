#pragma once

#include "vanta/ui/primitives.hpp"

namespace vanta::ui {

// Opaque, normalized colors for simple native-menu adapters. These neutral
// defaults are not a theme preset. Hosts may supply any valid colors, and
// native adapters use operating-system colors unless explicitly overridden.
[[nodiscard]] inline bool valid_opaque_color(UiColor color) noexcept {
    return color.finite() && color.r >= 0 && color.r <= 1 &&
           color.g >= 0 && color.g <= 1 && color.b >= 0 && color.b <= 1 && color.a == 1;
}

struct UiMenuColors {
    UiColor background{1, 1, 1, 1};
    UiColor foreground{0, 0, 0, 1};
    UiColor disabled_foreground{0.5F, 0.5F, 0.5F, 1};
    UiColor selected_background{0, 0, 0, 1};
    UiColor selected_foreground{1, 1, 1, 1};

    [[nodiscard]] bool valid() const noexcept {
        return valid_opaque_color(background) && valid_opaque_color(foreground) &&
               valid_opaque_color(disabled_foreground) && valid_opaque_color(selected_background) &&
               valid_opaque_color(selected_foreground);
    }
    friend bool operator==(const UiMenuColors&, const UiMenuColors&) = default;
};

} // namespace vanta::ui
