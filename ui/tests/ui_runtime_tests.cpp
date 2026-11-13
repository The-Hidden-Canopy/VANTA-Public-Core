#include "vanta/ui/runtime.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_string_table_requires_explicit_locale_and_fallback() {
    vanta::ui::StringTable strings;
    const vanta::ui::LocalizedString title{17};
    require(strings.upsert(title, {"en-US"}, U"Start"), "English string must be accepted");
    require(strings.upsert(title, {"fr-FR"}, U"Démarrer"), "French string must be accepted");

    std::u32string value;
    require(strings.resolve(title, {"fr-FR"}, value) && value == U"Démarrer",
            "exact locale lookup must return the requested translation");
    require(!strings.resolve(title, {"de-DE"}, value),
            "missing locale must fail closed instead of fabricating or silently selecting a translation");
    require(strings.resolve_with_fallback(title, {"de-DE"}, {"en-US"}, value) && value == U"Start",
            "fallback must occur only when the caller explicitly requests it");
    require(!strings.upsert({0}, {"en-US"}, U"invalid"), "zero string IDs must be rejected");
    require(!strings.upsert({18}, {"en--US"}, U"invalid"), "malformed locale tags must be rejected");
    require(strings.erase(title, {"fr-FR"}) && !strings.contains(title, {"fr-FR"}),
            "locale entries must be removable without affecting other locales");
    require(!strings.upsert({19}, {"en-US"}, std::u32string{static_cast<char32_t>(0xD800U)}),
            "surrogate code points must not enter the string table");
}


void test_accessibility_settings_are_bounded() {
    vanta::ui::AccessibilitySettings settings{};
    require(settings.valid() && settings.effective_text_scale() == 1.0F,
            "default accessibility settings must be valid");
    settings.ui_scale = 1.5F;
    settings.text_scale = 1.25F;
    require(settings.valid() && settings.effective_text_scale() == 1.875F,
            "caller UI scaling must be preserved");
    settings.ui_scale = 0;
    require(!settings.valid(), "nonpositive UI scale refused");
    settings.ui_scale = 1;
    settings.color_filter = static_cast<vanta::ui::UiColorFilter>(255);
    require(!settings.valid(), "invalid color preference refused");
}

void test_focus_navigation_is_deterministic_and_hit_tested() {
    vanta::ui::UiTree tree{};
    tree.root.bounds = {0.0F, 0.0F, 320.0F, 180.0F};
    vanta::ui::UiNode first{2, vanta::ui::UiRole::button};
    first.interaction = vanta::ui::InteractionFlags::focusable;
    first.accessibility.name = "First";
    first.bounds = {0.0F, 0.0F, 100.0F, 40.0F};
    vanta::ui::UiNode disabled{3, vanta::ui::UiRole::button};
    disabled.interaction = vanta::ui::InteractionFlags::focusable;
    disabled.accessibility = {"Disabled", {}, true};
    disabled.bounds = {100.0F, 0.0F, 100.0F, 40.0F};
    vanta::ui::UiNode second{4, vanta::ui::UiRole::toggle};
    second.interaction = vanta::ui::InteractionFlags::focusable;
    second.accessibility.name = "Second";
    second.bounds = {100.0F, 0.0F, 100.0F, 40.0F};
    tree.root.children = {first, disabled, second};
    require(tree.valid(), "focus test tree must be valid");

    vanta::ui::FocusModel focus;
    require(focus.rebuild(tree), "focus model must rebuild from a valid runtime tree");
    require(focus.traversal_order() == std::vector<vanta::ui::WidgetId>{2, 4} && focus.focused() == 2,
            "focus traversal must be pre-order and exclude disabled widgets");
    require(focus.move(vanta::ui::FocusMove::next) && focus.focused() == 4,
            "next navigation must advance deterministically");
    require(focus.move(vanta::ui::FocusMove::next) && focus.focused() == 2,
            "next navigation must wrap at the end");
    require(focus.focus_at(tree, 120.0F, 10.0F) == 4, "pointer focus must select the topmost focusable widget");

    vanta::ui::RuntimeNavigation navigation;
    const auto activation = navigation.handle(focus, vanta::ui::NavigationCommand::activate);
    require(activation.handled && activation.activated == 4,
            "navigation must emit an activation target without invoking application callbacks");
    require(navigation.handle(focus, vanta::ui::NavigationCommand::cancel).handled,
            "cancel must be handled while focus exists");
}

void test_ui_tree_rejects_unbounded_structure_before_layout() {
    vanta::ui::UiTree tree{};
    tree.root.children.reserve(vanta::ui::kMaxUiTreeNodes);
    for (std::size_t index = 0; index < vanta::ui::kMaxUiTreeNodes; ++index) {
        tree.root.children.push_back({static_cast<vanta::ui::WidgetId>(index + 2U), vanta::ui::UiRole::panel});
    }
    require(!tree.valid(), "UI trees above the node budget must fail closed");
    require(!tree.layout({0.0F, 0.0F, 640.0F, 480.0F}).laid_out(),
            "layout must not recurse through an invalid oversized tree");
}

void test_pointer_capture_and_ime_routing_are_explicit_and_bounded() {
    vanta::ui::UiTree tree{};
    tree.root.bounds = {0.0F, 0.0F, 320.0F, 180.0F};
    vanta::ui::UiNode button{2, vanta::ui::UiRole::button};
    button.interaction = vanta::ui::InteractionFlags::focusable | vanta::ui::InteractionFlags::draggable;
    button.bounds = {0.0F, 0.0F, 100.0F, 40.0F};
    vanta::ui::UiNode input{3, vanta::ui::UiRole::text_input};
    input.interaction = vanta::ui::InteractionFlags::focusable | vanta::ui::InteractionFlags::editable;
    input.bounds = {0.0F, 50.0F, 240.0F, 40.0F};
    tree.root.children = {button, input};
    require(tree.valid(), "pointer and IME fixture tree must be valid");

    vanta::ui::PointerCaptureModel capture;
    require(capture.begin(1U, 2U, tree) && capture.target(1U) == 2U,
            "an interactive widget must capture its pointer explicitly");
    require(capture.begin(1U, 2U, tree) && !capture.begin(1U, 3U, tree),
            "a pointer cannot silently retarget while captured");
    require(!capture.begin(2U, 99U, tree), "unknown widgets must not acquire pointer capture");
    require(capture.release(1U) && capture.target(1U) == vanta::ui::kInvalidWidgetId,
            "pointer release must remove the route deterministically");
    require(capture.begin(1U, 2U, tree), "a released pointer may be captured again");
    tree.root.children.front().accessibility.disabled = true;
    require(capture.reconcile(tree) && capture.size() == 0U,
            "tree reconciliation must revoke capture for disabled widgets");

    vanta::ui::TextInputRouter input_router;
    vanta::ui::TextBuffer buffer(U"base");
    tree.root.children.back().accessibility.disabled = true;
    require(input_router.begin(3U, tree) == false,
            "a disabled text input must not receive a new IME session");
    tree.root.children.back().accessibility.disabled = false;
    require(input_router.begin(3U, tree), "an editable text input must acquire an explicit IME session");
    require(!input_router.begin(2U, tree), "an active IME session must not retarget to another widget");
    require(buffer.set_selection({4U, 4U}), "the IME fixture must place the caret at the end of the buffer");
    require(input_router.set_composition(3U, buffer, {.active = true, .text = U" edit", .caret = 5U}) &&
                buffer.text() == U"base" && buffer.composition().active,
            "IME composition must remain uncommitted in the text buffer");
    require(input_router.commit(3U, buffer) && buffer.text() == U"base edit",
            "IME commit must route only through the focused text buffer");
    require(input_router.end(3U, buffer) && !input_router.active() && !buffer.composition().active,
            "ending an IME session must clear composition state and focus");
    require(input_router.begin(3U, tree), "the text input must be reopenable after a clean IME end");
    require(input_router.set_composition(3U, buffer, {.active = true, .text = U" stale", .caret = 6U}),
            "the IME fixture must admit a second composition");
    tree.root.children.back().accessibility.disabled = true;
    require(!input_router.reconcile(tree, buffer) && !input_router.active() && !buffer.composition().active,
            "tree reconciliation must revoke stale IME focus and clear composition");
}

} // namespace

int main() {
    try {
        test_string_table_requires_explicit_locale_and_fallback();
        test_accessibility_settings_are_bounded();
        test_focus_navigation_is_deterministic_and_hit_tested();
        test_ui_tree_rejects_unbounded_structure_before_layout();
        test_pointer_capture_and_ime_routing_are_explicit_and_bounded();
        std::cout << "ui runtime tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "ui runtime tests failed: " << error.what() << '\n';
        return 1;
    }
}
