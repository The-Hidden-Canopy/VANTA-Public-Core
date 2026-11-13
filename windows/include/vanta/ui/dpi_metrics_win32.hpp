#pragma once

#ifdef _WIN32
#include <windows.h>
#include <algorithm>

namespace vanta::ui {

[[nodiscard]] inline UINT window_dpi(HWND window) noexcept {
    using GetDpi = UINT (WINAPI*)(HWND);
    static const auto get_dpi = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    const UINT dpi = get_dpi && window ? get_dpi(window) : 96U;
    return dpi ? dpi : 96U;
}

[[nodiscard]] inline bool nonclient_metrics(UINT dpi, NONCLIENTMETRICSW& metrics) noexcept {
    metrics = {};
    metrics.cbSize = sizeof(metrics);
    using GetMetricsForDpi = BOOL (WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    static const auto get_for_dpi = reinterpret_cast<GetMetricsForDpi>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SystemParametersInfoForDpi"));
    if (get_for_dpi && get_for_dpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi ? dpi : 96U))
        return true;
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) return false;
    using GetSystemDpi = UINT (WINAPI*)();
    static const auto get_system_dpi = reinterpret_cast<GetSystemDpi>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem"));
    const UINT system = get_system_dpi ? get_system_dpi() : 96U;
    const UINT base = system ? system : 96U;
    metrics.lfMenuFont.lfHeight = MulDiv(metrics.lfMenuFont.lfHeight, static_cast<int>(dpi ? dpi : 96U), static_cast<int>(base));
    metrics.lfMessageFont.lfHeight = MulDiv(metrics.lfMessageFont.lfHeight, static_cast<int>(dpi ? dpi : 96U), static_cast<int>(base));
    return true;
}

[[nodiscard]] inline HFONT menu_font(HWND window) noexcept {
    NONCLIENTMETRICSW metrics{};
    return nonclient_metrics(window_dpi(window), metrics) ? CreateFontIndirectW(&metrics.lfMenuFont) : nullptr;
}

[[nodiscard]] inline bool set_logical_dpi_map(HDC dc, UINT dpi) noexcept {
    if (!dc || !dpi || !SetMapMode(dc, MM_ANISOTROPIC)) return false;
    return SetWindowExtEx(dc, 96, 96, nullptr) != FALSE &&
           SetViewportExtEx(dc, static_cast<int>(dpi), static_cast<int>(dpi), nullptr) != FALSE;
}

[[nodiscard]] inline bool move_window_logical(HWND control, int x, int y, int width, int height,
                                                      UINT dpi, bool repaint) noexcept {
    if (!control || !dpi) return false;
    const int left = MulDiv(x, static_cast<int>(dpi), 96), top = MulDiv(y, static_cast<int>(dpi), 96);
    const int right = MulDiv(x + std::max(0, width), static_cast<int>(dpi), 96);
    const int bottom = MulDiv(y + std::max(0, height), static_cast<int>(dpi), 96);
    return MoveWindow(control, left, top, std::max(0, right - left), std::max(0, bottom - top), repaint ? TRUE : FALSE) != FALSE;
}

} // namespace vanta::ui
#endif
