#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace vanta::platform {

enum class ProcessStatus : std::uint8_t {
    exited, invalid_request, launch_failed, wait_failed, timed_out, cancelled, unsupported,
};

struct ProcessRequest {
    std::filesystem::path executable{};
    std::vector<std::string> arguments{};
    std::chrono::milliseconds timeout{5'000};
    const std::atomic<bool>* cancellation{nullptr};
    // Optional bounded host-side pump, executed on the caller thread while
    // waiting. Throwing aborts/reaps the child; it must not block indefinitely.
    std::function<void()> on_poll{};
};

struct ProcessResult {
    ProcessStatus status{ProcessStatus::launch_failed};
    std::uint32_t exit_code{0U};
    std::string diagnostic{};
    [[nodiscard]] bool succeeded() const noexcept { return status == ProcessStatus::exited && exit_code == 0U; }
};

// Direct argv execution, without a command shell. Standard streams are discarded.
// Windows owns a kill-on-close Job. POSIX owns a monitored process group; a
// private close-on-exec lifetime pipe also propagates caller death into nested
// run_process invocations. A timeout, cancellation, callback failure or completed
// invocation kills its group and reaps its direct executable and monitor children.
// Managed nested groups clean themselves up when their caller's lifetime pipe
// closes. Independently detached processes are outside this cooperative contract.
// Callers must keep SIGCHLD ownership stable, not auto-reap/externally reap these
// children, and not retain lifetime descriptors in unrelated forked children.
// This is not a security sandbox.
[[nodiscard]] ProcessResult run_process(const ProcessRequest& request);

} // namespace vanta::platform
