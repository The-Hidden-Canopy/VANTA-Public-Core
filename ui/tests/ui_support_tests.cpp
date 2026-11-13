#include "vanta/ui/accessibility.hpp"
#include "vanta/ui/text_shaping.hpp"
#include "vanta/ui/theme.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

class SemanticAdapter final : public vanta::ui::UiAccessibilityPlatformAdapter {
public:
    bool publish(const vanta::ui::UiSemanticTree& value) override {
        if (!accept) return false;
        received = value;
        return true;
    }
    bool accept{true};
    vanta::ui::UiSemanticTree received{};
};

class ActionSink final : public vanta::ui::UiActionSink {
public:
    bool submit_activation(const vanta::ui::UiActivation& activation) override {
        received = activation;
        ++calls;
        if (throws) throw std::runtime_error("caller error");
        return accepts;
    }
    vanta::ui::UiActivation received{};
    int calls{};
    bool accepts{true}, throws{false};
};

class ShapingService final : public vanta::ui::UiTextShapingService {
public:
    bool shape(std::span<const vanta::ui::TextRun>, const vanta::ui::UiFontFallbackList&,
               const vanta::ui::TextLayoutConstraints&, vanta::ui::TextLayoutResult& result,
               std::string*) override {
        result.measured_size = {20, 10};
        return true;
    }
};

vanta::ui::UiTree tree_fixture() {
    vanta::ui::UiTree tree;
    vanta::ui::UiNode button{2, vanta::ui::UiRole::button};
    button.bounds = {0, 0, 100, 30};
    button.accessibility.name = "Start";
    button.interaction = vanta::ui::InteractionFlags::focusable;
    tree.root.bounds = {0, 0, 200, 100};
    tree.root.children.push_back(button);
    return tree;
}

void test_semantics_and_stale_actions() {
    using namespace vanta::ui;
    auto tree = tree_fixture();
    FocusModel focus;
    require(focus.rebuild(tree), "focus rebuild");
    UiWidgetStateStore state;
    require(state.upsert({2, UiRole::button, UiButtonState{true, 1}}), "retained button state");
    SemanticAdapter platform;
    UiAccessibilityBridge bridge;
    require(bridge.synchronize(tree, &focus, &state, platform), "semantic synchronization");
    require(platform.received.valid() && platform.received.nodes.size() == 2, "semantic tree valid");
    require(platform.received.nodes[1].focused &&
            std::get<UiSemanticButtonValue>(platform.received.nodes[1].value).pressed,
            "focus and retained state preserved");
    UiAccessibilityActionRequest request{bridge.tree().generation, 2, UiAccessibilityAction::activate};
    UiAccessibilityActionRequest accepted;
    require(bridge.accept_action(request, accepted), "current action accepted");
    UiActionBindings bindings;
    ActionSink sink;
    require(bindings.upsert({2, UiSemanticRole::button, {"open-document"}}), "caller action binding");
    require(bindings.dispatch_activation(bridge, request, 1, sink) && sink.calls == 1 &&
            sink.received.action.value == "open-document", "dispatch retains caller action identity");
    sink.accepts = false;
    require(!bindings.dispatch_activation(bridge, request, 2, sink), "caller may decline action");
    sink.throws = true;
    require(!bindings.dispatch_activation(bridge, request, 3, sink), "caller exception contained");
    platform.accept = false;
    require(!bridge.synchronize(tree, &focus, &state, platform) && bridge.accept_action(request, accepted),
            "failed platform publication preserves previous snapshot");
    platform.accept = true;
    require(bridge.synchronize(tree, &focus, &state, platform) && !bridge.accept_action(request, accepted),
            "old semantic generation rejected");
    const int calls = sink.calls;
    require(!bindings.dispatch_activation(bridge, request, 4, sink) && sink.calls == calls,
            "stale requests never reach caller");
    tree.root.children.clear();
    require(state.reconcile(tree) && state.size() == 0, "removed widget state pruned");
    require(bridge.clear(platform) && bridge.tree().nodes.empty(), "semantic clear");
}

void test_theme_cascade_and_transition() {
    using namespace vanta::ui;
    auto tree = tree_fixture();
    UiTheme theme;
    require(theme.set_transition_seconds(0.12F), "caller opts into animation");
    UiStylePatch patch;
    patch.background = UiColor{1, 0, 0, 1};
    require(theme.set_rule({UiRole::button, UiVisualState::hovered, std::nullopt, patch}), "theme rule");
    require(theme.resolve(2, UiRole::button, UiVisualState::hovered).background.r == 1, "cascade");
    UiThemeAnimator animator;
    std::vector<UiResolvedStyle> result;
    require(animator.resolve(tree, theme, {}, 0, result), "initial theme snapshot");
    const UiInteractionState hover{2, true};
    require(animator.resolve(tree, theme, std::span(&hover, 1), 0.06F, result), "transition snapshot");
    require(result[1].style.background.r > 0 && result[1].style.background.r < 1, "linear transition");
    require(animator.resolve(tree, theme, std::span(&hover, 1), 0.1F, result) &&
            result[1].style.background.r == 1, "transition finishes");
    tree.root.children[0].accessibility.disabled = true;
    require(animator.resolve(tree, theme, std::span(&hover, 1), 0.2F, result) &&
            result[1].state == UiVisualState::disabled, "disabled state takes precedence");
    const UiInteractionState unknown{99, true};
    require(!animator.resolve(tree, theme, std::span(&unknown, 1), 0.1F, result), "unknown widget rejected");
}

void test_shaping_adapter_boundary() {
    using namespace vanta::ui;
    UiTextShapingOwner owner;
    UiFontFallbackList fonts;
    require(fonts.push_back({1, "Example"}) && !fonts.push_back({1, "Duplicate"}), "bounded fallback identity");
    const TextRun run{1, U"sample"};
    TextLayoutResult result;
    std::string error;
    require(!owner.shape(std::span(&run, 1), fonts, {}, result, &error), "unbound shaping fails");
    ShapingService service;
    owner.bind(&service);
    require(owner.shape(std::span(&run, 1), fonts, {}, result, &error) && result.measured_size.width == 20,
            "shaping delegates without implementing a font engine");
    owner.unbind();
    require(!owner.available(), "shaping unbind");
}
}

int main() {
    try {
        test_semantics_and_stale_actions();
        test_theme_cascade_and_transition();
        test_shaping_adapter_boundary();
        std::cout << "CPU UI support tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
