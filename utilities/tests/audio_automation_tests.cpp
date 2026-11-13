#include "vanta/audio/automation.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace vanta::audio::production;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_saved_automation_matches_bounce() {
    AutomationLaneStore store({.max_lanes = 2U, .max_points_per_lane = 8U, .max_parameter_bytes = 32U});
    const AutomationLane gain{.lane_id = 7U,
                              .parameter = "bus.gain",
                              .points = {{.sample = 0U, .value = 0.5F},
                                         {.sample = 4U, .value = 1.0F},
                                         {.sample = 8U, .value = 0.25F}}};
    require(store.valid() && store.save(gain, 2U).status == AutomationStatus::stale_generation,
            "stale automation save must fail before mutating lanes");
    const auto saved = store.save(gain);
    require(saved.accepted() && saved.lane_digest != 0U && store.lane_count() == 1U,
            "valid automation lane must save with a digest");
    const auto midpoint = store.evaluate(7U, 2U, saved.active_generation);
    require(midpoint.accepted() && std::fabs(midpoint.value - 0.75F) < 0.0001F,
            "automation must linearly interpolate between sample points");
    std::vector<float> bounced(8U, 1.0F);
    require(store.apply_gain(7U, 0U, bounced, saved.active_generation) == AutomationStatus::accepted,
            "saved automation must apply to a caller-owned bounce buffer");
    const std::vector<float> expected{0.5F, 0.625F, 0.75F, 0.875F, 1.0F, 0.8125F, 0.625F, 0.4375F};
    for (std::size_t index = 0U; index < bounced.size(); ++index) {
        require(std::fabs(bounced[index] - expected[index]) < 0.0001F,
                "automation-applied bounce must match deterministic expected gains");
    }
    require(store.evaluate(7U, 0U, 1U).status == AutomationStatus::stale_generation,
            "stale automation evaluation must fail closed");
    require(store.remove(7U, saved.active_generation - 1U).status == AutomationStatus::stale_generation,
            "stale automation removal must preserve the saved lane");
    require(store.remove(7U, saved.active_generation).accepted() && store.lane_count() == 0U,
            "current-generation removal must retire the lane");
}

void test_automation_boundaries() {
    AutomationLaneStore store({.max_lanes = 1U, .max_points_per_lane = 2U, .max_parameter_bytes = 8U});
    const AutomationLane unsorted{.lane_id = 1U,
                                  .parameter = "gain",
                                  .points = {{.sample = 4U, .value = 1.0F}, {.sample = 4U, .value = 0.0F}}};
    require(store.save(unsorted).status == AutomationStatus::invalid_lane,
            "duplicate automation sample positions must fail closed");
    const AutomationLane invalid_value{.lane_id = 1U,
                                       .parameter = "gain",
                                       .points = {{.sample = 0U, .value = std::numeric_limits<float>::quiet_NaN()}}};
    require(store.save(invalid_value).status == AutomationStatus::invalid_lane,
            "non-finite automation values must fail closed");
    const AutomationLane valid{.lane_id = 1U,
                               .parameter = "gain",
                               .points = {{.sample = 0U, .value = 1.0F}, {.sample = 2U, .value = 0.0F}}};
    require(store.save(valid).accepted() &&
                store.save(AutomationLane{.lane_id = 1U, .parameter = "gain", .points = {{0U, 1.0F}}}).status ==
                    AutomationStatus::duplicate_lane,
            "automation lane ids must remain unique");
    std::vector<float> invalid_buffer{1.0F, std::numeric_limits<float>::infinity()};
    const auto before = invalid_buffer;
    require(store.apply_gain(1U, 0U, invalid_buffer) == AutomationStatus::invalid_input &&
                invalid_buffer == before,
            "invalid bounce input must not receive a partial automation write");
    require(store.save(AutomationLane{.lane_id = 2U, .parameter = "gain", .points = {{0U, 1.0F}}}).status ==
                AutomationStatus::capacity_exhausted,
            "automation lane capacity must be explicit");
    require(store.evaluate(99U, 0U).status == AutomationStatus::missing_lane,
            "unknown automation lanes must fail closed");
    AutomationLaneStore parameter_store({.max_lanes = 3U, .max_points_per_lane = 2U, .max_parameter_bytes = 16U});
    require(parameter_store.save(AutomationLane{.lane_id = 3U,
                                                 .parameter = "bus.pan",
                                                 .points = {{.sample = 0U, .value = 0.0F}}})
                .accepted(),
            "non-gain automation parameters may be saved for control-side inspection");
    std::vector<float> gain_buffer{1.0F};
    require(parameter_store.apply_gain(3U, 0U, gain_buffer) == AutomationStatus::invalid_input &&
                gain_buffer[0] == 1.0F,
            "a non-gain lane must not be applied as a gain lane");
    const AutomationLane false_positive{.lane_id = 4U,
                                        .parameter = "not_gain",
                                        .points = {{0U, 0.5F}}};
    require(parameter_store.save(false_positive).accepted() &&
                parameter_store.apply_gain(4U, 0U, gain_buffer) == AutomationStatus::invalid_input &&
                gain_buffer[0] == 1.0F,
            "gain substrings outside the final parameter segment must not authorize gain application");
    const AutomationLane wrong_segment{.lane_id = 5U,
                                       .parameter = "gain.attack",
                                       .points = {{0U, 0.5F}}};
    require(parameter_store.save(wrong_segment).accepted() &&
                parameter_store.apply_gain(5U, 0U, gain_buffer) == AutomationStatus::invalid_input &&
                gain_buffer[0] == 1.0F,
            "a gain subproperty must not be applied as a gain parameter");
}

void test_interleaved_gain_and_replacement_boundaries() {
    AutomationLaneStore store({.max_lanes = 1U, .max_points_per_lane = 4U, .max_parameter_bytes = 32U});
    AutomationLane lane{.lane_id = 1U, .parameter = "master.gain", .points = {{0U, 0.5F}, {2U, 1.0F}}};
    const auto saved = store.save(lane);
    require(saved.accepted(), "interleaved fixture must save through the normal receipt path");
    std::vector<float> stereo{1.0F, -1.0F, 1.0F, -1.0F, 1.0F, -1.0F};
    require(store.apply_gain_interleaved(1U, 0U, stereo, 2U, saved.active_generation) ==
                AutomationStatus::accepted &&
                stereo == std::vector<float>({0.5F, -0.5F, 0.75F, -0.75F, 1.0F, -1.0F}),
            "stereo automation must use one timeline sample for both channels");
    const auto before = stereo;
    require(store.apply_gain_interleaved(1U, 0U, stereo, 0U, saved.active_generation) ==
                AutomationStatus::invalid_input && stereo == before,
            "zero channels must fail without writing samples");
    require(store.apply_gain_interleaved(1U, 0U, stereo, 4U, saved.active_generation) ==
                AutomationStatus::invalid_input && stereo == before,
            "an incomplete interleaved frame must fail without writing samples");
    require(store.apply_gain_interleaved(1U, std::numeric_limits<std::uint64_t>::max(), stereo, 2U,
                                         saved.active_generation) == AutomationStatus::invalid_input && stereo == before,
            "timeline overflow must fail without writing samples");
    lane.points.front().value = 0.25F;
    require(store.replace(lane, saved.active_generation - 1U).status == AutomationStatus::stale_generation &&
                store.generation() == saved.active_generation && store.evaluate(1U, 0U).value == 0.5F,
            "stale replacement must preserve the lane and generation");
    const auto replaced = store.replace(lane, saved.active_generation);
    require(replaced.accepted() && replaced.prior_generation == saved.active_generation &&
                replaced.active_generation == saved.active_generation + 1U && replaced.lane_digest != saved.lane_digest &&
                store.evaluate(1U, 0U).value == 0.25F,
            "current replacement must emit a new generation and content digest");
    require(store.apply_gain_interleaved(1U, 0U, stereo, 2U, saved.active_generation) ==
                AutomationStatus::stale_generation && stereo == before,
            "stale gain application must preserve all channels");
    lane.points.front().value = std::numeric_limits<float>::quiet_NaN();
    require(store.replace(lane, replaced.active_generation).status == AutomationStatus::invalid_lane &&
                store.generation() == replaced.active_generation && store.evaluate(1U, 0U).value == 0.25F,
            "invalid replacement must preserve the admitted lane and receipt generation");
}

} // namespace

int main() {
    try {
        test_saved_automation_matches_bounce();
        test_automation_boundaries();
        test_interleaved_gain_and_replacement_boundaries();
        std::cout << "VANTA native automation tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "VANTA native automation test failure: " << error.what() << '\n';
        return 1;
    }
}
