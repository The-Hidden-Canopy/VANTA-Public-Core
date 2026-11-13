#pragma once

#include <vector>
#include "vanta/public_audio/audio.hpp"
#include "vanta/public_runtime/runtime.hpp"

namespace vanta::public_audio {
struct AdvanceResult {
    public_runtime::AdvanceResult runtime;
    bool audio_accepted{false};
    std::string error;
};
// Call advance/step through this bridge, not directly on Runtime. Systems stage
// sound with queue(tick,...); only successfully committed ticks become voices.
// Audio keeps playing when simulation pauses if the caller continues rendering.
class RuntimeAudio {
public:
    RuntimeAudio(public_runtime::Runtime& runtime, Mixer& mixer, std::size_t max_pending = 256);
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool queue(const public_runtime::TickContext& tick, ClipId clip,
                             float gain = 1, std::string* error = nullptr);
    [[nodiscard]] AdvanceResult advance(double elapsed_seconds, std::uint64_t now_nanoseconds);
    [[nodiscard]] AdvanceResult step(std::uint64_t now_nanoseconds);
    // Required after scene restore or external ticking. Discards pending events
    // and reanchors future ticks at the current audio cursor. Does not rewind it.
    // Existing voices are stopped by default, avoiding sounds from an old scene.
    void reset(bool stop_voices = true) noexcept;
private:
    struct Pending { std::uint64_t tick; ClipId clip; float gain; };
    [[nodiscard]] AdvanceResult finish(public_runtime::AdvanceResult result);
    public_runtime::Runtime& runtime_;
    Mixer& mixer_;
    std::size_t max_pending_;
    std::vector<Pending> pending_;
    std::vector<Play> batch_;
    std::uint64_t origin_tick_{0}, committed_tick_{0}, origin_frame_{0};
    bool collecting_{false};
};
} // namespace vanta::public_audio
