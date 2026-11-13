#pragma once

// Read-only photo metadata. Sniffs the format from the leading bytes (never from the file name), reads the pixel size
// from the header, and for JPEG reads the IPTC text fields and the EXIF fields a catalog needs (camera, lens, capture time, exposure, orientation).
// Every read is bounds-checked with 64-bit arithmetic and every loop is bounded, so truncated or hostile files give a partial or
// empty result with diagnostics. Nothing is decoded and no pixels are touched.

#include "vanta/image/diagnostic.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::image {

// `raw` is a camera raw container that is not plain TIFF: Olympus ORF, Panasonic RW2 and Fujifilm RAF (CR2, NEF, ARW and DNG are TIFF).
enum class PhotoFormat : std::uint8_t { unknown, jpeg, png, tiff, psd, bmp, webp, gif, raw };

[[nodiscard]] const char* to_string(PhotoFormat format) noexcept;
[[nodiscard]] PhotoFormat sniff_format(std::span<const std::uint8_t> head) noexcept;

struct ExifRational {
    std::uint32_t numerator{0};
    std::uint32_t denominator{1};
};

struct PhotoMetadata {
    PhotoFormat format{PhotoFormat::unknown};
    std::uint32_t width{0}, height{0};   // 0 when the header could not be read
    std::string camera_make{};
    std::string camera_model{};
    std::string lens_model{};
    std::string capture_time{};          // "YYYY:MM:DD HH:MM:SS" as stored, no time zone assumed
    std::uint8_t orientation{1};         // 1..8
    std::optional<std::uint32_t> iso{};
    std::optional<ExifRational> exposure_time{}; // seconds
    std::optional<ExifRational> f_number{};
    std::optional<ExifRational> focal_length_mm{};
    std::optional<std::int32_t> exposure_bias_mev{}; // EXIF ExposureBiasValue in thousandths of a stop (bracketed shots differ here)
    // IPTC-IIM (JPEG, in a Photoshop "8BIM" APP13 block): plain text, control characters replaced by spaces, bounded.
    std::string title{};                 // object name (2:05)
    std::string caption{};               // caption/abstract (2:120)
    std::string creator{};               // by-line (2:80)
    std::string copyright{};             // copyright notice (2:116)
    std::vector<std::string> keywords{}; // 2:25, in file order, at most kMaxIptcKeywords
    std::vector<ImageDiagnosticV1> diagnostics{}; // damaged or unsupported parts, never fatal
};

inline constexpr std::size_t kMaxIptcKeywords = 64;
inline constexpr std::size_t kMaxIptcTextBytes = 512;
inline constexpr std::size_t kMaxMetadataBytes = 4 * 1024 * 1024; // how much of a file is examined

// The JPEG preview inside a Fujifilm RAF file (offset and length from the header), or empty if there is none or it is out of range.
[[nodiscard]] std::span<const std::uint8_t> raf_embedded_jpeg(std::span<const std::uint8_t> file) noexcept;

[[nodiscard]] PhotoMetadata read_photo_metadata(std::span<const std::uint8_t> file_prefix);

} // namespace vanta::image
