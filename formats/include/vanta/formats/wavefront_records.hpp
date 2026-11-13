#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace vanta::formats::wavefront {

enum class Format { obj, mtl };
struct Limits {
    std::size_t bytes = 16 * 1024 * 1024;
    std::size_t line_bytes = 64 * 1024;
    std::size_t records = 100000;
    std::size_t tokens_per_record = 4096;
    std::size_t token_bytes = 4096;
};
struct Diagnostic {
    std::size_t line = 0; // 1-based input line or output record; 0 for whole document
    std::string message;
};
struct Numeric {
    std::string tag;
    std::vector<double> values;
    bool operator==(const Numeric&) const = default;
};
struct Names {
    std::string tag;
    std::vector<std::string> values;
    bool operator==(const Names&) const = default;
};
struct Corner {
    std::int64_t position = 0; // Authored signed, nonzero, 1-based/relative index
    std::optional<std::int64_t> texcoord;
    std::optional<std::int64_t> normal;
    bool operator==(const Corner&) const = default;
};
struct Polygon {
    std::vector<Corner> corners;
    bool operator==(const Polygon&) const = default;
};
using Record = std::variant<Numeric, Names, Polygon>;
struct Document {
    Format format = Format::obj;
    std::vector<Record> records;
    bool operator==(const Document&) const = default;
};
struct ParseResult {
    std::optional<Document> document;
    Diagnostic error;
    explicit operator bool() const noexcept { return document.has_value(); }
};
struct WriteResult {
    std::optional<std::string> text;
    Diagnostic error;
    explicit operator bool() const noexcept { return text.has_value(); }
};

// Strict ASCII subset. Unknown statements are errors, never silently dropped.
// OBJ indexes must reference records already seen; no filesystem access occurs.
[[nodiscard]] ParseResult parse(std::string_view text, Format format, Limits limits = {});
// Canonical whitespace/numbers, authored record order and index signs retained.
// Invalid caller-created documents produce no partial output.
[[nodiscard]] WriteResult write(const Document& document, Limits limits = {});

} // namespace vanta::formats::wavefront
