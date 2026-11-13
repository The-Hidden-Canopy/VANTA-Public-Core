#include "vanta/platform/clock.hpp"

#include <chrono>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace vanta::platform {

#if defined(_WIN32)

std::uint64_t monotonic_time_nanoseconds() noexcept {
    static const LARGE_INTEGER frequency = [] {
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return value;
    }();
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    if (frequency.QuadPart <= 0) return 0;
    const auto seconds = static_cast<std::uint64_t>(counter.QuadPart / frequency.QuadPart);
    const auto remainder = static_cast<std::uint64_t>(counter.QuadPart % frequency.QuadPart);
    return (seconds * 1'000'000'000ULL) +
           ((remainder * 1'000'000'000ULL) / static_cast<std::uint64_t>(frequency.QuadPart));
}

std::uint64_t wall_time_nanoseconds() noexcept {
    FILETIME file_time{};
    using GetSystemTimePreciseAsFileTimeFn = VOID(WINAPI*)(LPFILETIME);
    static const auto precise = reinterpret_cast<GetSystemTimePreciseAsFileTimeFn>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemTimePreciseAsFileTime"));
    if (precise != nullptr) {
        precise(&file_time);
    } else {
        GetSystemTimeAsFileTime(&file_time);
    }
    ULARGE_INTEGER ticks{};
    ticks.LowPart = file_time.dwLowDateTime;
    ticks.HighPart = file_time.dwHighDateTime;
    constexpr std::uint64_t kUnixEpochFileTimeTicks = 116'444'736'000'000'000ULL;
    if (ticks.QuadPart <= kUnixEpochFileTimeTicks) return 0;
    return (ticks.QuadPart - kUnixEpochFileTimeTicks) * 100ULL;
}

#else

std::uint64_t monotonic_time_nanoseconds() noexcept {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::steady_clock::now().time_since_epoch())
                                            .count());
}

std::uint64_t wall_time_nanoseconds() noexcept {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::system_clock::now().time_since_epoch())
                                            .count());
}

#endif

} // namespace vanta::platform
