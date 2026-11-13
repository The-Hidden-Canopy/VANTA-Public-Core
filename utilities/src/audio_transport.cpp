#include "vanta/audio/transport.hpp"

#include <cmath>
#include "audio_numeric_detail.hpp"
#include <limits>

namespace vanta::audio::production {

namespace {

static_assert(std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53);
using namespace numeric_detail;

[[nodiscard]] bool add_overflow(std::uint64_t left, std::uint64_t right) noexcept {
    return right > std::numeric_limits<std::uint64_t>::max() - left;
}

[[nodiscard]] double samples_for_ticks(const TempoMap& map, const TempoRamp& ramp,
                                            double ticks) noexcept {
    if (ticks <= 0.0) return 0.0;
    const double scale = static_cast<double>(map.sample_rate) * 60'000.0 /
                              static_cast<double>(map.ticks_per_quarter);
    const double start_bpm = static_cast<double>(ramp.start_milli_bpm);
    const double slope = static_cast<double>(ramp.end_milli_bpm) - start_bpm;
    const double span = static_cast<double>(ramp.end_beat_tick - ramp.start_beat_tick);
    if (slope == 0.0) return scale * static_cast<double>(ticks) / start_bpm;
    const double rate = slope / span;
    return scale * std::log1p(rate * ticks / start_bpm) / rate;
}

[[nodiscard]] double ticks_for_samples(const TempoMap& map, const TempoRamp& ramp,
                                            double samples) noexcept {
    if (samples <= 0.0) return 0.0;
    const double scale = static_cast<double>(map.sample_rate) * 60'000.0 /
                              static_cast<double>(map.ticks_per_quarter);
    const double start_bpm = static_cast<double>(ramp.start_milli_bpm);
    const double slope = static_cast<double>(ramp.end_milli_bpm) - start_bpm;
    const double span = static_cast<double>(ramp.end_beat_tick - ramp.start_beat_tick);
    if (slope == 0.0) return samples * start_bpm / scale;
    const double rate = slope / span;
    return start_bpm * std::expm1(samples * rate / scale) / rate;
}

[[nodiscard]] std::optional<std::uint64_t> rounded_sample(std::uint64_t anchor,
                                                          double delta) noexcept {
    if (!std::isfinite(delta) || delta < 0.0) return std::nullopt;
    // 2^64 is exactly representable, UINT64_MAX is not. Guard BEFORE casting.
    const double rounded = std::round(delta);
    if (rounded >= 0x1p64) return std::nullopt;
    const auto integer = static_cast<std::uint64_t>(rounded);
    if (integer > std::numeric_limits<std::uint64_t>::max() - anchor) return std::nullopt;
    return anchor + integer;
}

[[nodiscard]] std::optional<std::uint64_t> floored_ticks(double ticks, std::uint64_t max_ticks) noexcept {
    if (!std::isfinite(ticks) || ticks < 0.0) return std::nullopt;
    if (ticks >= 0x1p64) return max_ticks;
    return std::min(static_cast<std::uint64_t>(ticks), max_ticks);
}

// A uniform tempo is rational, so preserve all 64 timeline bits exactly.
[[nodiscard]] bool uniform_tempo(const TempoMap& map) noexcept {
    const auto bpm = map.ramps.front().start_milli_bpm;
    for (const auto& ramp : map.ramps)
        if (ramp.start_milli_bpm != bpm || ramp.end_milli_bpm != bpm) return false;
    return true;
}

} // namespace

bool AudioTimeMap::valid() const noexcept {
    return world_revision != 0U && engine_tick_rate != 0U && engine_tick_rate <= 1'000'000U &&
           sample_rate >= 8'000U && sample_rate <= 192'000U && tempo_map_id != 0U && generation != 0U;
}

bool TimeSignatureChange::valid(std::uint32_t ticks_per_quarter) const noexcept {
    if (ticks_per_quarter == 0U || numerator == 0U || numerator > 64U || denominator == 0U || denominator > 64U) {
        return false;
    }
    if ((denominator & static_cast<std::uint16_t>(denominator - 1U)) != 0U) return false;
    const std::uint64_t ticks_per_beat = (static_cast<std::uint64_t>(ticks_per_quarter) * 4U) / denominator;
    return ticks_per_beat > 0U && (static_cast<std::uint64_t>(ticks_per_quarter) * 4U) % denominator == 0U;
}

bool MusicalMarker::valid() const noexcept {
    return id != 0U && !label.empty() && label.size() <= 128U && label.find('\0') == std::string::npos;
}

bool TempoMap::valid() const noexcept {
    if (sample_rate < 8'000U || sample_rate > 192'000U || ticks_per_quarter == 0U ||
        ticks_per_quarter > 1'000'000U || ramps.empty() || ramps.size() > 4096U) {
        return false;
    }
    std::uint64_t expected_start = 0U;
    for (const TempoRamp& ramp : ramps) {
        if (!ramp.valid() || ramp.start_beat_tick != expected_start) return false;
        expected_start = ramp.end_beat_tick;
    }
    if (time_signatures.size() > 256U) return false;
    if (!time_signatures.empty()) {
        if (time_signatures.front().start_beat_tick != 0U ||
            !time_signatures.front().valid(ticks_per_quarter)) {
            return false;
        }
        for (std::size_t index = 1U; index < time_signatures.size(); ++index) {
            const TimeSignatureChange& previous = time_signatures[index - 1U];
            const TimeSignatureChange& current = time_signatures[index];
            if (!current.valid(ticks_per_quarter) || current.start_beat_tick <= previous.start_beat_tick) return false;
            const std::uint64_t previous_ticks_per_beat =
                (static_cast<std::uint64_t>(ticks_per_quarter) * 4U) / previous.denominator;
            const std::uint64_t previous_bar_ticks = previous_ticks_per_beat * previous.numerator;
            if (previous_bar_ticks == 0U ||
                (current.start_beat_tick - previous.start_beat_tick) % previous_bar_ticks != 0U) {
                return false;
            }
        }
    }
    if (markers.size() > 4'096U) return false;
    for (std::size_t index = 0U; index < markers.size(); ++index) {
        if (!markers[index].valid()) return false;
        for (std::size_t prior = 0U; prior < index; ++prior) {
            if (markers[prior].id == markers[index].id) return false;
        }
        if (index > 0U && (markers[index - 1U].beat_tick > markers[index].beat_tick ||
                           (markers[index - 1U].beat_tick == markers[index].beat_tick &&
                            markers[index - 1U].id >= markers[index].id))) {
            return false;
        }
    }
    return true;
}

std::optional<AudioSampleTime> sample_at_beat(const TempoMap& map, std::uint64_t beat_tick) noexcept {
    return sample_at_beat_fractional(map, beat_tick, 1U);
}

std::optional<AudioSampleTime> sample_at_beat_fractional(const TempoMap& map,
                                                         std::uint64_t beat_tick_numerator,
                                                         std::uint32_t beat_tick_denominator) noexcept {
    if (beat_tick_denominator == 0U) return std::nullopt;
    if (!map.valid()) return std::nullopt;
    if (uniform_tempo(map)) {
        const auto n = mul(beat_tick_numerator, std::uint64_t{map.sample_rate} * 60'000U);
        const auto d = mul(std::uint64_t{map.ticks_per_quarter} * map.ramps.front().start_milli_bpm,
                           beat_tick_denominator);
        auto result = divide(n,d);
        if (!result.quotient) return std::nullopt;
        auto value = *result.quotient;
        if (!less(result.remainder, sub(d,result.remainder))) {
            if (value == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
            ++value;
        }
        if (add_overflow(value,map.sample_anchor.value)) return std::nullopt;
        return AudioSampleTime{value+map.sample_anchor.value};
    }
    const auto whole = beat_tick_numerator / beat_tick_denominator;
    const double fraction = static_cast<double>(beat_tick_numerator % beat_tick_denominator) / beat_tick_denominator;
    double delta = 0.0;
    for (const TempoRamp& ramp : map.ramps) {
        if (whole < ramp.start_beat_tick || (whole == ramp.start_beat_tick && fraction == 0.0)) break;
        const bool within = whole < ramp.end_beat_tick || (whole == ramp.end_beat_tick && fraction == 0.0);
        // Subtract integer anchors before conversion, retaining short spans at huge timestamps.
        const double ticks = within ? static_cast<double>(whole-ramp.start_beat_tick)+fraction
                                    : static_cast<double>(ramp.end_beat_tick-ramp.start_beat_tick);
        delta += samples_for_ticks(map, ramp, ticks);
        if (within) {
            const auto value = rounded_sample(map.sample_anchor.value, delta);
            if (!value) return std::nullopt;
            return AudioSampleTime{*value};
        }
    }
    const TempoRamp& final_ramp = map.ramps.back();
    if (whole >= final_ramp.end_beat_tick) {
        const double ticks = static_cast<double>(whole-final_ramp.end_beat_tick)+fraction;
        const double scale = static_cast<double>(map.sample_rate) * 60'000.0 / map.ticks_per_quarter;
        delta += scale * ticks / final_ramp.end_milli_bpm;
    }
    const auto value = rounded_sample(map.sample_anchor.value, delta);
    if (!value) return std::nullopt;
    return AudioSampleTime{*value};
}

std::optional<std::uint64_t> beat_at_sample(const TempoMap& map, AudioSampleTime sample) noexcept {
    if (!map.valid() || sample.value < map.sample_anchor.value) return std::nullopt;
    if (uniform_tempo(map)) {
        const auto result = divide(mul(sample.value-map.sample_anchor.value,
                                       std::uint64_t{map.ticks_per_quarter}*map.ramps.front().start_milli_bpm),
                                   Wide{0U,std::uint64_t{map.sample_rate}*60'000U});
        return result.quotient.value_or(std::numeric_limits<std::uint64_t>::max());
    }
    double remaining = static_cast<double>(sample.value - map.sample_anchor.value);
    for (const TempoRamp& ramp : map.ramps) {
        const std::uint64_t span_ticks = ramp.end_beat_tick - ramp.start_beat_tick;
        const double segment_samples = samples_for_ticks(map, ramp, span_ticks);
        if (remaining <= segment_samples) {
            const auto offset = floored_ticks(ticks_for_samples(map, ramp, remaining), span_ticks);
            if (!offset) return std::nullopt;
            return ramp.start_beat_tick + *offset;
        }
        remaining -= segment_samples;
    }
    const TempoRamp& final_ramp = map.ramps.back();
    const TempoRamp held{.start_beat_tick = final_ramp.end_beat_tick,
                         .end_beat_tick = std::numeric_limits<std::uint64_t>::max(),
                         .start_milli_bpm = final_ramp.end_milli_bpm,
                         .end_milli_bpm = final_ramp.end_milli_bpm};
    const auto offset = floored_ticks(ticks_for_samples(map, held, remaining),
                                      std::numeric_limits<std::uint64_t>::max() - final_ramp.end_beat_tick);
    if (!offset.has_value()) return std::nullopt;
    return final_ramp.end_beat_tick + *offset;
}

std::optional<MusicalPosition> musical_position_at_beat(const TempoMap& map, std::uint64_t beat_tick) noexcept {
    if (!map.valid()) return std::nullopt;
    const TimeSignatureChange default_signature{};
    const TimeSignatureChange* signatures = map.time_signatures.empty() ? &default_signature : map.time_signatures.data();
    const std::size_t signature_count = map.time_signatures.empty() ? 1U : map.time_signatures.size();
    std::uint64_t bar_index = 0U;
    for (std::size_t index = 0U; index < signature_count; ++index) {
        const TimeSignatureChange& signature = signatures[index];
        const std::uint64_t ticks_per_beat =
            (static_cast<std::uint64_t>(map.ticks_per_quarter) * 4U) / signature.denominator;
        const std::uint64_t ticks_per_bar = ticks_per_beat * signature.numerator;
        const std::uint64_t section_end = index + 1U < signature_count ? signatures[index + 1U].start_beat_tick
                                                                            : std::numeric_limits<std::uint64_t>::max();
        if (beat_tick < signature.start_beat_tick) break;
        if (beat_tick < section_end) {
            const std::uint64_t offset = beat_tick - signature.start_beat_tick;
            const std::uint64_t section_bar = offset / ticks_per_bar;
            if (section_bar > std::numeric_limits<std::uint64_t>::max() - bar_index) return std::nullopt;
            const std::uint64_t in_bar = offset % ticks_per_bar;
            return MusicalPosition{.bar_index = bar_index + section_bar,
                                   .beat_index = static_cast<std::uint32_t>(in_bar / ticks_per_beat),
                                   .tick_in_beat = in_bar % ticks_per_beat,
                                   .numerator = signature.numerator,
                                   .denominator = signature.denominator};
        }
        const std::uint64_t section_ticks = section_end - signature.start_beat_tick;
        const std::uint64_t section_bars = section_ticks / ticks_per_bar;
        if (section_bars > std::numeric_limits<std::uint64_t>::max() - bar_index) return std::nullopt;
        bar_index += section_bars;
    }
    return std::nullopt;
}

const char* to_string(AudioEventStatus status) noexcept {
    switch (status) {
    case AudioEventStatus::accepted: return "accepted";
    case AudioEventStatus::invalid_map: return "invalid_map";
    case AudioEventStatus::invalid_event: return "invalid_event";
    case AudioEventStatus::stale_world_revision: return "stale_world_revision";
    case AudioEventStatus::stale_generation: return "stale_generation";
    case AudioEventStatus::late_skipped: return "late_skipped";
    case AudioEventStatus::late_catch_up_exceeded: return "late_catch_up_exceeded";
    case AudioEventStatus::overflow: return "overflow";
    }
    return "unknown";
}

const char* to_string(DeviceClockStatus status) noexcept {
    switch (status) {
    case DeviceClockStatus::accepted: return "accepted";
    case DeviceClockStatus::invalid_config: return "invalid_config";
    case DeviceClockStatus::timestamp_regression: return "timestamp_regression";
    case DeviceClockStatus::sample_regression: return "sample_regression";
    case DeviceClockStatus::drift_exceeded: return "drift_exceeded";
    case DeviceClockStatus::overflow: return "overflow";
    }
    return "unknown";
}

DeviceClockObservation DeviceClockSynchronizer::observe(std::uint64_t host_timestamp,
                                                        std::uint64_t device_sample) noexcept {
    DeviceClockObservation result{.host_timestamp = host_timestamp, .device_sample = device_sample};
    if (!valid_) {
        result.status = DeviceClockStatus::invalid_config;
        return result;
    }
    if (!snapshot_.anchored) {
        snapshot_.anchor_timestamp = host_timestamp;
        snapshot_.anchor_sample = device_sample;
        snapshot_.last_timestamp = host_timestamp;
        snapshot_.last_sample = device_sample;
        snapshot_.observations = 1U;
        snapshot_.generation = snapshot_.generation == 0U ? 1U : snapshot_.generation + 1U;
        snapshot_.anchored = true;
        result.status = DeviceClockStatus::accepted;
        return result;
    }
    if (host_timestamp < snapshot_.last_timestamp) {
        result.status = DeviceClockStatus::timestamp_regression;
        return result;
    }
    if (device_sample < snapshot_.last_sample) {
        result.status = DeviceClockStatus::sample_regression;
        return result;
    }
    const std::uint64_t host_delta = host_timestamp - snapshot_.last_timestamp;
    const std::uint64_t sample_delta = device_sample - snapshot_.last_sample;
    if (host_delta == 0U) {
        result.status = DeviceClockStatus::timestamp_regression;
        return result;
    }
    if (host_delta > std::numeric_limits<std::uint64_t>::max() / config_.sample_rate) {
        result.status = DeviceClockStatus::overflow;
        return result;
    }
    const std::uint64_t numerator = host_delta * config_.sample_rate;
    const std::uint64_t expected = numerator / config_.timestamp_units_per_second;
    const auto actual = mul(sample_delta,config_.timestamp_units_per_second);
    const Wide predicted{0U,numerator};
    const auto error = less(actual,predicted) ? sub(predicted,actual) : sub(actual,predicted);
    result.expected_delta_frames = expected;
    result.error_frames = divide(error,Wide{0U,config_.timestamp_units_per_second}).quotient.value();
    const auto allowed = add(mul_small(mul(config_.max_error_frames,config_.timestamp_units_per_second),1'000'000U),
                             mul(numerator,config_.max_rate_error_ppm));
    if (less(allowed,mul_small(error,1'000'000U))) {
        result.status = DeviceClockStatus::drift_exceeded;
        return result;
    }
    snapshot_.last_timestamp = host_timestamp;
    snapshot_.last_sample = device_sample;
    snapshot_.observations += 1U;
    result.status = DeviceClockStatus::accepted;
    return result;
}

std::optional<AudioSampleTime> DeviceClockSynchronizer::sample_at(std::uint64_t host_timestamp) const noexcept {
    if (!valid_ || !snapshot_.anchored || host_timestamp < snapshot_.anchor_timestamp) return std::nullopt;
    const std::uint64_t host_delta = host_timestamp - snapshot_.anchor_timestamp;
    if (host_delta > std::numeric_limits<std::uint64_t>::max() / config_.sample_rate) return std::nullopt;
    const std::uint64_t numerator = host_delta * config_.sample_rate;
    const std::uint64_t samples = numerator / config_.timestamp_units_per_second;
    if (samples > std::numeric_limits<std::uint64_t>::max() - snapshot_.anchor_sample) return std::nullopt;
    return AudioSampleTime{snapshot_.anchor_sample + samples};
}

void DeviceClockSynchronizer::reset() noexcept {
    snapshot_ = {};
    snapshot_.generation = 1U;
}

std::optional<AudioSampleTime> sample_at_world_tick(const AudioTimeMap& map, std::uint64_t world_tick) noexcept {
    if (!map.valid() || world_tick < map.world_tick) return std::nullopt;
    const std::uint64_t tick_delta = world_tick - map.world_tick;
    if (tick_delta > std::numeric_limits<std::uint64_t>::max() / map.sample_rate) return std::nullopt;
    const std::uint64_t numerator = tick_delta * map.sample_rate;
    const std::uint64_t samples = numerator / map.engine_tick_rate;
    if (add_overflow(map.sample_anchor.value, samples)) return std::nullopt;
    return AudioSampleTime{map.sample_anchor.value + samples};
}

AudioEventAdmission admit_audio_event(const AudioTimeMap& map, std::uint64_t current_sample,
                                      const AudioEventRequest& request, LateEventPolicy policy,
                                      std::uint64_t quantize_frames, std::uint64_t max_catch_up_frames) noexcept {
    AudioEventAdmission result{};
    if (!map.valid()) {
        result.status = AudioEventStatus::invalid_map;
        return result;
    }
    if (!request.valid()) {
        result.status = AudioEventStatus::invalid_event;
        return result;
    }
    if (request.world_revision != map.world_revision) {
        result.status = AudioEventStatus::stale_world_revision;
        return result;
    }
    if (request.time_map_generation != map.generation) {
        result.status = AudioEventStatus::stale_generation;
        return result;
    }
    if (request.origin_tick < map.world_tick) {
        result.status = AudioEventStatus::stale_generation;
        return result;
    }
    if (request.target_sample.value >= current_sample) {
        result.status = AudioEventStatus::accepted;
        result.scheduled_sample = request.target_sample;
        return result;
    }

    result.lateness_samples = current_sample - request.target_sample.value;
    switch (policy) {
    case LateEventPolicy::skip:
        result.status = AudioEventStatus::late_skipped;
        return result;
    case LateEventPolicy::play_now:
        result.status = AudioEventStatus::accepted;
        result.scheduled_sample = AudioSampleTime{current_sample};
        return result;
    case LateEventPolicy::quantize_next:
        if (quantize_frames == 0U) {
            result.status = AudioEventStatus::invalid_event;
            return result;
        }
        {
            const std::uint64_t remainder = current_sample % quantize_frames;
            const std::uint64_t advance = remainder == 0U ? 0U : quantize_frames - remainder;
            if (add_overflow(current_sample, advance)) {
                result.status = AudioEventStatus::overflow;
                return result;
            }
            result.status = AudioEventStatus::accepted;
            result.scheduled_sample = AudioSampleTime{current_sample + advance};
            return result;
        }
    case LateEventPolicy::bounded_catch_up:
        if (max_catch_up_frames == 0U || result.lateness_samples > max_catch_up_frames) {
            result.status = AudioEventStatus::late_catch_up_exceeded;
            return result;
        }
        result.status = AudioEventStatus::accepted;
        result.scheduled_sample = AudioSampleTime{current_sample};
        return result;
    }
    result.status = AudioEventStatus::invalid_event;
    return result;
}

} // namespace vanta::audio::production
