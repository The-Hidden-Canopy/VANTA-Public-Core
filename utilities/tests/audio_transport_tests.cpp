#include "vanta/audio/transport.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using namespace vanta::audio::production;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

AudioTimeMap map() {
    return {.world_tick = 100U,
            .world_revision = 7U,
            .engine_tick_rate = 60U,
            .sample_rate = 48'000U,
            .sample_anchor = {1'000U},
            .tempo_map_id = 9U,
            .generation = 2U};
}

void test_integer_world_to_sample_mapping() {
    const auto sample = sample_at_world_tick(map(), 160U);
    require(sample.has_value() && sample->value == 49'000U,
            "world tick mapping must use the declared integer sample clock");
    require(!sample_at_world_tick(map(), 99U).has_value(), "pre-anchor ticks must not wrap the sample clock");
    auto invalid = map();
    invalid.sample_rate = 0U;
    require(!sample_at_world_tick(invalid, 160U).has_value(), "invalid maps must fail closed");
    auto overflowing = map();
    overflowing.world_tick = 0U;
    require(!sample_at_world_tick(overflowing, std::numeric_limits<std::uint64_t>::max()).has_value(),
            "sample-clock multiplication overflow must fail closed");
}

void test_late_event_policies_and_stale_inputs() {
    const AudioEventRequest request{.token = 11U, .world_revision = 7U, .time_map_generation = 2U,
                                    .origin_tick = 160U,
                                    .target_sample = {900U}};
    require(admit_audio_event(map(), 1'000U, request, LateEventPolicy::skip).status ==
                AudioEventStatus::late_skipped,
            "skip policy must retain explicit late evidence");
    const auto quantized = admit_audio_event(map(), 1'000U, request, LateEventPolicy::quantize_next, 512U);
    require(quantized.accepted() && quantized.scheduled_sample.value == 1'024U,
            "quantized late events must land on the next declared boundary");
    const auto stale = admit_audio_event(
        map(), 1'000U, AudioEventRequest{.token = 11U, .world_revision = 6U, .time_map_generation = 2U,
                                         .origin_tick = 160U,
                                         .target_sample = {1'100U}},
        LateEventPolicy::play_now);
    require(stale.status == AudioEventStatus::stale_world_revision,
            "events from a different World revision must fail closed");
    const auto stale_map = admit_audio_event(
        map(), 1'000U,
        AudioEventRequest{.token = 11U, .world_revision = 7U, .time_map_generation = 1U, .origin_tick = 160U,
                          .target_sample = {1'100U}},
        LateEventPolicy::play_now);
    require(stale_map.status == AudioEventStatus::stale_generation,
            "events from an older sample-clock generation must fail closed");
    const auto bounded = admit_audio_event(map(), 1'000U, request, LateEventPolicy::bounded_catch_up, 0U, 50U);
    require(bounded.status == AudioEventStatus::late_catch_up_exceeded,
            "catch-up policy must enforce its explicit budget");
    const auto within_budget = admit_audio_event(map(), 920U, request, LateEventPolicy::bounded_catch_up, 0U, 50U);
    require(within_budget.accepted() && within_budget.scheduled_sample.value == 920U,
            "bounded catch-up must retain a late event within its declared budget");
    const auto malformed = admit_audio_event(
        map(), 1'000U,
        AudioEventRequest{.token = 0U, .world_revision = 7U, .time_map_generation = 2U, .origin_tick = 160U,
                          .target_sample = {900U}},
        LateEventPolicy::play_now);
    require(malformed.status == AudioEventStatus::invalid_event,
            "events without a stable token must fail closed");
}

void test_device_clock_rejects_regression_and_drift() {
    DeviceClockSynchronizer clock({.sample_rate = 48'000U,
                                   .timestamp_units_per_second = 1'000'000'000U,
                                   .max_error_frames = 2U,
                                   .max_rate_error_ppm = 100U});
    require(clock.valid(), "device clock fixture must be valid");
    require(clock.observe(1'000'000'000U, 10'000U).accepted(), "device clock anchor must be accepted");
    const auto nominal = clock.observe(1'010'000'000U, 10'480U);
    require(nominal.accepted() && nominal.expected_delta_frames == 480U && nominal.error_frames == 0U,
            "device clock must map a nominal endpoint interval to exact samples");
    require(clock.sample_at(1'020'000'000U).value() == AudioSampleTime{10'960U},
            "device clock sample lookup must remain anchored to integer endpoint time");
    require(clock.observe(1'009'000'000U, 10'432U).status == DeviceClockStatus::timestamp_regression,
            "timestamp regression must fail closed");
    require(clock.observe(1'020'000'000U, 10'479U).status == DeviceClockStatus::sample_regression,
            "device sample regression must fail closed");
    require(clock.observe(1'020'000'000U, 11'000U).status == DeviceClockStatus::drift_exceeded,
            "endpoint drift beyond the declared tolerance must fail closed");
    require(clock.snapshot().last_timestamp == 1'010'000'000U && clock.snapshot().last_sample == 10'480U,
            "rejected endpoint observations must not move the accepted clock anchor");

    DeviceClockSynchronizer invalid({.sample_rate = 0U});
    require(!invalid.valid() && invalid.observe(1U, 1U).status == DeviceClockStatus::invalid_config,
            "invalid device clock configuration must remain explicit");
    clock.reset();
    require(!clock.sample_at(1'000'000'000U).has_value() && clock.snapshot().generation == 1U,
            "reset must clear the anchor and start a new clock generation");
}

void test_tempo_map_handles_constant_and_ramped_sections() {
    const TempoMap map{.sample_rate = 48'000U,
                       .ticks_per_quarter = 960U,
                       .sample_anchor = {2'000U},
                       .ramps = {{.start_beat_tick = 0U,
                                  .end_beat_tick = 960U,
                                  .start_milli_bpm = 120'000U,
                                  .end_milli_bpm = 120'000U},
                                 {.start_beat_tick = 960U,
                                  .end_beat_tick = 1'920U,
                                  .start_milli_bpm = 120'000U,
                                  .end_milli_bpm = 60'000U}}};
    require(map.valid(), "tempo map fixture must be contiguous and bounded");
    require(sample_at_beat(map, 960U).value() == AudioSampleTime{26'000U},
            "constant tempo quarter note must map to exact samples");
    const auto ramp_end = sample_at_beat(map, 1'920U);
    require(ramp_end.has_value() && ramp_end->value > 59'000U && ramp_end->value < 60'000U,
            "tempo ramp must integrate between its endpoint rates");
    const auto round_trip = beat_at_sample(map, *ramp_end);
    require(round_trip.has_value() && *round_trip >= 1'919U && *round_trip <= 1'920U,
            "tempo ramp sample mapping must round trip at a sample boundary");
    const auto held = sample_at_beat(map, 2'880U);
    require(held.has_value() && held->value > ramp_end->value + 47'000U,
            "the final ramp value must be held after its declared end");

    TempoMap gap = map;
    gap.ramps[1].start_beat_tick = 961U;
    require(!gap.valid(), "tempo map gaps must fail closed");
    TempoMap invalid_bpm = map;
    invalid_bpm.ramps.front().start_milli_bpm = 0U;
    require(!invalid_bpm.valid(), "zero tempo must fail closed");
    require(!beat_at_sample(map, AudioSampleTime{1'999U}).has_value(),
            "samples before the tempo anchor must fail closed");
}

void test_time_signatures_markers_and_bar_positions_are_bounded() {
    TempoMap map{.sample_rate = 48'000U,
                 .ticks_per_quarter = 960U,
                 .sample_anchor = {0U},
                 .ramps = {{.start_beat_tick = 0U,
                            .end_beat_tick = 1'920U,
                            .start_milli_bpm = 120'000U,
                            .end_milli_bpm = 120'000U}},
                 .time_signatures = {{.start_beat_tick = 0U, .numerator = 4U, .denominator = 4U},
                                     {.start_beat_tick = 15'360U, .numerator = 7U, .denominator = 8U}},
                 .markers = {{.id = 1U, .beat_tick = 0U, .label = "intro"},
                             {.id = 2U, .beat_tick = 15'360U, .label = "odd meter"}}};
    require(map.valid(), "time-signature changes must be valid at bar boundaries");
    const auto position = musical_position_at_beat(map, 15'360U + 6U * 480U + 120U);
    require(position.has_value() && position->bar_index == 4U && position->beat_index == 6U &&
                position->tick_in_beat == 120U && position->numerator == 7U && position->denominator == 8U,
            "beat-to-bar mapping must preserve the 7/8 section and tick offset");
    TempoMap off_boundary = map;
    off_boundary.time_signatures[1].start_beat_tick = 3'000U;
    require(!off_boundary.valid(), "a time-signature change inside a bar must fail closed");
    TempoMap duplicate_marker = map;
    duplicate_marker.markers.push_back({.id = 2U, .beat_tick = 4'000U, .label = "duplicate"});
    require(!duplicate_marker.valid(), "duplicate marker identities must fail closed");
    TempoMap unsorted_markers = map;
    unsorted_markers.markers = {{.id = 2U, .beat_tick = 3'840U, .label = "later"},
                                {.id = 1U, .beat_tick = 0U, .label = "earlier"}};
    require(!unsorted_markers.valid(), "marker order must remain deterministic");
    TempoMap default_grid = map;
    default_grid.time_signatures.clear();
    const auto default_position = musical_position_at_beat(default_grid, 960U);
    require(default_position.has_value() && default_position->bar_index == 0U &&
                default_position->beat_index == 1U && default_position->denominator == 4U,
            "legacy maps without signatures must retain the conventional 4/4 grid");
}

} // namespace

int main() {
    try {
        test_integer_world_to_sample_mapping();
        test_late_event_policies_and_stale_inputs();
        test_device_clock_rejects_regression_and_drift();
        test_tempo_map_handles_constant_and_ramped_sections();
        test_time_signatures_markers_and_bar_positions_are_bounded();
        std::cout << "VANTA audio transport tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA audio transport test failure: " << error.what() << '\n';
        return 1;
    }
}
