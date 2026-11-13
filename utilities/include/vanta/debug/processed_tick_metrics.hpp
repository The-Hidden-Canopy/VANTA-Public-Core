#pragma once

#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

namespace vanta::debug {

// Headless simulation work has no window presentation. Keep its throughput
// separate from successful-present metrics while retaining a constant-size
// aggregate for multi-stage runs such as save/resume.
struct ProcessedTickMetricsSnapshot {
    std::optional<std::uint64_t> processed_ticks{};
    std::optional<std::uint64_t> processed_wall_ns{};
    std::optional<double> average_tick_wall_ms{};
    std::optional<double> processed_ticks_per_second{};
    std::optional<double> gpu_frame_ms{};
};

enum class ProcessedTickMetricsScope : std::uint8_t { package_run, lockstep_scenario, native_test_game };

class ProcessedTickMetrics {
public:
    // Adds only actual completed ticks and their measured elapsed wall time.
    // A zero duration or counter overflow keeps counts bounded and invalidates
    // timing instead of wrapping or manufacturing a throughput value.
    void record(const std::uint64_t completed_ticks, const std::uint64_t elapsed_wall_ns) noexcept {
        if (completed_ticks == 0U) return;
        if (tick_count_available_) {
            if (completed_ticks > std::numeric_limits<std::uint64_t>::max() - processed_ticks_) {
                processed_ticks_ = std::numeric_limits<std::uint64_t>::max();
                tick_count_available_ = false;
            } else {
                processed_ticks_ += completed_ticks;
            }
        }

        if (!timing_available_) return;
        if (elapsed_wall_ns == 0U ||
            elapsed_wall_ns > std::numeric_limits<std::uint64_t>::max() - processed_wall_ns_) {
            timing_available_ = false;
            return;
        }
        processed_wall_ns_ += elapsed_wall_ns;
    }

    [[nodiscard]] ProcessedTickMetricsSnapshot snapshot() const noexcept {
        ProcessedTickMetricsSnapshot result{};
        if (tick_count_available_) result.processed_ticks = processed_ticks_;
        if (!tick_count_available_ || !timing_available_ || processed_ticks_ == 0U || processed_wall_ns_ == 0U)
            return result;

        result.processed_wall_ns = processed_wall_ns_;
        result.average_tick_wall_ms = static_cast<double>(processed_wall_ns_) /
                                      1'000'000.0 / static_cast<double>(processed_ticks_);
        result.processed_ticks_per_second = static_cast<double>(processed_ticks_) * 1'000'000'000.0 /
                                            static_cast<double>(processed_wall_ns_);
        return result;
    }

private:
    std::uint64_t processed_ticks_{};
    std::uint64_t processed_wall_ns_{};
    bool tick_count_available_{true};
    bool timing_available_{true};
};

[[nodiscard]] inline std::string format_processed_tick_metrics(
    const ProcessedTickMetricsSnapshot& metrics,
    const ProcessedTickMetricsScope scope = ProcessedTickMetricsScope::package_run) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "  performance: mode=headless scope="
           << (scope == ProcessedTickMetricsScope::lockstep_scenario
                   ? "lockstep_scenario"
                   : scope == ProcessedTickMetricsScope::native_test_game ? "native_test_game" : "package_run")
           << " processed_ticks=";
    if (metrics.processed_ticks.has_value()) output << *metrics.processed_ticks;
    else output << "UNAVAILABLE";
    output << " average_tick_wall_ms=";
    if (metrics.average_tick_wall_ms.has_value()) output << std::fixed << std::setprecision(3) << *metrics.average_tick_wall_ms;
    else output << "UNAVAILABLE";
    output << " processed_ticks_per_second=";
    if (metrics.processed_ticks_per_second.has_value())
        output << std::fixed << std::setprecision(3) << *metrics.processed_ticks_per_second;
    else output << "UNAVAILABLE";
    output << " gpu_frame_ms=UNAVAILABLE presentation=none\n";
    return output.str();
}

} // namespace vanta::debug
