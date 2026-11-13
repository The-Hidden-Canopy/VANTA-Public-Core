#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include "vanta/public_renderer/renderer.hpp"
#include "vanta/public_runtime/runtime.hpp"

namespace vanta::public_renderer {

struct FrameRequest {
    RenderOptions render{};
    DisplayOptions display{};
    DisplayLayout layout{};
    // Caller-owned storage, live through the call. Must not refer to storage
    // owned or invalidated by the runtime, renderer or their callbacks.
    std::span<std::uint8_t> destination{};
    const ui::UiDrawList* overlay{nullptr};
};
enum class FrameStage { not_run, rejected, update, render, display, completed };
struct FrameRunResult {
    // completed means all stages succeeded. Otherwise this identifies the
    // failure stage; optional results distinguish skipped from attempted work.
    FrameStage stage{FrameStage::not_run};
    std::optional<public_runtime::AdvanceResult> update{};
    std::optional<RenderResult> rendering{};
    std::optional<Result> display{};
    std::uint64_t tick{0}, scene_revision{0};
    std::string error{};
    [[nodiscard]] bool succeeded() const noexcept { return stage==FrameStage::completed; }
    explicit operator bool() const noexcept { return succeeded(); }
};

// Non-owning, externally serialized connection from fixed-step runtime to the
// replaceable renderer and a caller-owned display surface. Dependencies must
// outlive this runner. No window, clock, input pump or thread is created.
//
// Stages commit separately: successful ticks are never rolled back by render or
// display failures. A rejected update skips rendering, including when earlier
// ticks in the same advance committed. A failed display copy keeps its target
// unchanged but the renderer may already contain a newer image. Retry with
// render_current(), not advance(), to avoid ticking twice. No implicit retry.
// Allocation/backend exceptions may propagate; the reentrancy guard is reset.
class FrameRunner {
public:
    FrameRunner(public_runtime::Runtime& runtime, Renderer& renderer) noexcept;
    FrameRunner(const FrameRunner&) = delete;
    FrameRunner& operator=(const FrameRunner&) = delete;
    [[nodiscard]] FrameRunResult render_current(const FrameRequest& request);
    [[nodiscard]] FrameRunResult advance(double elapsed_seconds, std::uint64_t now_nanoseconds,
                                         const FrameRequest& request);
    [[nodiscard]] FrameRunResult step(std::uint64_t now_nanoseconds, const FrameRequest& request);
private:
    enum class Operation { render, advance, step };
    [[nodiscard]] FrameRunResult run(Operation, double, std::uint64_t, const FrameRequest&);
    public_runtime::Runtime& runtime_;
    Renderer& renderer_;
    bool active_{false};
};

} // namespace vanta::public_renderer
