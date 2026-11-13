#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include "vanta/public_audio/audio.hpp"

namespace vanta::public_audio_render {
enum class PumpState { invalid, ready, failed, finished };
enum class PumpStage { rejected, mix, submit, drain, complete };
struct PumpResult {
    PumpStage stage{PumpStage::rejected};
    // This range describes PCM committed by this call, not device playback.
    std::uint64_t first_frame{0}, next_frame{0};
    std::size_t mixed_frames{0};
    bool output_attempted{false}; // submit or drain was invoked, not proof of playback
    std::string error{};
    [[nodiscard]] bool succeeded() const noexcept { return stage == PumpStage::complete; }
    explicit operator bool() const noexcept { return succeeded(); }
};
// Caller-driven Mixer -> Output bridge. Owns neither dependency nor scratch.
// The host chooses frame counts and a stereo backend matching Mixer sample rate.
// No clock, device, allocation for PCM, resampling or thread is created. Output
// calls may allocate/block; diagnostics may allocate. This is not a real-time
// callback or an A/V clock synchronizer.
//
// Dependencies and nonempty even-sized scratch must outlive the pump. Scratch
// must not overlap data used or invalidated by Mixer/Output. Serialize all calls;
// render PCM and submit/drain only through this pump while it owns the path.
// Do not assign, move or replace the Mixer while the pump exists. Backend
// callbacks must not mutate Mixer or scratch. Reentry is rejected. External
// cursor changes are detected, not same-cursor replacement or external backend
// calls. This is a cooperative contract, not a sandbox.
//
// Mixing commits before submission. False/exception may follow partial or full
// backend acceptance. Any backend failure/exception permanently fails this pump:
// no retry, rewind, resubmission or implicit drain. Resolve/replace the backend
// explicitly before constructing a new pump at the Mixer's current cursor.
// Mixing/backend exceptions propagate after failure is latched and the reentry
// guard is freed. Destruction performs no output calls.
class OutputPump {
public:
    OutputPump(public_audio::Mixer& mixer, public_audio::Output& output,
               std::span<float> scratch) noexcept
        : mixer_(mixer), output_(output), scratch_(scratch), expected_frame_(mixer.frame()) {
        if (mixer.valid() && !scratch.empty() && scratch.size() % 2 == 0) {
            capacity_ = std::min(scratch.size() / 2, mixer.config().max_block_frames);
            state_ = PumpState::ready;
        }
    }
    OutputPump(const OutputPump&) = delete;
    OutputPump& operator=(const OutputPump&) = delete;
    OutputPump(OutputPump&&) = delete;
    OutputPump& operator=(OutputPump&&) = delete;
    [[nodiscard]] PumpState state() const noexcept { return state_; }
    [[nodiscard]] std::size_t capacity_frames() const noexcept { return capacity_; }
    [[nodiscard]] PumpResult pump(std::size_t frames) {
        auto result = initial_result();
        if (!admit(result)) return result;
        if (frames > capacity_) { result.error = "PCM block exceeds output-pump capacity"; return result; }
        if (frames == 0) { result.stage = PumpStage::complete; return result; }
        Guard guard(active_);
        const auto block = scratch_.first(frames * 2);
        result.stage = PumpStage::mix;
        try {
            if (!mixer_.render(block, &result.error)) return result;
        } catch (...) { state_ = PumpState::failed; throw; }
        result.mixed_frames = frames;
        result.next_frame = expected_frame_ = mixer_.frame();
        result.stage = PumpStage::submit;
        result.output_attempted = true;
        try {
            if (!output_.submit(block, &result.error)) {
                state_ = PumpState::failed;
                if (result.error.empty()) result.error = "output submission failed; acceptance may be partial or complete";
                return result;
            }
        } catch (...) { state_ = PumpState::failed; throw; }
        if (!cursor_matches(result)) return result;
        result.error.clear(); result.stage = PumpStage::complete; return result;
    }
    // Drain once, then permanently finish. Does not render remaining voices
    // or advance simulation. The host chooses how much PCM to mix beforehand.
    [[nodiscard]] PumpResult finish() {
        auto result = initial_result();
        if (!admit(result)) return result;
        Guard guard(active_);
        result.stage = PumpStage::drain; result.output_attempted = true;
        try {
            if (!output_.drain(&result.error)) {
                state_ = PumpState::failed;
                if (result.error.empty()) result.error = "output drain failed; prior submissions remain committed";
                return result;
            }
        } catch (...) { state_ = PumpState::failed; throw; }
        if (!cursor_matches(result)) return result;
        state_ = PumpState::finished;
        result.error.clear(); result.stage = PumpStage::complete; return result;
    }
private:
    struct Guard {
        bool& active;
        explicit Guard(bool& value) noexcept : active(value) { active = true; }
        ~Guard() { active = false; }
    };
    [[nodiscard]] PumpResult initial_result() const {
        PumpResult result; result.first_frame = result.next_frame = mixer_.frame(); return result;
    }
    [[nodiscard]] bool cursor_matches(PumpResult& result) {
        if (mixer_.frame() == expected_frame_) return true;
        state_ = PumpState::failed;
        result.error = "Mixer cursor changed outside this output pump"; return false;
    }
    [[nodiscard]] bool admit(PumpResult& result) {
        if (active_) { result.error = "output pump cannot be called reentrantly"; return false; }
        if (state_ != PumpState::ready) { result.error = "output pump is not ready"; return false; }
        return cursor_matches(result);
    }
    public_audio::Mixer& mixer_;
    public_audio::Output& output_;
    std::span<float> scratch_;
    std::uint64_t expected_frame_{0};
    std::size_t capacity_{0};
    PumpState state_{PumpState::invalid};
    bool active_{false};
};
} // namespace vanta::public_audio_render
