#include "vanta/ui/docking.hpp"
#include "vanta/ui/text.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

class MemoryClipboard final : public vanta::ui::Clipboard {
public:
    [[nodiscard]] bool write(std::u32string_view value) override {
        value_ = std::u32string(value);
        return true;
    }
    [[nodiscard]] bool read(std::u32string& value) override {
        value = value_;
        return true;
    }
    [[nodiscard]] const std::u32string& value() const noexcept { return value_; }

private:
    std::u32string value_{};
};

void test_docking_tree_is_valid_and_layout_is_serializable() {
    vanta::ui::DockTree tree;
    const auto root = tree.root();
    require(tree.add_tab(root, {11, "First"}) && tree.add_tab(root, {12, "Second"}),
            "root tabs must be addable");
    require(!tree.add_tab(root, {11, "duplicate"}), "duplicate widget tabs must be rejected");
    require(tree.set_active_tab(root, 1), "active tab must be selectable");
    const auto second = tree.split(root, vanta::ui::DockSplitAxis::horizontal, 0.6F);
    require(second != vanta::ui::kInvalidDockNodeId && tree.add_tab(second, {13, "Third"}),
            "a tabs node must split into a second tabs leaf");
    require(tree.valid(), "docking tree must validate after split and tab insertion");

    const auto layout = tree.layout({0.0F, 0.0F, 1000.0F, 600.0F});
    require(layout.laid_out() && layout.panels.size() == 3U, "layout must expose every tab with a panel rectangle");
    require(layout.panels[0].bounds.width == 600.0F && layout.panels[2].bounds.x == 600.0F,
            "horizontal split ratio must be preserved exactly");
    require(!layout.panels[0].active && layout.panels[1].active,
            "active tab state must survive docking layout");
    require(!tree.split(root, vanta::ui::DockSplitAxis::vertical, 0.0F),
            "invalid split ratios must fail closed");
    vanta::ui::DockTree narrow;
    require(narrow.add_tab(narrow.root(), {21, "Narrow"}), "add narrow tab");
    const auto remaining = narrow.split(narrow.root(), vanta::ui::DockSplitAxis::horizontal, 0.01F);
    require(remaining && narrow.add_tab(remaining, {22, "Wide"}), "caller may select a one-percent split");
    const auto exact = narrow.layout({0, 0, 1000, 100});
    require(exact.laid_out() && exact.panels[0].bounds.width == 10, "no hidden application minimum split");
}

void test_text_buffer_preserves_selection_clipboard_ime_and_history() {
    vanta::ui::TextBuffer buffer(U"alpha\nbeta", 8, 32);
    require(buffer.set_selection({0, 5}), "selection must stay within the UTF-32 buffer");
    MemoryClipboard clipboard;
    require(buffer.copy(clipboard) && clipboard.value() == U"alpha", "copy must use the platform-neutral clipboard seam");
    require(buffer.cut(clipboard) && buffer.text() == U"\nbeta", "cut must remove exactly the selected range");
    require(buffer.undo() && buffer.text() == U"alpha\nbeta", "undo must restore the exact previous text");
    require(buffer.redo() && buffer.text() == U"\nbeta", "redo must reapply the exact edit");
    require(buffer.set_selection({0, 0}) && buffer.paste(clipboard) && buffer.text() == U"alpha\nbeta",
            "paste must route through the same bounded insertion path");
    require(buffer.set_selection({buffer.text().size(), buffer.text().size()}) &&
                buffer.set_composition({true, U"世界", 2}) && buffer.commit_composition(),
            "IME composition must commit only through the text buffer");
    require(buffer.text() == U"alpha\nbeta世界", "committed composition must append at the caret");
    require(buffer.set_selection({buffer.text().size(), buffer.text().size()}) &&
                buffer.move(vanta::ui::TextMove::line_start, false) && buffer.selection().cursor == 6U,
            "line navigation must remain codepoint-indexed and deterministic");
    require(!buffer.set_selection({999, 999}), "out-of-range selections must be rejected");

    vanta::ui::TextBuffer bounded({}, 4, 3);
    require(bounded.insert(U"abc") && !bounded.insert(U"d") && bounded.text() == U"abc",
            "maximum codepoint bounds must fail closed");

    vanta::ui::TextBuffer history(U"abcd");
    require(history.set_selection({4, 4}) && history.backspace() && history.text() == U"abc" &&
                history.selection().cursor == 3U,
            "backspace must update the caret exactly once");
    require(history.undo() && history.text() == U"abcd" && history.selection().cursor == 4U,
            "backspace undo must restore both text and the prior caret");
    require(history.set_selection({1, 1}) && history.delete_forward() && history.undo() &&
                history.text() == U"abcd" && history.selection().cursor == 1U,
            "forward-delete undo must preserve the original caret boundary");
}

} // namespace

int main() {
    try {
        test_docking_tree_is_valid_and_layout_is_serializable();
        test_text_buffer_preserves_selection_clipboard_ime_and_history();
        std::cout << "ui docking/text tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "ui docking/text tests failed: " << error.what() << '\n';
        return 1;
    }
}
