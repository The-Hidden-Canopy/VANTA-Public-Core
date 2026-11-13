#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "vanta/input/input.hpp"
#include "vanta/public_runtime/scene.hpp"

namespace vanta::public_runtime {
struct RuntimeConfig {
    double fixed_step_seconds{1.0 / 60.0};
    double max_frame_seconds{0.25};
    std::uint32_t max_steps_per_frame{8};
    std::size_t max_systems{32};
    std::size_t max_commands_per_tick{kMaxCommandsPerBatch};
    [[nodiscard]] bool valid() const noexcept;
};
struct TickContext {
    const Scene& scene;
    const input::Frame& input;
    std::uint64_t tick{0}; // ordinal of the tick being proposed, starting at 1
    double seconds{0.0};
};
// Trusted, synchronous, caller-supplied code. Not a sandbox. Only queued scene
// commands are transactional; external side effects of callbacks cannot roll back.
using UpdateSystem = std::function<bool(const TickContext&, CommandBuffer&, std::string& error)>;
struct AdvanceResult {
    bool accepted{false};
    std::uint32_t ticks_completed{0};
    double dropped_seconds{0.0};
    std::string error{};
    std::vector<core::EntityId> created{};
};
class Runtime {
public:
    explicit Runtime(RuntimeConfig config = {}, SceneLimits scene_limits = {});
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] const Scene& scene() const noexcept { return scene_; }
    [[nodiscard]] FrameView frame_view() const { return scene_.frame_view(); }
    [[nodiscard]] const RuntimeConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool running() const noexcept { return running_; }
    [[nodiscard]] bool paused() const noexcept { return paused_; }
    [[nodiscard]] std::uint64_t tick() const noexcept { return tick_; }
    [[nodiscard]] double interpolation_alpha() const noexcept;
    [[nodiscard]] bool add_system(std::string name, UpdateSystem system, std::string* error = nullptr);
    [[nodiscard]] bool add_input_context(input::Context context, std::string* error = nullptr);
    [[nodiscard]] bool queue_input(input::RawEvent event, std::string* error = nullptr);
    [[nodiscard]] bool ingest_input(const platform::InputEvent& event, std::string* error = nullptr);
    [[nodiscard]] bool start(bool paused = false, std::string* error = nullptr);
    [[nodiscard]] bool stop() noexcept;
    // Real pause/resume transitions clear accumulated time; same-state calls do not.
    [[nodiscard]] bool set_paused(bool paused) noexcept;
    // Input edges are evaluated only when a tick runs. Multiple substeps do not
    // repeat pressed/released edges; a zero-step frame does not discard them.
    // Paused advance() consumes input without ticking, preventing delayed edges.
    [[nodiscard]] AdvanceResult advance(double elapsed_seconds, std::uint64_t now_nanoseconds);
    [[nodiscard]] AdvanceResult step(std::uint64_t now_nanoseconds);
    // Edits/replacement are available while stopped or paused, never during a
    // system callback. Restore resets the runtime tick and accumulated time.
    [[nodiscard]] SceneResult edit(const CommandBuffer& commands);
    [[nodiscard]] bool restore(const SceneSnapshot& snapshot, std::string* error = nullptr);
private:
    struct System { std::string name; UpdateSystem update; };
    [[nodiscard]] bool execute_tick(std::uint64_t timestamp, AdvanceResult& result);
    [[nodiscard]] bool timestamp_ok(std::uint64_t timestamp, std::string& error) const;
    RuntimeConfig config_{};
    Scene scene_{};
    input::Mapper mapper_{};
    std::vector<System> systems_{};
    std::uint64_t tick_{0}, last_timestamp_{0};
    double accumulator_{0.0};
    bool have_timestamp_{false}, running_{false}, paused_{false}, updating_{false};
};
} // namespace vanta::public_runtime
