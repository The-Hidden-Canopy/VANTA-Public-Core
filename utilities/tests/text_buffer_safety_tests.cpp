#include "vanta/ui/text.hpp"
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>

namespace {
thread_local bool fail_allocations = false;
int failures = 0;
void check(bool value, const char* message) {
    if (!value) { ++failures; std::cerr << message << '\n'; }
}
}
void* operator new(std::size_t n) {
    if (fail_allocations) throw std::bad_alloc{};
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using vanta::ui::TextBuffer;
void composition_limits() {
    TextBuffer text(U"abcd", 3, 6);
    check(text.set_selection({4,4}), "move to end");
    check(text.set_composition({true,U"xy",2}), "preedit fits");
    const auto retained = text.retained_codepoints();
    check(!text.set_composition({true,U"xyz",3}), "oversized preedit rejected");
    check(text.composition().text == U"xy" && text.retained_codepoints() == retained,
          "failed staging preserves prior composition and retention");
    check(!text.set_composition({true,U"x",2}), "caret outside preedit rejected");
    check(text.commit_composition() && text.text() == U"abcdxy", "bounded commit succeeds");
    check(!text.composition().active && text.composition().text.empty(), "commit clears preedit");
    check(!text.commit_composition(), "repeated commit is a no-op");
    check(text.undo() && text.text() == U"abcd", "undo committed composition");
    check(text.redo() && text.text() == U"abcdxy", "redo committed composition");
    check(text.set_selection({0,6}), "select full buffer");
    check(text.set_composition({true,U"123456",6}), "selected text makes capacity available");
    check(text.set_selection({6,6}), "change selection after staging");
    check(!text.commit_composition(), "changed selection can reject commit");
    check(text.text() == U"abcdxy" && text.composition().active &&
          text.composition().text == U"123456", "rejected commit retains text and preedit");
    check(text.set_selection({0,6}) && text.commit_composition(), "retry commit after restoring selection");
    check(text.text() == U"123456", "replacement preserved");
    check(text.set_composition({false,std::u32string(100,U'x'),999}), "inactive composition cancels");
    check(!text.composition().active && text.composition().text.empty() &&
          text.composition().caret == 0, "cancel discards supplied inactive payload");
    TextBuffer zero({}, 0, 0);
    check(!zero.set_composition({true,U"x",0}), "zero budget rejects preedit");
    check(zero.set_composition({true,{},0}), "empty active preedit allowed");
    check(!zero.commit_composition() && zero.composition().active, "empty commit keeps preedit until cancel");
    check(zero.set_composition({}), "empty cancellation succeeds");
}

void edit_failure_is_atomic() {
    TextBuffer text(std::u32string(64,U'a'), 3, 512);
    check(text.set_selection({64,64}) && text.insert(U"b"), "prepare history");
    check(text.undo(), "prepare redo branch");
    check(text.set_selection({8,16}), "prepare selection");
    const auto original = text.text();
    const auto before = text.selection();
    const auto undo = text.undo_depth(), redo = text.redo_depth();
    bool threw = false;
    fail_allocations = true;
    try { (void)text.insert(U"replacement"); }
    catch (const std::bad_alloc&) { threw = true; }
    fail_allocations = false;
    check(threw, "edit allocation failure was injected");
    check(text.text() == original && text.selection().anchor == before.anchor &&
          text.selection().cursor == before.cursor, "failed edit preserves committed state");
    check(text.undo_depth() == undo && text.redo_depth() == redo, "failed edit preserves history");
    check(text.set_composition({true,U"composition",3}), "stage composition before allocation failure");
    threw = false;
    fail_allocations = true;
    try { (void)text.commit_composition(); }
    catch (const std::bad_alloc&) { threw = true; }
    fail_allocations = false;
    check(threw && text.composition().active && text.composition().text == U"composition",
          "failed commit retains preedit");
    check(text.text() == original && text.undo_depth() == undo && text.redo_depth() == redo,
          "failed commit preserves text and history");
    check(text.set_composition({}), "cancel before successful edit");
    check(text.insert(U"z") && !text.can_redo(), "successful edit clears stale redo");
}

void history_failure_is_atomic() {
    TextBuffer text(std::u32string(64,U'a'), 3, 512);
    check(text.set_selection({64,64}) && text.insert(U"b"), "prepare undo");
    check(text.set_composition({true,U"q",1}), "stage preedit");
    const auto original = text.text();
    const auto undo = text.undo_depth();
    fail_allocations = true;
    const bool undone = text.undo();
    fail_allocations = false;
    check(!undone && text.text() == original && text.undo_depth() == undo && text.redo_depth() == 0,
          "failed noexcept undo does not terminate or mutate");
    check(text.composition().active && text.composition().text == U"q", "failed undo preserves preedit");
    check(text.undo() && !text.composition().active, "successful undo clears preedit");
    const auto before_redo = text.text();
    const auto redo = text.redo_depth();
    fail_allocations = true;
    const bool redone = text.redo();
    fail_allocations = false;
    check(!redone && text.text() == before_redo && text.redo_depth() == redo && text.undo_depth() == 0,
          "failed noexcept redo does not terminate or mutate");
    check(text.redo() && text.text() == original, "successful redo after allocation recovery");
}

void self_alias_and_history_bound() {
    TextBuffer text(U"abcdef", 2, 64);
    check(text.set_selection({1,3}), "alias selection");
    const auto slice = std::u32string_view(text.text()).substr(2,3);
    check(text.insert(slice) && text.text() == U"acdedef", "self-aliasing replacement");
    check(text.undo() && text.text() == U"abcdef", "alias edit undo");
    check(text.redo() && text.text() == U"acdedef", "alias edit redo");
    for (int i = 0; i < 10; ++i) check(text.insert(U"x"), "bounded-history edit");
    check(text.undo_depth() == 2, "history retention remains bounded");
    check(text.undo() && text.undo() && !text.undo(), "only retained history is undoable");
}
int main() {
    composition_limits();
    edit_failure_is_atomic();
    history_failure_is_atomic();
    self_alias_and_history_bound();
    if (!failures) std::cout << "Text buffer safety checks passed\n";
    return failures ? 1 : 0;
}
