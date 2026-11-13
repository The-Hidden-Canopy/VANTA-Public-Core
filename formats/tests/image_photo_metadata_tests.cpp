// EXIF and header metadata from hand-built files, truncation, corruption and 32-bit-wrap regressions.
#include "vanta/image/photo_metadata.hpp"

#include <cstring>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

using namespace vanta::image;

namespace {

void require(bool c, const std::string& m) { if (!c) throw std::runtime_error(m); }

using Bytes = std::vector<std::uint8_t>;

void put16(Bytes& b, std::uint32_t v) { b.push_back(static_cast<std::uint8_t>(v >> 8)); b.push_back(static_cast<std::uint8_t>(v)); }
void put32(Bytes& b, std::uint32_t v) { put16(b, v >> 16); put16(b, v & 0xFFFF); }
void put_str(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); }

struct Ent { std::uint32_t tag, type, count, value; };
void put_ifd(Bytes& b, const std::vector<Ent>& es, std::uint32_t next = 0) {
    put16(b, static_cast<std::uint32_t>(es.size()));
    for (const auto& e : es) { put16(b, e.tag); put16(b, e.type); put32(b, e.count); if (e.type == 3 && e.count == 1) { put16(b, e.value); put16(b, 0); } else put32(b, e.value); }
    put32(b, next);
}

// Big-endian TIFF block with the offsets laid out by hand.
Bytes exif_tiff(std::uint32_t exif_ptr_override = 0) {
    Bytes t;
    put_str(t, "MM");
    put16(t, 42);
    put32(t, 8);
    // IFD0 at 8: 4 entries (2 + 4*12 + 4 = 54 bytes) -> data area starts at 62.
    const std::uint32_t make_off = 62, model_off = 62 + 5, exif_ifd_off = 62 + 5 + 8;
    put_ifd(t, {{0x010F, 2, 5, make_off}, {0x0110, 2, 8, model_off}, {0x0112, 3, 1, 6}, {0x8769, 4, 1, exif_ptr_override ? exif_ptr_override : exif_ifd_off}});
    put_str(t, std::string("ACME\0", 5));
    put_str(t, std::string("Cam-One", 7) + '\0');
    // Exif IFD: 7 entries (2 + 7*12 + 4 = 90) -> data after.
    const std::uint32_t data0 = exif_ifd_off + 90;
    put_ifd(t, {{0x829A, 5, 1, data0}, {0x829D, 5, 1, data0 + 8}, {0x8827, 3, 1, 400}, {0x9003, 2, 20, data0 + 16}, {0x920A, 5, 1, data0 + 36}, {0xA434, 2, 6, data0 + 44}, {0x9204, 10, 1, data0 + 51}});
    put32(t, 1); put32(t, 250);          // exposure 1/250
    put32(t, 28); put32(t, 10);          // f/2.8
    put_str(t, std::string("2026:10:17 09:30:00\0", 20));
    put32(t, 50); put32(t, 1);           // 50 mm
    put_str(t, std::string("Lens-A\0", 7));
    put32(t, 0xFFFFFFFEu); put32(t, 3);   // exposure bias -2/3 EV
    return t;
}

Bytes jpeg_with_exif(const Bytes& tiff, std::uint32_t w = 4000, std::uint32_t h = 3000) {
    Bytes j{0xFF, 0xD8};
    j.push_back(0xFF); j.push_back(0xE1);
    put16(j, static_cast<std::uint32_t>(2 + 6 + tiff.size()));
    put_str(j, std::string("Exif\0\0", 6));
    j.insert(j.end(), tiff.begin(), tiff.end());
    j.push_back(0xFF); j.push_back(0xC0);
    put16(j, 17);
    j.push_back(8); put16(j, h); put16(j, w); j.push_back(3);
    for (int i = 0; i < 3; ++i) { j.push_back(static_cast<std::uint8_t>(i + 1)); j.push_back(0x11); j.push_back(0); }
    j.push_back(0xFF); j.push_back(0xDA);
    put16(j, 12);
    j.insert(j.end(), 10, 0);
    j.push_back(0xFF); j.push_back(0xD9);
    return j;
}

} // namespace

int main() {
    try {
        const Bytes jpeg = jpeg_with_exif(exif_tiff());
        const auto m = read_photo_metadata(jpeg);
        require(m.format == PhotoFormat::jpeg && m.width == 4000 && m.height == 3000, "jpeg size");
        require(m.camera_make == "ACME" && m.camera_model == "Cam-One" && m.lens_model == "Lens-A", "camera and lens text");
        require(m.orientation == 6 && m.iso == 400u, "orientation and iso");
        require(m.capture_time == "2026:10:17 09:30:00", "capture time");
        require(m.exposure_time && m.exposure_time->numerator == 1 && m.exposure_time->denominator == 250, "exposure 1/250");
        require(m.f_number && m.f_number->numerator == 28 && m.f_number->denominator == 10, "f/2.8");
        require(m.focal_length_mm && m.focal_length_mm->numerator == 50, "50 mm");
        require(m.exposure_bias_mev == -667, "exposure bias -2/3 EV is -667 thousandths");
        require(m.diagnostics.empty(), "a clean file has no diagnostics");

        // Format sniffing ignores names and reads the content.
        require(sniff_format(Bytes{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}) == PhotoFormat::png, "png");
        require(sniff_format(Bytes{'I', 'I', '*', 0}) == PhotoFormat::tiff && sniff_format(Bytes{'M', 'M', 0, '*'}) == PhotoFormat::tiff, "tiff");
        require(sniff_format(Bytes{'G', 'I', 'F', '8', '9', 'a'}) == PhotoFormat::gif && sniff_format(Bytes{'8', 'B', 'P', 'S'}) == PhotoFormat::psd, "gif and psd");
        require(sniff_format(Bytes{'h', 'e', 'l', 'l', 'o'}) == PhotoFormat::unknown && sniff_format(Bytes{}) == PhotoFormat::unknown, "unknown and empty");

        // Headers of other formats.
        {
            Bytes png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
            put32(png, 640); put32(png, 480);
            const auto p = read_photo_metadata(png);
            require(p.format == PhotoFormat::png && p.width == 640 && p.height == 480, "png size");
            Bytes gif{'G', 'I', 'F', '8', '9', 'a', 0x40, 0x01, 0xF0, 0x00};
            const auto g = read_photo_metadata(gif);
            require(g.width == 320 && g.height == 240, "gif size");
        }

        // Every truncation of the file yields a result without crashing; sizes read are never invented.
        for (std::size_t n = 0; n <= jpeg.size(); ++n) {
            const auto t = read_photo_metadata(std::span<const std::uint8_t>(jpeg.data(), n));
            require(t.width == 0 || t.width == 4000, "no invented width at length " + std::to_string(n));
        }

        // The offset-wrap class of bug: pointers near 2^32 must be treated as out of range.
        {
            const Bytes wrap = jpeg_with_exif(exif_tiff(0xFFFFFFF8u));
            const auto w = read_photo_metadata(wrap);
            require(w.camera_make == "ACME" && !w.iso, "an exif pointer near 2^32 is ignored, IFD0 still read");
            Bytes t = exif_tiff();
            t[4] = 0xFF; t[5] = 0xFF; t[6] = 0xFF; t[7] = 0xFC; // IFD0 offset 0xFFFFFFFC
            require(read_photo_metadata(jpeg_with_exif(t)).camera_make.empty(), "an IFD0 offset near 2^32 reads nothing");
        }

        // Random corruption: no crashes, no hangs.
        {
            std::mt19937 rng(12345);
            for (int i = 0; i < 20000; ++i) {
                Bytes c = jpeg;
                const int flips = 1 + rng() % 6;
                for (int k = 0; k < flips; ++k) c[rng() % c.size()] = static_cast<std::uint8_t>(rng());
                if (rng() % 5 == 0) c.resize(rng() % c.size());
                (void)read_photo_metadata(c);
            }
        }
        // Bytes that are not an image at all.
        {
            std::mt19937 rng(7);
            for (int i = 0; i < 2000; ++i) {
                Bytes junk(rng() % 600);
                for (auto& b : junk) b = static_cast<std::uint8_t>(rng());
                if (!junk.empty() && i % 2 == 0) { junk[0] = 0xFF; if (junk.size() > 2) { junk[1] = 0xD8; junk[2] = 0xFF; } }
                (void)read_photo_metadata(junk);
            }
        }
        // TIFF (and DNG, which is TIFF): the size comes from the directories, the largest picture wins.
        {
            Bytes t;
            put_str(t, "MM"); put16(t, 42); put32(t, 8);
            // IFD0 at 8: width, height (shorts), make, SubIFDs -> 2 + 4*12 + 4 = 54, data from 62.
            put_ifd(t, {{0x0100, 3, 1, 640}, {0x0101, 3, 1, 480}, {0x010F, 2, 5, 62 + 30}, {0x014A, 4, 1, 62}});
            // SubIFD at 62: width, height (longs, inline) -> 2 + 2*12 + 4 = 30.
            put_ifd(t, {{0x0100, 4, 1, 6000}, {0x0101, 4, 1, 4000}});
            put_str(t, std::string("ACME\0", 5));
            const auto d = read_photo_metadata(t);
            require(d.format == PhotoFormat::tiff && d.width == 6000 && d.height == 4000 && d.camera_make == "ACME" && d.diagnostics.empty(), "DNG-style: the SubIFD picture is larger than the preview in IFD 0");
            Bytes plain;
            put_str(plain, "MM"); put16(plain, 42); put32(plain, 8);
            put_ifd(plain, {{0x0100, 3, 1, 320}, {0x0101, 3, 1, 200}});
            const auto p = read_photo_metadata(plain);
            require(p.width == 320 && p.height == 200, "plain TIFF size");
            // Little-endian, hand-assembled: one IFD, width 17 (short), height 9 (long).
            const Bytes le{'I', 'I', 42, 0, 8, 0, 0, 0, 2, 0,
                           0x00, 0x01, 3, 0, 1, 0, 0, 0, 17, 0, 0, 0,
                           0x01, 0x01, 4, 0, 1, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0};
            const auto l = read_photo_metadata(le);
            require(l.width == 17 && l.height == 9, "little-endian TIFF size");
            require(!read_photo_metadata(Bytes{'I', 'I', 42, 0, 8, 0, 0, 0}).diagnostics.empty(), "a TIFF without a directory is reported");
            for (std::size_t n = 0; n <= t.size(); ++n) {
                const auto c = read_photo_metadata(std::span<const std::uint8_t>(t.data(), n));
                require(c.width == 0 || c.width == 640 || c.width == 6000, "no invented TIFF width at length " + std::to_string(n));
            }
        }
        // WebP: lossy, lossless and extended headers, plus the EXIF chunk.
        {
            const auto le32v = [](Bytes& b, std::uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
            const auto riff = [&](const Bytes& chunks) { Bytes r; put_str(r, "RIFF"); le32v(r, static_cast<std::uint32_t>(4 + chunks.size())); put_str(r, "WEBP"); r.insert(r.end(), chunks.begin(), chunks.end()); return r; };
            const auto chunk = [&](const char* tag, const Bytes& body) { Bytes c; put_str(c, tag); le32v(c, static_cast<std::uint32_t>(body.size())); c.insert(c.end(), body.begin(), body.end()); if (body.size() & 1) c.push_back(0); return c; };
            Bytes lossy{0, 0, 0, 0x9D, 0x01, 0x2A, 0x00, 0x05, 0xE0, 0x01, 0, 0}; // 1280 x 480, scale bits clear
            lossy[7] = 0x05; lossy[6] = 0x00; lossy[8] = 0xE0; lossy[9] = 0x01;
            auto m1 = read_photo_metadata(riff(chunk("VP8 ", lossy)));
            require(m1.format == PhotoFormat::webp && m1.width == 1280 && m1.height == 480, "lossy WebP size");
            const std::uint32_t bits = (800 - 1) | (600 - 1) << 14;
            Bytes lossless{0x2F}; le32v(lossless, bits);
            auto m2 = read_photo_metadata(riff(chunk("VP8L", lossless)));
            require(m2.width == 800 && m2.height == 600, "lossless WebP size");
            Bytes vp8x{0x08, 0, 0, 0, 0xFF, 0x0F, 0x00, 0xFF, 0x07, 0x00}; // 4096 x 2048, EXIF flag
            Bytes exif = exif_tiff();
            Bytes chunks = chunk("VP8X", vp8x);
            const Bytes img = chunk("VP8 ", lossy);
            chunks.insert(chunks.end(), img.begin(), img.end());
            const Bytes ex = chunk("EXIF", exif);
            chunks.insert(chunks.end(), ex.begin(), ex.end());
            auto m3 = read_photo_metadata(riff(chunks));
            require(m3.width == 4096 && m3.height == 2048, "the extended header gives the canvas size");
            require(m3.camera_make == "ACME" && m3.iso == 400u && m3.lens_model == "Lens-A" && m3.orientation == 6, "EXIF chunk read");
            Bytes prefixed{'E', 'x', 'i', 'f', 0, 0}; prefixed.insert(prefixed.end(), exif.begin(), exif.end());
            Bytes chunks2 = chunk("VP8L", lossless); const Bytes ex2 = chunk("EXIF", prefixed); chunks2.insert(chunks2.end(), ex2.begin(), ex2.end());
            require(read_photo_metadata(riff(chunks2)).camera_model == "Cam-One", "EXIF chunk with the Exif header prefix");
            require(!read_photo_metadata(riff(chunk("JUNK", Bytes(10, 0)))).diagnostics.empty(), "no size chunk is reported");
            const Bytes whole = riff(chunks);
            for (std::size_t n = 0; n <= whole.size(); ++n) {
                const auto c = read_photo_metadata(std::span<const std::uint8_t>(whole.data(), n));
                require(c.width == 0 || c.width == 4096 || c.width == 1280, "no invented WebP width at length " + std::to_string(n));
            }
            std::mt19937 rng(99);
            for (int i = 0; i < 20000; ++i) {
                Bytes c = whole;
                for (int k = 0, flips = 1 + static_cast<int>(rng() % 6); k < flips; ++k) c[rng() % c.size()] = static_cast<std::uint8_t>(rng());
                if (rng() % 5 == 0) c.resize(rng() % c.size());
                (void)read_photo_metadata(c);
            }
        }
        // IPTC-IIM in a Photoshop APP13 block.
        {
            Bytes iim;
            const auto ds = [&](std::uint8_t record, std::uint8_t set, const std::string& text) { iim.push_back(0x1C); iim.push_back(record); iim.push_back(set); put16(iim, static_cast<std::uint32_t>(text.size())); put_str(iim, text); };
            ds(1, 90, "\x1B%G");
            ds(2, 5, "Harbour at dusk");
            ds(2, 25, "harbour"); ds(2, 25, "caf\xC3\xA9"); ds(2, 25, "caf\xE9"); // UTF-8 and a Latin-1 keyword
            ds(2, 80, "A. Photographer");
            ds(2, 116, "(c) 2026 A. Photographer");
            ds(2, 120, "Line one\nline two\x01");
            Bytes res;
            put_str(res, "8BIM"); put16(res, 0x0404); res.push_back(0); res.push_back(0); // empty Pascal name, padded to even
            put32(res, static_cast<std::uint32_t>(iim.size())); res.insert(res.end(), iim.begin(), iim.end());
            if (iim.size() & 1) res.push_back(0);
            Bytes j{0xFF, 0xD8, 0xFF, 0xED};
            put16(j, static_cast<std::uint32_t>(2 + 14 + res.size()));
            put_str(j, std::string("Photoshop 3.0\0", 14));
            j.insert(j.end(), res.begin(), res.end());
            const Bytes base = jpeg_with_exif(exif_tiff());
            j.insert(j.end(), base.begin() + 2, base.end()); // then the frame header and EXIF
            const auto m = read_photo_metadata(j);
            require(m.width == 4000 && m.camera_make == "ACME", "EXIF and size still read next to IPTC");
            require(m.title == "Harbour at dusk" && m.creator == "A. Photographer" && m.copyright == "(c) 2026 A. Photographer", "IPTC text");
            require(m.caption == "Line one line two", "control characters become spaces and trailing ones go: '" + m.caption + "'");
            require(m.keywords == std::vector<std::string>{"harbour", "caf\xC3\xA9", "caf\xC3\xA9"}, "UTF-8 kept, Latin-1 converted");
            for (std::size_t n = 0; n <= j.size(); ++n) (void)read_photo_metadata(std::span<const std::uint8_t>(j.data(), n));
            std::mt19937 rng(4242);
            for (int i = 0; i < 20000; ++i) {
                Bytes c = j;
                for (int k = 0, flips = 1 + static_cast<int>(rng() % 6); k < flips; ++k) c[rng() % c.size()] = static_cast<std::uint8_t>(rng());
                const auto r = read_photo_metadata(c);
                require(r.keywords.size() <= kMaxIptcKeywords && r.caption.size() <= kMaxIptcTextBytes * 2, "bounded output");
            }
            Bytes many;
            for (int i = 0; i < 100; ++i) { many.push_back(0x1C); many.push_back(2); many.push_back(25); put16(many, 3); put_str(many, "kwd"); }
            Bytes res2; put_str(res2, "8BIM"); put16(res2, 0x0404); res2.push_back(0); res2.push_back(0); put32(res2, static_cast<std::uint32_t>(many.size())); res2.insert(res2.end(), many.begin(), many.end());
            Bytes j2{0xFF, 0xD8, 0xFF, 0xED}; put16(j2, static_cast<std::uint32_t>(2 + 14 + res2.size())); put_str(j2, std::string("Photoshop 3.0\0", 14)); j2.insert(j2.end(), res2.begin(), res2.end()); j2.insert(j2.end(), base.begin() + 2, base.end());
            require(read_photo_metadata(j2).keywords.size() == kMaxIptcKeywords, "keywords are capped");
        }
        // IPTC inside a TIFF (tag 0x83BB, raw IIM records).
        {
            Bytes iim;
            const auto ds = [&](std::uint8_t set, const std::string& text) { iim.push_back(0x1C); iim.push_back(2); iim.push_back(set); put16(iim, static_cast<std::uint32_t>(text.size())); put_str(iim, text); };
            ds(80, "T. Shooter"); ds(25, "tiff"); ds(25, "scan");
            Bytes t;
            put_str(t, "MM"); put16(t, 42); put32(t, 8);
            // IFD0 at 8: width, height, IPTC (UNDEFINED x n) -> 2 + 3*12 + 4 = 42, data from 50.
            put_ifd(t, {{0x0100, 3, 1, 64}, {0x0101, 3, 1, 48}, {0x83BB, 7, static_cast<std::uint32_t>(iim.size()), 50}});
            t.insert(t.end(), iim.begin(), iim.end());
            const auto m = read_photo_metadata(t);
            require(m.width == 64 && m.height == 48 && m.creator == "T. Shooter" && m.keywords == std::vector<std::string>{"tiff", "scan"}, "TIFF IPTC");
            for (std::size_t n = 0; n <= t.size(); ++n) (void)read_photo_metadata(std::span<const std::uint8_t>(t.data(), n));
        }
        // Camera raw containers that are not plain TIFF.
        {
            const Bytes base = jpeg_with_exif(exif_tiff(), 1600, 1200);
            Bytes raf(160, 0);
            std::memcpy(raf.data(), "FUJIFILMCCD-RAW 0201", 20);
            const auto be = [&](std::size_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) raf[at + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i)); };
            be(84, 160); be(88, static_cast<std::uint32_t>(base.size()));
            raf.insert(raf.end(), base.begin(), base.end());
            const auto m = read_photo_metadata(raf);
            require(m.format == PhotoFormat::raw && std::string(to_string(m.format)) == "raw" && m.width == 1600 && m.height == 1200 && m.camera_make == "ACME" && m.iso == 400u, "RAF: size and EXIF from the preview");
            require(!m.diagnostics.empty(), "and the caveat is reported");
            require(raf_embedded_jpeg(raf).size() == base.size() && raf_embedded_jpeg(Bytes(10, 0)).empty(), "preview span");
            be(88, 1u << 30);
            require(raf_embedded_jpeg(raf).empty() && !read_photo_metadata(raf).diagnostics.empty(), "an out-of-range preview is reported");
            for (std::size_t n = 0; n <= raf.size(); n += 7) (void)read_photo_metadata(std::span<const std::uint8_t>(raf.data(), n));
            // ORF: little-endian TIFF with magic 0x4F52 and a Make tag.
            const Bytes orf{'I', 'I', 'R', 'O', 8, 0, 0, 0, 1, 0, 0x0F, 0x01, 2, 0, 4, 0, 0, 0, 'O', 'L', 'Y', 0, 0, 0, 0, 0};
            const auto o = read_photo_metadata(orf);
            require(o.format == PhotoFormat::raw && o.camera_make == "OLY", "ORF: camera from IFD0");
            const Bytes rw2{'I', 'I', 0x55, 0, 8, 0, 0, 0, 1, 0, 0x0F, 0x01, 2, 0, 4, 0, 0, 0, 'P', 'A', 'N', 0, 0, 0, 0, 0};
            require(read_photo_metadata(rw2).camera_make == "PAN" && sniff_format(rw2) == PhotoFormat::raw, "RW2 likewise");
            std::mt19937 rng(77);
            for (int i = 0; i < 5000; ++i) { Bytes c = raf; c[rng() % c.size()] = static_cast<std::uint8_t>(rng()); (void)read_photo_metadata(c); }
        }
        // eXIf in PNG and IPTC in PSD.
        {
            const Bytes tiff = exif_tiff();
            Bytes png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
            put32(png, 13); put_str(png, "IHDR"); put32(png, 640); put32(png, 480); png.insert(png.end(), {8, 6, 0, 0, 0}); put32(png, 0);
            put32(png, static_cast<std::uint32_t>(tiff.size())); put_str(png, "eXIf"); png.insert(png.end(), tiff.begin(), tiff.end()); put32(png, 0);
            put32(png, 0); put_str(png, "IDAT"); put32(png, 0);
            const auto m = read_photo_metadata(png);
            require(m.format == PhotoFormat::png && m.width == 640 && m.camera_make == "ACME" && m.iso == 400u && m.orientation == 6, "PNG eXIf chunk");
            for (std::size_t n = 0; n <= png.size(); ++n) (void)read_photo_metadata(std::span<const std::uint8_t>(png.data(), n));
            Bytes iim;
            iim.push_back(0x1C); iim.push_back(2); iim.push_back(80); put16(iim, 4); put_str(iim, "Ansa");
            iim.push_back(0x1C); iim.push_back(2); iim.push_back(25); put16(iim, 3); put_str(iim, "psd");
            Bytes res; put_str(res, "8BIM"); put16(res, 0x0404); res.push_back(0); res.push_back(0); put32(res, static_cast<std::uint32_t>(iim.size())); res.insert(res.end(), iim.begin(), iim.end());
            if (iim.size() & 1) res.push_back(0);
            Bytes psd; put_str(psd, "8BPS"); put16(psd, 1); psd.insert(psd.end(), 6, 0); put16(psd, 3); put32(psd, 30); put32(psd, 40); put16(psd, 8); put16(psd, 3);
            put32(psd, 0); put32(psd, static_cast<std::uint32_t>(res.size())); psd.insert(psd.end(), res.begin(), res.end());
            const auto p = read_photo_metadata(psd);
            require(p.format == PhotoFormat::psd && p.width == 40 && p.height == 30 && p.creator == "Ansa" && p.keywords == std::vector<std::string>{"psd"}, "PSD IPTC resource");
            for (std::size_t n = 0; n <= psd.size(); ++n) (void)read_photo_metadata(std::span<const std::uint8_t>(psd.data(), n));
        }
        std::cout << "image photo metadata tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "image photo metadata test failure: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
