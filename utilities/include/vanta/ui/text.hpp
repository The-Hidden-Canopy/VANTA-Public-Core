#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::ui {

using TextIndex = std::size_t;

struct TextSelection {
    TextIndex anchor{0};
    TextIndex cursor{0};

    [[nodiscard]] TextIndex begin() const noexcept { return anchor < cursor ? anchor : cursor; }
    [[nodiscard]] TextIndex end() const noexcept { return anchor < cursor ? cursor : anchor; }
    [[nodiscard]] bool empty() const noexcept { return anchor == cursor; }
};

enum class TextMove : std::uint8_t {
    character_left,
    character_right,
    line_start,
    line_end,
    document_start,
    document_end,
};

class Clipboard {
public:
    virtual ~Clipboard() = default;
    [[nodiscard]] virtual bool write(std::u32string_view text) = 0;
    [[nodiscard]] virtual bool read(std::u32string& text) = 0;
};

struct ImeComposition {
    bool active{false};
    std::u32string text{};
    TextIndex caret{0};
};

// A bounded, platform-neutral UTF-32 edit buffer. UTF-16/IME/clipboard
// adapters translate at the platform edge; the text model never stores HWND or
// DirectWrite objects in this model.
class TextBuffer {
public:
    explicit TextBuffer(std::u32string text = {}, std::size_t history_limit = 128U,
                        std::size_t max_codepoints = 1U << 20U);

    [[nodiscard]] const std::u32string& text() const noexcept { return text_; }
    [[nodiscard]] TextSelection selection() const noexcept { return selection_; }
    [[nodiscard]] const ImeComposition& composition() const noexcept { return composition_; }
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }
    [[nodiscard]] std::size_t history_limit() const noexcept { return history_limit_; }
    [[nodiscard]] std::size_t max_codepoints() const noexcept { return max_codepoints_; }
    [[nodiscard]] std::size_t undo_depth() const noexcept { return undo_.size(); }
    [[nodiscard]] std::size_t redo_depth() const noexcept { return redo_.size(); }
    [[nodiscard]] std::size_t retained_codepoints() const noexcept;

    [[nodiscard]] bool set_selection(TextSelection selection) noexcept;
    [[nodiscard]] std::u32string selected_text() const;
    [[nodiscard]] bool insert(std::u32string_view text);
    [[nodiscard]] bool backspace();
    [[nodiscard]] bool delete_forward();
    [[nodiscard]] bool move(TextMove move, bool extend_selection) noexcept;
    // Allocation failure leaves state/history unchanged and returns false.
    [[nodiscard]] bool undo() noexcept;
    [[nodiscard]] bool redo() noexcept;

    // Active preedit must fit the current selection and max_codepoints budget.
    // Inactive composition cancels and discards all preedit data. Failed staging
    // or commit leaves prior state intact. Commit never edits text until success.
    [[nodiscard]] bool set_composition(ImeComposition composition) noexcept;
    [[nodiscard]] bool commit_composition();
    [[nodiscard]] bool copy(Clipboard& clipboard) const;
    [[nodiscard]] bool cut(Clipboard& clipboard);
    [[nodiscard]] bool paste(Clipboard& clipboard);

private:
    struct State {
        std::u32string text{};
        TextSelection selection{};
    };

    [[nodiscard]] bool replace_selection(std::u32string_view text);
    void record_state();
    [[nodiscard]] TextIndex line_start(TextIndex index) const noexcept;
    [[nodiscard]] TextIndex line_end(TextIndex index) const noexcept;

    std::u32string text_{};
    TextSelection selection_{};
    ImeComposition composition_{};
    std::size_t history_limit_{128U};
    std::size_t max_codepoints_{1U << 20U};
    std::vector<State> undo_{};
    std::vector<State> redo_{};
};

} // namespace vanta::ui
