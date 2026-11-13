// Portions derived from The Hidden Canopy LLC, VANTA_Engine.
// Source: https://github.com/The-Hidden-Canopy/VANTA_Engine
// Public-core copy licensed under Apache-2.0; see LICENSE. Original attribution retained.
#include "vanta/audio/bwf_metadata.hpp"

#include <limits>
#include <string_view>
#include <utility>

namespace vanta::audio::production {
namespace {

void write_le16(std::vector<std::byte>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void write_le32(std::vector<std::byte>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
}

void write_le32_at(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::byte>(value & 0xFFU);
    bytes[offset + 1U] = static_cast<std::byte>((value >> 8U) & 0xFFU);
    bytes[offset + 2U] = static_cast<std::byte>((value >> 16U) & 0xFFU);
    bytes[offset + 3U] = static_cast<std::byte>((value >> 24U) & 0xFFU);
}

[[nodiscard]] std::uint32_t read_le32(std::span<const std::byte> bytes, std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[offset])) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[offset + 1U])) << 8U) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[offset + 2U])) << 16U) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[offset + 3U])) << 24U);
}

void write_text(std::vector<std::byte>& bytes, const char* text) {
    while (*text != '\0') bytes.push_back(static_cast<std::byte>(*text++));
}

void write_fixed_text(std::vector<std::byte>& bytes, std::string_view text, std::size_t width) {
    for (std::size_t index = 0U; index < width; ++index) {
        bytes.push_back(index < text.size() ? static_cast<std::byte>(text[index]) : std::byte{0});
    }
}

[[nodiscard]] bool chunk_id(std::span<const std::byte> bytes, std::size_t offset, char a, char b, char c,
                            char d) noexcept {
    return std::to_integer<unsigned char>(bytes[offset]) == static_cast<unsigned char>(a) &&
           std::to_integer<unsigned char>(bytes[offset + 1U]) == static_cast<unsigned char>(b) &&
           std::to_integer<unsigned char>(bytes[offset + 2U]) == static_cast<unsigned char>(c) &&
           std::to_integer<unsigned char>(bytes[offset + 3U]) == static_cast<unsigned char>(d);
}

struct BwfChunk {
    std::size_t payload_offset{0U};
    std::size_t payload_size{0U};
};

[[nodiscard]] std::optional<BwfChunk> find_bwf_chunk(std::span<const std::byte> wav, bool require_data,
                                                     std::string& diagnostic) {
    if (wav.size() < 12U || !chunk_id(wav, 0U, 'R', 'I', 'F', 'F') || !chunk_id(wav, 8U, 'W', 'A', 'V', 'E') ||
        static_cast<std::uint64_t>(read_le32(wav, 4U)) + 8U != wav.size()) {
        diagnostic = "BWF input must be an exact RIFF/WAVE artifact";
        return std::nullopt;
    }
    std::size_t offset = 12U;
    std::optional<BwfChunk> found;
    bool saw_data = false;
    while (offset < wav.size()) {
        if (wav.size() - offset < 8U) {
            diagnostic = "BWF chunk header is truncated";
            return std::nullopt;
        }
        const std::uint32_t chunk_size = read_le32(wav, offset + 4U);
        const std::uint64_t payload_end = static_cast<std::uint64_t>(offset) + 8U + chunk_size;
        const std::uint64_t padded_end = payload_end + (chunk_size & 1U);
        if (padded_end > wav.size()) {
            diagnostic = "BWF chunk payload is truncated";
            return std::nullopt;
        }
        if (chunk_id(wav, offset, 'b', 'e', 'x', 't')) {
            if (found.has_value()) {
                diagnostic = "BWF contains duplicate bext chunks";
                return std::nullopt;
            }
            found = BwfChunk{offset + 8U, chunk_size};
        } else if (chunk_id(wav, offset, 'd', 'a', 't', 'a')) {
            saw_data = true;
        }
        offset = static_cast<std::size_t>(padded_end);
    }
    if (require_data && !saw_data) {
        diagnostic = "BWF input is missing a data chunk";
        return std::nullopt;
    }
    return found;
}

[[nodiscard]] std::string read_fixed_text(std::span<const std::byte> bytes) {
    std::size_t length = 0U;
    while (length < bytes.size() && bytes[length] != std::byte{0}) ++length;
    std::string result;
    result.reserve(length);
    for (std::size_t index = 0U; index < length; ++index) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(bytes[index])));
    }
    return result;
}

} // namespace

bool BwfMetadata::valid() const noexcept {
    const auto bounded_text = [](const std::string& value, std::size_t width) {
        return value.size() <= width && value.find('\0') == std::string::npos;
    };
    const auto valid_date = [&]() {
        if (origination_date.size() != 10U) return false;
        for (std::size_t index = 0U; index < origination_date.size(); ++index) {
            const bool separator = index == 4U || index == 7U;
            const char value = origination_date[index];
            if (separator ? value != '-' : (value < '0' || value > '9')) return false;
        }
        return true;
    }();
    const auto valid_time = [&]() {
        if (origination_time.size() != 8U) return false;
        for (std::size_t index = 0U; index < origination_time.size(); ++index) {
            const bool separator = index == 2U || index == 5U;
            const char value = origination_time[index];
            if (separator ? value != ':' : (value < '0' || value > '9')) return false;
        }
        return true;
    }();
    return bounded_text(description, 256U) && bounded_text(originator, 32U) &&
           bounded_text(originator_reference, 32U) && bounded_text(origination_date, 10U) &&
           bounded_text(origination_time, 8U) &&
           valid_date && valid_time;
}

BwfExportResult export_bwf(std::span<const std::byte> wav, BwfMetadata metadata) {
    BwfExportResult result{.status = BwfStatus::invalid_wave, .metadata = std::move(metadata)};
    if (!result.metadata.valid()) {
        result.status = BwfStatus::invalid_metadata;
        result.diagnostic = "BWF metadata exceeds fixed fields or has invalid date/time";
        return result;
    }
    std::string diagnostic;
    const auto existing_bext = find_bwf_chunk(wav, true, diagnostic);
    if (existing_bext.has_value() || diagnostic == "BWF contains duplicate bext chunks") {
        result.diagnostic = "BWF input already contains a bext chunk";
        return result;
    }
    if (!diagnostic.empty()) {
        result.diagnostic = std::move(diagnostic);
        return result;
    }
    if (wav.size() > std::numeric_limits<std::uint32_t>::max() - 610U) {
        result.status = BwfStatus::capacity_exhausted;
        result.diagnostic = "BWF artifact exceeds RIFF size bounds";
        return result;
    }
    if (wav.size() < 12U || !chunk_id(wav, 0U, 'R', 'I', 'F', 'F') || !chunk_id(wav, 8U, 'W', 'A', 'V', 'E') ||
        static_cast<std::uint64_t>(read_le32(wav, 4U)) + 8U != wav.size()) {
        result.diagnostic = "BWF input must be an exact RIFF/WAVE artifact";
        return result;
    }
    std::size_t insertion = 0U;
    std::size_t offset = 12U;
    bool saw_data = false;
    while (offset < wav.size()) {
        if (wav.size() - offset < 8U) {
            result.diagnostic = "BWF chunk header is truncated";
            return result;
        }
        const std::uint32_t chunk_size = read_le32(wav, offset + 4U);
        const std::uint64_t payload_end = static_cast<std::uint64_t>(offset) + 8U + chunk_size;
        const std::uint64_t padded_end = payload_end + (chunk_size & 1U);
        if (padded_end > wav.size()) {
            result.diagnostic = "BWF chunk payload is truncated";
            return result;
        }
        if (chunk_id(wav, offset, 'd', 'a', 't', 'a')) {
            insertion = offset;
            saw_data = true;
            break;
        }
        offset = static_cast<std::size_t>(padded_end);
    }
    if (!saw_data) {
        result.diagnostic = "BWF input is missing a data chunk";
        return result;
    }
    constexpr std::uint32_t bext_size = 602U;
    result.wav_bytes.reserve(wav.size() + 8U + bext_size);
    result.wav_bytes.insert(result.wav_bytes.end(), wav.begin(), wav.begin() + static_cast<std::ptrdiff_t>(insertion));
    write_text(result.wav_bytes, "bext");
    write_le32(result.wav_bytes, bext_size);
    write_fixed_text(result.wav_bytes, result.metadata.description, 256U);
    write_fixed_text(result.wav_bytes, result.metadata.originator, 32U);
    write_fixed_text(result.wav_bytes, result.metadata.originator_reference, 32U);
    write_fixed_text(result.wav_bytes, result.metadata.origination_date, 10U);
    write_fixed_text(result.wav_bytes, result.metadata.origination_time, 8U);
    write_le32(result.wav_bytes, static_cast<std::uint32_t>(result.metadata.time_reference & 0xFFFF'FFFFULL));
    write_le32(result.wav_bytes, static_cast<std::uint32_t>(result.metadata.time_reference >> 32U));
    write_le16(result.wav_bytes, 1U);
    result.wav_bytes.insert(result.wav_bytes.end(), 64U, std::byte{0}); // UMID
    result.wav_bytes.insert(result.wav_bytes.end(), 10U, std::byte{0}); // loudness fields
    result.wav_bytes.insert(result.wav_bytes.end(), 180U, std::byte{0}); // reserved
    result.wav_bytes.insert(result.wav_bytes.end(), wav.begin() + static_cast<std::ptrdiff_t>(insertion), wav.end());
    write_le32_at(result.wav_bytes, 4U, static_cast<std::uint32_t>(result.wav_bytes.size() - 8U));
    result.status = BwfStatus::accepted;
    result.diagnostic = "native BWF metadata artifact exported in memory";
    return result;
}

std::optional<BwfMetadata> read_bwf_metadata(std::span<const std::byte> wav, std::string* diagnostic) {
    std::string local_diagnostic;
    const auto chunk = find_bwf_chunk(wav, true, local_diagnostic);
    if (!chunk.has_value()) {
        if (diagnostic != nullptr) *diagnostic = local_diagnostic.empty() ? "BWF bext chunk is absent" : local_diagnostic;
        return std::nullopt;
    }
    if (chunk->payload_size < 602U) {
        if (diagnostic != nullptr) *diagnostic = "BWF bext chunk is shorter than the fixed v1 fields";
        return std::nullopt;
    }
    const auto payload = wav.subspan(chunk->payload_offset, chunk->payload_size);
    BwfMetadata metadata{};
    metadata.description = read_fixed_text(payload.subspan(0U, 256U));
    metadata.originator = read_fixed_text(payload.subspan(256U, 32U));
    metadata.originator_reference = read_fixed_text(payload.subspan(288U, 32U));
    metadata.origination_date = read_fixed_text(payload.subspan(320U, 10U));
    metadata.origination_time = read_fixed_text(payload.subspan(330U, 8U));
    metadata.time_reference = static_cast<std::uint64_t>(read_le32(payload, 338U)) |
                             (static_cast<std::uint64_t>(read_le32(payload, 342U)) << 32U);
    if (!metadata.valid()) {
        if (diagnostic != nullptr) *diagnostic = "BWF bext metadata fields are invalid";
        return std::nullopt;
    }
    if (diagnostic != nullptr) diagnostic->clear();
    return metadata;
}

} // namespace vanta::audio::production
