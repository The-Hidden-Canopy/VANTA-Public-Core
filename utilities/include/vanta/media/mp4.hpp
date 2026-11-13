#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::media {

// VANTA-owned ISO base media (MP4) demuxer. It turns a file into tracks,
// codec configuration, and a sample table: where each compressed frame
// lives, when it decodes and presents, and whether it is a keyframe. It
// never decodes; a codec backend consumes the samples (see the media
// module's decoder seam). Scope is progressive (non-fragmented) files with
// one sample description per track; everything else fails closed.

enum class TrackKind : std::uint8_t {
    video,
    audio,
    other,
};

[[nodiscard]] const char* to_string(TrackKind kind) noexcept;

// One compressed access unit.
struct Mp4Sample {
    std::uint64_t offset{0};
    std::uint32_t size{0};
    // In the track's timescale.
    std::uint64_t decode_time{0};
    std::int64_t composition_offset{0};
    bool sync{false};

    [[nodiscard]] std::int64_t presentation_time() const noexcept {
        return static_cast<std::int64_t>(decode_time) + composition_offset;
    }
    friend bool operator==(const Mp4Sample&, const Mp4Sample&) = default;
};

// avcC (ISO/IEC 14496-15): what an H.264 decoder needs before the first
// sample. Samples carry length-prefixed NAL units of nal_length_size bytes.
struct AvcConfig {
    std::uint8_t profile{0};
    std::uint8_t profile_compatibility{0};
    std::uint8_t level{0};
    std::uint8_t nal_length_size{4};
    std::vector<std::vector<std::byte>> sequence_parameter_sets{};
    std::vector<std::vector<std::byte>> picture_parameter_sets{};
};

// esds DecoderSpecificInfo for AAC (ISO/IEC 14496-3 AudioSpecificConfig).
struct AacConfig {
    std::uint8_t object_type{0};
    std::uint32_t sample_rate{0};
    std::uint8_t channel_configuration{0};
    std::vector<std::byte> audio_specific_config{};
};

struct Mp4VideoColor {
    // ISO/IEC 23001-8 nclx/nclc CICP values.
    std::uint16_t primaries{0U};
    std::uint16_t transfer_characteristics{0U};
    std::uint16_t matrix_coefficients{0U};
    bool full_range{false};
    bool full_range_defined{false};
    friend bool operator==(const Mp4VideoColor&, const Mp4VideoColor&) = default;
};

struct Mp4Track {
    std::uint32_t track_id{0};
    TrackKind kind{TrackKind::other};
    // Sample entry four-character code, for example "avc1" or "mp4a".
    std::string codec{};
    std::uint32_t timescale{0};
    std::uint64_t duration{0};
    // Video only.
    std::uint32_t width{0};
    std::uint32_t height{0};
    // Audio only, from the sample entry.
    std::uint16_t channel_count{0};
    std::uint32_t sample_rate{0};
    // Edit list: media time (track timescale) shown first, and any leading
    // empty edit (movie timescale). Without an edit list both are 0.
    std::uint64_t media_start{0};
    std::uint64_t presentation_delay{0};
    std::optional<AvcConfig> avc{};
    std::optional<Mp4VideoColor> video_color{};
    std::optional<AacConfig> aac{};
    // Decode order.
    std::vector<Mp4Sample> samples{};

    [[nodiscard]] double duration_seconds() const noexcept {
        return timescale == 0 ? 0.0 : static_cast<double>(duration) / static_cast<double>(timescale);
    }
};

struct Mp4File {
    std::uint32_t movie_timescale{0};
    std::uint64_t movie_duration{0};
    std::vector<Mp4Track> tracks{};

    [[nodiscard]] double duration_seconds() const noexcept {
        return movie_timescale == 0 ? 0.0
                                    : static_cast<double>(movie_duration) / static_cast<double>(movie_timescale);
    }
    [[nodiscard]] const Mp4Track* first(TrackKind kind) const noexcept;
};

struct Mp4ParseResult {
    std::optional<Mp4File> file{};
    std::string error{};

    [[nodiscard]] bool parsed() const noexcept { return file.has_value(); }
};

inline constexpr std::size_t kMaxMp4Tracks = 64;
inline constexpr std::size_t kMaxMp4SamplesPerTrack = 16U * 1024U * 1024U;

// Every sample must lie inside `data`; box sizes, table counts, and sample
// totals are checked against each other and against the bounds above.
[[nodiscard]] Mp4ParseResult parse_mp4(std::span<const std::byte> data);
[[nodiscard]] Mp4ParseResult parse_mp4_file(const std::filesystem::path& path);

} // namespace vanta::media
