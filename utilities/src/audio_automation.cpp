#include "vanta/audio/automation.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace vanta::audio::production {

namespace {

void mix(std::uint64_t& hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
    hash *= 0x100000001B3ULL;
}

} // namespace

bool AutomationPoint::valid() const noexcept {
    return std::isfinite(value) && std::fabs(value) <= 8.0F;
}

bool AutomationLane::valid(std::size_t max_points, std::size_t max_parameter_bytes) const noexcept {
    if (lane_id == 0U || parameter.empty() || parameter.size() > max_parameter_bytes || points.empty() ||
        points.size() > max_points || parameter.find_first_of("\r\n\t") != std::string::npos) {
        return false;
    }
    std::uint64_t previous_sample = 0U;
    bool first = true;
    for (const AutomationPoint& point : points) {
        if (!point.valid() || (!first && point.sample <= previous_sample)) return false;
        previous_sample = point.sample;
        first = false;
    }
    return true;
}

bool AutomationConfig::valid() const noexcept {
    return max_lanes > 0U && max_lanes <= 4'096U && max_points_per_lane > 0U && max_points_per_lane <= 1'000'000U &&
           max_parameter_bytes > 0U && max_parameter_bytes <= 4'096U;
}

const char* to_string(AutomationStatus status) noexcept {
    switch (status) {
    case AutomationStatus::accepted: return "accepted";
    case AutomationStatus::invalid_config: return "invalid_config";
    case AutomationStatus::invalid_lane: return "invalid_lane";
    case AutomationStatus::invalid_input: return "invalid_input";
    case AutomationStatus::duplicate_lane: return "duplicate_lane";
    case AutomationStatus::missing_lane: return "missing_lane";
    case AutomationStatus::stale_generation: return "stale_generation";
    case AutomationStatus::capacity_exhausted: return "capacity_exhausted";
    case AutomationStatus::generation_exhausted: return "generation_exhausted";
    }
    return "unknown";
}

AutomationLaneStore::AutomationLaneStore(AutomationConfig config) : config_(config), valid_(config.valid()) {
    if (valid_) lanes_.reserve(config_.max_lanes);
}

std::uint64_t AutomationLaneStore::digest(const AutomationLane& lane) noexcept {
    std::uint64_t hash = 0xCBF29CE484222325ULL;
    mix(hash, lane.lane_id);
    mix(hash, lane.parameter.size());
    for (const char character : lane.parameter) mix(hash, static_cast<std::uint8_t>(character));
    for (const AutomationPoint& point : lane.points) {
        mix(hash, point.sample);
        mix(hash, std::bit_cast<std::uint32_t>(point.value));
    }
    return hash == 0U ? 1U : hash;
}

const AutomationLane* AutomationLaneStore::find(std::uint64_t lane_id) const noexcept {
    const auto found = std::find_if(lanes_.begin(), lanes_.end(), [lane_id](const AutomationLane& lane) {
        return lane.lane_id == lane_id;
    });
    return found == lanes_.end() ? nullptr : &*found;
}

AutomationReceipt AutomationLaneStore::save(const AutomationLane& lane, std::uint64_t expected_generation) {
    AutomationReceipt receipt{.status = AutomationStatus::invalid_config,
                              .prior_generation = generation_,
                              .active_generation = generation_,
                              .lane_id = lane.lane_id};
    if (!valid_) {
        receipt.diagnostic = "automation store configuration is invalid";
        return receipt;
    }
    if (expected_generation != 0U && expected_generation != generation_) {
        receipt.status = AutomationStatus::stale_generation;
        receipt.diagnostic = "automation upsert used a stale generation";
        return receipt;
    }
    if (!lane.valid(config_.max_points_per_lane, config_.max_parameter_bytes)) {
        receipt.status = AutomationStatus::invalid_lane;
        receipt.diagnostic = "automation lane points or parameter are invalid";
        return receipt;
    }
    if (find(lane.lane_id) != nullptr) {
        receipt.status = AutomationStatus::duplicate_lane;
        receipt.diagnostic = "automation lane id is already present";
        return receipt;
    }
    if (lanes_.size() >= config_.max_lanes) {
        receipt.status = AutomationStatus::capacity_exhausted;
        receipt.diagnostic = "automation lane capacity is exhausted";
        return receipt;
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        receipt.status = AutomationStatus::generation_exhausted;
        receipt.diagnostic = "automation generation is exhausted";
        return receipt;
    }
    lanes_.push_back(lane);
    ++generation_;
    receipt.status = AutomationStatus::accepted;
    receipt.active_generation = generation_;
    receipt.lane_digest = digest(lane);
    receipt.diagnostic = "automation lane saved";
    return receipt;
}

AutomationReceipt AutomationLaneStore::replace(const AutomationLane& lane, std::uint64_t expected_generation) {
    AutomationReceipt receipt{.status = AutomationStatus::invalid_config,
                              .prior_generation = generation_,
                              .active_generation = generation_,
                              .lane_id = lane.lane_id};
    if (!valid_) {
        receipt.diagnostic = "automation store configuration is invalid";
        return receipt;
    }
    if (expected_generation != generation_) {
        receipt.status = AutomationStatus::stale_generation;
        receipt.diagnostic = "automation replacement used a stale generation";
        return receipt;
    }
    if (!lane.valid(config_.max_points_per_lane, config_.max_parameter_bytes)) {
        receipt.status = AutomationStatus::invalid_lane;
        receipt.diagnostic = "automation lane points or parameter are invalid";
        return receipt;
    }
    const auto found = std::find_if(lanes_.begin(), lanes_.end(), [&lane](const AutomationLane& value) {
        return value.lane_id == lane.lane_id;
    });
    if (found == lanes_.end()) {
        receipt.status = AutomationStatus::missing_lane;
        receipt.diagnostic = "automation lane is not present";
        return receipt;
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
        receipt.status = AutomationStatus::generation_exhausted;
        receipt.diagnostic = "automation generation is exhausted";
        return receipt;
    }

    AutomationLane candidate = lane;
    *found = std::move(candidate);
    ++generation_;
    receipt.status = AutomationStatus::accepted;
    receipt.active_generation = generation_;
    receipt.lane_digest = digest(*found);
    receipt.diagnostic = "automation lane replaced";
    return receipt;
}

AutomationReceipt AutomationLaneStore::remove(std::uint64_t lane_id, std::uint64_t expected_generation) {
    AutomationReceipt receipt{.status = AutomationStatus::invalid_config,
                              .prior_generation = generation_,
                              .active_generation = generation_,
                              .lane_id = lane_id};
    if (!valid_) {
        receipt.diagnostic = "automation store configuration is invalid";
        return receipt;
    }
    if (expected_generation != generation_) {
        receipt.status = AutomationStatus::stale_generation;
        receipt.diagnostic = "automation removal used a stale generation";
        return receipt;
    }
    const auto found = std::find_if(lanes_.begin(), lanes_.end(), [lane_id](const AutomationLane& lane) {
        return lane.lane_id == lane_id;
    });
    if (found == lanes_.end()) {
        receipt.status = AutomationStatus::missing_lane;
        receipt.diagnostic = "automation lane is not present";
        return receipt;
    }
    lanes_.erase(found);
    if (generation_ != std::numeric_limits<std::uint64_t>::max()) ++generation_;
    receipt.status = AutomationStatus::accepted;
    receipt.active_generation = generation_;
    receipt.diagnostic = "automation lane removed";
    return receipt;
}

AutomationValueReceipt AutomationLaneStore::evaluate(std::uint64_t lane_id, std::uint64_t sample,
                                                     std::uint64_t expected_generation) const {
    AutomationValueReceipt result{.status = AutomationStatus::invalid_config, .generation = generation_};
    if (!valid_) {
        result.diagnostic = "automation store configuration is invalid";
        return result;
    }
    if (expected_generation != 0U && expected_generation != generation_) {
        result.status = AutomationStatus::stale_generation;
        result.diagnostic = "automation evaluation used a stale generation";
        return result;
    }
    const AutomationLane* lane = find(lane_id);
    if (lane == nullptr) {
        result.status = AutomationStatus::missing_lane;
        result.diagnostic = "automation lane is not present";
        return result;
    }
    const auto upper = std::upper_bound(lane->points.begin(), lane->points.end(), sample,
                                        [](std::uint64_t value, const AutomationPoint& point) {
                                            return value < point.sample;
                                        });
    if (upper == lane->points.begin()) {
        result.value = lane->points.front().value;
    } else if (upper == lane->points.end()) {
        result.value = lane->points.back().value;
    } else {
        const AutomationPoint& left = *(upper - 1U);
        const AutomationPoint& right = *upper;
        const std::uint64_t distance = right.sample - left.sample;
        const std::uint64_t offset = sample - left.sample;
        const float blend = static_cast<float>(static_cast<double>(offset) / static_cast<double>(distance));
        result.value = left.value + (right.value - left.value) * blend;
    }
    result.status = AutomationStatus::accepted;
    result.diagnostic = "automation value evaluated";
    return result;
}

AutomationStatus AutomationLaneStore::apply_gain(std::uint64_t lane_id, std::uint64_t start_sample,
                                                 std::span<float> buffer,
                                                 std::uint64_t expected_generation) const noexcept {
    return apply_gain_interleaved(lane_id, start_sample, buffer, 1U, expected_generation);
}

AutomationStatus AutomationLaneStore::apply_gain_interleaved(std::uint64_t lane_id, std::uint64_t start_sample,
                                                             std::span<float> buffer, std::size_t channels,
                                                             std::uint64_t expected_generation) const noexcept {
    if (!valid_) return AutomationStatus::invalid_config;
    if (expected_generation != 0U && expected_generation != generation_) return AutomationStatus::stale_generation;
    const AutomationLane* lane = find(lane_id);
    if (lane == nullptr) return AutomationStatus::missing_lane;
    const bool gain_parameter =
        lane->parameter == "gain" ||
        (lane->parameter.size() > 5U &&
         lane->parameter.compare(lane->parameter.size() - 5U, 5U, ".gain") == 0);
    if (channels == 0U || buffer.size() % channels != 0U || !gain_parameter) {
        return AutomationStatus::invalid_input;
    }
    if (std::any_of(lane->points.begin(), lane->points.end(), [](const AutomationPoint& point) {
            return point.value < 0.0F;
        })) {
        return AutomationStatus::invalid_input;
    }
    const std::size_t frame_count = buffer.size() / channels;
    if constexpr (sizeof(std::size_t) > sizeof(std::uint64_t)) {
        if (frame_count > static_cast<std::size_t>(std::numeric_limits<std::uint64_t>::max())) {
            return AutomationStatus::invalid_input;
        }
    }
    const std::uint64_t frame_count_u64 = static_cast<std::uint64_t>(frame_count);
    if (start_sample > std::numeric_limits<std::uint64_t>::max() - frame_count_u64) {
        return AutomationStatus::invalid_input;
    }
    for (const float sample : buffer) {
        if (!std::isfinite(sample) || std::fabs(sample) > 8.0F) return AutomationStatus::invalid_input;
    }
    for (std::size_t frame = 0U; frame < frame_count; ++frame) {
        const std::uint64_t sample = start_sample + static_cast<std::uint64_t>(frame);
        const auto upper = std::upper_bound(lane->points.begin(), lane->points.end(), sample,
                                            [](std::uint64_t value, const AutomationPoint& point) {
                                                return value < point.sample;
                                            });
        float gain = lane->points.front().value;
        if (upper == lane->points.end()) {
            gain = lane->points.back().value;
        } else if (upper != lane->points.begin()) {
            const AutomationPoint& left = *(upper - 1U);
            const AutomationPoint& right = *upper;
            const std::uint64_t distance = right.sample - left.sample;
            const std::uint64_t offset = sample - left.sample;
            const float blend = static_cast<float>(static_cast<double>(offset) / static_cast<double>(distance));
            gain = left.value + (right.value - left.value) * blend;
        }
        if (!std::isfinite(gain)) return AutomationStatus::invalid_input;
        const std::size_t offset = frame * channels;
        for (std::size_t channel = 0U; channel < channels; ++channel) {
            buffer[offset + channel] *= gain;
        }
    }
    return AutomationStatus::accepted;
}

void AutomationLaneStore::clear() noexcept {
    lanes_.clear();
    if (generation_ != std::numeric_limits<std::uint64_t>::max()) ++generation_;
}

} // namespace vanta::audio::production
