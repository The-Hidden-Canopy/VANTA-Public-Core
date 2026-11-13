#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include "vanta/public_audio/runtime_audio.hpp"
#include "vanta/public_renderer/frame_runner.hpp"

namespace vanta::public_audio_render {
struct Result {
    // Missing optional means the stage was not attempted, not that it passed.
    std::optional<public_audio::AdvanceResult> audio{};
    std::optional<public_renderer::FrameRunResult> video{};
    std::string error{};
    [[nodiscard]] bool succeeded() const noexcept {
        return audio && audio->runtime.accepted && audio->audio_accepted && video && video->succeeded();
    }
    explicit operator bool() const noexcept { return succeeded(); }
};
// Small reference coordinator, not a clock synchronizer or application host.
// Constructs both bridges against the same Runtime and keeps direct video
// ticking private. Call queue() from that runtime's update systems. The caller
// still owns input, Runtime start/pause, PCM rendering, device output and native
// presentation. Runtime, Mixer and Renderer must outlive this object.
//
// A rejected runtime/audio stage skips video. Already committed ticks/voices
// remain. A video failure never rolls them back. Use render_current() after a
// repair instead of retrying advance/step. PCM is deliberately separate so a
// host can continue committed sounds while recovering video. Calls are externally
// serialized. Reentry is rejected; exceptions propagate and release the guard.
class Loop {
public:
    Loop(public_runtime::Runtime& runtime,public_audio::Mixer& mixer,public_renderer::Renderer& renderer,
         std::size_t max_pending=256) : audio_(runtime,mixer,max_pending),graphics_(runtime,renderer) {}
    Loop(const Loop&)=delete;
    Loop& operator=(const Loop&)=delete;
    [[nodiscard]] bool valid() const noexcept { return audio_.valid(); }
    [[nodiscard]] bool queue(const public_runtime::TickContext& tick,public_audio::ClipId clip,
                             float gain=1,std::string* error=nullptr) {
        return audio_.queue(tick,clip,gain,error);
    }
    [[nodiscard]] Result advance(double seconds,std::uint64_t now,const public_renderer::FrameRequest& request) {
        return run(false,seconds,now,request);
    }
    [[nodiscard]] Result step(std::uint64_t now,const public_renderer::FrameRequest& request) {
        return run(true,0,now,request);
    }
    [[nodiscard]] public_renderer::FrameRunResult render_current(const public_renderer::FrameRequest& request) {
        if(active_) {
            public_renderer::FrameRunResult result;result.stage=public_renderer::FrameStage::rejected;
            result.error="audio/render loop cannot render reentrantly";return result;
        }
        Guard guard(active_);return graphics_.render_current(request);
    }
    // Required after restore/external ticking. Does not rewind PCM or cancel
    // device buffers. Returns false rather than silently resetting during a call.
    [[nodiscard]] bool reset(bool stop_voices=true) noexcept {
        if(active_) return false;
        audio_.reset(stop_voices);return true;
    }
private:
    struct Guard {
        bool& active;
        explicit Guard(bool& flag) noexcept : active(flag) {active=true;}
        ~Guard() {active=false;}
    };
    [[nodiscard]] Result run(bool single_step,double seconds,std::uint64_t now,const public_renderer::FrameRequest& request) {
        Result result;
        if(active_) {result.error="audio/render loop cannot advance reentrantly";return result;}
        Guard guard(active_);
        result.audio=single_step?audio_.step(now):audio_.advance(seconds,now);
        if(!result.audio->runtime.accepted || !result.audio->audio_accepted) {
            result.error=result.audio->runtime.error.empty()?result.audio->error:result.audio->runtime.error;
            return result;
        }
        result.video=graphics_.render_current(request);
        if(!result.video->succeeded()) result.error=result.video->error;
        return result;
    }
    public_audio::RuntimeAudio audio_;
    public_renderer::FrameRunner graphics_;
    bool active_{false};
};
} // namespace vanta::public_audio_render
