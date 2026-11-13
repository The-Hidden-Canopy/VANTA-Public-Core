#include "vanta/image/photo_metadata.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vanta::image {

namespace {

struct Reader {
    std::span<const std::uint8_t> d;
    bool big{true};

    [[nodiscard]] bool has(std::uint64_t off, std::uint64_t n) const { return off <= d.size() && n <= d.size() - off; }
    [[nodiscard]] std::optional<std::uint32_t> u16(std::uint64_t off) const {
        if (!has(off, 2)) return std::nullopt;
        return big ? (d[off] << 8 | d[off + 1]) : (d[off + 1] << 8 | d[off]);
    }
    [[nodiscard]] std::optional<std::uint32_t> u32(std::uint64_t off) const {
        if (!has(off, 4)) return std::nullopt;
        return big ? (static_cast<std::uint32_t>(d[off]) << 24 | d[off + 1] << 16 | d[off + 2] << 8 | d[off + 3])
                   : (static_cast<std::uint32_t>(d[off + 3]) << 24 | d[off + 2] << 16 | d[off + 1] << 8 | d[off]);
    }
};

std::string clean_text(std::span<const std::uint8_t> bytes) {
    std::string s;
    for (const auto b : bytes) {
        if (b == 0) break;
        s.push_back(b >= 0x20 && b < 0x7F ? static_cast<char>(b) : '?');
        if (s.size() >= 128) break;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

// One IFD entry's value location. Values of up to 4 bytes sit inside the entry.
struct Entry {
    std::uint32_t tag{0}, type{0}, count{0};
    std::uint64_t value_offset{0}; // absolute within the TIFF block
};

constexpr std::uint32_t type_size(std::uint32_t t) {
    switch (t) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: return 4;
    case 5: case 10: case 12: return 8;
    default: return 0;
    }
}

std::vector<Entry> read_ifd(const Reader& r, std::uint64_t ifd, PhotoMetadata& m) {
    std::vector<Entry> out;
    const auto n = r.u16(ifd);
    if (!n) { m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF directory is cut off", std::nullopt, std::nullopt, false}); return out; }
    const std::uint32_t entries = std::min<std::uint32_t>(*n, 512);
    for (std::uint32_t i = 0; i < entries; ++i) {
        const std::uint64_t e = ifd + 2 + std::uint64_t{i} * 12;
        if (!r.has(e, 12)) { m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF directory is cut off", std::nullopt, std::nullopt, false}); break; }
        Entry en;
        en.tag = *r.u16(e);
        en.type = *r.u16(e + 2);
        en.count = *r.u32(e + 4);
        const std::uint64_t size = std::uint64_t{type_size(en.type)} * en.count;
        if (type_size(en.type) == 0) continue;
        if (size <= 4) en.value_offset = e + 8;
        else {
            const auto off = r.u32(e + 8);
            if (!off || !r.has(*off, size)) continue; // value outside the block: skip this field only
            en.value_offset = *off;
        }
        out.push_back(en);
    }
    return out;
}

std::optional<std::string> text_of(const Reader& r, const Entry& e) {
    if (e.type != 2 || e.count == 0 || e.count > 4096) return std::nullopt;
    return clean_text(r.d.subspan(static_cast<std::size_t>(e.value_offset), e.count));
}
std::optional<std::uint32_t> int_of(const Reader& r, const Entry& e) {
    if (e.count < 1) return std::nullopt;
    if (e.type == 3) return r.u16(e.value_offset);
    if (e.type == 4) return r.u32(e.value_offset);
    return std::nullopt;
}
std::optional<ExifRational> rational_of(const Reader& r, const Entry& e) {
    if (e.type != 5 || e.count < 1) return std::nullopt;
    const auto n = r.u32(e.value_offset), d = r.u32(e.value_offset + 4);
    if (!n || !d || *d == 0) return std::nullopt;
    return ExifRational{*n, *d};
}

void read_iim(std::span<const std::uint8_t> iim, PhotoMetadata& m);

// `size_from_ifd` is true for TIFF/DNG files, where the pixel size is in the directory itself: the largest picture among the
// first directory and its SubIFDs (a DNG keeps a small preview in IFD 0 and the raw in a SubIFD) is the photo's size.
void read_exif(std::span<const std::uint8_t> tiff, PhotoMetadata& m, bool size_from_ifd = false) {
    if (tiff.size() < 8) return;
    Reader r{tiff, true};
    if (tiff[0] == 'I' && tiff[1] == 'I') r.big = false;
    else if (!(tiff[0] == 'M' && tiff[1] == 'M')) { m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF byte order mark is invalid", std::nullopt, std::nullopt, false}); return; }
    const auto magic = r.u16(2); // 42 for TIFF; Olympus ORF uses 0x4F52 / 0x5352 and Panasonic RW2 0x0055 with the same directory layout
    if (magic != 42u && magic != 0x4F52u && magic != 0x5352u && magic != 0x55u) { m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF header is invalid", std::nullopt, std::nullopt, false}); return; }
    const auto ifd0 = r.u32(4);
    if (!ifd0) return;
    std::optional<std::uint32_t> exif_ifd;
    std::vector<std::uint32_t> sub_ifds;
    std::uint64_t best_area = 0;
    const auto consider = [&](const std::vector<Entry>& entries) {
        std::optional<std::uint32_t> w, h;
        for (const Entry& e : entries) {
            if (e.tag == 0x0100) w = int_of(r, e);
            else if (e.tag == 0x0101) h = int_of(r, e);
        }
        if (w && h && std::uint64_t{*w} * *h > best_area) { best_area = std::uint64_t{*w} * *h; m.width = *w; m.height = *h; }
    };
    const auto ifd0_entries = read_ifd(r, *ifd0, m);
    if (size_from_ifd) consider(ifd0_entries);
    for (const Entry& e : ifd0_entries) {
        switch (e.tag) {
        case 0x014A:
            if (size_from_ifd && (e.type == 4 || e.type == 13)) for (std::uint32_t i = 0; i < std::min<std::uint32_t>(e.count, 8); ++i) if (const auto o = r.u32(e.value_offset + std::uint64_t{i} * 4)) sub_ifds.push_back(*o);
            break;
        case 0x010F: if (auto s = text_of(r, e)) m.camera_make = *s; break;
        case 0x0110: if (auto s = text_of(r, e)) m.camera_model = *s; break;
        case 0x0112: if (auto v = int_of(r, e); v && *v >= 1 && *v <= 8) m.orientation = static_cast<std::uint8_t>(*v); break;
        case 0x0132: if (m.capture_time.empty()) if (auto s = text_of(r, e)) m.capture_time = *s; break;
        case 0x8769: exif_ifd = int_of(r, e); break;
        case 0x83BB: // IPTC-NAA in a TIFF: raw IIM records (type LONG/UNDEFINED/BYTE; count is in units of that type)
            if (size_from_ifd && (e.type == 1 || e.type == 4 || e.type == 7)) {
                const std::uint64_t bytes = std::uint64_t{type_size(e.type)} * e.count;
                if (bytes <= (1u << 20) && r.has(e.value_offset, bytes)) read_iim(tiff.subspan(static_cast<std::size_t>(e.value_offset), static_cast<std::size_t>(bytes)), m);
            }
            break;
        default: break;
        }
    }
    for (const auto sub : sub_ifds) consider(read_ifd(r, sub, m));
    if (!exif_ifd) return;
    for (const Entry& e : read_ifd(r, *exif_ifd, m)) {
        switch (e.tag) {
        case 0x9003: if (auto s = text_of(r, e)) m.capture_time = *s; break;
        case 0x829A: m.exposure_time = rational_of(r, e); break;
        case 0x829D: m.f_number = rational_of(r, e); break;
        case 0x920A: m.focal_length_mm = rational_of(r, e); break;
        case 0x9204: // SRATIONAL: signed numerator and denominator
            if (e.type == 10 && e.count >= 1) {
                const auto n = r.u32(e.value_offset), d = r.u32(e.value_offset + 4);
                if (n && d && *d != 0) {
                    const double ev = static_cast<double>(static_cast<std::int32_t>(*n)) / static_cast<double>(static_cast<std::int32_t>(*d));
                    if (ev >= -32.0 && ev <= 32.0) m.exposure_bias_mev = static_cast<std::int32_t>(std::lround(ev * 1000.0));
                }
            }
            break;
        case 0x8827: m.iso = int_of(r, e); break;
        case 0xA434: if (auto s = text_of(r, e)) m.lens_model = *s; break;
        default: break;
        }
    }
}

// Text from an IPTC dataset: UTF-8 if it is valid UTF-8, otherwise Latin-1 converted; control characters become spaces.
std::string iptc_text(std::span<const std::uint8_t> bytes) {
    if (bytes.size() > kMaxIptcTextBytes) bytes = bytes.first(kMaxIptcTextBytes);
    bool utf8 = true;
    for (std::size_t i = 0; i < bytes.size() && utf8;) {
        const std::uint8_t b = bytes[i];
        const std::size_t n = b < 0x80 ? 1 : (b >= 0xC2 && b <= 0xDF) ? 2 : (b >= 0xE0 && b <= 0xEF) ? 3 : (b >= 0xF0 && b <= 0xF4) ? 4 : 0;
        if (n == 0 || i + n > bytes.size()) { utf8 = false; break; }
        for (std::size_t k = 1; k < n; ++k) if ((bytes[i + k] & 0xC0) != 0x80) utf8 = false;
        i += n;
    }
    std::string s;
    for (const std::uint8_t b : bytes) {
        if (b < 0x20 || b == 0x7F) s.push_back(' ');
        else if (b < 0x80 || utf8) s.push_back(static_cast<char>(b));
        else { s.push_back(static_cast<char>(0xC0 | b >> 6)); s.push_back(static_cast<char>(0x80 | (b & 0x3F))); }
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

// IPTC-IIM records (0x1C, record, dataset, length, data): the text fields of record 2.
void read_iim(std::span<const std::uint8_t> iim, PhotoMetadata& m) {
        std::size_t i = 0;
        for (int n = 0; n < 4096 && i + 5 <= iim.size() && iim[i] == 0x1C; ++n) {
            const std::uint8_t record = iim[i + 1], dataset = iim[i + 2];
            std::size_t len = static_cast<std::size_t>(iim[i + 3]) << 8 | iim[i + 4];
            std::size_t data = i + 5;
            if (len & 0x8000) { // extended length: the low bits say how many length bytes follow
                const std::size_t nb = len & 0x7FFF;
                if (nb == 0 || nb > 4 || data + nb > iim.size()) break;
                len = 0;
                for (std::size_t k = 0; k < nb; ++k) len = len << 8 | iim[data + k];
                data += nb;
            }
            if (len > iim.size() - data) break;
            if (record == 2) {
                const auto text = [&] { return iptc_text(iim.subspan(data, len)); };
                switch (dataset) {
                case 5: if (m.title.empty()) m.title = text(); break;
                case 25: if (m.keywords.size() < kMaxIptcKeywords) { auto k = text(); if (!k.empty() && k.size() <= 64) m.keywords.push_back(std::move(k)); } break;
                case 80: if (m.creator.empty()) m.creator = text(); break;
                case 116: if (m.copyright.empty()) m.copyright = text(); break;
                case 120: if (m.caption.empty()) m.caption = text(); break;
                default: break;
                }
            }
            i = data + len;
        }
}

// A Photoshop image resource block (APP13): "8BIM" resources, id 0x0404 holds the IPTC-IIM records.
void read_iptc(std::span<const std::uint8_t> d, PhotoMetadata& m) {
    std::uint64_t pos = 0;
    for (int guard = 0; guard < 256 && pos + 12 <= d.size(); ++guard) {
        if (std::memcmp(&d[pos], "8BIM", 4) != 0) break;
        const std::uint32_t id = static_cast<std::uint32_t>(d[pos + 4]) << 8 | d[pos + 5];
        std::uint64_t at = pos + 6;
        const std::uint64_t name_len = d[at];
        at += 1 + name_len;
        if (at % 2) ++at; // the Pascal name is padded to even length
        if (at + 4 > d.size()) break;
        const std::uint64_t size = static_cast<std::uint64_t>(d[at]) << 24 | static_cast<std::uint64_t>(d[at + 1]) << 16 | static_cast<std::uint64_t>(d[at + 2]) << 8 | d[at + 3];
        at += 4;
        if (size > d.size() - at) break;
        if (id == 0x0404) read_iim(d.subspan(static_cast<std::size_t>(at), static_cast<std::size_t>(size)), m);
        pos = at + size + (size & 1);
    }
}

void read_jpeg(std::span<const std::uint8_t> d, PhotoMetadata& m) {
    std::uint64_t pos = 2;
    bool have_size = false, have_exif = false;
    for (int guard = 0; guard < 4096 && pos + 4 <= d.size(); ++guard) {
        if (d[pos] != 0xFF) { ++pos; continue; }
        const std::uint8_t marker = d[pos + 1];
        if (marker == 0xFF) { ++pos; continue; }
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) { pos += 2; continue; }
        if (marker == 0xD9 || marker == 0xDA) break; // end of image / start of scan: headers are done
        const std::uint64_t len = static_cast<std::uint64_t>(d[pos + 2]) << 8 | d[pos + 3];
        if (len < 2) break;
        const std::uint64_t body = pos + 4, body_len = len - 2;
        if (body > d.size()) break;
        const std::uint64_t avail = std::min<std::uint64_t>(body_len, d.size() - body);
        if ((marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 && marker != 0xC8 && marker != 0xCC && !have_size && avail >= 5) {
            m.height = static_cast<std::uint32_t>(d[body + 1]) << 8 | d[body + 2];
            m.width = static_cast<std::uint32_t>(d[body + 3]) << 8 | d[body + 4];
            have_size = true;
        } else if (marker == 0xED && avail > 14 && std::memcmp(&d[body], "Photoshop 3.0\0", 14) == 0) {
            read_iptc(d.subspan(static_cast<std::size_t>(body + 14), static_cast<std::size_t>(avail - 14)), m);
        } else if (marker == 0xE1 && !have_exif && avail >= 6 && std::memcmp(&d[body], "Exif\0\0", 6) == 0) {
            have_exif = true;
            if (avail < body_len) m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF segment is cut off", std::nullopt, std::nullopt, false});
            read_exif(d.subspan(static_cast<std::size_t>(body + 6), static_cast<std::size_t>(avail - 6)), m);
        }
        pos = body + body_len;
    }
    if (!have_size) m.diagnostics.push_back({FailureClass::corrupt_source, "JPEG size header not found", std::nullopt, std::nullopt, false});
}

void read_webp(std::span<const std::uint8_t> d, PhotoMetadata& m) {
    const auto le = [&](std::uint64_t o, int n) { std::uint32_t v = 0; for (int i = n - 1; i >= 0; --i) v = v << 8 | d[o + static_cast<std::uint64_t>(i)]; return v; };
    std::uint64_t pos = 12;
    bool have_size = false;
    for (int guard = 0; guard < 4096 && pos + 8 <= d.size(); ++guard) {
        const std::uint64_t size = le(pos + 4, 4), body = pos + 8;
        const std::uint64_t avail = std::min<std::uint64_t>(size, d.size() - body);
        const auto tag = [&](const char* t) { return std::memcmp(&d[pos], t, 4) == 0; };
        if (!have_size && tag("VP8X") && avail >= 10) { m.width = le(body + 4, 3) + 1; m.height = le(body + 7, 3) + 1; have_size = true; }
        else if (!have_size && tag("VP8 ") && avail >= 10 && d[body + 3] == 0x9D && d[body + 4] == 0x01 && d[body + 5] == 0x2A) { m.width = le(body + 6, 2) & 0x3FFF; m.height = le(body + 8, 2) & 0x3FFF; have_size = true; }
        else if (!have_size && tag("VP8L") && avail >= 5 && d[body] == 0x2F) { const std::uint32_t bits = le(body + 1, 4); m.width = (bits & 0x3FFF) + 1; m.height = ((bits >> 14) & 0x3FFF) + 1; have_size = true; }
        else if (tag("EXIF") && avail >= 8) {
            if (avail < size) m.diagnostics.push_back({FailureClass::corrupt_source, "EXIF chunk is cut off", std::nullopt, std::nullopt, false});
            const bool prefixed = avail >= 14 && std::memcmp(&d[body], "Exif\0\0", 6) == 0;
            const std::uint64_t skip = prefixed ? 6 : 0;
            read_exif(d.subspan(static_cast<std::size_t>(body + skip), static_cast<std::size_t>(avail - skip)), m);
        }
        pos = body + size + (size & 1);
    }
    if (!have_size) m.diagnostics.push_back({FailureClass::corrupt_source, "WebP size header not found", std::nullopt, std::nullopt, false});
}

std::uint32_t be32(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

} // namespace

std::span<const std::uint8_t> raf_embedded_jpeg(std::span<const std::uint8_t> f) noexcept {
    if (f.size() < 92 || std::memcmp(f.data(), "FUJIFILMCCD-RAW", 15) != 0) return {};
    const std::uint64_t off = be32(f.data() + 84), len = be32(f.data() + 88);
    if (len < 4 || off > f.size() || len > f.size() - off) return {};
    const auto jpeg = f.subspan(static_cast<std::size_t>(off), static_cast<std::size_t>(len));
    return jpeg[0] == 0xFF && jpeg[1] == 0xD8 ? jpeg : std::span<const std::uint8_t>{};
}

const char* to_string(PhotoFormat f) noexcept {
    switch (f) {
    case PhotoFormat::jpeg: return "jpeg";
    case PhotoFormat::png: return "png";
    case PhotoFormat::tiff: return "tiff";
    case PhotoFormat::psd: return "psd";
    case PhotoFormat::bmp: return "bmp";
    case PhotoFormat::webp: return "webp";
    case PhotoFormat::gif: return "gif";
    case PhotoFormat::raw: return "raw";
    case PhotoFormat::unknown: break;
    }
    return "unknown";
}

PhotoFormat sniff_format(std::span<const std::uint8_t> h) noexcept {
    const auto is = [&](std::size_t off, const char* s, std::size_t n) { return h.size() >= off + n && std::memcmp(h.data() + off, s, n) == 0; };
    if (h.size() >= 3 && h[0] == 0xFF && h[1] == 0xD8 && h[2] == 0xFF) return PhotoFormat::jpeg;
    if (is(0, "\x89PNG\r\n\x1A\n", 8)) return PhotoFormat::png;
    if (is(0, "II*\0", 4) || is(0, "MM\0*", 4)) return PhotoFormat::tiff;
    if (is(0, "8BPS", 4)) return PhotoFormat::psd;
    if (is(0, "BM", 2) && h.size() >= 14) return PhotoFormat::bmp;
    if (is(0, "RIFF", 4) && is(8, "WEBP", 4)) return PhotoFormat::webp;
    if (is(0, "IIRO", 4) || is(0, "IIRS", 4) || is(0, "II\x55\0", 4) || is(0, "FUJIFILMCCD-RAW", 15)) return PhotoFormat::raw;
    if (is(0, "GIF87a", 6) || is(0, "GIF89a", 6)) return PhotoFormat::gif;
    return PhotoFormat::unknown;
}

PhotoMetadata read_photo_metadata(std::span<const std::uint8_t> file) {
    PhotoMetadata m;
    if (file.size() > kMaxMetadataBytes) file = file.first(kMaxMetadataBytes);
    m.format = sniff_format(file);
    switch (m.format) {
    case PhotoFormat::jpeg: read_jpeg(file, m); break;
    case PhotoFormat::png:
        if (file.size() >= 24 && std::memcmp(file.data() + 12, "IHDR", 4) == 0) { m.width = be32(file.data() + 16); m.height = be32(file.data() + 20); }
        else m.diagnostics.push_back({FailureClass::corrupt_source, "PNG header is cut off", std::nullopt, std::nullopt, false});
        // An eXIf chunk (before the first IDAT) holds a TIFF block with the same fields as JPEG EXIF.
        for (std::uint64_t pos = 8, guard = 0; guard < 256 && pos + 12 <= file.size(); ++guard) {
            const std::uint64_t len = be32(file.data() + pos);
            const std::uint64_t body = pos + 8;
            if (std::memcmp(file.data() + pos + 4, "IDAT", 4) == 0 || std::memcmp(file.data() + pos + 4, "IEND", 4) == 0) break;
            if (std::memcmp(file.data() + pos + 4, "eXIf", 4) == 0 && len >= 8 && len <= file.size() - body) { read_exif(file.subspan(static_cast<std::size_t>(body), static_cast<std::size_t>(len)), m); break; }
            if (len > file.size() - body) break;
            pos = body + len + 4;
        }
        break;
    case PhotoFormat::psd:
        if (file.size() >= 22) {
            m.height = be32(file.data() + 14); m.width = be32(file.data() + 18);
            // After the 26-byte header: colour mode data (length-prefixed), then the image resources, which may hold IPTC.
            if (file.size() >= 34) {
                const std::uint64_t cm = be32(file.data() + 26);
                const std::uint64_t rs = 30 + cm;
                if (rs + 4 <= file.size()) {
                    const std::uint64_t rlen = be32(file.data() + rs);
                    const std::uint64_t avail = std::min<std::uint64_t>(rlen, file.size() - rs - 4);
                    read_iptc(file.subspan(static_cast<std::size_t>(rs + 4), static_cast<std::size_t>(avail)), m);
                }
            }
        }
        else m.diagnostics.push_back({FailureClass::corrupt_source, "PSD header is cut off", std::nullopt, std::nullopt, false});
        break;
    case PhotoFormat::bmp:
        if (file.size() >= 26) {
            const auto le32 = [&](std::size_t o) { return static_cast<std::uint32_t>(file[o]) | file[o + 1] << 8 | file[o + 2] << 16 | static_cast<std::uint32_t>(file[o + 3]) << 24; };
            m.width = le32(18);
            const std::int32_t h = static_cast<std::int32_t>(le32(22));
            m.height = h < 0 ? static_cast<std::uint32_t>(-static_cast<std::int64_t>(h)) : static_cast<std::uint32_t>(h);
        }
        break;
    case PhotoFormat::gif:
        if (file.size() >= 10) { m.width = file[6] | file[7] << 8; m.height = file[8] | file[9] << 8; }
        break;
    case PhotoFormat::tiff:
        read_exif(file, m, true);
        if (m.width == 0 || m.height == 0) m.diagnostics.push_back({FailureClass::corrupt_source, "TIFF size not found", std::nullopt, std::nullopt, false});
        break;
    case PhotoFormat::webp: read_webp(file, m); break;
    case PhotoFormat::raw:
        if (file.size() >= 15 && std::memcmp(file.data(), "FUJIFILM", 8) == 0) {
            const auto jpeg = raf_embedded_jpeg(file);
            if (jpeg.empty()) m.diagnostics.push_back({FailureClass::corrupt_source, "RAF preview not found", std::nullopt, std::nullopt, false});
            else { read_jpeg(jpeg, m); m.diagnostics.push_back({FailureClass::unsupported_feature, "RAF size and EXIF come from the embedded preview", std::nullopt, std::nullopt, false}); }
        } else {
            read_exif(file, m, true); // ORF / RW2: the IFD0 fields it has (camera, time; sizes where present)
            if (m.width == 0 || m.height == 0) m.diagnostics.push_back({FailureClass::unsupported_feature, "raw size is not stored in a standard tag for this format", std::nullopt, std::nullopt, false});
        }
        break;
    case PhotoFormat::unknown: break;
    }
    return m;
}

} // namespace vanta::image
