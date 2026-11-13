#pragma once
#ifdef _WIN32
#include "vanta/ui/menu_style_win32.hpp"
#include "vanta/ui/dpi_metrics_win32.hpp"
#include <windows.h>
#include <algorithm>
#include <cwctype>
#include <iterator>
#include <string>
#include <vector>

namespace vanta::ui {
// Styles only the root menu bar; native popup menus retain their normal behavior.
class NativeMenuBar {
    struct Item { std::wstring label; UINT original_type{}; ULONG_PTR original_data{}; };
public:
    ~NativeMenuBar() { detach(); }
    NativeMenuBar() = default;
    NativeMenuBar(const NativeMenuBar&) = delete;
    NativeMenuBar& operator=(const NativeMenuBar&) = delete;
    [[nodiscard]] bool attach(HWND window, NativeMenuStyle style = {}) {
        if (!style.valid() || !window || window_ || !GetMenu(window)) return false;
        window_ = window; menu_ = GetMenu(window); style_ = style;
        const int count = GetMenuItemCount(menu_);
        if (count <= 0) { detach(); return false; }
        MENUINFO old{}; old.cbSize = sizeof(old); old.fMask = MIM_BACKGROUND;
        if (!GetMenuInfo(menu_, &old)) { detach(); return false; }
        original_brush_ = old.hbrBack;
        items_.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            wchar_t label[256]{};
            MENUITEMINFOW item{}; item.cbSize = sizeof(item); item.fMask = MIIM_STRING | MIIM_FTYPE | MIIM_DATA;
            item.dwTypeData = label; item.cch = static_cast<UINT>(std::size(label));
            if (!GetMenuItemInfoW(menu_, i, TRUE, &item) || (item.fType & MFT_OWNERDRAW) || !label[0]) { detach(); return false; }
            items_.push_back({label, item.fType, item.dwItemData});
        }
        for (std::size_t i = 0; i < items_.size(); ++i) {
            MENUITEMINFOW item{}; item.cbSize = sizeof(item); item.fMask = MIIM_FTYPE | MIIM_DATA;
            item.fType = items_[i].original_type | MFT_OWNERDRAW; item.dwItemData = reinterpret_cast<ULONG_PTR>(&items_[i]);
            if (!SetMenuItemInfoW(menu_, static_cast<UINT>(i), TRUE, &item)) { detach(); return false; }
            ++installed_;
        }
        if (!set_style(style)) { detach(); return false; }
        DrawMenuBar(window_); return true;
    }
    void detach() noexcept {
        if (menu_ && IsMenu(menu_)) {
            for (std::size_t i = 0; i < installed_; ++i) {
                MENUITEMINFOW item{}; item.cbSize = sizeof(item); item.fMask = MIIM_FTYPE | MIIM_DATA;
                item.fType = items_[i].original_type; item.dwItemData = items_[i].original_data;
                SetMenuItemInfoW(menu_, static_cast<UINT>(i), TRUE, &item);
            }
            MENUINFO info{}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND; info.hbrBack = original_brush_;
            SetMenuInfo(menu_, &info);
            if (window_ && IsWindow(window_)) DrawMenuBar(window_);
        }
        if (brush_) DeleteObject(brush_);
        brush_ = nullptr; original_brush_ = nullptr; window_ = nullptr; menu_ = nullptr; installed_ = 0; items_.clear();
    }
    [[nodiscard]] bool set_style(const NativeMenuStyle& style) noexcept {
        if (!menu_ || !style.valid()) return false;
        const auto colors = detail::native_menu_colors(style); HBRUSH next = CreateSolidBrush(colors.background);
        if (!next) return false;
        MENUINFO info{}; info.cbSize = sizeof(info); info.fMask = MIM_BACKGROUND; info.hbrBack = next;
        if (!SetMenuInfo(menu_, &info)) { DeleteObject(next); return false; }
        if (brush_) DeleteObject(brush_); brush_ = next; style_ = style;
        if (window_) DrawMenuBar(window_); return true;
    }
    [[nodiscard]] bool measure(MEASUREITEMSTRUCT& item) const noexcept {
        const auto* entry = lookup(item.itemData);
        if (item.CtlType != ODT_MENU || !entry || !window_) return false;
        HDC dc = GetDC(window_); if (!dc) return false;
        HFONT font = menu_font(window_);
        HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
        SIZE extent{}; const bool ok = GetTextExtentPoint32W(dc, entry->label.c_str(), static_cast<int>(entry->label.size()), &extent) != 0;
        if (old) SelectObject(dc, old); if (font) DeleteObject(font); ReleaseDC(window_, dc);
        if (!ok) return false;
        const int dpi = static_cast<int>(window_dpi(window_));
        item.itemWidth = static_cast<UINT>(std::max<LONG>(MulDiv(style_.minimum_width, dpi, 96), extent.cx + MulDiv(2 * style_.horizontal_padding, dpi, 96)));
        item.itemHeight = static_cast<UINT>(std::max<LONG>({detail::native_metric(SM_CYMENU, static_cast<UINT>(dpi)), MulDiv(style_.minimum_height, dpi, 96), extent.cy + MulDiv(2 * style_.vertical_padding, dpi, 96)}));
        return true;
    }
    [[nodiscard]] bool draw(const DRAWITEMSTRUCT& item) const noexcept {
        const auto* entry = lookup(item.itemData);
        if (item.CtlType != ODT_MENU || !entry || !item.hDC) return false;
        const auto colors = detail::native_menu_colors(style_);
        const bool selected = (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
        HBRUSH fill = CreateSolidBrush(selected ? colors.selection : colors.background);
        if (fill) { FillRect(item.hDC, &item.rcItem, fill); DeleteObject(fill); }
        const int saved = SaveDC(item.hDC);
        const int mode = SetBkMode(item.hDC, TRANSPARENT);
        const COLORREF previous = SetTextColor(item.hDC, (item.itemState & (ODS_DISABLED | ODS_GRAYED)) ? colors.disabled : selected ? colors.selected_text : colors.text);
        HFONT font = menu_font(window_);
        HGDIOBJ old_font = font ? SelectObject(item.hDC, font) : nullptr;
        RECT rect = item.rcItem;
        UINT flags = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
        if (item.itemState & ODS_NOACCEL) flags |= DT_HIDEPREFIX;
        DrawTextW(item.hDC, entry->label.c_str(), static_cast<int>(entry->label.size()), &rect, flags);
        if (saved) RestoreDC(item.hDC, saved); else { if (old_font) SelectObject(item.hDC, old_font); SetBkMode(item.hDC, mode); SetTextColor(item.hDC, previous); }
        if (font) DeleteObject(font);
        return true;
    }
    [[nodiscard]] bool mnemonic(HMENU menu, wchar_t key, LRESULT& result) const noexcept {
        if (!menu_ || menu != menu_) return false;
        for (std::size_t i = 0; i < items_.size(); ++i) {
            if (GetMenuState(menu_, static_cast<UINT>(i), MF_BYPOSITION) & (MFS_DISABLED | MFS_GRAYED)) continue;
            const auto& text = items_[i].label;
            for (std::size_t n = 0; n + 1 < text.size(); ++n) if (text[n] == L'&') {
                if (text[n+1] == L'&') { ++n; continue; }
                if (std::towlower(text[n+1]) == std::towlower(key)) {
                    result = MAKELRESULT(static_cast<WORD>(i), MNC_EXECUTE); return true;
                }
                break;
            }
        }
        return false;
    }
private:
    [[nodiscard]] const Item* lookup(ULONG_PTR address) const noexcept {
        for (const auto& item : items_) if (reinterpret_cast<ULONG_PTR>(&item) == address) return &item;
        return nullptr;
    }
    HWND window_{}; HMENU menu_{}; HBRUSH original_brush_{}, brush_{};
    NativeMenuStyle style_{}; std::vector<Item> items_{}; std::size_t installed_{};
};
} // namespace vanta::ui
#endif
