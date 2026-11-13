#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "vanta/ui/runtime.hpp"

namespace vanta::ui {

inline constexpr std::size_t kMaxUiSemanticTextBytes = 1U << 20U;
inline constexpr std::size_t kMaxUiSemanticTextCodepoints = 1U << 20U;
inline constexpr std::size_t kMaxUiActionBindings = 4096U;
inline constexpr std::size_t kMaxUiActionIdBytes = 128U;

enum class UiSemanticRole : std::uint8_t {
    group,
    button,
    checkbox,
    radio_button,
    slider,
    progress_indicator,
    text,
    text_field,
    scroll_area,
    tree,
    list,
    table,
    tab_list,
    menu,
    popup,
    tooltip,
    separator,
    image,
};

struct UiSemanticButtonValue {
    bool pressed{false};
    friend constexpr bool operator==(const UiSemanticButtonValue&, const UiSemanticButtonValue&) noexcept = default;
};

struct UiSemanticToggleValue {
    bool checked{false};
    friend constexpr bool operator==(const UiSemanticToggleValue&, const UiSemanticToggleValue&) noexcept = default;
};

struct UiSemanticRangeValue {
    float minimum{0.0F};
    float maximum{1.0F};
    float value{0.0F};

    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const UiSemanticRangeValue&, const UiSemanticRangeValue&) noexcept = default;
};

struct UiSemanticCollectionValue {
    std::uint64_t item_count{0U};
    std::uint64_t selected_index{kNoUiListSelection};
    UiVirtualizedRange visible{};

    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const UiSemanticCollectionValue&, const UiSemanticCollectionValue&) noexcept = default;
};

struct UiSemanticTextValue {
    std::u32string text{};
    bool dirty{false};

    [[nodiscard]] bool valid() const noexcept;
};

struct UiSemanticMenuValue {
    bool expanded{false};
    WidgetId active_item{kInvalidWidgetId};
    friend constexpr bool operator==(const UiSemanticMenuValue&, const UiSemanticMenuValue&) noexcept = default;
};

using UiSemanticControlValue = std::variant<std::monostate, UiSemanticButtonValue, UiSemanticToggleValue,
                                            UiSemanticRangeValue, UiSemanticCollectionValue,
                                            UiSemanticTextValue, UiSemanticMenuValue>;

struct UiSemanticNode {
    WidgetId widget{kInvalidWidgetId};
    WidgetId parent{kInvalidWidgetId};
    UiSemanticRole role{UiSemanticRole::group};
    std::string name{};
    std::string description{};
    UiRect bounds{};
    UiSemanticControlValue value{};
    bool disabled{false};
    bool focusable{false};
    bool editable{false};
    bool focused{false};
    bool visible{false};
};

struct UiSemanticTree {
    std::uint64_t generation{0U};
    std::vector<UiSemanticNode> nodes{};

    [[nodiscard]] bool valid() const;
    [[nodiscard]] const UiSemanticNode* find(WidgetId widget) const noexcept;
};

enum class UiAccessibilityAction : std::uint8_t {
    focus,
    activate,
    increment,
    decrement,
    select_item,
    dismiss,
};

struct UiAccessibilityActionRequest {
    std::uint64_t generation{0U};
    WidgetId widget{kInvalidWidgetId};
    UiAccessibilityAction action{UiAccessibilityAction::activate};
    std::uint64_t item_index{kNoUiListSelection};

    [[nodiscard]] bool valid() const noexcept;
};

// Builds a stable pre-order semantic snapshot. Missing retained values remain
// absent; no text or control value is inferred from draw data.
[[nodiscard]] bool build_ui_semantic_tree(const UiTree& source, const FocusModel* focus,
                                          const UiWidgetStateStore* state, UiSemanticTree& output,
                                          std::string* error = nullptr);

// A platform implementation publishes native accessibility data from this
// semantic contract. It must reject older generations, preserve its last
// accepted snapshot when publish returns false, and must not replace the
// caller-owned UI with native widgets.
class UiAccessibilityPlatformAdapter {
public:
    virtual ~UiAccessibilityPlatformAdapter() = default;
    [[nodiscard]] virtual bool publish(const UiSemanticTree& tree) = 0;
};

class UiAccessibilityBridge {
public:
    [[nodiscard]] bool synchronize(const UiTree& source, const FocusModel* focus,
                                   const UiWidgetStateStore* state,
                                   UiAccessibilityPlatformAdapter& platform,
                                   std::string* error = nullptr);
    [[nodiscard]] bool clear(UiAccessibilityPlatformAdapter& platform, std::string* error = nullptr);
    // Converts platform initiated requests into validated, typed proposals.
    // The owner still decides whether and how each proposal is applied.
    [[nodiscard]] bool accept_action(const UiAccessibilityActionRequest& request,
                                     UiAccessibilityActionRequest& accepted) const noexcept;
    [[nodiscard]] const UiSemanticTree& tree() const noexcept { return tree_; }

private:
    UiSemanticTree tree_{};
};

struct UiActionId {
    std::string value{};

    [[nodiscard]] bool valid() const noexcept;
    friend bool operator==(const UiActionId&, const UiActionId&) noexcept = default;
};

struct UiActionBinding {
    WidgetId widget{kInvalidWidgetId};
    UiSemanticRole role{UiSemanticRole::group};
    UiActionId action{};

    [[nodiscard]] bool valid() const noexcept;
};

struct UiActivation {
    UiActionId action{};
    WidgetId source_widget{kInvalidWidgetId};
    std::uint64_t semantic_generation{0U};
    std::uint64_t input_sequence{0U};

    [[nodiscard]] bool valid() const noexcept;
};

// A caller receives an immutable, typed activation. The caller decides what
// application action, if any, to perform. This is not an IPC or wire protocol.
class UiActionSink {
public:
    virtual ~UiActionSink() = default;
    [[nodiscard]] virtual bool submit_activation(const UiActivation& activation) = 0;
};

class UiActionBindings {
public:
    [[nodiscard]] bool upsert(UiActionBinding binding);
    [[nodiscard]] bool erase(WidgetId widget) noexcept;
    [[nodiscard]] const UiActionBinding* find(WidgetId widget) const noexcept;
    [[nodiscard]] bool dispatch_activation(const UiAccessibilityBridge& bridge,
                                           const UiAccessibilityActionRequest& request,
                                           std::uint64_t input_sequence, UiActionSink& sink,
                                           std::string* error = nullptr) const;
    [[nodiscard]] std::size_t size() const noexcept { return bindings_.size(); }

private:
    std::vector<UiActionBinding> bindings_{};
};

} // namespace vanta::ui
