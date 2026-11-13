#include "vanta/ui/runtime.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <string>
#include <utility>

namespace vanta::ui {

namespace {

[[nodiscard]] bool finite(float value) noexcept { return std::isfinite(value); }

[[nodiscard]] bool valid_locale_tag(std::string_view tag) noexcept {
    if (tag.empty() || tag.size() > kMaxLocaleTagBytes) return false;
    if (tag.front() == '-' || tag.back() == '-') return false;
    bool previous_separator = false;
    for (const char character : tag) {
        const bool alpha = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
        const bool digit = character >= '0' && character <= '9';
        const bool separator = character == '-' || character == '_';
        if (!alpha && !digit && !separator) return false;
        if (separator && previous_separator) return false;
        previous_separator = separator;
    }
    return true;
}

[[nodiscard]] bool valid_codepoint(char32_t codepoint) noexcept {
    const std::uint32_t value = static_cast<std::uint32_t>(codepoint);
    return value <= 0x10FFFFU && !(value >= 0xD800U && value <= 0xDFFFU);
}

[[nodiscard]] bool valid_text(std::u32string_view value) noexcept {
    return value.size() <= kMaxLocalizedTextCodepoints &&
           std::all_of(value.begin(), value.end(), valid_codepoint);
}

[[nodiscard]] bool valid_identifier(std::string_view value) noexcept {
    if (value.empty() || value.size() > kMaxLocalizedArgumentNameBytes) return false;
    const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    const auto alphanumeric = [&](char c) { return alpha(c) || (c >= '0' && c <= '9'); };
    return alpha(value.front()) && std::all_of(value.begin() + 1, value.end(), alphanumeric);
}

[[nodiscard]] bool valid_selector(std::string_view value) noexcept {
    return valid_identifier(value);
}

[[nodiscard]] bool valid_form_kind(UiMessageFormKind kind) noexcept {
    return static_cast<std::uint8_t>(kind) <= static_cast<std::uint8_t>(UiMessageFormKind::select);
}

[[nodiscard]] std::string_view plural_name(UiPluralCategory category) noexcept {
    switch (category) {
    case UiPluralCategory::zero: return "zero";
    case UiPluralCategory::one: return "one";
    case UiPluralCategory::two: return "two";
    case UiPluralCategory::few: return "few";
    case UiPluralCategory::many: return "many";
    case UiPluralCategory::other: return "other";
    }
    return {};
}

[[nodiscard]] std::string_view gender_name(UiMessageGender gender) noexcept {
    switch (gender) {
    case UiMessageGender::female: return "female";
    case UiMessageGender::male: return "male";
    case UiMessageGender::neutral: return "neutral";
    case UiMessageGender::other: return "other";
    }
    return {};
}

[[nodiscard]] bool valid_plural_selector(std::string_view selector) noexcept {
    if (selector == "zero" || selector == "one" || selector == "two" || selector == "few" ||
        selector == "many" || selector == "other") {
        return true;
    }
    if (selector.size() < 2U || selector.size() > kMaxLocalizedSelectorBytes || selector.front() != '=') return false;
    std::int64_t exact = 0;
    const char* first = selector.data() + 1;
    const char* last = selector.data() + selector.size();
    const auto parsed = std::from_chars(first, last, exact);
    return parsed.ec == std::errc{} && parsed.ptr == last;
}

[[nodiscard]] bool append_bounded(std::u32string& output, std::u32string_view value) {
    if (value.size() > kMaxLocalizedTextCodepoints - std::min(output.size(), kMaxLocalizedTextCodepoints)) {
        return false;
    }
    output.append(value.data(), value.size());
    return true;
}

[[nodiscard]] bool append_ascii(std::u32string& output, std::string_view value) {
    if (value.size() > kMaxLocalizedTextCodepoints - std::min(output.size(), kMaxLocalizedTextCodepoints)) {
        return false;
    }
    for (const char character : value) output.push_back(static_cast<char32_t>(static_cast<unsigned char>(character)));
    return true;
}

[[nodiscard]] bool append_integer(std::u32string& output, std::int64_t value) {
    char buffer[32]{};
    const auto encoded = std::to_chars(std::begin(buffer), std::end(buffer), value);
    return encoded.ec == std::errc{} && append_ascii(output, {buffer, static_cast<std::size_t>(encoded.ptr - buffer)});
}

[[nodiscard]] const UiMessageArgument* find_argument(
    const std::vector<const UiMessageArgument*>& arguments, std::string_view name) noexcept {
    const auto found = std::lower_bound(arguments.begin(), arguments.end(), name,
                                        [](const UiMessageArgument* argument, std::string_view target) {
                                            return argument->name < target;
                                        });
    return found != arguments.end() && (*found)->name == name ? *found : nullptr;
}

[[nodiscard]] bool append_argument(std::u32string& output, const UiMessageArgument& argument) {
    switch (argument.kind) {
    case UiMessageArgumentKind::text: return append_bounded(output, argument.text);
    case UiMessageArgumentKind::integer:
    case UiMessageArgumentKind::plural: return append_integer(output, argument.integer);
    case UiMessageArgumentKind::gender: return append_ascii(output, gender_name(argument.gender));
    case UiMessageArgumentKind::select: return append_ascii(output, argument.select);
    }
    return false;
}

[[nodiscard]] const LocalizedMessageForm* find_form(const StringTableEntry& entry,
                                                     std::string_view selector) noexcept {
    const auto found = std::find_if(entry.forms.begin(), entry.forms.end(), [selector](const auto& form) {
        return form.selector == selector;
    });
    return found == entry.forms.end() ? nullptr : &*found;
}

[[nodiscard]] bool render_message(const StringTableEntry& entry, std::span<const UiMessageArgument> input,
                                  std::u32string& output) {
    if (input.size() > kMaxLocalizedArguments) return false;
    std::vector<const UiMessageArgument*> arguments;
    arguments.reserve(input.size());
    for (const UiMessageArgument& argument : input) {
        if (!argument.valid()) return false;
        arguments.push_back(&argument);
    }
    std::sort(arguments.begin(), arguments.end(), [](const auto* left, const auto* right) {
        return left->name < right->name;
    });
    for (std::size_t index = 1U; index < arguments.size(); ++index) {
        if (arguments[index - 1U]->name == arguments[index]->name) return false;
    }

    const LocalizedMessageForm* selected_form = nullptr;
    const UiMessageArgument* form_argument = nullptr;
    std::u32string_view pattern = entry.value;
    if (entry.form_kind != UiMessageFormKind::none) {
        form_argument = find_argument(arguments, entry.form_argument);
        if (form_argument == nullptr) return false;
        std::string selector;
        switch (entry.form_kind) {
        case UiMessageFormKind::plural: {
            if (form_argument->kind != UiMessageArgumentKind::plural) return false;
            char buffer[32]{};
            const auto encoded = std::to_chars(std::begin(buffer), std::end(buffer), form_argument->integer);
            if (encoded.ec != std::errc{}) return false;
            selector.assign("=");
            selector.append(buffer, encoded.ptr);
            selected_form = find_form(entry, selector);
            if (selected_form == nullptr) {
                const std::string_view category = plural_name(form_argument->plural_category);
                selector.assign(category.data(), category.size());
                selected_form = find_form(entry, selector);
            }
            break;
        }
        case UiMessageFormKind::gender:
            if (form_argument->kind != UiMessageArgumentKind::gender) return false;
            selected_form = find_form(entry, gender_name(form_argument->gender));
            break;
        case UiMessageFormKind::select:
            if (form_argument->kind != UiMessageArgumentKind::select) return false;
            selected_form = find_form(entry, form_argument->select);
            break;
        case UiMessageFormKind::none: break;
        }
        if (selected_form == nullptr) selected_form = find_form(entry, "other");
        if (selected_form == nullptr) return false;
        pattern = selected_form->value;
    }

    std::u32string rendered;
    for (std::size_t index = 0U; index < pattern.size();) {
        const char32_t current = pattern[index];
        if (current == U'{' && index + 1U < pattern.size() && pattern[index + 1U] == U'{') {
            if (!append_bounded(rendered, U"{")) return false;
            index += 2U;
            continue;
        }
        if (current == U'}' && index + 1U < pattern.size() && pattern[index + 1U] == U'}') {
            if (!append_bounded(rendered, U"}")) return false;
            index += 2U;
            continue;
        }
        if (current == U'{') {
            const std::size_t close = pattern.find(U'}', index + 1U);
            if (close == std::u32string_view::npos || close == index + 1U ||
                close - index - 1U > kMaxLocalizedArgumentNameBytes) return false;
            std::string name;
            name.reserve(close - index - 1U);
            for (std::size_t token = index + 1U; token < close; ++token) {
                if (pattern[token] > 0x7FU) return false;
                name.push_back(static_cast<char>(pattern[token]));
            }
            if (!valid_identifier(name)) return false;
            const UiMessageArgument* argument = find_argument(arguments, name);
            if (argument == nullptr || !append_argument(rendered, *argument)) return false;
            index = close + 1U;
            continue;
        }
        if (current == U'}') return false;
        if (current == U'#' && form_argument != nullptr && entry.form_kind == UiMessageFormKind::plural) {
            if (!append_integer(rendered, form_argument->integer)) return false;
        } else if (!append_bounded(rendered, pattern.substr(index, 1U))) {
            return false;
        }
        ++index;
    }
    output.swap(rendered);
    return true;
}

struct FocusCandidate {
    WidgetId id{kInvalidWidgetId};
    std::size_t depth{0};
    std::size_t order{0};
};

[[nodiscard]] const UiNode* find_node(const UiNode& node, WidgetId id) noexcept {
    if (node.id == id) return &node;
    for (const UiNode& child : node.children) {
        if (const UiNode* found = find_node(child, id); found != nullptr) return found;
    }
    return nullptr;
}

[[nodiscard]] bool accepts_pointer(const UiNode& node) noexcept {
    return !node.accessibility.disabled &&
           (has_flag(node.interaction, InteractionFlags::hoverable) ||
            has_flag(node.interaction, InteractionFlags::focusable) ||
            has_flag(node.interaction, InteractionFlags::draggable) ||
            has_flag(node.interaction, InteractionFlags::editable));
}

[[nodiscard]] bool accepts_text_input(const UiNode& node) noexcept {
    return !node.accessibility.disabled && node.role == UiRole::text_input &&
           has_flag(node.interaction, InteractionFlags::editable);
}

void collect_focusable(const UiNode& node, std::vector<WidgetId>& result) {
    if (has_flag(node.interaction, InteractionFlags::focusable) && !node.accessibility.disabled) {
        result.push_back(node.id);
    }
    for (const UiNode& child : node.children) collect_focusable(child, result);
}

void collect_hit(const UiNode& node, float x, float y, std::size_t depth, std::size_t& order,
                 FocusCandidate& best) {
    // Each laid-out node carries the inherited clip for its own hit region.
    // Descendants are still visited because unclipped containers may overflow.
    const bool inside_clip = !node.has_clip_bounds || node.clip_bounds.contains(x, y);
    if (inside_clip && node.bounds.contains(x, y) && has_flag(node.interaction, InteractionFlags::focusable) &&
        !node.accessibility.disabled) {
        const FocusCandidate candidate{node.id, depth, order++};
        if (candidate.depth > best.depth ||
            (candidate.depth == best.depth && candidate.order >= best.order)) {
            best = candidate;
        }
    }
    for (const UiNode& child : node.children) collect_hit(child, x, y, depth + 1U, order, best);
}

} // namespace

bool Locale::valid() const noexcept { return valid_locale_tag(tag); }

bool UiMessageArgument::valid() const noexcept {
    if (!valid_identifier(name)) return false;
    switch (kind) {
    case UiMessageArgumentKind::text:
        return valid_text(text) && integer == 0 && plural_category == UiPluralCategory::other &&
               gender == UiMessageGender::other && select.empty();
    case UiMessageArgumentKind::integer:
        return text.empty() && plural_category == UiPluralCategory::other && gender == UiMessageGender::other &&
               select.empty();
    case UiMessageArgumentKind::plural:
        return text.empty() && plural_name(plural_category).size() != 0U && gender == UiMessageGender::other &&
               select.empty();
    case UiMessageArgumentKind::gender:
        return text.empty() && integer == 0 && plural_category == UiPluralCategory::other &&
               gender_name(gender).size() != 0U && select.empty();
    case UiMessageArgumentKind::select:
        return text.empty() && integer == 0 && plural_category == UiPluralCategory::other &&
               gender == UiMessageGender::other && valid_selector(select);
    }
    return false;
}

bool LocalizedMessageForm::valid(UiMessageFormKind kind) const noexcept {
    if (value.size() > kMaxLocalizedTextCodepoints || !valid_text(value) ||
        selector.size() > kMaxLocalizedSelectorBytes) return false;
    switch (kind) {
    case UiMessageFormKind::plural: return valid_plural_selector(selector);
    case UiMessageFormKind::gender:
        return selector == "female" || selector == "male" || selector == "neutral" || selector == "other";
    case UiMessageFormKind::select: return valid_selector(selector);
    case UiMessageFormKind::none: return false;
    }
    return false;
}

bool StringTableEntry::valid() const noexcept {
    if (!key.valid() || !locale.valid() || !valid_text(value) || !valid_form_kind(form_kind) ||
        forms.size() > kMaxLocalizedFormsPerEntry) return false;
    if (form_kind == UiMessageFormKind::none) return form_argument.empty() && forms.empty();
    if (!valid_identifier(form_argument) || !value.empty() || forms.empty()) return false;
    bool has_other = false;
    for (std::size_t index = 0U; index < forms.size(); ++index) {
        if (!forms[index].valid(form_kind)) return false;
        if (forms[index].selector == "other") has_other = true;
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (forms[previous].selector == forms[index].selector) return false;
        }
    }
    return has_other;
}

const StringTable::Entry* StringTable::find(LocalizedString key, const Locale& locale) const noexcept {
    const auto iterator = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return entry.key == key && entry.locale == locale;
    });
    return iterator == entries_.end() ? nullptr : &*iterator;
}

StringTable::Entry* StringTable::find(LocalizedString key, const Locale& locale) noexcept {
    const auto iterator = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return entry.key == key && entry.locale == locale;
    });
    return iterator == entries_.end() ? nullptr : &*iterator;
}

bool StringTable::upsert(LocalizedString key, Locale locale, std::u32string_view value) {
    if (!key.valid() || !locale.valid() || !valid_text(value)) return false;
    if (Entry* existing = find(key, locale); existing != nullptr) {
        existing->value.assign(value.begin(), value.end());
        existing->form_kind = UiMessageFormKind::none;
        existing->form_argument.clear();
        existing->forms.clear();
        return true;
    }
    if (entries_.size() >= kMaxLocalizedStrings) return false;
    entries_.push_back({key, std::move(locale), std::u32string(value)});
    return true;
}

bool StringTable::upsert_message(LocalizedString key, Locale locale, UiMessageFormKind kind,
                                 std::string form_argument, std::vector<LocalizedMessageForm> forms) {
    if (kind == UiMessageFormKind::none) return false;
    std::stable_sort(forms.begin(), forms.end(), [](const auto& left, const auto& right) {
        return left.selector < right.selector;
    });
    StringTableEntry candidate{key, std::move(locale), {}, kind, std::move(form_argument), std::move(forms)};
    if (!candidate.valid()) return false;
    if (Entry* existing = find(key, candidate.locale); existing != nullptr) {
        *existing = std::move(candidate);
        return true;
    }
    if (entries_.size() >= kMaxLocalizedStrings) return false;
    entries_.push_back(std::move(candidate));
    return true;
}

bool StringTable::erase(LocalizedString key, const Locale& locale) noexcept {
    const auto iterator = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) {
        return entry.key == key && entry.locale == locale;
    });
    if (iterator == entries_.end()) return false;
    entries_.erase(iterator);
    return true;
}

bool StringTable::resolve(LocalizedString key, const Locale& locale, std::u32string& value) const {
    if (!key.valid() || !locale.valid()) return false;
    const Entry* entry = find(key, locale);
    if (entry == nullptr || entry->form_kind != UiMessageFormKind::none) return false;
    value = entry->value;
    return true;
}

bool StringTable::resolve_with_fallback(LocalizedString key, const Locale& locale, const Locale& fallback,
                                        std::u32string& value) const {
    if (!key.valid() || !locale.valid() || !fallback.valid()) return false;
    if (const Entry* entry = find(key, locale); entry != nullptr) {
        if (entry->form_kind != UiMessageFormKind::none) return false;
        value = entry->value;
        return true;
    }
    if (locale == fallback) return false;
    return resolve(key, fallback, value);
}

bool StringTable::resolve_message(LocalizedString key, const Locale& locale,
                                  std::span<const UiMessageArgument> arguments, std::u32string& value) const {
    if (!key.valid() || !locale.valid()) return false;
    const Entry* entry = find(key, locale);
    if (entry == nullptr || !entry->valid()) return false;
    std::u32string candidate;
    if (!render_message(*entry, arguments, candidate)) return false;
    value.swap(candidate);
    return true;
}

bool StringTable::resolve_message_with_fallback(LocalizedString key, const Locale& locale, const Locale& fallback,
                                                std::span<const UiMessageArgument> arguments,
                                                std::u32string& value, bool* used_fallback) const {
    if (used_fallback != nullptr) *used_fallback = false;
    if (!key.valid() || !locale.valid() || !fallback.valid()) return false;
    if (const Entry* entry = find(key, locale); entry != nullptr) {
        if (!entry->valid()) return false;
        std::u32string candidate;
        if (!render_message(*entry, arguments, candidate)) return false;
        value.swap(candidate);
        return true;
    }
    if (locale == fallback) return false;
    const Entry* entry = find(key, fallback);
    if (entry == nullptr || !entry->valid()) return false;
    std::u32string candidate;
    if (!render_message(*entry, arguments, candidate)) return false;
    value.swap(candidate);
    if (used_fallback != nullptr) *used_fallback = true;
    return true;
}

bool StringTable::contains(LocalizedString key, const Locale& locale) const noexcept {
    return key.valid() && locale.valid() && find(key, locale) != nullptr;
}

std::vector<StringTableEntry> StringTable::snapshot() const {
    std::vector<StringTableEntry> result(entries_.begin(), entries_.end());
    for (StringTableEntry& entry : result) {
        std::stable_sort(entry.forms.begin(), entry.forms.end(), [](const auto& left, const auto& right) {
            return left.selector < right.selector;
        });
    }
    std::stable_sort(result.begin(), result.end(), [](const StringTableEntry& left, const StringTableEntry& right) {
        if (left.key.id != right.key.id) return left.key.id < right.key.id;
        return left.locale.tag < right.locale.tag;
    });
    return result;
}

bool StringTable::restore(std::vector<StringTableEntry> entries, std::string* error) {
    if (entries.size() > kMaxLocalizedStrings) {
        if (error != nullptr) *error = "string table exceeds its entry budget";
        return false;
    }
    if (std::any_of(entries.begin(), entries.end(), [](const StringTableEntry& entry) { return !entry.valid(); })) {
        if (error != nullptr) *error = "string table contains an invalid locale, key, or Unicode scalar";
        return false;
    }
    for (StringTableEntry& entry : entries) {
        std::stable_sort(entry.forms.begin(), entry.forms.end(), [](const auto& left, const auto& right) {
            return left.selector < right.selector;
        });
    }
    std::stable_sort(entries.begin(), entries.end(), [](const StringTableEntry& left, const StringTableEntry& right) {
        if (left.key.id != right.key.id) return left.key.id < right.key.id;
        return left.locale.tag < right.locale.tag;
    });
    for (std::size_t index = 1; index < entries.size(); ++index) {
        if (entries[index - 1U].key == entries[index].key &&
            entries[index - 1U].locale == entries[index].locale) {
            if (error != nullptr) *error = "string table contains duplicate key and locale entries";
            return false;
        }
    }
    entries_.swap(entries);
    return true;
}

bool UiSliderState::valid() const noexcept {
    return finite(minimum) && finite(maximum) && finite(value) && minimum <= maximum && value >= minimum &&
           value <= maximum;
}

bool make_virtualized_ui_range(std::uint64_t total_items, std::uint64_t first_item,
                               std::uint64_t requested_count, std::size_t page_capacity,
                               UiVirtualizedRange& output) noexcept {
    if (first_item > total_items || page_capacity > kMaxVirtualizedUiPageItems) return false;
    const std::uint64_t count = std::min({requested_count, static_cast<std::uint64_t>(page_capacity),
                                          total_items - first_item});
    output = {total_items, first_item, count};
    return true;
}

bool UiListState::valid() const noexcept {
    return first_visible <= item_count && visible_capacity <= kMaxVirtualizedUiPageItems &&
           (selected_index == kNoUiListSelection || selected_index < item_count);
}

bool UiListState::visible_range(UiVirtualizedRange& output) const noexcept {
    return valid() && make_virtualized_ui_range(item_count, first_visible,
                                                 static_cast<std::uint64_t>(visible_capacity),
                                                 visible_capacity, output);
}

bool UiRetainedWidgetState::valid() const noexcept {
    if (widget == kInvalidWidgetId) return false;
    switch (role) {
    case UiRole::button: return std::holds_alternative<UiButtonState>(state);
    case UiRole::toggle:
    case UiRole::checkbox:
    case UiRole::radio: return std::holds_alternative<UiToggleState>(state);
    case UiRole::slider:
        return std::holds_alternative<UiSliderState>(state) && std::get<UiSliderState>(state).valid();
    case UiRole::list:
    case UiRole::tree:
    case UiRole::table:
    case UiRole::tabs:
        return std::holds_alternative<UiListState>(state) && std::get<UiListState>(state).valid();
    case UiRole::text_input: {
        if (!std::holds_alternative<UiTextInputState>(state)) return false;
        const UiTextInputState& input = std::get<UiTextInputState>(state);
        const TextSelection selection = input.buffer.selection();
        const ImeComposition& composition = input.buffer.composition();
        return input.buffer.history_limit() <= kMaxUiTextHistoryEntries &&
               input.buffer.max_codepoints() <= kMaxRetainedUiTextCodepoints &&
               input.buffer.undo_depth() <= input.buffer.history_limit() &&
               input.buffer.redo_depth() <= input.buffer.history_limit() &&
               input.buffer.retained_codepoints() <= kMaxRetainedUiTextCodepoints &&
               valid_text(input.buffer.text()) && selection.anchor <= input.buffer.text().size() &&
               selection.cursor <= input.buffer.text().size() && composition.caret <= composition.text.size() &&
               valid_text(composition.text);
    }
    case UiRole::menu:
    case UiRole::popup:
        return std::holds_alternative<UiMenuState>(state) &&
               (!std::get<UiMenuState>(state).open || std::get<UiMenuState>(state).active_item != kInvalidWidgetId);
    default: return false;
    }
}

bool UiWidgetStateStore::upsert(UiRetainedWidgetState state) {
    if (!state.valid()) return false;
    const auto found = std::lower_bound(entries_.begin(), entries_.end(), state.widget,
                                        [](const UiRetainedWidgetState& entry, WidgetId widget) {
                                            return entry.widget < widget;
                                        });
    std::size_t retained_text = std::holds_alternative<UiTextInputState>(state.state)
                                    ? std::get<UiTextInputState>(state.state).buffer.retained_codepoints()
                                    : 0U;
    std::size_t retained_history = std::holds_alternative<UiTextInputState>(state.state)
                                      ? std::get<UiTextInputState>(state.state).buffer.undo_depth() +
                                            std::get<UiTextInputState>(state.state).buffer.redo_depth()
                                      : 0U;
    for (const UiRetainedWidgetState& entry : entries_) {
        if (entry.widget == state.widget || !std::holds_alternative<UiTextInputState>(entry.state)) continue;
        const TextBuffer& buffer = std::get<UiTextInputState>(entry.state).buffer;
        const std::size_t count = buffer.retained_codepoints();
        const std::size_t history = buffer.undo_depth() + buffer.redo_depth();
        if (count > kMaxRetainedUiTextCodepoints - std::min(retained_text, kMaxRetainedUiTextCodepoints) ||
            history > kMaxRetainedUiTextHistoryEntries - std::min(retained_history, kMaxRetainedUiTextHistoryEntries)) {
            return false;
        }
        retained_text += count;
        retained_history += history;
    }
    if (retained_text > kMaxRetainedUiTextCodepoints ||
        retained_history > kMaxRetainedUiTextHistoryEntries) return false;
    if (found != entries_.end() && found->widget == state.widget) {
        *found = std::move(state);
        return true;
    }
    if (entries_.size() >= kMaxRetainedUiWidgetStates) return false;
    entries_.insert(found, std::move(state));
    return true;
}

bool UiWidgetStateStore::erase(WidgetId widget) noexcept {
    if (widget == kInvalidWidgetId) return false;
    const auto found = std::lower_bound(entries_.begin(), entries_.end(), widget,
                                        [](const UiRetainedWidgetState& entry, WidgetId value) {
                                            return entry.widget < value;
                                        });
    if (found == entries_.end() || found->widget != widget) return false;
    entries_.erase(found);
    return true;
}

const UiRetainedWidgetState* UiWidgetStateStore::find(WidgetId widget) const noexcept {
    if (widget == kInvalidWidgetId) return nullptr;
    const auto found = std::lower_bound(entries_.begin(), entries_.end(), widget,
                                        [](const UiRetainedWidgetState& entry, WidgetId value) {
                                            return entry.widget < value;
                                        });
    return found == entries_.end() || found->widget != widget ? nullptr : &*found;
}

bool UiWidgetStateStore::reconcile(const UiTree& tree) {
    if (!tree.valid()) return false;
    std::vector<std::pair<WidgetId, UiRole>> nodes;
    std::vector<const UiNode*> pending{&tree.root};
    while (!pending.empty()) {
        const UiNode* node = pending.back();
        pending.pop_back();
        nodes.emplace_back(node->id, node->role);
        for (auto child = node->children.rbegin(); child != node->children.rend(); ++child) {
            pending.push_back(&*child);
        }
    }
    std::sort(nodes.begin(), nodes.end(), [](const auto& left, const auto& right) {
        return left.first < right.first;
    });
    std::vector<UiRetainedWidgetState> next;
    next.reserve(std::min(entries_.size(), nodes.size()));
    for (const UiRetainedWidgetState& entry : entries_) {
        const auto node = std::lower_bound(nodes.begin(), nodes.end(), entry.widget,
                                           [](const auto& candidate, WidgetId widget) {
                                               return candidate.first < widget;
                                           });
        if (node != nodes.end() && node->first == entry.widget && node->second == entry.role) {
            next.push_back(entry);
        }
    }
    entries_.swap(next);
    return true;
}

bool UiWidgetStateStore::restore(std::vector<UiRetainedWidgetState> entries, std::string* error) {
    if (entries.size() > kMaxRetainedUiWidgetStates ||
        std::any_of(entries.begin(), entries.end(), [](const UiRetainedWidgetState& entry) {
            return !entry.valid();
        })) {
        if (error != nullptr) *error = "retained UI state contains an invalid entry or exceeds its capacity";
        return false;
    }
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return left.widget < right.widget;
    });
    std::size_t retained_text = 0U;
    std::size_t retained_history = 0U;
    for (std::size_t index = 1U; index < entries.size(); ++index) {
        if (entries[index - 1U].widget == entries[index].widget) {
            if (error != nullptr) *error = "retained UI state contains duplicate widget identities";
            return false;
        }
    }
    for (const UiRetainedWidgetState& entry : entries) {
        if (!std::holds_alternative<UiTextInputState>(entry.state)) continue;
        const TextBuffer& buffer = std::get<UiTextInputState>(entry.state).buffer;
        const std::size_t count = buffer.retained_codepoints();
        const std::size_t history = buffer.undo_depth() + buffer.redo_depth();
        if (count > kMaxRetainedUiTextCodepoints - std::min(retained_text, kMaxRetainedUiTextCodepoints)) {
            if (error != nullptr) *error = "retained UI text exceeds its aggregate codepoint budget";
            return false;
        }
        if (history > kMaxRetainedUiTextHistoryEntries - std::min(retained_history, kMaxRetainedUiTextHistoryEntries)) {
            if (error != nullptr) *error = "retained UI text exceeds its aggregate history budget";
            return false;
        }
        retained_text += count;
        retained_history += history;
    }
    if (error != nullptr) error->clear();
    entries_.swap(entries);
    return true;
}

bool AccessibilitySettings::valid() const noexcept {
    return finite(ui_scale) && finite(text_scale) && ui_scale > 0.0F && text_scale > 0.0F &&
           finite(effective_text_scale()) &&
           static_cast<std::uint8_t>(color_filter) <= static_cast<std::uint8_t>(UiColorFilter::tritanopia);
}

bool FocusModel::rebuild(const UiTree& tree) noexcept {
    if (!tree.valid()) return false;
    std::vector<WidgetId> next;
    next.reserve(std::min(kMaxFocusableWidgets, traversal_order_.size()));
    collect_focusable(tree.root, next);
    if (next.size() > kMaxFocusableWidgets) return false;

    const WidgetId previous = focused_;
    traversal_order_ = std::move(next);
    focused_ = kInvalidWidgetId;
    if (std::find(traversal_order_.begin(), traversal_order_.end(), previous) != traversal_order_.end()) {
        focused_ = previous;
    } else if (!traversal_order_.empty()) {
        focused_ = traversal_order_.front();
    }
    return true;
}

bool FocusModel::move(FocusMove direction) noexcept {
    if (traversal_order_.empty()) {
        focused_ = kInvalidWidgetId;
        return false;
    }
    if (direction == FocusMove::first) {
        focused_ = traversal_order_.front();
        return true;
    }
    if (direction == FocusMove::last) {
        focused_ = traversal_order_.back();
        return true;
    }
    const auto iterator = std::find(traversal_order_.begin(), traversal_order_.end(), focused_);
    const std::size_t index = iterator == traversal_order_.end()
                                  ? (direction == FocusMove::next ? 0U : traversal_order_.size() - 1U)
                                  : static_cast<std::size_t>(iterator - traversal_order_.begin());
    if (direction == FocusMove::next) {
        focused_ = traversal_order_[(index + 1U) % traversal_order_.size()];
    } else {
        focused_ = traversal_order_[(index + traversal_order_.size() - 1U) % traversal_order_.size()];
    }
    return true;
}

bool FocusModel::focus(WidgetId id) noexcept {
    if (id == kInvalidWidgetId || std::find(traversal_order_.begin(), traversal_order_.end(), id) == traversal_order_.end()) {
        return false;
    }
    focused_ = id;
    return true;
}

WidgetId FocusModel::focus_at(const UiTree& tree, float x, float y) noexcept {
    if (!tree.valid() || !rebuild(tree)) return kInvalidWidgetId;
    FocusCandidate best{};
    std::size_t order = 0;
    collect_hit(tree.root, x, y, 0U, order, best);
    if (best.id == kInvalidWidgetId || !focus(best.id)) return kInvalidWidgetId;
    return focused_;
}

bool PointerCaptureModel::begin(std::uint32_t pointer_id, WidgetId widget, const UiTree& tree) noexcept {
    if (pointer_id == 0U || widget == kInvalidWidgetId || !tree.valid()) return false;
    const UiNode* node = find_node(tree.root, widget);
    if (node == nullptr || !accepts_pointer(*node)) return false;
    for (std::size_t index = 0; index < count_; ++index) {
        if (captures_[index].pointer_id == pointer_id) return captures_[index].widget == widget;
    }
    if (count_ >= captures_.size()) return false;
    captures_[count_++] = {pointer_id, widget};
    return true;
}

bool PointerCaptureModel::release(std::uint32_t pointer_id) noexcept {
    for (std::size_t index = 0; index < count_; ++index) {
        if (captures_[index].pointer_id != pointer_id) continue;
        captures_[index] = captures_[count_ - 1U];
        --count_;
        captures_[count_] = {};
        return true;
    }
    return false;
}

WidgetId PointerCaptureModel::target(std::uint32_t pointer_id) const noexcept {
    if (pointer_id == 0U) return kInvalidWidgetId;
    for (std::size_t index = 0; index < count_; ++index) {
        if (captures_[index].pointer_id == pointer_id) return captures_[index].widget;
    }
    return kInvalidWidgetId;
}

bool PointerCaptureModel::reconcile(const UiTree& tree) noexcept {
    if (!tree.valid()) {
        clear();
        return false;
    }
    for (std::size_t index = count_; index > 0U; --index) {
        const Capture& capture = captures_[index - 1U];
        const UiNode* node = find_node(tree.root, capture.widget);
        if (node == nullptr || !accepts_pointer(*node)) (void)release(capture.pointer_id);
    }
    return true;
}

bool TextInputRouter::begin(WidgetId widget, const UiTree& tree) noexcept {
    if (widget == kInvalidWidgetId || !tree.valid()) return false;
    const UiNode* node = find_node(tree.root, widget);
    if (node == nullptr || !accepts_text_input(*node)) return false;
    if (focused_ != kInvalidWidgetId && focused_ != widget) return false;
    focused_ = widget;
    return true;
}

bool TextInputRouter::end(WidgetId widget, TextBuffer& buffer) noexcept {
    if (widget == kInvalidWidgetId || focused_ != widget) return false;
    (void)buffer.set_composition({});
    focused_ = kInvalidWidgetId;
    return true;
}

bool TextInputRouter::reconcile(const UiTree& tree, TextBuffer& buffer) noexcept {
    if (!tree.valid()) {
        (void)buffer.set_composition({});
        focused_ = kInvalidWidgetId;
        return false;
    }
    if (focused_ == kInvalidWidgetId) return true;
    const UiNode* node = find_node(tree.root, focused_);
    if (node != nullptr && accepts_text_input(*node)) return true;
    (void)buffer.set_composition({});
    focused_ = kInvalidWidgetId;
    return false;
}

bool TextInputRouter::set_composition(WidgetId widget, TextBuffer& buffer, ImeComposition composition) noexcept {
    return widget != kInvalidWidgetId && focused_ == widget && buffer.set_composition(std::move(composition));
}

bool TextInputRouter::commit(WidgetId widget, TextBuffer& buffer) {
    return widget != kInvalidWidgetId && focused_ == widget && buffer.commit_composition();
}

NavigationResult RuntimeNavigation::handle(FocusModel& focus_model, NavigationCommand command) const noexcept {
    NavigationResult result{};
    switch (command) {
    case NavigationCommand::next:
        result.handled = focus_model.move(FocusMove::next);
        break;
    case NavigationCommand::previous:
        result.handled = focus_model.move(FocusMove::previous);
        break;
    case NavigationCommand::activate:
        result.handled = focus_model.can_activate();
        if (result.handled) result.activated = focus_model.focused();
        break;
    case NavigationCommand::cancel:
        result.handled = focus_model.has_focus();
        break;
    }
    result.focused = focus_model.focused();
    return result;
}

} // namespace vanta::ui
