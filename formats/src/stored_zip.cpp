#include "vanta/formats/stored_zip.hpp"

#include <array>
#include <cstring>
#include <type_traits>

namespace vanta::formats {

std::uint32_t crc32_bytes(const void* data, std::size_t n) noexcept {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1U) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            values[i] = c;
        }
        return values;
    }();
    std::uint32_t c = 0xFFFFFFFFU;
    const auto* p = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFFU] ^ (c >> 8);
    return c ^ 0xFFFFFFFFU;
}

namespace {
template <class T> bool rd(std::span<const std::uint8_t> d, std::uint64_t at, T& v) {
    if (at > d.size() || sizeof(T) > d.size() - at) return false;
    static_assert(std::is_unsigned_v<T>);
    v = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        v = static_cast<T>(v | (static_cast<T>(d[static_cast<std::size_t>(at) + i]) << (8U * i)));
    return true;
}

bool safe_name(const std::string& n) {
    if (n.empty() || n.size() > 512 || n.front() == '/' || n.find('\\') != std::string::npos || n.find('\0') != std::string::npos || n.find(':') != std::string::npos) return false;
    std::size_t i = 0;
    while (i <= n.size()) {
        const std::size_t j = n.find('/', i);
        const std::string seg = n.substr(i, j == std::string::npos ? std::string::npos : j - i);
        if (seg == ".." || seg == "." || (seg.empty() && j != std::string::npos)) return false;
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return true;
}
}  // namespace

std::optional<StoredZipArchive> StoredZipArchive::open(std::span<const std::uint8_t> bytes, const ArchiveLimits& lim, std::string& error) {
    error.clear();
    if (bytes.size() < 22) { error = "not a ZIP archive"; return std::nullopt; }
    std::uint64_t eocd = ~0ULL;
    const std::uint64_t lo = bytes.size() > 65557 ? bytes.size() - 65557 : 0;
    for (std::uint64_t i = bytes.size() - 22 + 1; i-- > lo;) {
        std::uint32_t sig = 0;
        std::uint16_t comment = 0;
        if (rd(bytes, i, sig) && sig == 0x06054b50U && rd(bytes, i + 20, comment) &&
            i + 22ULL + comment == bytes.size()) { eocd = i; break; }
    }
    if (eocd == ~0ULL) { error = "no end-of-central-directory record"; return std::nullopt; }
    std::uint16_t n = 0, disk = 0, cd_disk = 0;
    std::uint32_t cd_size = 0, cd_off = 0;
    if (!rd(bytes, eocd + 4, disk) || !rd(bytes, eocd + 6, cd_disk) || !rd(bytes, eocd + 10, n) || !rd(bytes, eocd + 12, cd_size) || !rd(bytes, eocd + 16, cd_off)) { error = "truncated end record"; return std::nullopt; }
    std::uint16_t on_disk = 0;
    if (!rd(bytes, eocd + 8, on_disk) || on_disk != n) { error = "inconsistent disk entry count"; return std::nullopt; }
    if (disk != 0 || cd_disk != 0) { error = "multi-disk archives are not supported"; return std::nullopt; }
    if (n == 0xFFFF || cd_size == 0xFFFFFFFFU || cd_off == 0xFFFFFFFFU) { error = "ZIP64 archives are not supported"; return std::nullopt; }
    if (n > lim.max_entries) { error = "entry count exceeds the limit"; return std::nullopt; }
    if (static_cast<std::uint64_t>(cd_off) + cd_size != eocd) { error = "central directory is out of bounds"; return std::nullopt; }
    StoredZipArchive z;
    z.data_ = bytes;
    z.directory_offset_ = cd_off;
    std::uint64_t at = cd_off, total = 0;
    for (std::uint16_t e = 0; e < n; ++e) {
        std::uint32_t sig = 0, csize = 0, usize = 0, crc = 0, lho = 0, ext = 0;
        std::uint16_t flags = 0, method = 0, nlen = 0, xlen = 0, clen = 0, made = 0;
        if (!rd(bytes, at, sig) || sig != 0x02014b50U) { error = "bad central directory entry"; return std::nullopt; }
        if (!rd(bytes, at + 4, made) || !rd(bytes, at + 8, flags) || !rd(bytes, at + 10, method) || !rd(bytes, at + 16, crc) || !rd(bytes, at + 20, csize) || !rd(bytes, at + 24, usize) ||
            !rd(bytes, at + 28, nlen) || !rd(bytes, at + 30, xlen) || !rd(bytes, at + 32, clen) || !rd(bytes, at + 38, ext) || !rd(bytes, at + 42, lho)) { error = "truncated central directory"; return std::nullopt; }
        if (at + 46ULL + nlen > bytes.size()) { error = "entry name is out of bounds"; return std::nullopt; }
        ZipEntry ze;
        ze.name.assign(reinterpret_cast<const char*>(bytes.data() + at + 46), nlen);
        at += 46ULL + nlen + xlen + clen;
        if (at > cd_off + static_cast<std::uint64_t>(cd_size)) { error = "central directory entry overruns the directory"; return std::nullopt; }

        if (!safe_name(ze.name)) { error = "unsafe entry name '" + ze.name + "'"; return std::nullopt; }
        if (flags & ~0x0800U) { error = "unsupported flags on entry '" + ze.name + "'"; return std::nullopt; }
        if (method != 0) { error = "entry '" + ze.name + "' uses unsupported compression method " + std::to_string(method); return std::nullopt; }
        std::uint16_t start_disk = 0;
        if (!rd(bytes, at - (46ULL + nlen + xlen + clen) + 34, start_disk) || start_disk != 0) {
            error = "entry starts on another disk"; return std::nullopt;
        }
        if (csize == 0xFFFFFFFFU || usize == 0xFFFFFFFFU || lho == 0xFFFFFFFFU) { error = "ZIP64 entry '" + ze.name + "'"; return std::nullopt; }
        if (csize != usize) { error = "stored entry '" + ze.name + "' has mismatched sizes"; return std::nullopt; }
        if (usize > lim.max_entry_bytes) { error = "entry '" + ze.name + "' exceeds the per-entry size limit"; return std::nullopt; }
        total += usize;
        if (total > lim.max_total_bytes) { error = "archive expands beyond the total size limit"; return std::nullopt; }
        ze.method = method;
        ze.flags = flags;
        ze.compressed = csize;
        ze.size = usize;
        ze.crc = crc;
        ze.local_offset = lho;
        ze.mode = (made >> 8) == 3 ? (ext >> 16) & 0xFFFFU : 0;
        if (!z.index_.emplace(ze.name, z.entries_.size()).second) { error = "duplicate entry '" + ze.name + "'"; return std::nullopt; }
        z.entries_.push_back(std::move(ze));
    }
    if (at != static_cast<std::uint64_t>(cd_off) + cd_size) {
        error = "central directory size mismatch"; return std::nullopt;
    }
    return z;
}

const ZipEntry* StoredZipArchive::find(const std::string& name) const noexcept {
    const auto it = index_.find(name);
    return it == index_.end() ? nullptr : &entries_[it->second];
}

std::optional<std::string> StoredZipArchive::read(const std::string& name, std::string& error) const {
    error.clear();
    const ZipEntry* e = find(name);
    if (!e) { error = "no such entry '" + name + "'"; return std::nullopt; }
    std::uint32_t lsig = 0;
    std::uint16_t lnl = 0, lxl = 0;
    if (!rd(data_, e->local_offset, lsig) || lsig != 0x04034b50U || !rd(data_, e->local_offset + 26, lnl) || !rd(data_, e->local_offset + 28, lxl)) { error = "bad local header for '" + name + "'"; return std::nullopt; }
    const std::uint64_t start = e->local_offset + 30ULL + lnl + lxl;
    if (start > data_.size() || e->compressed > data_.size() - start) { error = "entry '" + name + "' data is out of bounds"; return std::nullopt; }
    std::uint16_t flags = 0, method = 0;
    std::uint32_t crc = 0, compressed = 0, size = 0;
    if (!rd(data_, e->local_offset + 6, flags) || !rd(data_, e->local_offset + 8, method) ||
        !rd(data_, e->local_offset + 14, crc) || !rd(data_, e->local_offset + 18, compressed) ||
        !rd(data_, e->local_offset + 22, size) || (flags & ~0x0800U) != 0 ||
        flags != e->flags || method != 0 || crc != e->crc || compressed != e->compressed || size != e->size ||
        lnl != name.size() || start > directory_offset_ || e->compressed > directory_offset_ - start ||
        std::memcmp(data_.data() + e->local_offset + 30, name.data(), lnl) != 0) {
        error = "local header disagrees with the directory"; return std::nullopt;
    }
    std::string out(reinterpret_cast<const char*>(data_.data() + start), static_cast<std::size_t>(e->compressed));
    if (out.size() != e->size) { error = "entry '" + name + "' decoded to " + std::to_string(out.size()) + " bytes, the directory says " + std::to_string(e->size); return std::nullopt; }
    if (crc32_bytes(out.data(), out.size()) != e->crc) { error = "entry '" + name + "' fails its CRC-32 check"; return std::nullopt; }
    return out;
}

}  // namespace vanta::formats
