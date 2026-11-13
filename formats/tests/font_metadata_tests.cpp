#include "vanta/image/font_metadata.hpp"

#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

using namespace vanta::image;

namespace {

void require(bool c, const std::string& m) { if (!c) throw std::runtime_error(m); }

using Bytes = std::vector<std::uint8_t>;
void p16(Bytes& b, std::uint32_t v) { b.push_back(static_cast<std::uint8_t>(v >> 8)); b.push_back(static_cast<std::uint8_t>(v)); }
void p32(Bytes& b, std::uint32_t v) { p16(b, v >> 16); p16(b, v & 0xFFFF); }
void ps(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }

// Glyphs: 0 .notdef (advance 500), 1 'A' (700), 2 'V' (720), 3 'B' (650), 4 U+1F600 (1000). 5 glyphs, 4 long metrics (last advance repeats for glyph 4).
Bytes make_font(bool format12 = false, bool with_kern = true, unsigned legacy_format = 4) {
    Bytes head(54, 0);
    head[18] = 0x03; head[19] = 0xE8; // unitsPerEm 1000
    Bytes hhea(36, 0);
    hhea[4] = 0x03; hhea[5] = 0x20;           // ascent 800
    hhea[6] = 0xFF; hhea[7] = 0x38;           // descent -200
    hhea[8] = 0x00; hhea[9] = 0x64;           // line gap 100
    hhea[34] = 0; hhea[35] = 4;               // 4 long metrics
    Bytes maxp(6, 0);
    maxp[4] = 0; maxp[5] = 5;                 // 5 glyphs
    Bytes hmtx;
    for (const std::uint32_t adv : {500u, 700u, 720u, 650u}) { p16(hmtx, adv); p16(hmtx, 0); }
    p16(hmtx, 0); // lsb of glyph 4
    Bytes cmap;
    p16(cmap, 0); p16(cmap, 1);
    p16(cmap, !format12 && legacy_format != 4 ? 1 : 3); p16(cmap, format12 ? 10 : legacy_format == 4 ? 1 : 0); p32(cmap, 12);
    if (!format12 && legacy_format == 0) {
        p16(cmap, 0); p16(cmap, 262); p16(cmap, 0);
        for (unsigned cp = 0; cp < 256; ++cp) cmap.push_back(cp == 65 ? 1 : cp == 66 ? 3 : cp == 86 ? 2 : 0);
    } else if (!format12 && legacy_format == 6) {
        p16(cmap, 6); p16(cmap, 54); p16(cmap, 0); p16(cmap, 65); p16(cmap, 22);
        for (unsigned cp = 65; cp <= 86; ++cp) p16(cmap, cp == 65 ? 1 : cp == 66 ? 3 : cp == 86 ? 2 : 0);
    } else if (!format12) {
        // format 4: segments A-B (glyphs 1..3 via delta: 'A'=65 -> 1, 'B'=66 -> 3?) use idRangeOffset 0 with delta for 'A','V' separately.
        // segment 0: 'A' (65) -> delta so glyph 1; segment 1: 'B' (66) -> glyph 3; segment 2: 'V' (86) -> glyph 2; final 0xFFFF.
        const std::uint32_t segs = 4;
        p16(cmap, 4); p16(cmap, 16 + segs * 8); p16(cmap, 0);
        p16(cmap, segs * 2); p16(cmap, 8); p16(cmap, 2); p16(cmap, 0);
        for (const std::uint32_t e : {65u, 66u, 86u, 0xFFFFu}) p16(cmap, e);
        p16(cmap, 0);
        for (const std::uint32_t s : {65u, 66u, 86u, 0xFFFFu}) p16(cmap, s);
        p16(cmap, (1 - 65) & 0xFFFF); p16(cmap, (3 - 66) & 0xFFFF); p16(cmap, (2 - 86) & 0xFFFF); p16(cmap, 1);
        for (int i = 0; i < 4; ++i) p16(cmap, 0);
    } else {
        p16(cmap, 12); p16(cmap, 0); p32(cmap, 16 + 12 * 3); p32(cmap, 0); p32(cmap, 3);
        p32(cmap, 65); p32(cmap, 66); p32(cmap, 1);     // A,B -> 1,2
        p32(cmap, 86); p32(cmap, 86); p32(cmap, 3);     // V -> 3
        p32(cmap, 0x1F600); p32(cmap, 0x1F600); p32(cmap, 4);
    }
    Bytes name;
    {
        const auto utf16 = [](const std::string& s) { Bytes b; for (const char c : s) { b.push_back(0); b.push_back(static_cast<std::uint8_t>(c)); } return b; };
        const Bytes fam = utf16("Test Sans"), sty = utf16("Regular");
        p16(name, 0); p16(name, 2); p16(name, 6 + 24);
        p16(name, 3); p16(name, 1); p16(name, 0x409); p16(name, 1); p16(name, static_cast<std::uint32_t>(fam.size())); p16(name, 0);
        p16(name, 3); p16(name, 1); p16(name, 0x409); p16(name, 2); p16(name, static_cast<std::uint32_t>(sty.size())); p16(name, static_cast<std::uint32_t>(fam.size()));
        name.insert(name.end(), fam.begin(), fam.end());
        name.insert(name.end(), sty.begin(), sty.end());
    }
    Bytes kern;
    if (with_kern) {
        p16(kern, 0); p16(kern, 1);
        p16(kern, 0); p16(kern, 14 + 2 * 6); p16(kern, 1); // version, length, coverage: horizontal, format 0
        p16(kern, 2); p16(kern, 12); p16(kern, 0); p16(kern, 0);
        p32(kern, 1u << 16 | 2u); p16(kern, static_cast<std::uint32_t>(-80) & 0xFFFF); // A,V -> -80
        p32(kern, 2u << 16 | 1u); p16(kern, static_cast<std::uint32_t>(-60) & 0xFFFF); // V,A -> -60
    }
    struct T { const char* tag; const Bytes* data; };
    std::vector<T> tables{{"cmap", &cmap}, {"head", &head}, {"hhea", &hhea}, {"hmtx", &hmtx}, {"maxp", &maxp}, {"name", &name}};
    if (with_kern) tables.push_back({"kern", &kern});
    Bytes f;
    p32(f, 0x00010000); p16(f, static_cast<std::uint32_t>(tables.size())); p16(f, 0); p16(f, 0); p16(f, 0);
    std::uint32_t off = 12 + 16 * static_cast<std::uint32_t>(tables.size());
    for (const auto& t : tables) {
        ps(f, t.tag); p32(f, 0); p32(f, off); p32(f, static_cast<std::uint32_t>(t.data->size()));
        off += (static_cast<std::uint32_t>(t.data->size()) + 3) & ~3u;
    }
    for (const auto& t : tables) { f.insert(f.end(), t.data->begin(), t.data->end()); while (f.size() % 4) f.push_back(0); }
    return f;
}

} // namespace

int main() {
    try {
        for (const bool fmt12 : {false, true}) {
            const auto o = FontMetadata::open(make_font(fmt12));
            require(o.status == ImageStatusV1::accepted && o.font, std::string("opens (cmap ") + (fmt12 ? "12" : "4") + ")");
            const auto& f = *o.font;
            require(f.info().family == "Test Sans" && f.info().style == "Regular" && f.info().units_per_em == 1000 && f.info().ascent == 800 && f.info().descent == -200 && f.info().line_gap == 100 && f.info().glyph_count == 5, "names and vertical metrics");
            require(f.info().has_kern_table, "kern table found");
            const auto a = f.glyph_for('A'), v = f.glyph_for('V'), b = f.glyph_for('B');
            require(a && v && b && f.advance_units(*a) == 700 && f.advance_units(*v) == (fmt12 ? 650 : 720) && f.advance_units(*b) == (fmt12 ? 720 : 650), "glyph lookup and advances");
            require(!f.glyph_for('Z') && !f.glyph_for(0) && !f.glyph_for(0x10FFFF), "unmapped code points have no glyph");
            if (fmt12) {
                const auto emoji = f.glyph_for(0x1F600);
                require(emoji && *emoji == 4 && f.advance_units(*emoji) == 650, "format 12 reaches beyond the BMP; glyphs past the long metrics reuse the last advance");
            } else {
                require(!f.glyph_for(0x1F600), "format 4 cannot map beyond the BMP");
                require(f.kerning_units(*a, *v) == -80 && f.kerning_units(*v, *a) == -60 && f.kerning_units(*a, *a) == 0, "kerning pairs");
            }
        }
        {
            const auto o = FontMetadata::open(make_font(false, false));
            require(o.status == ImageStatusV1::accepted && !o.font->info().has_kern_table && o.font->kerning_units(1, 2) == 0, "no kern table is fine");
        }
        for (unsigned format : {0U, 6U}) {
            const auto opened = FontMetadata::open(make_font(false, false, format));
            require(opened.font && opened.font->glyph_for(U'A') == 1 && opened.font->glyph_for(U'V') == 2,
                    "legacy cmap metadata");
            require(!opened.font->glyph_for(U'Z') && !opened.font->glyph_for(0x1F600), "legacy cmap bounds");
        }
        // One-face TTC container with absolute table offsets.
        {
            Bytes face = make_font();
            const auto table_count = (std::uint32_t{face[4]} << 8) | face[5];
            for (std::uint32_t i = 0; i < table_count; ++i) {
                const auto at = 12U + i * 16U + 8U;
                auto offset = (std::uint32_t{face[at]} << 24) | (std::uint32_t{face[at+1]} << 16) |
                              (std::uint32_t{face[at+2]} << 8) | face[at+3];
                offset += 16;
                for (unsigned n = 0; n < 4; ++n) face[at+n] = static_cast<std::uint8_t>(offset >> (24-8*n));
            }
            Bytes collection; ps(collection, "ttcf"); p32(collection, 0x00010000); p32(collection, 1); p32(collection, 16);
            collection.insert(collection.end(), face.begin(), face.end());
            const auto opened = FontMetadata::open(collection);
            require(opened.font && opened.font->face_count() == 1 && opened.font->info().family == "Test Sans", "TTC metadata");
            require(FontMetadata::open(collection, 1).status == ImageStatusV1::rejected, "TTC index bounds");
        }
        // Cross-table reads and invalid Unicode are refused.
        {
            auto bytes = make_font();
            // The first directory record is cmap. Claim only its header while
            // leaving all bytes present, which must not authorize neighboring data.
            bytes[24] = bytes[25] = bytes[26] = 0; bytes[27] = 4;
            require(FontMetadata::open(bytes).status == ImageStatusV1::rejected, "short cmap table refused");
            const auto font = FontMetadata::open(make_font()).font;
            require(!font->glyph_for(0xD800) && !font->glyph_for(0x110000), "invalid Unicode refused");
            require(font->advance_units(65535) == 0, "invalid glyph advance refused");
        }
        // Refusals.
        require(FontMetadata::open(Bytes{1, 2, 3}).status == ImageStatusV1::rejected, "too short");
        require(FontMetadata::open(Bytes(64, 0)).status == ImageStatusV1::rejected, "not a font");
        require(FontMetadata::open(make_font(), 1).status == ImageStatusV1::rejected, "face index on a single font refused");
        {
            Bytes bad = make_font();
            bad[12 + 8] = 0xFF; bad[12 + 9] = 0xFF; bad[12 + 10] = 0xFF; bad[12 + 11] = 0xF0; // first table's offset near 2^32
            require(FontMetadata::open(bad).status == ImageStatusV1::rejected, "a table offset near 2^32 is refused");
        }
        // Every truncation, then random corruption: no crash.
        const Bytes good = make_font();
        for (std::size_t n = 0; n <= good.size(); ++n) {
            const auto o = FontMetadata::open(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n)));
            if (o.status == ImageStatusV1::accepted) { (void)o.font->glyph_for('A'); (void)o.font->advance_units(3); (void)o.font->kerning_units(1, 2); }
        }
        std::mt19937 rng(77);
        for (int i = 0; i < 20000; ++i) {
            Bytes c = good;
            const int flips = 1 + rng() % 6;
            for (int k = 0; k < flips; ++k) c[rng() % c.size()] = static_cast<std::uint8_t>(rng());
            const auto o = FontMetadata::open(std::move(c));
            if (o.status == ImageStatusV1::accepted) {
                for (const char32_t cp : {char32_t{'A'}, char32_t{'V'}, char32_t{0xFFFF}, char32_t{0x1F600}, char32_t{0}}) {
                    const auto g = o.font->glyph_for(cp);
                    (void)o.font->advance_units(g.value_or(0));
                }
                (void)o.font->kerning_units(static_cast<std::uint16_t>(rng()), static_cast<std::uint16_t>(rng()));
            }
        }
        std::cout << "font metadata tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "font metadata test failure: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
