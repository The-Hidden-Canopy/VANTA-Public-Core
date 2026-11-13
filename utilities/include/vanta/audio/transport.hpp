#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace vanta::audio::production {

struct AudioSampleTime {
    std::uint64_t value{0U};
    friend constexpr bool operator==(const AudioSampleTime&, const AudioSampleTime&) noexcept = default;
};

struct AudioTimeMap {
    std::uint64_t world_tick{0U};
    std::uint64_t world_revision{0U};
    std::uint32_t engine_tick_rate{0U};
    std::uint32_t sample_rate{0U};
    AudioSampleTime sample_anchor{};
    std::uint64_t tempo_map_id{0U};
    std::uint64_t generation{0U};

    [[nodiscard]] bool valid() const noexcept;
};

struct TempoRamp {
    std::uint64_t start_beat_tick{0U};
    std::uint64_t end_beat_tick{0U};
    // Beats per minute in milli-BPM. Linear interpolation is applied across
    // the bounded beat interval; the final value is held after its end.
    std::uint32_t start_milli_bpm{120'000U};
    std::uint32_t end_milli_bpm{120'000U};

    [[nodiscard]] bool valid() const noexcept {
        return start_beat_tick < end_beat_tick && start_milli_bpm >= 1'000U && start_milli_bpm <= 600'000U &&
               end_milli_bpm >= 1'000U && end_milli_bpm <= 600'000U;
    }
};

struct TimeSignatureChange {
    std::uint64_t start_beat_tick{0U};
    std::uint16_t numerator{4U};
    std::uint16_t denominator{4U};

    [[nodiscard]] bool valid(std::uint32_t ticks_per_quarter) const noexcept;
};

struct MusicalMarker {
    std::uint64_t id{0U};
    std::uint64_t beat_tick{0U};
    std::string label{};

    [[nodiscard]] bool valid() const noexcept;
};

struct MusicalPosition {
    std::uint64_t bar_index{0U};
    std::uint32_t beat_index{0U};
    std::uint64_t tick_in_beat{0U};
    std::uint16_t numerator{4U};
    std::uint16_t denominator{4U};
};

struct TempoMap {
    std::uint32_t sample_rate{48'000U};
    std::uint32_t ticks_per_quarter{960U};
    AudioSampleTime sample_anchor{};
    std::vector<TempoRamp> ramps{};
    // Empty means the conventional 4/4 grid for backward-compatible maps.
    std::vector<TimeSignatureChange> time_signatures{};
    std::vector<MusicalMarker> markers{};

    [[nodiscard]] bool valid() const noexcept;
};

// Sample-accurate reference mapping over contiguous constant or linearly
// ramped tempos. This is a pure control-side calculation; it does not advance
// a clock, read wall time, or mutate a session.
[[nodiscard]] std::optional<AudioSampleTime> sample_at_beat(const TempoMap& map,
                                                             std::uint64_t beat_tick) noexcept;
// Maps a rational beat tick without first rounding it to the TempoMap's PPQ.
// This is used when a source clip has a different PPQ than the project map.
[[nodiscard]] std::optional<AudioSampleTime> sample_at_beat_fractional(
    const TempoMap& map, std::uint64_t beat_tick_numerator, std::uint32_t beat_tick_denominator) noexcept;
[[nodiscard]] std::optional<std::uint64_t> beat_at_sample(const TempoMap& map,
                                                          AudioSampleTime sample) noexcept;
[[nodiscard]] std::optional<MusicalPosition> musical_position_at_beat(const TempoMap& map,
                                                                       std::uint64_t beat_tick) noexcept;

struct DeviceClockConfig {
    std::uint32_t sample_rate{48'000U};
    std::uint64_t timestamp_units_per_second{1'000'000'000U};
    std::uint64_t max_error_frames{2U};
    std::uint32_t max_rate_error_ppm{100U};

    [[nodiscard]] bool valid() const noexcept {
        return sample_rate >= 8'000U && sample_rate <= 192'000U && timestamp_units_per_second > 0U &&
               timestamp_units_per_second <= 1'000'000'000'000ULL && max_error_frames <= 1'000'000U &&
               max_rate_error_ppm <= 100'000U;
    }
};

enum class DeviceClockStatus : std::uint8_t {
    accepted,
    invalid_config,
    timestamp_regression,
    sample_regression,
    drift_exceeded,
    overflow,
};

struct DeviceClockObservation {
    DeviceClockStatus status{DeviceClockStatus::invalid_config};
    std::uint64_t host_timestamp{0U};
    std::uint64_t device_sample{0U};
    std::uint64_t expected_delta_frames{0U};
    std::uint64_t error_frames{0U};

    [[nodiscard]] bool accepted() const noexcept { return status == DeviceClockStatus::accepted; }
};

struct DeviceClockSnapshot {
    std::uint64_t anchor_timestamp{0U};
    std::uint64_t anchor_sample{0U};
    std::uint64_t last_timestamp{0U};
    std::uint64_t last_sample{0U};
    std::uint64_t observations{0U};
    std::uint64_t generation{0U};
    bool anchored{false};
};

[[nodiscard]] const char* to_string(DeviceClockStatus status) noexcept;

// Control-side device-clock evidence. The caller supplies monotonic integer
// timestamps from its endpoint; this class never consults wall time or owns a
// device. A rejected observation leaves the accepted anchor unchanged.
class DeviceClockSynchronizer {
public:
    explicit DeviceClockSynchronizer(DeviceClockConfig config = {}) : config_(config), valid_(config.valid()) {}

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] const DeviceClockConfig& config() const noexcept { return config_; }
    [[nodiscard]] DeviceClockSnapshot snapshot() const noexcept { return snapshot_; }

    [[nodiscard]] DeviceClockObservation observe(std::uint64_t host_timestamp,
                                                 std::uint64_t device_sample) noexcept;
    [[nodiscard]] std::optional<AudioSampleTime> sample_at(std::uint64_t host_timestamp) const noexcept;
    void reset() noexcept;

private:
    DeviceClockConfig config_{};
    bool valid_{false};
    DeviceClockSnapshot snapshot_{};
};

struct AudioEventRequest {
    std::uint64_t token{0U};
    std::uint64_t world_revision{0U};
    std::uint64_t time_map_generation{0U};
    std::uint64_t origin_tick{0U};
    AudioSampleTime target_sample{};

    [[nodiscard]] bool valid() const noexcept {
        return token != 0U && world_revision != 0U && time_map_generation != 0U;
    }
};

enum class LateEventPolicy : std::uint8_t {
    skip,
    play_now,
    quantize_next,
    bounded_catch_up,
};

enum class AudioEventStatus : std::uint8_t {
    accepted,
    invalid_map,
    invalid_event,
    stale_world_revision,
    stale_generation,
    late_skipped,
    late_catch_up_exceeded,
    overflow,
};

struct AudioEventAdmission {
    AudioEventStatus status{AudioEventStatus::invalid_event};
    AudioSampleTime scheduled_sample{};
    std::uint64_t lateness_samples{0U};

    [[nodiscard]] bool accepted() const noexcept { return status == AudioEventStatus::accepted; }
};

[[nodiscard]] const char* to_string(AudioEventStatus status) noexcept;

// Integer sample-clock mapping and bounded late-event admission. This layer
// does not mutate World and does not consult wall time or a device handle.
[[nodiscard]] std::optional<AudioSampleTime> sample_at_world_tick(const AudioTimeMap& map,
                                                                   std::uint64_t world_tick) noexcept;
[[nodiscard]] AudioEventAdmission admit_audio_event(const AudioTimeMap& map,
                                                    std::uint64_t current_sample,
                                                    const AudioEventRequest& request,
                                                    LateEventPolicy policy,
                                                    std::uint64_t quantize_frames = 0U,
                                                    std::uint64_t max_catch_up_frames = 0U) noexcept;

} // namespace vanta::audio::production
