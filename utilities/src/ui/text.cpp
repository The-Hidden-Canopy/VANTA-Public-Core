#include "vanta/ui/text.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace vanta::ui {

TextBuffer::TextBuffer(std::u32string text, std::size_t history_limit, std::size_t max_codepoints)
    : text_(std::move(text)), history_limit_(history_limit), max_codepoints_(max_codepoints) {
    if (text_.size() > max_codepoints_) text_.resize(max_codepoints_);
}

std::size_t TextBuffer::retained_codepoints() const noexcept {
    std::size_t total = text_.size();
    const auto add = [&total](std::size_t count) {
        if (count > std::numeric_limits<std::size_t>::max() - total) {
            total = std::numeric_limits<std::size_t>::max();
        } else {
            total += count;
        }
    };
    add(composition_.text.size());
    for (const State& state : undo_) add(state.text.size());
    for (const State& state : redo_) add(state.text.size());
    return total;
}

bool TextBuffer::set_selection(TextSelection selection) noexcept {
    if (selection.anchor > text_.size() || selection.cursor > text_.size()) return false;
    selection_ = selection;
    return true;
}

std::u32string TextBuffer::selected_text() const {
    return text_.substr(selection_.begin(), selection_.end() - selection_.begin());
}

void TextBuffer::record_state() {
    if (history_limit_ == 0U) return;
    undo_.push_back({text_, selection_});
    if (undo_.size() > history_limit_) undo_.erase(undo_.begin());
    redo_.clear();
}

bool TextBuffer::replace_selection(std::u32string_view value) {
    const TextIndex begin = selection_.begin();
    const TextIndex end = selection_.end();
    const std::size_t retained = text_.size() - (end - begin);
    if (value.size() > max_codepoints_ - std::min(retained, max_codepoints_)) return false;
    // Prepare both string storage and history before changing committed state.
    // This also makes insertion from a view of the current text alias-safe.
    std::u32string next = text_;
    next.replace(begin, end - begin, value);
    record_state();
    text_.swap(next);
    selection_ = {begin + value.size(), begin + value.size()};
    return true;
}

bool TextBuffer::insert(std::u32string_view value) {
    if (value.empty()) return false;
    return replace_selection(value);
}

bool TextBuffer::backspace() {
    if (!selection_.empty()) return replace_selection({});
    if (selection_.cursor == 0U) return false;
    record_state();
    text_.erase(selection_.cursor - 1U, 1U);
    selection_ = {selection_.cursor - 1U, selection_.cursor - 1U};
    redo_.clear();
    return true;
}

bool TextBuffer::delete_forward() {
    if (!selection_.empty()) return replace_selection({});
    if (selection_.cursor >= text_.size()) return false;
    record_state();
    text_.erase(selection_.cursor, 1U);
    redo_.clear();
    return true;
}

bool TextBuffer::move(TextMove direction, bool extend_selection) noexcept {
    TextIndex destination = selection_.cursor;
    switch (direction) {
    case TextMove::character_left:
        destination = destination == 0U ? 0U : destination - 1U;
        break;
    case TextMove::character_right:
        destination = std::min(text_.size(), destination + 1U);
        break;
    case TextMove::line_start:
        destination = line_start(destination);
        break;
    case TextMove::line_end:
        destination = line_end(destination);
        break;
    case TextMove::document_start:
        destination = 0U;
        break;
    case TextMove::document_end:
        destination = text_.size();
        break;
    }
    if (extend_selection) {
        selection_.cursor = destination;
    } else {
        selection_ = {destination, destination};
    }
    return true;
}

bool TextBuffer::undo() noexcept {
    if (undo_.empty()) return false;
    try {
        redo_.push_back({text_, selection_});
    } catch (...) {
        return false;
    }
    State state = std::move(undo_.back());
    undo_.pop_back();
    text_.swap(state.text);
    selection_ = state.selection;
    composition_ = {};
    return true;
}

bool TextBuffer::redo() noexcept {
    if (redo_.empty()) return false;
    try {
        undo_.push_back({text_, selection_});
    } catch (...) {
        return false;
    }
    State state = std::move(redo_.back());
    redo_.pop_back();
    text_.swap(state.text);
    selection_ = state.selection;
    composition_ = {};
    return true;
}

bool TextBuffer::set_composition(ImeComposition composition) noexcept {
    if (!composition.active) {
        composition_ = {};
        return true;
    }
    if (composition.caret > composition.text.size()) return false;
    const auto retained = text_.size() - (selection_.end() - selection_.begin());
    if (composition.text.size() > max_codepoints_ - std::min(retained, max_codepoints_)) return false;
    composition_ = std::move(composition);
    return true;
}

bool TextBuffer::commit_composition() {
    if (!composition_.active) return false;
    // Retain preedit data when selection changes make the commit too large,
    // or when preparing the edit throws. Callers may retry or explicitly cancel.
    if (!insert(composition_.text)) return false;
    composition_ = {};
    return true;
}

bool TextBuffer::copy(Clipboard& clipboard) const {
    if (selection_.empty()) return false;
    return clipboard.write(selected_text());
}

bool TextBuffer::cut(Clipboard& clipboard) {
    if (!copy(clipboard)) return false;
    return replace_selection({});
}

bool TextBuffer::paste(Clipboard& clipboard) {
    std::u32string value;
    if (!clipboard.read(value)) return false;
    return insert(value);
}

TextIndex TextBuffer::line_start(TextIndex index) const noexcept {
    index = std::min(index, text_.size());
    while (index > 0U && text_[index - 1U] != U'\n') --index;
    return index;
}

TextIndex TextBuffer::line_end(TextIndex index) const noexcept {
    index = std::min(index, text_.size());
    while (index < text_.size() && text_[index] != U'\n') ++index;
    return index;
}

} // namespace vanta::ui
