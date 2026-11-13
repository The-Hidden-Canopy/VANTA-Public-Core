#pragma once

// Standard sfnt/TTC font metadata, character maps and horizontal metrics only.
// No outline extraction, shaping, rasterization, font discovery or host integration.
// Caller supplies bytes; unsupported tables do not silently select another font.

#include "vanta/image/diagnostic.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace vanta::image {

inline constexpr std::size_t kMaxFontBytes = 64u * 1024 * 1024;

struct FontInfo {
    std::string family{};
    std::string style{};
    std::string full_name{};
    std::uint16_t units_per_em{0};
    std::int16_t ascent{0}, descent{0}, line_gap{0}; // font units (descent is negative)
    std::uint32_t glyph_count{0};
    bool has_kern_table{false};
    bool is_cff{false};
    bool kern_length_inconsistent{false}; // the kern subtable's 16-bit length does not match its pair count (common in large fonts); all pairs that fit in the table are used
    bool symbol_charmap{false};  // the character map is a Windows symbol map (codes live at F000..F0FF)
};

class FontMetadata {
public:
    struct OpenResult {
        ImageStatusV1 status{ImageStatusV1::rejected};
        std::shared_ptr<const FontMetadata> font{};
        std::vector<ImageDiagnosticV1> diagnostics{};
    };
    // `face_index` selects a font inside a .ttc collection (0 for single fonts). With `glyph_ids_only` a font without a usable
    // character map is accepted (fonts embedded in PDF files are often subsets addressed by glyph index); glyph_for then finds nothing.
    [[nodiscard]] static OpenResult open(std::vector<std::uint8_t> bytes, std::uint32_t face_index = 0, bool glyph_ids_only = false);

    [[nodiscard]] const FontInfo& info() const noexcept { return info_; }
    [[nodiscard]] std::uint32_t face_count() const noexcept { return faces_; }
    // Glyph index for a code point; nullopt when the font has no glyph for it (glyph 0, .notdef, is never returned).
    [[nodiscard]] std::optional<std::uint16_t> glyph_for(char32_t cp) const;
    // Advance width in font units; for glyphs past the long metrics table the last advance applies, as the format defines.
    [[nodiscard]] std::uint16_t advance_units(std::uint16_t glyph) const;
    // Kerning adjustment in font units from the `kern` table (0 when none).
    [[nodiscard]] std::int16_t kerning_units(std::uint16_t left, std::uint16_t right) const;

private:
    struct Table { std::uint64_t offset{0}, length{0}; };
    std::vector<std::uint8_t> data_{};
    FontInfo info_{};
    std::uint32_t faces_{1};
    Table cmap_{}, hmtx_{}, kern_{};
    std::uint16_t long_metrics_{0};
    // Chosen cmap subtable (offset within the file) and its format.
    std::uint64_t cmap_sub_{0};
    std::uint64_t cmap_sub_length_{0};
    std::uint16_t cmap_format_{0};
    bool cmap_symbol_{false}; // platform 3 encoding 0: characters 0x20..0xFF live at 0xF020..0xF0FF
    std::uint64_t kern_pairs_{0};
    std::uint32_t kern_count_{0};
    [[nodiscard]] std::optional<std::uint16_t> glyph_in_map(char32_t cp) const;
    friend struct FontMetadataParser;
};

} // namespace vanta::image
