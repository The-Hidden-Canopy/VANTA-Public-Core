#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "vanta/ui/primitives.hpp"
#include "vanta/ui/text.hpp"

namespace vanta::ui {

using StringId = std::uint64_t;

inline constexpr StringId kInvalidStringId = 0;
inline constexpr std::size_t kMaxLocaleTagBytes = 32U;
inline constexpr std::size_t kMaxLocalizedStrings = 1U << 16U;
inline constexpr std::size_t kMaxLocalizedTextCodepoints = 1U << 20U;
inline constexpr std::size_t kMaxLocalizedFormsPerEntry = 64U;
inline constexpr std::size_t kMaxLocalizedArguments = 64U;
inline constexpr std::size_t kMaxLocalizedArgumentNameBytes = 64U;
inline constexpr std::size_t kMaxLocalizedSelectorBytes = 64U;
inline constexpr std::size_t kMaxFocusableWidgets = 1U << 16U;
inline constexpr std::size_t kMaxPointerCaptures = 16U;

struct Locale {
    std::string tag{"en-US"};

    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const Locale&, const Locale&) noexcept = default;
};

struct LocalizedString {
    StringId id{kInvalidStringId};

    [[nodiscard]] bool valid() const noexcept { return id != kInvalidStringId; }
    friend constexpr bool operator==(const LocalizedString&, const LocalizedString&) noexcept = default;
};

enum class UiMessageFormKind : std::uint8_t { none, plural, gender, select };
// The caller supplies the locale-resolved category; this table does not infer
// plural rules from a locale tag or substitute a guessed category.
enum class UiPluralCategory : std::uint8_t { zero, one, two, few, many, other };
enum class UiMessageGender : std::uint8_t { female, male, neutral, other };
enum class UiMessageArgumentKind : std::uint8_t { text, integer, plural, gender, select };

struct UiMessageArgument {
    std::string name{};
    UiMessageArgumentKind kind{UiMessageArgumentKind::text};
    std::u32string text{};
    std::int64_t integer{0};
    // Required for UiMessageArgumentKind::plural.
    UiPluralCategory plural_category{UiPluralCategory::other};
    UiMessageGender gender{UiMessageGender::other};
    // Bounded ASCII identifier for UiMessageArgumentKind::select.
    std::string select{};

    [[nodiscard]] bool valid() const noexcept;
};

struct LocalizedMessageForm {
    // Plural selectors accept CLDR category names and exact integer selectors
    // such as "=0". Gender selectors are female/male/neutral/other. Select
    // selectors are bounded ASCII identifiers supplied by the caller. Values
    // interpolate `{name}` arguments; `{{` and `}}` emit literal braces, and
    // plural forms replace `#` with the exact integer argument.
    std::string selector{};
    std::u32string value{};

    [[nodiscard]] bool valid(UiMessageFormKind kind) const noexcept;
    friend bool operator==(const LocalizedMessageForm&, const LocalizedMessageForm&) noexcept = default;
};

struct StringTableEntry {
    LocalizedString key{};
    Locale locale{};
    std::u32string value{};
    UiMessageFormKind form_kind{UiMessageFormKind::none};
    std::string form_argument{};
    std::vector<LocalizedMessageForm> forms{};

    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const StringTableEntry&, const StringTableEntry&) noexcept = default;
};

// A string table is deliberately exact-match by default. Locale fallback is
// an explicit caller decision so a missing translation cannot silently become
// authoritative product text.
class StringTable {
public:
    [[nodiscard]] bool upsert(LocalizedString key, Locale locale, std::u32string_view value);
    [[nodiscard]] bool upsert_message(LocalizedString key, Locale locale, UiMessageFormKind kind,
                                      std::string form_argument, std::vector<LocalizedMessageForm> forms);
    [[nodiscard]] bool erase(LocalizedString key, const Locale& locale) noexcept;
    [[nodiscard]] bool resolve(LocalizedString key, const Locale& locale, std::u32string& value) const;
    [[nodiscard]] bool resolve_with_fallback(LocalizedString key, const Locale& locale, const Locale& fallback,
                                             std::u32string& value) const;
    [[nodiscard]] bool resolve_message(LocalizedString key, const Locale& locale,
                                       std::span<const UiMessageArgument> arguments, std::u32string& value) const;
    [[nodiscard]] bool resolve_message_with_fallback(LocalizedString key, const Locale& locale,
                                                     const Locale& fallback,
                                                     std::span<const UiMessageArgument> arguments,
                                                     std::u32string& value, bool* used_fallback = nullptr) const;
    [[nodiscard]] bool contains(LocalizedString key, const Locale& locale) const noexcept;
    [[nodiscard]] std::vector<StringTableEntry> snapshot() const;
    // Replaces the table only after every entry, locale, Unicode scalar, and
    // duplicate key/locale pair validates. The input is sorted canonically.
    [[nodiscard]] bool restore(std::vector<StringTableEntry> entries, std::string* error = nullptr);
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
    using Entry = StringTableEntry;

    [[nodiscard]] const Entry* find(LocalizedString key, const Locale& locale) const noexcept;
    [[nodiscard]] Entry* find(LocalizedString key, const Locale& locale) noexcept;

    std::vector<Entry> entries_{};
};

inline constexpr std::size_t kMaxRetainedUiWidgetStates = kMaxUiTreeNodes;
inline constexpr std::size_t kMaxVirtualizedUiPageItems = 4096U;
inline constexpr std::size_t kMaxUiTextHistoryEntries = 128U;
inline constexpr std::size_t kMaxRetainedUiTextHistoryEntries = 1U << 16U;
inline constexpr std::size_t kMaxRetainedUiTextCodepoints = 1U << 20U;
inline constexpr std::uint64_t kNoUiListSelection = std::numeric_limits<std::uint64_t>::max();

struct UiButtonState {
    bool pressed{false};
    std::uint64_t activation_sequence{0U};
    friend constexpr bool operator==(const UiButtonState&, const UiButtonState&) noexcept = default;
};

struct UiToggleState {
    bool checked{false};
    friend constexpr bool operator==(const UiToggleState&, const UiToggleState&) noexcept = default;
};

struct UiSliderState {
    float minimum{0.0F};
    float maximum{1.0F};
    float value{0.0F};
    bool dragging{false};

    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const UiSliderState&, const UiSliderState&) noexcept = default;
};

struct UiVirtualizedRange {
    std::uint64_t total_items{0U};
    std::uint64_t first_item{0U};
    std::uint64_t item_count{0U};

    [[nodiscard]] bool valid() const noexcept {
        return first_item <= total_items && item_count <= total_items - first_item &&
               item_count <= kMaxVirtualizedUiPageItems;
    }
    friend constexpr bool operator==(const UiVirtualizedRange&, const UiVirtualizedRange&) noexcept = default;
};

[[nodiscard]] bool make_virtualized_ui_range(std::uint64_t total_items, std::uint64_t first_item,
                                             std::uint64_t requested_count, std::size_t page_capacity,
                                             UiVirtualizedRange& output) noexcept;

struct UiListState {
    std::uint64_t item_count{0U};
    std::uint64_t first_visible{0U};
    std::size_t visible_capacity{0U};
    std::uint64_t selected_index{kNoUiListSelection};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool visible_range(UiVirtualizedRange& output) const noexcept;
    friend constexpr bool operator==(const UiListState&, const UiListState&) noexcept = default;
};

struct UiTextInputState {
    TextBuffer buffer{};
    bool dirty{false};
};

struct UiMenuState {
    bool open{false};
    WidgetId active_item{kInvalidWidgetId};
    friend constexpr bool operator==(const UiMenuState&, const UiMenuState&) noexcept = default;
};

using UiRetainedControlState = std::variant<UiButtonState, UiToggleState, UiSliderState, UiListState,
                                            UiTextInputState, UiMenuState>;

struct UiRetainedWidgetState {
    WidgetId widget{kInvalidWidgetId};
    UiRole role{UiRole::panel};
    UiRetainedControlState state{UiButtonState{}};

    [[nodiscard]] bool valid() const noexcept;
};

// State is keyed by stable widget identity, bounded by the tree budget, and
// pruned when a new tree removes or changes the role of a widget.
class UiWidgetStateStore {
public:
    [[nodiscard]] bool upsert(UiRetainedWidgetState state);
    [[nodiscard]] bool erase(WidgetId widget) noexcept;
    [[nodiscard]] const UiRetainedWidgetState* find(WidgetId widget) const noexcept;
    [[nodiscard]] bool reconcile(const UiTree& tree);
    [[nodiscard]] std::vector<UiRetainedWidgetState> snapshot() const { return entries_; }
    [[nodiscard]] bool restore(std::vector<UiRetainedWidgetState> entries, std::string* error = nullptr);
    void clear() noexcept { entries_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
    std::vector<UiRetainedWidgetState> entries_{};
};

enum class UiColorFilter : std::uint8_t {
    none,
    high_contrast,
    protanopia,
    deuteranopia,
    tritanopia,
};

// Caller preferences only. A host decides how to apply scaling, color
// presentation, reduced motion and alternate toggle input to its controls.
struct AccessibilitySettings {
    float ui_scale{1.0F};
    float text_scale{1.0F};
    UiColorFilter color_filter{UiColorFilter::none};
    bool reduce_motion{false};
    bool hold_to_toggle{false};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] float effective_text_scale() const noexcept { return ui_scale * text_scale; }
};

enum class FocusMove : std::uint8_t {
    next,
    previous,
    first,
    last,
};

class FocusModel {
public:
    // Rebuilds a stable pre-order traversal. Existing focus is preserved only
    // when the widget remains focusable; otherwise focus moves to the first
    // focusable widget.
    [[nodiscard]] bool rebuild(const UiTree& tree) noexcept;
    [[nodiscard]] bool move(FocusMove move) noexcept;
    [[nodiscard]] bool focus(WidgetId id) noexcept;
    [[nodiscard]] WidgetId focus_at(const UiTree& tree, float x, float y) noexcept;

    [[nodiscard]] const std::vector<WidgetId>& traversal_order() const noexcept { return traversal_order_; }
    [[nodiscard]] WidgetId focused() const noexcept { return focused_; }
    [[nodiscard]] bool has_focus() const noexcept { return focused_ != kInvalidWidgetId; }
    [[nodiscard]] bool can_activate() const noexcept { return has_focus(); }

private:
    std::vector<WidgetId> traversal_order_{};
    WidgetId focused_{kInvalidWidgetId};
};

// Pointer capture is an explicit, bounded routing model. The platform edge
// supplies pointer ids and hit-tested trees; this model never changes application state or
// invokes a widget callback on its own.
class PointerCaptureModel {
public:
    [[nodiscard]] bool begin(std::uint32_t pointer_id, WidgetId widget, const UiTree& tree) noexcept;
    [[nodiscard]] bool release(std::uint32_t pointer_id) noexcept;
    void clear() noexcept { count_ = 0U; }
    [[nodiscard]] WidgetId target(std::uint32_t pointer_id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] bool reconcile(const UiTree& tree) noexcept;

private:
    struct Capture {
        std::uint32_t pointer_id{0};
        WidgetId widget{kInvalidWidgetId};
    };

    std::array<Capture, kMaxPointerCaptures> captures_{};
    std::size_t count_{0};
};

// Text input focus is separate from keyboard focus so a platform IME can
// route composition updates to exactly one validated editable text widget.
// Composition remains uncommitted until TextBuffer::commit_composition().
class TextInputRouter {
public:
    [[nodiscard]] bool begin(WidgetId widget, const UiTree& tree) noexcept;
    [[nodiscard]] bool end(WidgetId widget, TextBuffer& buffer) noexcept;
    [[nodiscard]] bool reconcile(const UiTree& tree, TextBuffer& buffer) noexcept;
    [[nodiscard]] bool set_composition(WidgetId widget, TextBuffer& buffer,
                                       ImeComposition composition) noexcept;
    [[nodiscard]] bool commit(WidgetId widget, TextBuffer& buffer);
    [[nodiscard]] WidgetId focused() const noexcept { return focused_; }
    [[nodiscard]] bool active() const noexcept { return focused_ != kInvalidWidgetId; }

private:
    WidgetId focused_{kInvalidWidgetId};
};

enum class NavigationCommand : std::uint8_t {
    next,
    previous,
    activate,
    cancel,
};

struct NavigationResult {
    bool handled{false};
    WidgetId focused{kInvalidWidgetId};
    WidgetId activated{kInvalidWidgetId};

    [[nodiscard]] bool valid() const noexcept {
        return focused != kInvalidWidgetId || activated == kInvalidWidgetId;
    }
};

// Runtime-only navigation seam. It emits an activation target; it never
// changes application state or invokes a handler on behalf of the caller.
class RuntimeNavigation {
public:
    [[nodiscard]] NavigationResult handle(FocusModel& focus, NavigationCommand command) const noexcept;
};

} // namespace vanta::ui
