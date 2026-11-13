#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vanta::audio::production {

struct AutomationPoint {
    std::uint64_t sample{0U};
    float value{0.0F};

    [[nodiscard]] bool valid() const noexcept;
};

struct AutomationLane {
    std::uint64_t lane_id{0U};
    std::string parameter{};
    std::vector<AutomationPoint> points{};

    [[nodiscard]] bool valid(std::size_t max_points, std::size_t max_parameter_bytes) const noexcept;
};

struct AutomationConfig {
    std::size_t max_lanes{256U};
    std::size_t max_points_per_lane{16'384U};
    std::size_t max_parameter_bytes{128U};

    [[nodiscard]] bool valid() const noexcept;
};

enum class AutomationStatus : std::uint8_t {
    accepted,
    invalid_config,
    invalid_lane,
    invalid_input,
    duplicate_lane,
    missing_lane,
    stale_generation,
    capacity_exhausted,
    generation_exhausted,
};

[[nodiscard]] const char* to_string(AutomationStatus status) noexcept;

struct AutomationReceipt {
    AutomationStatus status{AutomationStatus::invalid_config};
    std::uint64_t prior_generation{0U};
    std::uint64_t active_generation{0U};
    std::uint64_t lane_id{0U};
    std::uint64_t lane_digest{0U};
    std::string diagnostic{};

    [[nodiscard]] bool accepted() const noexcept { return status == AutomationStatus::accepted; }
};

struct AutomationValueReceipt {
    AutomationStatus status{AutomationStatus::invalid_config};
    std::uint64_t generation{0U};
    float value{0.0F};
    std::string diagnostic{};

    [[nodiscard]] bool accepted() const noexcept { return status == AutomationStatus::accepted; }
};

// Native saved automation control. Lanes are generation-fenced immutable
// point sets; callers evaluate or apply them to their own buffers. No Studio
// UI, World, filesystem, or realtime callback authority is acquired.
class AutomationLaneStore final {
public:
    explicit AutomationLaneStore(AutomationConfig config = {});

    [[nodiscard]] bool valid() const noexcept { return valid_; }
    [[nodiscard]] const AutomationConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    [[nodiscard]] std::size_t lane_count() const noexcept { return lanes_.size(); }
    [[nodiscard]] const std::vector<AutomationLane>& lanes() const noexcept { return lanes_; }

    [[nodiscard]] AutomationReceipt save(const AutomationLane& lane,
                                         std::uint64_t expected_generation = 0U);
    // Atomically replaces an existing lane only when the caller holds the active generation.
    [[nodiscard]] AutomationReceipt replace(const AutomationLane& lane,
                                            std::uint64_t expected_generation);
    [[nodiscard]] AutomationReceipt remove(std::uint64_t lane_id,
                                           std::uint64_t expected_generation);
    [[nodiscard]] AutomationValueReceipt evaluate(std::uint64_t lane_id, std::uint64_t sample,
                                                  std::uint64_t expected_generation = 0U) const;
    [[nodiscard]] AutomationStatus apply_gain(std::uint64_t lane_id, std::uint64_t start_sample,
                                              std::span<float> buffer,
                                              std::uint64_t expected_generation = 0U) const noexcept;
    // Evaluates once per frame and applies the same gain to every interleaved channel.
    [[nodiscard]] AutomationStatus apply_gain_interleaved(std::uint64_t lane_id, std::uint64_t start_sample,
                                                          std::span<float> buffer, std::size_t channels,
                                                          std::uint64_t expected_generation = 0U) const noexcept;
    void clear() noexcept;

private:
    [[nodiscard]] static std::uint64_t digest(const AutomationLane& lane) noexcept;
    [[nodiscard]] const AutomationLane* find(std::uint64_t lane_id) const noexcept;

    AutomationConfig config_{};
    bool valid_{false};
    std::uint64_t generation_{1U};
    std::vector<AutomationLane> lanes_{};
};

} // namespace vanta::audio::production
