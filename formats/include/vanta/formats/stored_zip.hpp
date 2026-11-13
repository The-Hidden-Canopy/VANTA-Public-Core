#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::formats {

// Bounded classic ZIP reader for stored (uncompressed) members only.
// The caller owns the bytes and must keep them alive and unchanged while this
// object or its copies are used. No filesystem access or extraction is performed.
// CRC-32 detects accidental corruption; it is not authentication.

struct ArchiveLimits {
    std::size_t max_entries{4096};
    std::uint64_t max_entry_bytes{128ULL * 1024 * 1024};
    std::uint64_t max_total_bytes{256ULL * 1024 * 1024};
};

struct ZipEntry {
    std::string name{};
    std::uint16_t method{0};
    std::uint16_t flags{0};
    std::uint64_t compressed{0};
    std::uint64_t size{0};
    std::uint32_t crc{0};
    std::uint32_t mode{0};  // unix permission bits from the external attributes, 0 if absent
    std::uint64_t local_offset{0};
};

[[nodiscard]] std::uint32_t crc32_bytes(const void* data, std::size_t n) noexcept;

class StoredZipArchive {
public:
    [[nodiscard]] static std::optional<StoredZipArchive> open(std::span<const std::uint8_t> bytes, const ArchiveLimits& limits, std::string& error);
    [[nodiscard]] const std::vector<ZipEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] const ZipEntry* find(const std::string& name) const noexcept;
    // Copies one stored member, verifying local metadata, size and CRC-32.
    [[nodiscard]] std::optional<std::string> read(const std::string& name, std::string& error) const;

private:
    std::span<const std::uint8_t> data_{};
    std::uint64_t directory_offset_{0};
    std::vector<ZipEntry> entries_{};
    std::map<std::string, std::size_t> index_{};
};

}  // namespace vanta::formats
