#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vanta::formats {

static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
    std::numeric_limits<double>::radix == 2 && std::numeric_limits<double>::digits == 53 &&
    std::numeric_limits<double>::max_exponent == 1024, "PDF numeric values require IEEE binary64");

// Raw PDF lexical values only. String bytes have no assumed character encoding.
struct PdfObject {
    enum Kind : std::uint8_t { null, boolean, number, string, name, array, dict, ref, keyword } kind{null};
    bool b{false};
    double num{0};
    std::string str;
    std::vector<PdfObject> arr;
    std::vector<std::pair<std::string, PdfObject>> map;
    std::uint32_t ref_num{0}, ref_gen{0};
    [[nodiscard]] const PdfObject* get(std::string_view key) const {
        for (const auto& [k, v] : map) if (k == key) return &v;
        return nullptr;
    }
};

struct PdfSyntaxLimits {
    std::size_t max_input_bytes{16u << 20};
    std::size_t max_nodes{100000};
    std::size_t max_string_bytes{8u << 20};
    std::size_t max_depth{64}; // An absolute ceiling of 128 also applies.
};

struct PdfSyntaxResult {
    std::optional<PdfObject> object;
    std::size_t next_offset{0}; // First byte after the object; error position on failure.
    std::string error;
    explicit operator bool() const noexcept { return object.has_value(); }
};

// Parse one object at offset; comments and whitespace before it are skipped.
// Trailing data is not consumed. Bare tokens are returned as keywords, not executed.
// Rejects malformed input, duplicate dictionary keys and out-of-range references.
// No stream decoding, indirect-object resolution, xref handling or PDF rendering.
[[nodiscard]] PdfSyntaxResult parse_pdf_object(std::span<const std::uint8_t> bytes,
    std::size_t offset = 0, PdfSyntaxLimits limits = {});

} // namespace vanta::formats
