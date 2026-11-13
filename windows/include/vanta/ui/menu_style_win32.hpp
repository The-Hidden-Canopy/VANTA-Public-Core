#pragma once
#ifdef _WIN32
#include "vanta/ui/appearance.hpp"
#include "vanta/ui/dpi_metrics_win32.hpp"
#include <windows.h>
#include <optional>

namespace vanta::ui {

// Metrics are logical pixels at 96 DPI. Zero leaves only the native minimum
// menu dimensions and indicator columns. No product spacing preset is implied.
struct NativeMenuStyle {
    std::optional<UiMenuColors> colors{};
    int horizontal_padding{};
    int vertical_padding{};
    int minimum_width{};
    int minimum_height{};

    [[nodiscard]] bool valid() const noexcept {
        const auto bounded = [](int value) { return value >= 0 && value <= 4096; };
        return (!colors || colors->valid()) && bounded(horizontal_padding) &&
               bounded(vertical_padding) && bounded(minimum_width) && bounded(minimum_height);
    }
};

namespace detail {
struct NativeMenuColors { COLORREF background, text, disabled, selection, selected_text; };
[[nodiscard]] inline COLORREF native_color(UiColor color) noexcept {
    const auto channel = [](float value) { return static_cast<BYTE>(value * 255.0F + 0.5F); };
    return RGB(channel(color.r), channel(color.g), channel(color.b));
}
[[nodiscard]] inline NativeMenuColors native_menu_colors(const NativeMenuStyle& style) noexcept {
    HIGHCONTRASTW high{}; high.cbSize = sizeof(high);
    const bool known = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high), &high, 0) != FALSE;
    if (!style.colors || !known || (high.dwFlags & HCF_HIGHCONTRASTON))
        return {GetSysColor(COLOR_MENU), GetSysColor(COLOR_MENUTEXT), GetSysColor(COLOR_GRAYTEXT),
                GetSysColor(COLOR_HIGHLIGHT), GetSysColor(COLOR_HIGHLIGHTTEXT)};
    const auto& c = *style.colors;
    return {native_color(c.background), native_color(c.foreground), native_color(c.disabled_foreground),
            native_color(c.selected_background), native_color(c.selected_foreground)};
}
[[nodiscard]] inline int native_metric(int index, UINT dpi) noexcept {
    using GetMetric = int (WINAPI*)(int, UINT);
    static const auto fn = reinterpret_cast<GetMetric>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetSystemMetricsForDpi"));
    return fn ? fn(index, dpi) : GetSystemMetrics(index);
}
} // namespace detail
} // namespace vanta::ui
#endif
