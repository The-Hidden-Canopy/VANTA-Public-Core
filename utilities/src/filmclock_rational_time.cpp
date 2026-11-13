#include "vanta/film/filmclock_rational_time.hpp"

#include <limits>
#include <numeric>

namespace vanta::film {
namespace {

bool checked_multiply(const std::uint64_t left, const std::uint64_t right,
                      std::uint64_t& result) noexcept {
    if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left) return false;
    result = left * right;
    return true;
}

} // namespace

std::optional<FilmRate> FilmRate::make(const std::uint32_t numerator,
                                      const std::uint32_t denominator) noexcept {
    if (numerator == 0U || denominator == 0U || numerator > kMaxFilmRateComponent ||
        denominator > kMaxFilmRateComponent) return std::nullopt;
    const std::uint32_t divisor = std::gcd(numerator, denominator);
    return FilmRate{numerator / divisor, denominator / divisor};
}

bool FilmRate::valid() const noexcept {
    return numerator > 0U && denominator > 0U && numerator <= kMaxFilmRateComponent &&
           denominator <= kMaxFilmRateComponent && std::gcd(numerator, denominator) == 1U;
}

std::optional<FilmTime> FilmTime::make(const std::int64_t numerator,
                                      const std::uint32_t denominator) noexcept {
    if (denominator == 0U || denominator > kMaxFilmRateComponent) return std::nullopt;
    const std::uint64_t magnitude = numerator < 0
        ? static_cast<std::uint64_t>(-(numerator + 1)) + 1U
        : static_cast<std::uint64_t>(numerator);
    const std::uint64_t divisor = std::gcd(magnitude, static_cast<std::uint64_t>(denominator));
    const std::int64_t reduced_numerator = numerator / static_cast<std::int64_t>(divisor);
    return FilmTime{reduced_numerator, static_cast<std::uint32_t>(denominator / divisor)};
}

bool FilmTime::valid() const noexcept {
    if (denominator == 0U || denominator > kMaxFilmRateComponent) return false;
    const std::uint64_t magnitude = numerator < 0
        ? static_cast<std::uint64_t>(-(numerator + 1)) + 1U
        : static_cast<std::uint64_t>(numerator);
    return std::gcd(magnitude, static_cast<std::uint64_t>(denominator)) == 1U;
}

std::optional<FilmTime> frame_time(const FrameIndex frame, const FilmRate rate) noexcept {
    if (!rate.valid()) return std::nullopt;
    if (frame > static_cast<FrameIndex>(std::numeric_limits<std::int64_t>::max()) / rate.denominator) {
        return std::nullopt;
    }
    return FilmTime::make(static_cast<std::int64_t>(frame * rate.denominator), rate.numerator);
}

std::optional<FilmTime> add_nonnegative_times(const FilmTime left, const FilmTime right) noexcept {
    if (!left.valid() || !right.valid() || left.numerator < 0 || right.numerator < 0) return std::nullopt;
    const std::uint64_t left_denominator = left.denominator;
    const std::uint64_t right_denominator = right.denominator;
    const std::uint64_t common = std::gcd(left_denominator, right_denominator);
    const std::uint64_t left_factor = right_denominator / common;
    const std::uint64_t right_factor = left_denominator / common;
    std::uint64_t left_scaled = 0U;
    std::uint64_t right_scaled = 0U;
    if (!checked_multiply(static_cast<std::uint64_t>(left.numerator), left_factor, left_scaled) ||
        !checked_multiply(static_cast<std::uint64_t>(right.numerator), right_factor, right_scaled)) {
        return std::nullopt;
    }
    const std::uint64_t max_numerator = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (left_scaled > max_numerator || right_scaled > max_numerator - left_scaled) return std::nullopt;
    std::uint64_t denominator = 0U;
    if (!checked_multiply(left_denominator, left_factor, denominator)) return std::nullopt;
    const std::uint64_t numerator = left_scaled + right_scaled;
    const std::uint64_t divisor = std::gcd(numerator, denominator);
    const std::uint64_t reduced_denominator = denominator / divisor;
    if (reduced_denominator > kMaxFilmRateComponent) return std::nullopt;
    return FilmTime{static_cast<std::int64_t>(numerator / divisor),
                    static_cast<std::uint32_t>(reduced_denominator)};
}

std::optional<FrameIndex> frame_index_at_or_before(const FilmTime time, const FilmRate rate) noexcept {
    if (!time.valid() || time.numerator < 0 || !rate.valid()) return std::nullopt;
    const std::uint64_t denominator = static_cast<std::uint64_t>(time.denominator) * rate.denominator;
    const std::uint64_t numerator = static_cast<std::uint64_t>(time.numerator);
    const std::uint64_t whole_seconds = numerator / denominator;
    const std::uint64_t remaining = numerator % denominator;
    if (whole_seconds > std::numeric_limits<FrameIndex>::max() / rate.numerator) return std::nullopt;
    const std::uint64_t whole_frames = whole_seconds * rate.numerator;
    // Both rational denominator components are bounded by 1e6, so this product
    // remains below 1e18 and cannot overflow uint64_t.
    const std::uint64_t partial_frames = (remaining * rate.numerator) / denominator;
    if (whole_frames > std::numeric_limits<FrameIndex>::max() - partial_frames) return std::nullopt;
    return whole_frames + partial_frames;
}

std::optional<SampleIndex> sample_at_frame_boundary(const FrameIndex frame, const FilmRate rate,
                                                    const std::uint32_t sample_rate) noexcept {
    if (!rate.valid() || sample_rate == 0U || sample_rate > 384'000U) return std::nullopt;

    const std::uint64_t denominator = rate.numerator;
    const std::uint64_t sample_numerator = static_cast<std::uint64_t>(sample_rate) * rate.denominator;
    const std::uint64_t whole_frames = frame / denominator;
    const std::uint64_t partial_frames = frame % denominator;
    if (whole_frames != 0U && sample_numerator > std::numeric_limits<std::uint64_t>::max() / whole_frames) {
        return std::nullopt;
    }
    const std::uint64_t whole_samples = whole_frames * sample_numerator;
    // rate.numerator and rate.denominator are bounded to 1e6, so this product
    // remains below uint64 even at the maximum accepted audio sample rate.
    const std::uint64_t partial_samples = (partial_frames * sample_numerator) / denominator;
    if (whole_samples > std::numeric_limits<std::uint64_t>::max() - partial_samples) return std::nullopt;
    return whole_samples + partial_samples;
}

std::optional<FrameIndex> frame_at_sample_position(const SampleIndex sample, const FilmRate rate,
                                                    const std::uint32_t sample_rate) noexcept {
    if (!rate.valid() || sample_rate == 0U || sample_rate > 384'000U) return std::nullopt;
    std::uint64_t denominator = 0U;
    if (!checked_multiply(sample_rate, rate.denominator, denominator) || denominator == 0U) return std::nullopt;
    const std::uint64_t whole_seconds = sample / denominator;
    const std::uint64_t remainder = sample % denominator;
    std::uint64_t whole_frames = 0U;
    if (!checked_multiply(whole_seconds, rate.numerator, whole_frames)) return std::nullopt;
    // `remainder < sample_rate * rate.denominator`; with both public bounds
    // this product remains below 4.8e16 and fits uint64_t.
    const std::uint64_t fractional_frames = remainder * rate.numerator / denominator;
    if (whole_frames > std::numeric_limits<std::uint64_t>::max() - fractional_frames) return std::nullopt;
    return whole_frames + fractional_frames;
}

std::optional<FilmTime> subtract_nonnegative_times(const FilmTime left, const FilmTime right) noexcept {
    if (!left.valid() || !right.valid() || left.numerator < 0 || right.numerator < 0) return std::nullopt;
    const std::uint64_t left_denominator = left.denominator;
    const std::uint64_t right_denominator = right.denominator;
    const std::uint64_t common = std::gcd(left_denominator, right_denominator);
    const std::uint64_t left_factor = right_denominator / common;
    const std::uint64_t right_factor = left_denominator / common;
    std::uint64_t left_scaled = 0U;
    std::uint64_t right_scaled = 0U;
    std::uint64_t denominator = 0U;
    if (!checked_multiply(static_cast<std::uint64_t>(left.numerator), left_factor, left_scaled) ||
        !checked_multiply(static_cast<std::uint64_t>(right.numerator), right_factor, right_scaled) ||
        !checked_multiply(left_denominator, left_factor, denominator)) {
        return std::nullopt;
    }
    if (left_scaled < right_scaled) return std::nullopt;
    const std::uint64_t numerator = left_scaled - right_scaled;
    if (numerator > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return std::nullopt;
    const std::uint64_t divisor = std::gcd(numerator, denominator);
    const std::uint64_t reduced_denominator = denominator / divisor;
    if (reduced_denominator > kMaxFilmRateComponent) return std::nullopt;
    return FilmTime{static_cast<std::int64_t>(numerator / divisor),
                    static_cast<std::uint32_t>(reduced_denominator)};
}

std::optional<std::uint32_t> timecode_nominal_fps(const FilmRate rate) noexcept {
    if (!rate.valid()) return std::nullopt;
    const std::uint64_t nominal = (static_cast<std::uint64_t>(rate.numerator) + rate.denominator / 2U) /
                                  rate.denominator;
    if (nominal == 0U || nominal > 240U) return std::nullopt;
    return static_cast<std::uint32_t>(nominal);
}

std::optional<std::uint32_t> drop_frame_labels_per_minute(const FilmRate rate) noexcept {
    if (rate == FilmRate{30'000U, 1'001U}) return 2U;
    if (rate == FilmRate{60'000U, 1'001U}) return 4U;
    return std::nullopt;
}

std::optional<FilmTimecode> timecode_from_frame(const FrameIndex frame, const FilmRate rate,
                                                const bool drop_frame) noexcept {
    const auto nominal = timecode_nominal_fps(rate);
    if (!nominal.has_value()) return std::nullopt;
    std::uint64_t labelled = frame;
    if (drop_frame) {
        const auto drop = drop_frame_labels_per_minute(rate);
        if (!drop.has_value()) return std::nullopt;
        const std::uint64_t per_minute = static_cast<std::uint64_t>(*nominal) * 60U - *drop;
        const std::uint64_t per_ten = static_cast<std::uint64_t>(*nominal) * 600U - 9U * *drop;
        const std::uint64_t tens = frame / per_ten;
        const std::uint64_t within = frame % per_ten;
        std::uint64_t skipped = 9U * *drop * tens;
        if (within >= *drop) skipped += static_cast<std::uint64_t>(*drop) * ((within - *drop) / per_minute);
        if (skipped > std::numeric_limits<std::uint64_t>::max() - frame) return std::nullopt;
        labelled = frame + skipped;
    }
    const std::uint64_t total_seconds = labelled / *nominal;
    const std::uint64_t hours = total_seconds / 3600U;
    if (hours > kMaxTimecodeHours) return std::nullopt;
    return FilmTimecode{static_cast<std::uint32_t>(hours),
                        static_cast<std::uint32_t>((total_seconds / 60U) % 60U),
                        static_cast<std::uint32_t>(total_seconds % 60U),
                        static_cast<std::uint32_t>(labelled % *nominal), drop_frame};
}

std::optional<FrameIndex> frame_from_timecode(const FilmTimecode& timecode, const FilmRate rate) noexcept {
    const auto nominal = timecode_nominal_fps(rate);
    if (!nominal.has_value() || timecode.hours > kMaxTimecodeHours || timecode.minutes >= 60U ||
        timecode.seconds >= 60U || timecode.frames >= *nominal) {
        return std::nullopt;
    }
    std::uint64_t dropped = 0U;
    if (timecode.drop_frame) {
        const auto drop = drop_frame_labels_per_minute(rate);
        if (!drop.has_value()) return std::nullopt;
        if (timecode.seconds == 0U && timecode.minutes % 10U != 0U && timecode.frames < *drop) {
            return std::nullopt;  // label skipped by drop-frame counting
        }
        const std::uint64_t total_minutes = timecode.hours * 60ULL + timecode.minutes;
        dropped = static_cast<std::uint64_t>(*drop) * (total_minutes - total_minutes / 10U);
    }
    const std::uint64_t seconds = timecode.hours * 3600ULL + timecode.minutes * 60ULL + timecode.seconds;
    return seconds * *nominal + timecode.frames - dropped;
}

std::string format_timecode(const FilmTimecode& timecode) {
    const auto two = [](const std::uint32_t value) {
        std::string text = std::to_string(value);
        if (text.size() < 2U) text.insert(0U, 2U - text.size(), '0');
        return text;
    };
    return two(timecode.hours) + ":" + two(timecode.minutes) + ":" + two(timecode.seconds) +
           (timecode.drop_frame ? ";" : ":") + two(timecode.frames);
}

std::optional<FilmTimecode> parse_timecode(const std::string_view text) noexcept {
    if (text.size() != 11U) return std::nullopt;
    if (text[2] != ':' || text[5] != ':' || (text[8] != ':' && text[8] != ';')) return std::nullopt;
    std::uint32_t fields[4]{};
    const std::size_t offsets[4]{0U, 3U, 6U, 9U};
    for (int i = 0; i < 4; ++i) {
        const char tens = text[offsets[i]];
        const char ones = text[offsets[i] + 1U];
        if (tens < '0' || tens > '9' || ones < '0' || ones > '9') return std::nullopt;
        fields[i] = static_cast<std::uint32_t>((tens - '0') * 10 + (ones - '0'));
    }
    return FilmTimecode{fields[0], fields[1], fields[2], fields[3], text[8] == ';'};
}

std::optional<FilmEngineTickBridge> FilmEngineTickBridge::make(const FilmRate tick_rate,
                                                               const std::uint64_t anchor_tick,
                                                               const FilmTime anchor_time) noexcept {
    const FilmEngineTickBridge bridge{tick_rate, anchor_tick, anchor_time};
    if (!bridge.valid()) return std::nullopt;
    return bridge;
}

bool FilmEngineTickBridge::valid() const noexcept {
    return tick_rate.valid() && anchor_time.valid() && anchor_time.numerator >= 0;
}

std::optional<FilmTime> film_time_at_tick(const FilmEngineTickBridge& bridge, const std::uint64_t tick) noexcept {
    if (!bridge.valid() || tick < bridge.anchor_tick) return std::nullopt;
    const auto elapsed = frame_time(tick - bridge.anchor_tick, bridge.tick_rate);
    if (!elapsed.has_value()) return std::nullopt;
    return add_nonnegative_times(bridge.anchor_time, *elapsed);
}

std::optional<FilmTickAlignment> tick_at_or_before(const FilmEngineTickBridge& bridge,
                                                   const FilmTime time) noexcept {
    if (!bridge.valid() || !time.valid()) return std::nullopt;
    const auto elapsed = subtract_nonnegative_times(time, bridge.anchor_time);
    if (!elapsed.has_value()) return std::nullopt;
    const auto ticks = frame_index_at_or_before(*elapsed, bridge.tick_rate);
    if (!ticks.has_value() || *ticks > std::numeric_limits<std::uint64_t>::max() - bridge.anchor_tick) {
        return std::nullopt;
    }
    const std::uint64_t tick = bridge.anchor_tick + *ticks;
    const auto boundary = film_time_at_tick(bridge, tick);
    if (!boundary.has_value()) return std::nullopt;
    return FilmTickAlignment{tick, *boundary == time};
}

} // namespace vanta::film
