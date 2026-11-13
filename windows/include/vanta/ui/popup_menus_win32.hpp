#pragma once
#ifdef _WIN32
#include "vanta/ui/menu_style_win32.hpp"
#include "vanta/ui/dpi_metrics_win32.hpp"
#include <windows.h>
#include <algorithm>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>

namespace vanta::ui {
// Popup menus retain their native handles, commands, accessibility text and ownership.
class NativePopupMenus {
    struct Item { std::wstring label; UINT type{}; ULONG_PTR data{}; bool submenu{}; };
    struct Menu { HMENU handle{}; HBRUSH background{}; };
public:
    ~NativePopupMenus() { detach(); }
    NativePopupMenus() = default;
    NativePopupMenus(const NativePopupMenus&) = delete;
    NativePopupMenus& operator=(const NativePopupMenus&) = delete;
    [[nodiscard]] bool attach(HWND window, NativeMenuStyle style = {}) noexcept {
        if (!window || !IsWindow(window) || window_ || !style.valid()) return false;
        if (!set_style(style)) return false;
        window_ = window; return true;
    }
    [[nodiscard]] bool prepare(HMENU menu) noexcept {
        try { return prepare_inner(menu); } catch (...) { return false; }
    }
    [[nodiscard]] bool prepare_inner(HMENU menu) {
        if (!window_ || !menu || !IsMenu(menu)) return false;
        prune();
        MENUINFO info{}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND;
        if (!GetMenuInfo(menu, &info)) return false;
        auto found = std::find_if(menus_.begin(), menus_.end(), [menu](const Menu& item){ return item.handle == menu; });
        if (found == menus_.end()) { menus_.push_back({menu, info.hbrBack}); found = menus_.end() - 1; }
        else if (info.hbrBack != brush_) found->background = info.hbrBack;
        if (!brush_) { brush_ = CreateSolidBrush(detail::native_menu_colors(style_).background); if (!brush_) return false; }
        info.hbrBack = brush_; if (!SetMenuInfo(menu, &info)) return false;
        const int count = GetMenuItemCount(menu);
        for (int position = 0; position < count; ++position) {
            MENUITEMINFOW native{}; native.cbSize = sizeof(native); native.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_SUBMENU | MIIM_BITMAP | MIIM_CHECKMARKS;
            if (!GetMenuItemInfoW(menu, position, TRUE, &native)) return false;
            if ((native.fType & MFT_SEPARATOR) != 0 || lookup(native.dwItemData)) continue;
            if ((native.fType & MFT_OWNERDRAW) || native.hbmpItem || native.hbmpChecked || native.hbmpUnchecked)
                continue; // preserve existing custom item rendering
            const int length = GetMenuStringW(menu, position, nullptr, 0, MF_BYPOSITION);
            if (length <= 0 || length > 4096) continue;
            auto item = std::make_unique<Item>(); item->label.resize(static_cast<std::size_t>(length) + 1);
            GetMenuStringW(menu, position, item->label.data(), length + 1, MF_BYPOSITION);
            item->label.resize(static_cast<std::size_t>(length)); item->type = native.fType;
            item->data = native.dwItemData; item->submenu = native.hSubMenu != nullptr;
            auto* pointer = item.get(); items_.push_back(std::move(item));
            native.fMask = MIIM_FTYPE | MIIM_DATA; native.fType |= MFT_OWNERDRAW;
            native.dwItemData = reinterpret_cast<ULONG_PTR>(pointer);
            if (!SetMenuItemInfoW(menu, position, TRUE, &native)) return false;
        }
        return true;
    }
    [[nodiscard]] bool set_style(const NativeMenuStyle& style) noexcept {
        if (!style.valid()) return false;
        HBRUSH next = CreateSolidBrush(detail::native_menu_colors(style).background); if (!next) return false;
        for (auto& menu : menus_) if (IsMenu(menu.handle)) {
            MENUINFO info{}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND; info.hbrBack = next;
            if (!SetMenuInfo(menu.handle, &info)) {
                for (auto& previous : menus_) if (IsMenu(previous.handle)) {
                    MENUINFO reset{}; reset.cbSize = sizeof(reset); reset.fMask = MIM_BACKGROUND; reset.hbrBack = brush_;
                    (void)SetMenuInfo(previous.handle, &reset);
                }
                DeleteObject(next); return false;
            }
        }
        if (brush_) DeleteObject(brush_); brush_ = next; style_ = style;
        return true;
    }
    void detach() noexcept {
        for (auto& menu : menus_) if (IsMenu(menu.handle)) {
            const int count = GetMenuItemCount(menu.handle);
            for (int position = 0; position < count; ++position) {
                MENUITEMINFOW native{}; native.cbSize = sizeof(native); native.fMask = MIIM_DATA;
                if (!GetMenuItemInfoW(menu.handle, position, TRUE, &native)) continue;
                if (const Item* item = lookup(native.dwItemData)) {
                    native.fMask = MIIM_FTYPE | MIIM_DATA; native.fType = item->type; native.dwItemData = item->data;
                    (void)SetMenuItemInfoW(menu.handle, position, TRUE, &native);
                }
            }
            MENUINFO info{}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND; info.hbrBack = menu.background;
            (void)SetMenuInfo(menu.handle, &info);
        }
        if (brush_) DeleteObject(brush_); brush_ = nullptr; window_ = nullptr; menus_.clear(); items_.clear();
    }
    [[nodiscard]] bool measure(MEASUREITEMSTRUCT& draw) const noexcept {
        const auto* item = lookup(draw.itemData);
        if (!item || draw.CtlType != ODT_MENU || !window_) return false;
        HDC dc = GetDC(window_); if (!dc) return false;
        HFONT font = menu_font(window_);
        HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
        SIZE size{}; const bool ok = GetTextExtentPoint32W(dc, item->label.c_str(), static_cast<int>(item->label.size()), &size) != 0;
        if (old) SelectObject(dc, old); if (font) DeleteObject(font); ReleaseDC(window_, dc);
        if (!ok) return false;
        draw.itemWidth = static_cast<UINT>(std::max<LONG>(px(style_.minimum_width), size.cx + 2 * indicator_width() + 2 * px(style_.horizontal_padding)));
        draw.itemHeight = static_cast<UINT>(std::max<LONG>({detail::native_metric(SM_CYMENU, window_dpi(window_)), px(style_.minimum_height), size.cy + 2 * px(style_.vertical_padding)}));
        return true;
    }
    [[nodiscard]] bool draw(const DRAWITEMSTRUCT& draw) const noexcept {
        const auto* item = lookup(draw.itemData);
        if (!item || draw.CtlType != ODT_MENU || !draw.hDC) return false;
        const auto colors = detail::native_menu_colors(style_); const bool selected = (draw.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
        const bool disabled = (draw.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
        const COLORREF text = disabled ? colors.disabled : selected ? colors.selected_text : colors.text;
        HBRUSH fill = CreateSolidBrush(selected ? colors.selection : colors.background);
        if (fill) { FillRect(draw.hDC, &draw.rcItem, fill); DeleteObject(fill); }
        const int saved = SaveDC(draw.hDC); const int old_mode = SetBkMode(draw.hDC, TRANSPARENT);
        const COLORREF old_text = SetTextColor(draw.hDC, text);
        HFONT font = menu_font(window_);
        HGDIOBJ old_font = font ? SelectObject(draw.hDC, font) : nullptr;
        const auto tab = item->label.find(L'\t');
        const auto label_size = tab == std::wstring::npos ? item->label.size() : tab;
        RECT left = draw.rcItem; left.left += indicator_width() + px(style_.horizontal_padding); left.right -= indicator_width() + px(style_.horizontal_padding);
        UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
        if (draw.itemState & ODS_NOACCEL) flags |= DT_HIDEPREFIX;
        DrawTextW(draw.hDC, item->label.c_str(), static_cast<int>(label_size), &left, flags);
        if (tab != std::wstring::npos) {
            RECT right = draw.rcItem; right.left += indicator_width() + px(style_.horizontal_padding); right.right -= indicator_width() + px(style_.horizontal_padding);
            DrawTextW(draw.hDC, item->label.c_str() + tab + 1,
                      static_cast<int>(item->label.size() - tab - 1), &right,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        // Use native indicator glyphs rather than a toolkit-specific icon design.
        const int indicator = indicator_width();
        const int cy = draw.rcItem.top + (draw.rcItem.bottom - draw.rcItem.top) / 2;
        const UINT state = disabled ? DFCS_INACTIVE : 0U;
        if (draw.itemState & ODS_CHECKED) {
            RECT mark{draw.rcItem.left, cy - indicator / 2, draw.rcItem.left + indicator, cy + (indicator + 1) / 2};
            (void)DrawFrameControl(draw.hDC, &mark, DFC_MENU,
                state | ((item->type & MFT_RADIOCHECK) ? DFCS_MENUBULLET : DFCS_MENUCHECK));
        }
        if (item->submenu) {
            RECT arrow{draw.rcItem.right - indicator, cy - indicator / 2, draw.rcItem.right, cy + (indicator + 1) / 2};
            (void)DrawFrameControl(draw.hDC, &arrow, DFC_MENU, state | DFCS_MENUARROW);
        }
        if (old_font) SelectObject(draw.hDC, old_font); if (font) DeleteObject(font);
        if (saved) RestoreDC(draw.hDC, saved); else { SetBkMode(draw.hDC, old_mode); SetTextColor(draw.hDC, old_text); }
        return true;
    }
    [[nodiscard]] bool mnemonic(HMENU menu, wchar_t key, LRESULT& result) const noexcept {
        if (!menu || !IsMenu(menu)) return false;
        int match = -1, matches = 0, highlighted = -1, next = -1;
        for (int i = 0; i < GetMenuItemCount(menu); ++i) {
            if (GetMenuState(menu, static_cast<UINT>(i), MF_BYPOSITION) & MFS_HILITE) highlighted = i;
        }
        for (int i = 0; i < GetMenuItemCount(menu); ++i) {
            MENUITEMINFOW native{}; native.cbSize = sizeof(native); native.fMask = MIIM_DATA | MIIM_STATE;
            if (!GetMenuItemInfoW(menu, i, TRUE, &native) || (native.fState & MFS_DISABLED)) continue;
            const Item* item = lookup(native.dwItemData); if (!item) continue;
            for (std::size_t j = 0; j + 1 < item->label.size(); ++j) if (item->label[j] == L'&') {
                if (item->label[j+1] == L'&') { ++j; continue; }
                if (std::towlower(item->label[j+1]) == std::towlower(key)) { if (match < 0) match = i; if (i > highlighted && next < 0) next = i; ++matches; }
                break;
            }
        }
        if (match < 0) return false;
        const int chosen = matches > 1 && next >= 0 ? next : match;
        result = MAKELRESULT(static_cast<WORD>(chosen), matches == 1 ? MNC_EXECUTE : MNC_SELECT); return true;
    }
private:
    [[nodiscard]] int px(int value) const noexcept {
        using GetDpi = UINT (WINAPI*)(HWND);
        const auto fn = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        const UINT dpi = fn && window_ ? fn(window_) : 96U;
        return MulDiv(value, static_cast<int>(dpi ? dpi : 96U), 96);
    }
    [[nodiscard]] int indicator_width() const noexcept {
        return std::max(1, detail::native_metric(SM_CXMENUCHECK, window_dpi(window_)));
    }
    void prune() noexcept {
        std::erase_if(menus_, [](const Menu& menu) { return !IsMenu(menu.handle); });
        std::erase_if(items_, [&](const std::unique_ptr<Item>& item) {
            const ULONG_PTR address = reinterpret_cast<ULONG_PTR>(item.get());
            for (const auto& menu : menus_) {
                const int count = GetMenuItemCount(menu.handle);
                for (int position = 0; position < count; ++position) {
                    MENUITEMINFOW native{}; native.cbSize = sizeof(native); native.fMask = MIIM_DATA;
                    if (GetMenuItemInfoW(menu.handle, position, TRUE, &native) && native.dwItemData == address)
                        return false;
                }
            }
            return true;
        });
    }
    [[nodiscard]] const Item* lookup(ULONG_PTR data) const noexcept {
        for (const auto& item : items_) if (reinterpret_cast<ULONG_PTR>(item.get()) == data) return item.get();
        return nullptr;
    }
    HWND window_{}; NativeMenuStyle style_{}; HBRUSH brush_{};
    std::vector<Menu> menus_{}; std::vector<std::unique_ptr<Item>> items_{};
};
} // namespace vanta::ui
#endif
