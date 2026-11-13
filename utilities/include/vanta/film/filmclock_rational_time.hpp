#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vanta::film {

inline constexpr std::uint32_t kMaxFilmRateComponent = 1'000'000U;

struct FilmRate {
    std::uint32_t numerator{24U};
    std::uint32_t denominator{1U};

    [[nodiscard]] static std::optional<FilmRate> make(std::uint32_t numerator,
                                                       std::uint32_t denominator) noexcept;
    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const FilmRate&, const FilmRate&) noexcept = default;
};

struct FilmTime {
    std::int64_t numerator{0};
    std::uint32_t denominator{1U};

    [[nodiscard]] static std::optional<FilmTime> make(std::int64_t numerator,
                                                       std::uint32_t denominator) noexcept;
    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const FilmTime&, const FilmTime&) noexcept = default;
};

using FrameIndex = std::uint64_t;
using SampleIndex = std::uint64_t;

[[nodiscard]] std::optional<FilmTime> frame_time(FrameIndex frame, FilmRate rate) noexcept;
// Adds two non-negative rational film times without rounding. A sum that
// cannot be represented by the bounded FilmTime type is rejected.
[[nodiscard]] std::optional<FilmTime> add_nonnegative_times(FilmTime left,
                                                            FilmTime right) noexcept;
// Returns the greatest frame boundary at or before a non-negative film time.
[[nodiscard]] std::optional<FrameIndex> frame_index_at_or_before(FilmTime time,
                                                                  FilmRate rate) noexcept;

// Maps a frame boundary to the sample boundary at or immediately before the
// exact rational time. It uses integer arithmetic and carries fractional
// frames across calls, avoiding per-frame rounding drift.
[[nodiscard]] std::optional<SampleIndex> sample_at_frame_boundary(
    FrameIndex frame, FilmRate rate, std::uint32_t sample_rate) noexcept;
// Maps an audio sample-clock position to the edit frame at or immediately
// before it. The exact rational rate is retained; no floating-point clock
// accumulation is involved.
[[nodiscard]] std::optional<FrameIndex> frame_at_sample_position(
    SampleIndex sample, FilmRate rate, std::uint32_t sample_rate) noexcept;

// Subtracts right from left (both non-negative); a negative result is rejected
// rather than represented, as are results the bounded FilmTime cannot hold.
[[nodiscard]] std::optional<FilmTime> subtract_nonnegative_times(FilmTime left,
                                                                 FilmTime right) noexcept;

// ---- Timecode: display labels are separate from the real frame count --------

inline constexpr std::uint32_t kMaxTimecodeHours = 99U;

struct FilmTimecode {
    std::uint32_t hours{0U};
    std::uint32_t minutes{0U};
    std::uint32_t seconds{0U};
    std::uint32_t frames{0U};
    // Drop-frame skips *labels* only (never frames): the real frame index stays
    // a plain integer count.
    bool drop_frame{false};
    friend constexpr bool operator==(const FilmTimecode&, const FilmTimecode&) noexcept = default;
};

// Nominal labelled frames per second: the rate rounded to the nearest integer
// (24000/1001 -> 24, 30000/1001 -> 30). 29.97 is never silently treated as 30:
// 30/1 and 30000/1001 are different rates with different frame times.
[[nodiscard]] std::optional<std::uint32_t> timecode_nominal_fps(FilmRate rate) noexcept;
// Drop-frame labelling exists only for 30000/1001 (drop 2 labels per minute) and
// 60000/1001 (drop 4); returns the dropped label count, nullopt otherwise.
[[nodiscard]] std::optional<std::uint32_t> drop_frame_labels_per_minute(FilmRate rate) noexcept;

[[nodiscard]] std::optional<FilmTimecode> timecode_from_frame(FrameIndex frame, FilmRate rate,
                                                              bool drop_frame) noexcept;
// Rejects out-of-range fields, drop-frame on an unsupported rate, and the
// labels a drop-frame sequence skips (e.g. 00:01:00;00 and ;01 at 30000/1001).
[[nodiscard]] std::optional<FrameIndex> frame_from_timecode(const FilmTimecode& timecode,
                                                            FilmRate rate) noexcept;
// "HH:MM:SS:FF", or "HH:MM:SS;FF" for drop-frame.
[[nodiscard]] std::string format_timecode(const FilmTimecode& timecode);
[[nodiscard]] std::optional<FilmTimecode> parse_timecode(std::string_view text) noexcept;

// ---- Engine tick bridge: explicit anchor, never assumed equivalence ---------

// Relates an engine tick rate to FilmClock through a declared anchor pair. The
// tick rate is independent of any film frame rate; a bridge is only valid for
// ticks at or after its anchor.
struct FilmEngineTickBridge {
    FilmRate tick_rate{60U, 1U};
    std::uint64_t anchor_tick{0U};
    FilmTime anchor_time{};

    [[nodiscard]] static std::optional<FilmEngineTickBridge> make(FilmRate tick_rate,
                                                                  std::uint64_t anchor_tick,
                                                                  FilmTime anchor_time) noexcept;
    [[nodiscard]] bool valid() const noexcept;
    friend constexpr bool operator==(const FilmEngineTickBridge&,
                                     const FilmEngineTickBridge&) noexcept = default;
};

[[nodiscard]] std::optional<FilmTime> film_time_at_tick(const FilmEngineTickBridge& bridge,
                                                        std::uint64_t tick) noexcept;

struct FilmTickAlignment {
    std::uint64_t tick{0U};
    // True only when the film time lands exactly on the tick boundary.
    bool exact{false};
    friend constexpr bool operator==(const FilmTickAlignment&, const FilmTickAlignment&) noexcept = default;
};
// Greatest tick at or before `time`; times before the anchor are rejected.
[[nodiscard]] std::optional<FilmTickAlignment> tick_at_or_before(const FilmEngineTickBridge& bridge,
                                                                 FilmTime time) noexcept;

} // namespace vanta::film
