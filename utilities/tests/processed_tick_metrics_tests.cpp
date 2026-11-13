#include "vanta/debug/processed_tick_metrics.hpp"

#include <cstdio>
#include <limits>
#include <string>

namespace {

int failures = 0;

void check(const bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void test_aggregates_actual_completed_ticks_with_wall_time() {
    vanta::debug::ProcessedTickMetrics metrics;
    metrics.record(2U, 10'000'000U);
    metrics.record(1U, 5'000'000U);
    const auto snapshot = metrics.snapshot();
    check(snapshot.processed_ticks == 3U, "only completed tick counts are accumulated");
    check(snapshot.processed_wall_ns == 15'000'000U, "stage wall durations are accumulated");
    check(snapshot.average_tick_wall_ms.has_value() && *snapshot.average_tick_wall_ms == 5.0,
          "average wall time is derived from actual completed ticks");
    check(snapshot.processed_ticks_per_second.has_value() && *snapshot.processed_ticks_per_second == 200.0,
          "headless throughput is ticks per second, not presented FPS");
    check(!snapshot.gpu_frame_ms.has_value(), "headless GPU timing remains unavailable");
}

void test_empty_zero_duration_and_overflow_boundaries() {
    vanta::debug::ProcessedTickMetrics empty;
    empty.record(0U, 8'000'000U);
    const auto empty_snapshot = empty.snapshot();
    check(empty_snapshot.processed_ticks == 0U && !empty_snapshot.processed_wall_ns.has_value(),
          "a run with no completed ticks has no timing or throughput sample");

    vanta::debug::ProcessedTickMetrics zero_duration;
    zero_duration.record(1U, 0U);
    zero_duration.record(1U, 2'000'000U);
    const auto zero_snapshot = zero_duration.snapshot();
    check(zero_snapshot.processed_ticks == 2U && !zero_snapshot.average_tick_wall_ms.has_value() &&
              !zero_snapshot.processed_ticks_per_second.has_value(),
          "zero duration invalidates aggregate timing instead of inventing a rate");

    vanta::debug::ProcessedTickMetrics overflow;
    overflow.record(std::numeric_limits<std::uint64_t>::max(), 1U);
    overflow.record(1U, 1U);
    const auto overflow_snapshot = overflow.snapshot();
    check(!overflow_snapshot.processed_ticks.has_value() && !overflow_snapshot.processed_ticks_per_second.has_value(),
          "tick-count overflow is refused without wrapping or publishing throughput");

    vanta::debug::ProcessedTickMetrics elapsed_overflow;
    elapsed_overflow.record(1U, std::numeric_limits<std::uint64_t>::max());
    elapsed_overflow.record(1U, 1U);
    const auto elapsed_snapshot = elapsed_overflow.snapshot();
    check(elapsed_snapshot.processed_ticks == 2U && !elapsed_snapshot.processed_wall_ns.has_value() &&
              !elapsed_snapshot.processed_ticks_per_second.has_value(),
          "elapsed-time overflow invalidates timing without wrapping");
}

void test_headless_summary_names_are_explicit_and_bounded() {
    vanta::debug::ProcessedTickMetrics metrics;
    metrics.record(3U, 15'000'000U);
    const std::string summary = vanta::debug::format_processed_tick_metrics(metrics.snapshot());
    check(summary.find("mode=headless scope=package_run processed_ticks=3") != std::string::npos,
          "summary identifies headless processed-tick counts");
    check(summary.find("processed_ticks_per_second=200.000") != std::string::npos,
          "summary names throughput with its processed-tick unit");
    check(summary.find("gpu_frame_ms=UNAVAILABLE presentation=none") != std::string::npos,
          "summary does not claim presented FPS or GPU timing");
    check(summary.find("presented_fps") == std::string::npos,
          "headless processed throughput is never mislabeled as presented FPS");
    check(summary.size() < 256U, "summary output stays within a fixed small bound");

    const std::string online_summary = vanta::debug::format_processed_tick_metrics(
        metrics.snapshot(), vanta::debug::ProcessedTickMetricsScope::lockstep_scenario);
    check(online_summary.find("scope=lockstep_scenario") != std::string::npos,
          "online headless summary states that its throughput scope is the lockstep scenario");
    check(online_summary.size() < 256U, "online headless summary remains bounded");

    const std::string native_game_summary = vanta::debug::format_processed_tick_metrics(
        metrics.snapshot(), vanta::debug::ProcessedTickMetricsScope::native_test_game);
    check(native_game_summary.find("scope=native_test_game") != std::string::npos,
          "standalone CMake test-game summary identifies its measurement scope");
}

} // namespace

int main() {
    test_aggregates_actual_completed_ticks_with_wall_time();
    test_empty_zero_duration_and_overflow_boundaries();
    test_headless_summary_names_are_explicit_and_bounded();
    if (failures != 0) return 1;
    std::fprintf(stdout, "PASS: bounded headless processed-tick metrics\n");
    return 0;
}
