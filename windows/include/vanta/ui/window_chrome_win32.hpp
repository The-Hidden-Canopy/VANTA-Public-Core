#pragma once
#ifdef _WIN32
#include "vanta/ui/appearance.hpp"
#include <windows.h>
#include <dwmapi.h>
#include <optional>

namespace vanta::ui {

// Empty fields leave existing OS/caller settings untouched. No palette,
// dark mode, tint, or rounded-corner choice is implied by construction.
struct NativeCaptionStyle {
    std::optional<UiColor> background{}, foreground{}, border{};
    std::optional<bool> dark_controls{};
    [[nodiscard]] bool valid() const noexcept {
        return (!background || valid_opaque_color(*background)) &&
               (!foreground || valid_opaque_color(*foreground)) &&
               (!border || valid_opaque_color(*border));
    }
};

// Applies only requested attributes to a caller-owned window. Partial failure
// is possible on older Windows; false means at least one requested attribute
// failed or high-contrast mode prevented a custom override. No state is saved.
[[nodiscard]] inline bool apply_caption_style(HWND window, const NativeCaptionStyle& style = {}) noexcept {
    if (!window || !IsWindow(window) || !style.valid()) return false;
    if (!style.background && !style.foreground && !style.border && !style.dark_controls) return true;
    HIGHCONTRASTW contrast{}; contrast.cbSize = sizeof(contrast);
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) ||
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) return false;
    bool success = true;
    if (style.dark_controls) {
        const BOOL value = *style.dark_controls ? TRUE : FALSE;
        HRESULT result = DwmSetWindowAttribute(window, 20, &value, sizeof(value));
        if (FAILED(result)) result = DwmSetWindowAttribute(window, 19, &value, sizeof(value));
        success = SUCCEEDED(result);
    }
    const auto apply_color = [window, &success](DWORD attribute, const std::optional<UiColor>& color) {
        if (!color) return;
        const auto channel = [](float value) { return static_cast<BYTE>(value * 255.0F + 0.5F); };
        const COLORREF native = RGB(channel(color->r), channel(color->g), channel(color->b));
        if (FAILED(DwmSetWindowAttribute(window, attribute, &native, sizeof(native)))) success = false;
    };
    apply_color(34, style.border);
    apply_color(35, style.background);
    apply_color(36, style.foreground);
    return success;
}
} // namespace vanta::ui
#endif
