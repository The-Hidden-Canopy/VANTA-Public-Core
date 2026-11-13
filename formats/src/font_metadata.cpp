#include "vanta/image/font_metadata.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vanta::image {

namespace {

ImageDiagnosticV1 diag(FailureClass c, std::string m) { return {c, std::move(m), std::nullopt, std::nullopt, false}; }

struct Be {
    const std::vector<std::uint8_t>& d;
    [[nodiscard]] bool has(std::uint64_t off, std::uint64_t n) const { return off <= d.size() && n <= d.size() - off; }
    [[nodiscard]] std::optional<std::uint16_t> u16(std::uint64_t off) const {
        if (!has(off, 2)) return std::nullopt;
        return static_cast<std::uint16_t>(d[off] << 8 | d[off + 1]);
    }
    [[nodiscard]] std::optional<std::int16_t> i16(std::uint64_t off) const {
        const auto v = u16(off);
        return v ? std::optional<std::int16_t>(static_cast<std::int16_t>(*v)) : std::nullopt;
    }
    [[nodiscard]] std::optional<std::uint32_t> u32(std::uint64_t off) const {
        if (!has(off, 4)) return std::nullopt;
        return static_cast<std::uint32_t>(d[off]) << 24 | static_cast<std::uint32_t>(d[off + 1]) << 16 | static_cast<std::uint32_t>(d[off + 2]) << 8 | d[off + 3];
    }
};

void append_utf8(std::string& s, std::uint32_t cp) {
    if (cp < 0x80) s.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { s.push_back(static_cast<char>(0xC0 | cp >> 6)); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { s.push_back(static_cast<char>(0xE0 | cp >> 12)); s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else { s.push_back(static_cast<char>(0xF0 | cp >> 18)); s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); s.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
}

} // namespace

struct FontMetadataParser {
    static FontMetadata::OpenResult run(std::vector<std::uint8_t> bytes, std::uint32_t face_index, bool glyph_ids_only) {
        FontMetadata::OpenResult r;
        const auto refuse = [&](FailureClass c, std::string why) {
            r.status = ImageStatusV1::rejected;
            r.font.reset();
            r.diagnostics.push_back(diag(c, std::move(why)));
            return r;
        };
        if (bytes.size() > kMaxFontBytes) return refuse(FailureClass::capacity_exceeded, "the font file is too large");
        if (bytes.size() < 12) return refuse(FailureClass::corrupt_source, "the file is too short to be a font");
        auto font = std::make_shared<FontMetadata>();
        font->data_ = std::move(bytes);
        const Be be{font->data_};
        std::uint64_t base = 0;
        if (std::memcmp(font->data_.data(), "ttcf", 4) == 0) {
            const auto n = be.u32(8);
            if (!n || *n == 0 || *n > 1024) return refuse(FailureClass::corrupt_source, "the font collection header is damaged");
            font->faces_ = *n;
            if (face_index >= *n) return refuse(FailureClass::invalid_input, "the collection has " + std::to_string(*n) + " fonts; index " + std::to_string(face_index) + " does not exist");
            const auto off = be.u32(12 + std::uint64_t{face_index} * 4);
            if (!off) return refuse(FailureClass::corrupt_source, "the collection's offset table is cut off");
            base = *off;
        } else if (face_index != 0) {
            return refuse(FailureClass::invalid_input, "this file holds a single font");
        }
        const auto sig = be.u32(base);
        if (!sig || (*sig != 0x00010000u && *sig != 0x74727565u /*true*/ && *sig != 0x4F54544Fu /*OTTO*/)) return refuse(FailureClass::unsupported_feature, "not a TrueType or OpenType (sfnt) font");
        font->info_.is_cff = *sig == 0x4F54544Fu;
        const auto num_tables = be.u16(base + 4);
        if (!num_tables || *num_tables == 0 || *num_tables > 512) return refuse(FailureClass::corrupt_source, "the table directory is damaged");

        if (!be.has(base + 12, std::uint64_t{*num_tables} * 16)) return refuse(FailureClass::corrupt_source, "the table directory is truncated");

        const auto find = [&](const char* tag) -> std::optional<FontMetadata::Table> {
            for (std::uint32_t i = 0; i < *num_tables; ++i) {
                const std::uint64_t rec = base + 12 + std::uint64_t{i} * 16;
                if (!be.has(rec, 16)) return std::nullopt;
                if (std::memcmp(&font->data_[rec], tag, 4) != 0) continue;
                const auto off = be.u32(rec + 8), len = be.u32(rec + 12);
                if (!off || !len || !be.has(*off, *len)) return std::nullopt; // a table outside the file is treated as missing
                return FontMetadata::Table{*off, *len};
            }
            return std::nullopt;
        };
        const auto head = find("head"), hhea = find("hhea"), maxp = find("maxp"), hmtx = find("hmtx"), cmap = find("cmap");
        if (!head || !hhea || !maxp || !hmtx || (!cmap && !glyph_ids_only)) return refuse(FailureClass::corrupt_source, "a required table (head, hhea, maxp, hmtx or cmap) is missing or outside the file");
        const auto upem = head->length >= 20 ? be.u16(head->offset + 18) : std::nullopt;
        if (!upem || *upem < 16 || *upem > 16384) return refuse(FailureClass::corrupt_source, "units per em is missing or out of range");
        font->info_.units_per_em = *upem;
        if (hhea->length < 36 || maxp->length < 6) return refuse(FailureClass::corrupt_source, "hhea or maxp is too short");
        font->info_.ascent = *be.i16(hhea->offset + 4);
        font->info_.descent = *be.i16(hhea->offset + 6);
        font->info_.line_gap = *be.i16(hhea->offset + 8);
        font->long_metrics_ = *be.u16(hhea->offset + 34);
        font->info_.glyph_count = *be.u16(maxp->offset + 4);
        if (font->long_metrics_ == 0 || font->long_metrics_ > font->info_.glyph_count || hmtx->length < std::uint64_t{font->long_metrics_} * 4)
            return refuse(FailureClass::corrupt_source, "the horizontal metrics table is inconsistent");
        font->hmtx_ = *hmtx;
        if (cmap) font->cmap_ = *cmap;

        // Pick the best usable character map.
        const auto ncm = cmap && cmap->length >= 4 ? be.u16(cmap->offset + 2) : std::nullopt;
        int best_rank = -1;
        for (std::uint32_t i = 0; ncm && i < std::min<std::uint32_t>(*ncm, 64); ++i) {
            const std::uint64_t rec = cmap->offset + 4 + std::uint64_t{i} * 8;
            if (rec + 8 > cmap->offset + cmap->length) break;
            const auto plat = be.u16(rec), enc = be.u16(rec + 2);
            const auto off = be.u32(rec + 4);
            if (!plat || !enc || !off || *off >= cmap->length) continue;
            const std::uint64_t sub = cmap->offset + *off;
            const auto fmt = be.u16(sub);
            if (!fmt || (*fmt != 4 && *fmt != 12 && *fmt != 0 && *fmt != 6)) continue;
            const std::uint64_t minimum = *fmt == 0 ? 262 : *fmt == 6 ? 10 : *fmt == 4 ? 16 : 16;
            if (sub + minimum > cmap->offset + cmap->length) continue;
            const std::uint64_t length = *fmt == 12 ? be.u32(sub + 4).value_or(0) : be.u16(sub + 2).value_or(0);
            if (length < minimum || length > cmap->offset + cmap->length - sub) continue;
            if (*fmt == 6 && 10U + std::uint64_t{be.u16(sub + 8).value_or(0)} * 2U > length) continue;
            if (*fmt == 4) {
                const auto segments_x2 = be.u16(sub + 6).value_or(0);
                if (segments_x2 < 2 || (segments_x2 & 1U) || 16U + std::uint64_t{segments_x2} * 4U > length) continue;
            }
            if (*fmt == 12 && 16U + std::uint64_t{be.u32(sub + 12).value_or(0)} * 12U > length) continue;
            int rank = -1;
            if (*plat == 3 && *enc == 10 && *fmt == 12) rank = 5;
            else if (*plat == 0 && *fmt == 12) rank = 4;
            else if (*plat == 3 && *enc == 1 && *fmt == 4) rank = 3;
            else if (*plat == 0 && *fmt == 4) rank = 2;
            else if (*plat == 3 && *enc == 0 && *fmt == 4) rank = 2;
            else if (*plat == 1 && *enc == 0 && (*fmt == 0 || *fmt == 6)) rank = 1;
            else if (*plat == 3 && *fmt == 6) rank = 1;
            if (rank > best_rank) { best_rank = rank; font->cmap_sub_ = sub; font->cmap_sub_length_ = length; font->cmap_format_ = *fmt; font->cmap_symbol_ = *plat == 3 && *enc == 0; }
        }
        if (best_rank < 0 && glyph_ids_only) font->cmap_format_ = 0xFFFF; // no map: glyph_for finds nothing
        else if (best_rank < 0) return refuse(FailureClass::unsupported_feature, "the font has no character map this reader understands (cmap format 0, 4, 6 or 12)");

        // Names.
        if (const auto name = find("name"); name && name->length >= 6) {
            const auto count = be.u16(name->offset + 2), str_off = be.u16(name->offset + 4);
            std::string family, style, full, tfamily, tstyle;
            std::string family_mac, style_mac, full_mac, tfamily_mac, tstyle_mac;
            std::set<const std::string*> english_slots;
            for (std::uint32_t i = 0; count && str_off && i < std::min<std::uint32_t>(*count, 512); ++i) {
                const std::uint64_t rec = name->offset + 6 + std::uint64_t{i} * 12;
                if (rec + 12 > name->offset + name->length || !be.has(rec, 12)) break;
                const auto plat = *be.u16(rec), enc = *be.u16(rec + 2), lang = *be.u16(rec + 4), id = *be.u16(rec + 6), len = *be.u16(rec + 8), off = *be.u16(rec + 10);
                if (id != 1 && id != 2 && id != 4 && id != 16 && id != 17) continue;
                const std::uint64_t at = name->offset + *str_off + off;
                if (!be.has(at, len) || at + len > name->offset + name->length) continue;
                std::string text;
                if (plat == 3 || plat == 0) {
                    if (plat == 3 && enc != 1 && enc != 10 && enc != 0) continue;
                    for (std::uint32_t k = 0; k + 1 < len; k += 2) {
                        std::uint32_t cu = font->data_[at + k] << 8 | font->data_[at + k + 1];
                        if (cu >= 0xD800 && cu < 0xDC00 && k + 3 < len) {
                            const std::uint32_t lo = font->data_[at + k + 2] << 8 | font->data_[at + k + 3];
                            if (lo >= 0xDC00 && lo < 0xE000) { cu = 0x10000 + ((cu - 0xD800) << 10) + (lo - 0xDC00); k += 2; }
                        }
                        if (cu >= 0xD800 && cu <= 0xDFFF) cu = 0xFFFD;
                        append_utf8(text, cu);
                    }
                } else if (plat == 1 && lang == 0) {
                    for (std::uint32_t k = 0; k < len; ++k) if (font->data_[at + k] < 0x80) text.push_back(static_cast<char>(font->data_[at + k]));
                } else continue;
                auto& slot = plat == 1 ? (id == 1 ? family_mac : id == 2 ? style_mac : id == 4 ? full_mac : id == 16 ? tfamily_mac : tstyle_mac)
                                       : (id == 1 ? family : id == 2 ? style : id == 4 ? full : id == 16 ? tfamily : tstyle);
                // Prefer the first usable US-English (0x409) record over an earlier non-English name.
                const bool english = plat == 3 && lang == 0x409;
                if (!text.empty() && text.size() <= 256 && (slot.empty() || (english && !english_slots.count(&slot)))) {
                    slot = text;
                    if (english) english_slots.insert(&slot);
                }
            }
            // OpenType naming: prefer typographic names 16/17, falling back to legacy names 1/2.
            const std::string legacy_family = family.empty() ? family_mac : family, legacy_style = style.empty() ? style_mac : style;
            const std::string typo_family = tfamily.empty() ? tfamily_mac : tfamily, typo_style = tstyle.empty() ? tstyle_mac : tstyle;
            font->info_.family = typo_family.empty() ? legacy_family : typo_family;
            font->info_.style = typo_style.empty() ? legacy_style : typo_style;
            font->info_.full_name = full.empty() ? full_mac : full;
        }

        // kern table: version 0, first horizontal format-0 subtable.
        if (const auto kern = find("kern"); kern && kern->length >= 4 && be.u16(kern->offset) == 0u) {
            const auto ntab = be.u16(kern->offset + 2);
            std::uint64_t pos = kern->offset + 4;
            for (std::uint32_t t = 0; ntab && t < std::min<std::uint32_t>(*ntab, 32); ++t) {
                if (pos + 14 > kern->offset + kern->length) break;
                const auto len = be.u16(pos + 2), cov = be.u16(pos + 4);
                if (!len || !cov || *len < 14 || *len > kern->offset + kern->length - pos) break;
                if ((*cov & 1) && !(*cov & 0x04) && (*cov >> 8) == 0) { // horizontal, not cross-stream, format 0
                    const auto np = be.u16(pos + 6);
                    if (np && std::uint64_t{*np} * 6 <= kern->offset + kern->length - (pos + 14)) {
                        font->kern_pairs_ = pos + 14;
                        font->kern_count_ = *np;
                        font->info_.kern_length_inconsistent = *len != 14 + std::uint64_t{*np} * 6;
                        font->info_.has_kern_table = true;
                    }
                    break;
                }
                pos += *len;
            }
        }
        font->info_.symbol_charmap = font->cmap_symbol_;
        r.font = font;
        r.status = ImageStatusV1::accepted;
        return r;
    }
};

FontMetadata::OpenResult FontMetadata::open(std::vector<std::uint8_t> bytes, std::uint32_t face_index, bool glyph_ids_only) { return FontMetadataParser::run(std::move(bytes), face_index, glyph_ids_only); }

std::optional<std::uint16_t> FontMetadata::glyph_for(char32_t cp) const {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return std::nullopt;
    if (cmap_symbol_ && cp < 0x100) {
        // Symbol fonts keep their characters in the private-use block F000..F0FF; a plain code is tried second.
        if (const auto g = glyph_in_map(0xF000u + cp)) return g;
    }
    return glyph_in_map(cp);
}

std::optional<std::uint16_t> FontMetadata::glyph_in_map(char32_t cp) const {
    const Be be{data_};
    std::optional<std::uint16_t> g;
    if (cmap_format_ == 0) {
        if (cp > 255) return std::nullopt;
        if (be.has(cmap_sub_ + 6 + cp, 1)) g = data_[cmap_sub_ + 6 + cp];
    } else if (cmap_format_ == 6) { // trimmed table: firstCode, entryCount, glyph ids
        const auto first = be.u16(cmap_sub_ + 6), count = be.u16(cmap_sub_ + 8);
        if (!first || !count || cp < *first || cp - *first >= *count) return std::nullopt;
        const auto v = be.u16(cmap_sub_ + 10 + std::uint64_t{cp - *first} * 2);
        if (v) g = *v;
    } else if (cmap_format_ == 4) {
        if (cp > 0xFFFF) return std::nullopt;
        const auto segx2 = be.u16(cmap_sub_ + 6);
        if (!segx2 || *segx2 < 2) return std::nullopt;
        const std::uint32_t seg = *segx2 / 2;
        const std::uint64_t ends = cmap_sub_ + 14, starts = ends + *segx2 + 2, deltas = starts + *segx2, ranges = deltas + *segx2;
        std::uint32_t lo = 0, hi = seg; // first segment whose end >= cp
        while (lo < hi) {
            const std::uint32_t mid = (lo + hi) / 2;
            const auto e = be.u16(ends + std::uint64_t{mid} * 2);
            if (!e) return std::nullopt;
            if (*e < cp) lo = mid + 1; else hi = mid;
        }
        if (lo >= seg) return std::nullopt;
        const auto start = be.u16(starts + std::uint64_t{lo} * 2), delta = be.u16(deltas + std::uint64_t{lo} * 2), range = be.u16(ranges + std::uint64_t{lo} * 2);
        if (!start || !delta || !range || cp < *start) return std::nullopt;
        if (*range == 0) g = static_cast<std::uint16_t>((cp + *delta) & 0xFFFF);
        else {
            const std::uint64_t at = ranges + std::uint64_t{lo} * 2 + *range + std::uint64_t{cp - *start} * 2;
            if (at < cmap_sub_ || at + 2 > cmap_sub_ + cmap_sub_length_) return std::nullopt;
            const auto v = be.u16(at);
            if (!v || *v == 0) return std::nullopt;
            g = static_cast<std::uint16_t>((*v + *delta) & 0xFFFF);
        }
    } else if (cmap_format_ == 12) {
        const auto n = be.u32(cmap_sub_ + 12);
        if (!n) return std::nullopt;
        std::uint32_t lo = 0, hi = *n;
        while (lo < hi) {
            const std::uint32_t mid = (lo + hi) / 2;
            const std::uint64_t rec = cmap_sub_ + 16 + std::uint64_t{mid} * 12;
            const auto end = be.u32(rec + 4);
            if (!end) return std::nullopt;
            if (*end < cp) lo = mid + 1; else hi = mid;
        }
        if (lo >= *n) return std::nullopt;
        const std::uint64_t rec = cmap_sub_ + 16 + std::uint64_t{lo} * 12;
        const auto start = be.u32(rec), gid = be.u32(rec + 8);
        if (!start || !gid || cp < *start) return std::nullopt;
        const std::uint64_t v = std::uint64_t{*gid} + (cp - *start);
        if (v > 0xFFFF) return std::nullopt;
        g = static_cast<std::uint16_t>(v);
    }
    if (!g || *g == 0 || *g >= info_.glyph_count) return std::nullopt;
    return g;
}

std::uint16_t FontMetadata::advance_units(std::uint16_t glyph) const {
    if (glyph >= info_.glyph_count) return 0;
    const Be be{data_};
    const std::uint32_t idx = glyph < long_metrics_ ? glyph : static_cast<std::uint32_t>(long_metrics_) - 1;
    return be.u16(hmtx_.offset + std::uint64_t{idx} * 4).value_or(0);
}

std::int16_t FontMetadata::kerning_units(std::uint16_t left, std::uint16_t right) const {
    if (kern_count_ == 0) return 0;
    const Be be{data_};
    const std::uint32_t key = static_cast<std::uint32_t>(left) << 16 | right;
    std::uint32_t lo = 0, hi = kern_count_;
    while (lo < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        const std::uint64_t rec = kern_pairs_ + std::uint64_t{mid} * 6;
        const auto pair = be.u32(rec);
        if (!pair) return 0;
        if (*pair == key) return be.i16(rec + 4).value_or(0);
        if (*pair < key) lo = mid + 1; else hi = mid;
    }
    return 0;
}

} // namespace vanta::image
