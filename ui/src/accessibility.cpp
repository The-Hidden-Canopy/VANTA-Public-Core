#include "vanta/ui/accessibility.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace vanta::ui {

namespace {

std::atomic<std::uint64_t> g_next_semantic_generation{1U};

[[nodiscard]] bool reserve_semantic_generation(std::uint64_t& generation) noexcept {
    std::uint64_t candidate = g_next_semantic_generation.load(std::memory_order_relaxed);
    while (candidate != std::numeric_limits<std::uint64_t>::max()) {
        if (g_next_semantic_generation.compare_exchange_weak(candidate, candidate + 1U,
                                                             std::memory_order_relaxed,
                                                             std::memory_order_relaxed)) {
            generation = candidate;
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool valid_codepoint(char32_t codepoint) noexcept {
    const std::uint32_t value = static_cast<std::uint32_t>(codepoint);
    return value <= 0x10FFFFU && !(value >= 0xD800U && value <= 0xDFFFU);
}

[[nodiscard]] bool valid_semantic_text(std::u32string_view text) noexcept {
    return text.size() <= kMaxUiSemanticTextCodepoints &&
           std::all_of(text.begin(), text.end(), valid_codepoint);
}

[[nodiscard]] bool map_role(UiRole role, UiSemanticRole& result) noexcept {
    switch (role) {
    case UiRole::root:
    case UiRole::panel:
    case UiRole::inspector:
    case UiRole::viewport:
    case UiRole::overlay:
    case UiRole::canvas:
    case UiRole::graph:
    case UiRole::timeline: result = UiSemanticRole::group; return true;
    case UiRole::button: result = UiSemanticRole::button; return true;
    case UiRole::toggle:
    case UiRole::checkbox: result = UiSemanticRole::checkbox; return true;
    case UiRole::radio: result = UiSemanticRole::radio_button; return true;
    case UiRole::slider: result = UiSemanticRole::slider; return true;
    case UiRole::progress: result = UiSemanticRole::progress_indicator; return true;
    case UiRole::label: result = UiSemanticRole::text; return true;
    case UiRole::image: result = UiSemanticRole::image; return true;
    case UiRole::text_input: result = UiSemanticRole::text_field; return true;
    case UiRole::scroll_view: result = UiSemanticRole::scroll_area; return true;
    case UiRole::tree: result = UiSemanticRole::tree; return true;
    case UiRole::list: result = UiSemanticRole::list; return true;
    case UiRole::table: result = UiSemanticRole::table; return true;
    case UiRole::tabs: result = UiSemanticRole::tab_list; return true;
    case UiRole::menu: result = UiSemanticRole::menu; return true;
    case UiRole::popup: result = UiSemanticRole::popup; return true;
    case UiRole::tooltip: result = UiSemanticRole::tooltip; return true;
    case UiRole::splitter: result = UiSemanticRole::separator; return true;
    }
    return false;
}

[[nodiscard]] bool supports_activation(UiSemanticRole role) noexcept {
    return role == UiSemanticRole::button || role == UiSemanticRole::checkbox ||
           role == UiSemanticRole::radio_button || role == UiSemanticRole::list ||
           role == UiSemanticRole::tree || role == UiSemanticRole::table ||
           role == UiSemanticRole::tab_list || role == UiSemanticRole::menu || role == UiSemanticRole::popup;
}

[[nodiscard]] bool make_control_value(const UiNode& node, const UiWidgetStateStore* state,
                                      UiSemanticControlValue& output, std::string* error) {
    if (state == nullptr) return true;
    const UiRetainedWidgetState* retained = state->find(node.id);
    if (retained == nullptr) return true;
    if (retained->role != node.role || !retained->valid()) {
        if (error != nullptr) *error = "retained widget state does not match the semantic tree role";
        return false;
    }
    switch (node.role) {
    case UiRole::button: {
        const auto& value = std::get<UiButtonState>(retained->state);
        output = UiSemanticButtonValue{value.pressed};
        return true;
    }
    case UiRole::toggle:
    case UiRole::checkbox:
    case UiRole::radio: {
        const auto& value = std::get<UiToggleState>(retained->state);
        output = UiSemanticToggleValue{value.checked};
        return true;
    }
    case UiRole::slider: {
        const auto& value = std::get<UiSliderState>(retained->state);
        output = UiSemanticRangeValue{value.minimum, value.maximum, value.value};
        return true;
    }
    case UiRole::list:
    case UiRole::tree:
    case UiRole::table:
    case UiRole::tabs: {
        const auto& value = std::get<UiListState>(retained->state);
        UiVirtualizedRange visible{};
        if (!value.visible_range(visible)) {
            if (error != nullptr) *error = "retained collection state has an invalid visible range";
            return false;
        }
        output = UiSemanticCollectionValue{value.item_count, value.selected_index, visible};
        return true;
    }
    case UiRole::text_input: {
        const auto& value = std::get<UiTextInputState>(retained->state);
        output = UiSemanticTextValue{value.buffer.text(), value.dirty};
        return true;
    }
    case UiRole::menu:
    case UiRole::popup: {
        const auto& value = std::get<UiMenuState>(retained->state);
        output = UiSemanticMenuValue{value.open, value.active_item};
        return true;
    }
    default:
        if (error != nullptr) *error = "retained state is unsupported for this semantic role";
        return false;
    }
}

[[nodiscard]] std::size_t semantic_value_bytes(const UiSemanticControlValue& value) noexcept {
    if (!std::holds_alternative<UiSemanticTextValue>(value)) return 0U;
    const std::size_t codepoints = std::get<UiSemanticTextValue>(value).text.size();
    if (codepoints > std::numeric_limits<std::size_t>::max() / sizeof(char32_t)) {
        return std::numeric_limits<std::size_t>::max();
    }
    return codepoints * sizeof(char32_t);
}

[[nodiscard]] bool semantic_value_matches_role(UiSemanticRole role,
                                               const UiSemanticControlValue& value) noexcept {
    if (std::holds_alternative<std::monostate>(value)) return true;
    switch (role) {
    case UiSemanticRole::button: return std::holds_alternative<UiSemanticButtonValue>(value);
    case UiSemanticRole::checkbox:
    case UiSemanticRole::radio_button: return std::holds_alternative<UiSemanticToggleValue>(value);
    case UiSemanticRole::slider:
        return std::holds_alternative<UiSemanticRangeValue>(value) && std::get<UiSemanticRangeValue>(value).valid();
    case UiSemanticRole::tree:
    case UiSemanticRole::list:
    case UiSemanticRole::table:
    case UiSemanticRole::tab_list:
        return std::holds_alternative<UiSemanticCollectionValue>(value) &&
               std::get<UiSemanticCollectionValue>(value).valid();
    case UiSemanticRole::text_field:
        return std::holds_alternative<UiSemanticTextValue>(value) && std::get<UiSemanticTextValue>(value).valid();
    case UiSemanticRole::menu:
    case UiSemanticRole::popup: return std::holds_alternative<UiSemanticMenuValue>(value);
    default: return false;
    }
}

[[nodiscard]] bool add_text_budget(std::size_t count, std::size_t& total) noexcept {
    if (count > kMaxUiSemanticTextBytes - std::min(total, kMaxUiSemanticTextBytes)) return false;
    total += count;
    return true;
}

} // namespace

bool UiSemanticRangeValue::valid() const noexcept {
    return std::isfinite(minimum) && std::isfinite(maximum) && std::isfinite(value) && minimum <= maximum &&
           value >= minimum && value <= maximum;
}

bool UiSemanticCollectionValue::valid() const noexcept {
    return visible.valid() && visible.total_items == item_count &&
           (selected_index == kNoUiListSelection || selected_index < item_count);
}

bool UiSemanticTextValue::valid() const noexcept { return valid_semantic_text(text); }

bool UiSemanticTree::valid() const {
    if (nodes.size() > kMaxUiTreeNodes) return false;
    std::unordered_map<WidgetId, std::size_t> depths;
    depths.reserve(nodes.size());
    std::size_t text_bytes = 0U;
    std::size_t roots = 0U;
    for (const UiSemanticNode& node : nodes) {
        if (node.widget == kInvalidWidgetId || !node.bounds.valid() ||
            static_cast<std::uint8_t>(node.role) > static_cast<std::uint8_t>(UiSemanticRole::image) ||
            node.name.size() > 4096U || node.description.size() > 16384U ||
            !semantic_value_matches_role(node.role, node.value) || node.parent == node.widget ||
            depths.contains(node.widget)) {
            return false;
        }
        if (!add_text_budget(node.name.size(), text_bytes) ||
            !add_text_budget(node.description.size(), text_bytes) ||
            !add_text_budget(semantic_value_bytes(node.value), text_bytes)) {
            return false;
        }
        std::size_t depth = 0U;
        if (node.parent == kInvalidWidgetId) {
            ++roots;
        } else {
            const auto parent = depths.find(node.parent);
            if (parent == depths.end() || parent->second >= kMaxUiTreeDepth) return false;
            depth = parent->second + 1U;
        }
        depths.emplace(node.widget, depth);
        if (node.focused && (!node.focusable || node.disabled)) return false;
    }
    return nodes.empty() || roots == 1U;
}

const UiSemanticNode* UiSemanticTree::find(WidgetId widget) const noexcept {
    if (widget == kInvalidWidgetId) return nullptr;
    const auto found = std::find_if(nodes.begin(), nodes.end(), [widget](const UiSemanticNode& node) {
        return node.widget == widget;
    });
    return found == nodes.end() ? nullptr : &*found;
}

bool UiAccessibilityActionRequest::valid() const noexcept {
    if (generation == 0U || widget == kInvalidWidgetId ||
        static_cast<std::uint8_t>(action) > static_cast<std::uint8_t>(UiAccessibilityAction::dismiss)) {
        return false;
    }
    return action == UiAccessibilityAction::select_item ? item_index != kNoUiListSelection
                                                        : item_index == kNoUiListSelection;
}

bool build_ui_semantic_tree(const UiTree& source, const FocusModel* focus, const UiWidgetStateStore* state,
                            UiSemanticTree& output, std::string* error) {
    if (!source.valid()) {
        if (error != nullptr) *error = "semantic tree requires a valid UI tree";
        return false;
    }
    UiSemanticTree next{};
    struct PendingNode {
        const UiNode* node{nullptr};
        WidgetId parent{kInvalidWidgetId};
    };
    std::vector<PendingNode> pending{{&source.root, kInvalidWidgetId}};
    while (!pending.empty()) {
        const PendingNode current = pending.back();
        pending.pop_back();
        UiSemanticNode semantic{};
        semantic.widget = current.node->id;
        semantic.parent = current.parent;
        if (!map_role(current.node->role, semantic.role)) {
            if (error != nullptr) *error = "UI tree contains an unsupported semantic role";
            return false;
        }
        semantic.name = current.node->accessibility.name;
        semantic.description = current.node->accessibility.description;
        semantic.disabled = current.node->accessibility.disabled;
        semantic.focusable = !semantic.disabled && has_flag(current.node->interaction, InteractionFlags::focusable);
        semantic.editable = !semantic.disabled && has_flag(current.node->interaction, InteractionFlags::editable);
        semantic.focused = focus != nullptr && focus->focused() == current.node->id;
        semantic.visible = !current.node->bounds.empty();
        semantic.bounds = current.node->bounds;
        if (current.node->has_clip_bounds) {
            semantic.bounds = semantic.bounds.intersect(current.node->clip_bounds);
            semantic.visible = !semantic.bounds.empty();
        }
        if (!make_control_value(*current.node, state, semantic.value, error)) return false;
        next.nodes.push_back(std::move(semantic));
        for (auto child = current.node->children.rbegin(); child != current.node->children.rend(); ++child) {
            pending.push_back({&*child, current.node->id});
        }
    }
    const WidgetId focused = focus == nullptr ? kInvalidWidgetId : focus->focused();
    if (focused != kInvalidWidgetId) {
        const UiSemanticNode* focused_node = next.find(focused);
        if (focused_node == nullptr || !focused_node->focusable || focused_node->disabled) {
            if (error != nullptr) *error = "focus model references a widget that is absent or not focusable";
            return false;
        }
    }
    if (!next.valid()) {
        if (error != nullptr) *error = "semantic tree exceeds a bound or contains inconsistent values";
        return false;
    }
    if (error != nullptr) error->clear();
    output = std::move(next);
    return true;
}

bool UiAccessibilityBridge::synchronize(const UiTree& source, const FocusModel* focus,
                                        const UiWidgetStateStore* state,
                                        UiAccessibilityPlatformAdapter& platform, std::string* error) {
    UiSemanticTree next{};
    if (!build_ui_semantic_tree(source, focus, state, next, error)) return false;
    if (!reserve_semantic_generation(next.generation)) {
        if (error != nullptr) *error = "accessibility snapshot generation is exhausted";
        return false;
    }
    if (!platform.publish(next)) {
        if (error != nullptr) *error = "platform accessibility adapter rejected the semantic snapshot";
        return false;
    }
    tree_ = std::move(next);
    if (error != nullptr) error->clear();
    return true;
}

bool UiAccessibilityBridge::clear(UiAccessibilityPlatformAdapter& platform, std::string* error) {
    UiSemanticTree next{};
    if (!reserve_semantic_generation(next.generation)) {
        if (error != nullptr) *error = "accessibility snapshot generation is exhausted";
        return false;
    }
    if (!platform.publish(next)) {
        if (error != nullptr) *error = "platform accessibility adapter rejected the empty snapshot";
        return false;
    }
    tree_ = std::move(next);
    if (error != nullptr) error->clear();
    return true;
}

bool UiAccessibilityBridge::accept_action(const UiAccessibilityActionRequest& request,
                                          UiAccessibilityActionRequest& accepted) const noexcept {
    if (!request.valid() || request.generation != tree_.generation) return false;
    const UiSemanticNode* node = tree_.find(request.widget);
    if (node == nullptr || !node->visible || node->disabled) return false;
    switch (request.action) {
    case UiAccessibilityAction::focus:
        if (!node->focusable) return false;
        break;
    case UiAccessibilityAction::activate:
        if (node->role == UiSemanticRole::text_field) {
            if (!node->editable) return false;
            break;
        }
        if (!supports_activation(node->role)) return false;
        break;
    case UiAccessibilityAction::increment:
    case UiAccessibilityAction::decrement:
        if (node->role != UiSemanticRole::slider ||
            !std::holds_alternative<UiSemanticRangeValue>(node->value)) {
            return false;
        }
        break;
    case UiAccessibilityAction::select_item:
        if (!std::holds_alternative<UiSemanticCollectionValue>(node->value) ||
            request.item_index >= std::get<UiSemanticCollectionValue>(node->value).item_count) {
            return false;
        }
        break;
    case UiAccessibilityAction::dismiss:
        if ((node->role != UiSemanticRole::menu && node->role != UiSemanticRole::popup) ||
            !std::holds_alternative<UiSemanticMenuValue>(node->value) ||
            !std::get<UiSemanticMenuValue>(node->value).expanded) {
            return false;
        }
        break;
    }
    accepted = request;
    return true;
}

bool UiActionId::valid() const noexcept {
    return !value.empty() && value.size() <= kMaxUiActionIdBytes &&
           std::all_of(value.begin(), value.end(), [](const unsigned char character) {
               return character >= 0x21U && character <= 0x7EU;
           });
}

bool UiActionBinding::valid() const noexcept {
    return widget != kInvalidWidgetId && supports_activation(role) && action.valid();
}

bool UiActivation::valid() const noexcept {
    return action.valid() && source_widget != kInvalidWidgetId && semantic_generation != 0U &&
           input_sequence != 0U;
}

bool UiActionBindings::upsert(UiActionBinding binding) {
    if (!binding.valid()) return false;
    const auto found = std::lower_bound(bindings_.begin(), bindings_.end(), binding.widget,
                                        [](const UiActionBinding& entry, WidgetId widget) {
                                            return entry.widget < widget;
                                        });
    if (found != bindings_.end() && found->widget == binding.widget) {
        *found = std::move(binding);
        return true;
    }
    if (bindings_.size() >= kMaxUiActionBindings) return false;
    bindings_.insert(found, std::move(binding));
    return true;
}

bool UiActionBindings::erase(WidgetId widget) noexcept {
    if (widget == kInvalidWidgetId) return false;
    const auto found = std::lower_bound(bindings_.begin(), bindings_.end(), widget,
                                        [](const UiActionBinding& entry, WidgetId value) {
                                            return entry.widget < value;
                                        });
    if (found == bindings_.end() || found->widget != widget) return false;
    bindings_.erase(found);
    return true;
}

const UiActionBinding* UiActionBindings::find(WidgetId widget) const noexcept {
    if (widget == kInvalidWidgetId) return nullptr;
    const auto found = std::lower_bound(bindings_.begin(), bindings_.end(), widget,
                                        [](const UiActionBinding& entry, WidgetId value) {
                                            return entry.widget < value;
                                        });
    return found == bindings_.end() || found->widget != widget ? nullptr : &*found;
}

bool UiActionBindings::dispatch_activation(const UiAccessibilityBridge& bridge,
                                                   const UiAccessibilityActionRequest& request,
                                                   const std::uint64_t input_sequence,
                                                   UiActionSink& sink, std::string* error) const {
    if (request.action != UiAccessibilityAction::activate || input_sequence == 0U) {
        if (error != nullptr) *error = "UI activation requires an activate request and nonzero input sequence";
        return false;
    }
    UiAccessibilityActionRequest accepted{};
    if (!bridge.accept_action(request, accepted)) {
        if (error != nullptr) *error = "accessibility action is stale or unavailable for UI activation";
        return false;
    }
    const UiSemanticNode* node = bridge.tree().find(accepted.widget);
    const UiActionBinding* binding = find(accepted.widget);
    if (node == nullptr || binding == nullptr || !binding->valid() || binding->role != node->role) {
        if (error != nullptr) *error = "UI action binding is absent or no longer matches the widget role";
        return false;
    }
    const UiActivation activation{binding->action, accepted.widget, accepted.generation, input_sequence};
    if (!activation.valid()) {
        if (error != nullptr) *error = "UI activation event is invalid";
        return false;
    }
    try {
        if (!sink.submit_activation(activation)) {
            if (error != nullptr) *error = "UI action sink declined the typed activation";
            return false;
        }
    } catch (...) {
        if (error != nullptr) *error = "UI action sink raised an exception";
        return false;
    }
    if (error != nullptr) error->clear();
    return true;
}

} // namespace vanta::ui
