#pragma once

#include <cstdint>

namespace vanta::platform {

// Monotonic time is suitable for scheduling, input ordering, and durations.
// It is not a wall-clock timestamp and must not be used as durable identity.
[[nodiscard]] std::uint64_t monotonic_time_nanoseconds() noexcept;

// Wall-clock time is an observation only. Callers that persist it must retain
// their own uncertainty/clock-source policy.
[[nodiscard]] std::uint64_t wall_time_nanoseconds() noexcept;

} // namespace vanta::platform
