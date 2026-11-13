#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vanta::formats {

enum class CaptionTextFormat { subrip, webvtt };

// Milliseconds, independent of any frame rate or timeline runtime.
struct TextCaption {
    std::uint64_t start_ms{};
    std::uint64_t end_ms{};
    std::string text;
    friend bool operator==(const TextCaption&, const TextCaption&) = default;
};

struct CaptionTextLimits {
    std::size_t document_bytes{16 * 1024 * 1024};
    std::size_t cues{10000};
    std::size_t text_bytes{4096};
};

// Plain-text subset. SRT indices and VTT cue identifiers are discarded.
// VTT settings, STYLE/REGION blocks and markup are rejected, not silently lost.
// VTT NOTE blocks are ignored. UTF-8 bytes are preserved without transcoding.
// Text uses LF internally, contains no blank lines, and is nonempty.
[[nodiscard]] std::optional<std::vector<TextCaption>> parse_caption_text(
    std::string_view input, CaptionTextFormat format,
    std::string* error = nullptr, CaptionTextLimits limits = {});
[[nodiscard]] std::optional<std::string> serialize_caption_text(
    const std::vector<TextCaption>& cues, CaptionTextFormat format,
    std::string* error = nullptr, CaptionTextLimits limits = {});

} // namespace vanta::formats
