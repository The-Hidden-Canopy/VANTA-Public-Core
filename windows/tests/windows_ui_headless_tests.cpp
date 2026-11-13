#include "vanta/ui/dpi_metrics_win32.hpp"
#include "vanta/ui/menu_bar_win32.hpp"
#include "vanta/ui/popup_menus_win32.hpp"
#include "vanta/ui/window_chrome_win32.hpp"
#include <iostream>
#include <stdexcept>
#include <limits>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct HiddenFixture {
    static constexpr const wchar_t* class_name = L"CpuUiWrapperHeadlessTest";
    HINSTANCE instance{GetModuleHandleW(nullptr)};
    HWND window{};
    HMENU root{}, popup{};
    HDC dc{};
    bool registered{};
    ~HiddenFixture() {
        if (window) { SetMenu(window, nullptr); DestroyWindow(window); }
        if (root) DestroyMenu(root);
        if (dc) DeleteDC(dc);
        if (registered) UnregisterClassW(class_name, instance);
    }
    void create() {
        WNDCLASSW type{};
        type.lpfnWndProc = DefWindowProcW;
        type.hInstance = instance;
        type.lpszClassName = class_name;
        registered = RegisterClassW(&type) != 0;
        require(registered, "register synthetic class");
        // No WS_VISIBLE, ShowWindow, dialog or popup-tracking call is used.
        window = CreateWindowExW(0, class_name, L"Invisible test host", WS_OVERLAPPEDWINDOW,
                                 0, 0, 320, 200, nullptr, nullptr, instance, nullptr);
        require(window && !IsWindowVisible(window), "test window remains hidden");
        root = CreateMenu(); popup = CreatePopupMenu();
        require(root && popup, "allocate memory-only menu handles");
        require(AppendMenuW(popup, MF_STRING, 101, L"&Alpha\tCtrl+A") &&
                AppendMenuW(popup, MF_STRING, 102, L"&Beta") &&
                AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), L"&File"), "populate menu");
        require(SetMenu(window, root), "attach menu to invisible host");
        dc = CreateCompatibleDC(nullptr);
        require(dc != nullptr, "offscreen DC");
    }
};

MENUITEMINFOW info(HMENU menu) {
    MENUITEMINFOW value{}; value.cbSize = sizeof(value); value.fMask = MIIM_FTYPE | MIIM_DATA;
    require(GetMenuItemInfoW(menu, 0, TRUE, &value), "read menu metadata");
    return value;
}

void test_dpi_and_menus() {
    using namespace vanta::ui;
    HiddenFixture f; f.create();
    require(window_dpi(nullptr) == 96, "null-window DPI fallback");
    require(!set_logical_dpi_map(nullptr, 144) && !move_window_logical(nullptr, 0, 0, 1, 1, 96, false),
            "null native handle refusal");
    require(set_logical_dpi_map(f.dc, 144), "set offscreen DPI map");
    POINT point{96, 96};
    require(LPtoDP(f.dc, &point, 1) && point.x == 144 && point.y == 144, "DPI coordinate mapping");
    require(!apply_caption_style(nullptr, {}), "null caption handle refusal");
    // DWM support varies by Windows version; absence is not a test failure.
    require(apply_caption_style(f.window, {}), "empty caption style is a no-op");
    NativeCaptionStyle invalid_caption; invalid_caption.background = UiColor{2, 0, 0, 1};
    require(!apply_caption_style(f.window, invalid_caption), "invalid caption colors refused");
    const auto system = detail::native_menu_colors({});
    require(system.background == GetSysColor(COLOR_MENU) && system.text == GetSysColor(COLOR_MENUTEXT),
            "default native appearance uses operating-system colors");
    const auto root_before = info(f.root);
    const auto popup_before = info(f.popup);
    {
        NativeMenuBar bar;
        require(!bar.attach(nullptr, {}), "menu bar null owner refusal");
        require(bar.attach(f.window, {}), "menu bar styling attachment");
        const auto native = info(f.root);
        require((native.fType & MFT_OWNERDRAW) != 0, "root menu ownerdraw installed");
        LRESULT result{};
        require(bar.mnemonic(f.root, L'f', result) && HIWORD(result) == MNC_EXECUTE, "root mnemonic");
        MEASUREITEMSTRUCT measure{}; measure.CtlType = ODT_MENU; measure.itemData = native.dwItemData;
        require(bar.measure(measure) && measure.itemWidth > 0 && measure.itemHeight > 0, "root measure");
        DRAWITEMSTRUCT draw{}; draw.CtlType = ODT_MENU; draw.itemData = native.dwItemData;
        draw.hDC = f.dc; draw.rcItem = {0, 0, 100, 30};
        require(bar.draw(draw), "root offscreen GDI rendering");
        NativeMenuStyle custom;
        custom.colors = UiMenuColors{};
        custom.colors->background = {0.2F, 0.4F, 0.8F, 1};
        custom.horizontal_padding = 12;
        custom.vertical_padding = 8;
        custom.minimum_width = 250;
        custom.minimum_height = 60;
        require(bar.set_style(custom), "caller colors and metrics accepted");
        require(bar.measure(measure) && measure.itemWidth >= static_cast<UINT>(MulDiv(250, window_dpi(f.window), 96)) &&
                measure.itemHeight >= static_cast<UINT>(MulDiv(60, window_dpi(f.window), 96)), "caller menu-bar dimensions used");
        custom.colors->foreground.r = std::numeric_limits<float>::quiet_NaN();
        require(!bar.set_style(custom), "invalid colors refused");
        require(!bar.attach(f.window), "repeated attach refused without replacing state");
        EnableMenuItem(f.root, 0, MF_BYPOSITION | MF_DISABLED);
        require(!bar.mnemonic(f.root, L'f', result), "disabled root mnemonic refused");
        EnableMenuItem(f.root, 0, MF_BYPOSITION | MF_ENABLED);
        bar.detach(); bar.detach();
        require(bar.attach(f.window), "reattach after repeated detach");
    }
    const auto root_after = info(f.root);
    require(root_before.fType == root_after.fType && root_before.dwItemData == root_after.dwItemData,
            "root original menu state restored");
    {
        NativePopupMenus menus;
        require(!menus.prepare(f.popup), "popup requires caller owner");
        require(!menus.attach(nullptr) && menus.attach(f.window), "popup attachment requires a valid caller owner");
        require(!menus.attach(f.window), "repeated popup attach refused");
        require(menus.prepare(f.popup) && menus.prepare(f.popup), "popup preparation is repeatable");
        const auto native = info(f.popup);
        require((native.fType & MFT_OWNERDRAW) != 0, "popup ownerdraw installed");
        LRESULT result{};
        require(menus.mnemonic(f.popup, L'a', result) && LOWORD(result) == 0, "popup mnemonic");
        MEASUREITEMSTRUCT measure{}; measure.CtlType = ODT_MENU; measure.itemData = native.dwItemData;
        require(menus.measure(measure) && measure.itemWidth > 0, "popup measure");
        DRAWITEMSTRUCT draw{}; draw.CtlType = ODT_MENU; draw.itemData = native.dwItemData;
        draw.hDC = f.dc; draw.rcItem = {0, 0, 160, 30}; draw.itemState = ODS_CHECKED;
        require(menus.draw(draw), "popup offscreen GDI rendering");
        NativeMenuStyle custom; custom.minimum_width = 400; custom.vertical_padding = 10;
        require(menus.set_style(custom) && menus.measure(measure) &&
                measure.itemWidth >= static_cast<UINT>(MulDiv(400, window_dpi(f.window), 96)), "caller popup dimensions used");
        custom.horizontal_padding = -1;
        require(!menus.set_style(custom), "invalid popup dimensions refused");
        menus.detach(); menus.detach();
        require(menus.attach(f.window) && menus.prepare(f.popup), "popup reattach after repeated detach");
    }
    const auto popup_after = info(f.popup);
    require(popup_before.fType == popup_after.fType && popup_before.dwItemData == popup_after.dwItemData,
            "popup original menu state restored");
    require(!IsWindowVisible(f.window), "synthetic host never became visible");
}
}
int main() {
    try {
        test_dpi_and_menus();
        std::cout << "Headless Windows UI wrapper tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
