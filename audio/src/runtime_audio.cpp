#include "vanta/public_audio/runtime_audio.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace vanta::public_audio {
namespace {
bool fail(std::string* error, const char* text) { if (error) *error = text; return false; }
struct CollectGuard {
    bool& value;
    explicit CollectGuard(bool& flag) : value(flag) { value = true; }
    ~CollectGuard() { value = false; }
};
}
RuntimeAudio::RuntimeAudio(public_runtime::Runtime& runtime, Mixer& mixer, std::size_t max_pending)
    : runtime_(runtime), mixer_(mixer), max_pending_(max_pending) {
    if (max_pending_ > 0 && max_pending_ <= 4096) { pending_.reserve(max_pending_); batch_.reserve(max_pending_); }
    reset(false);
}
bool RuntimeAudio::valid() const noexcept {
    return runtime_.valid() && mixer_.valid() && max_pending_ > 0 && max_pending_ <= 4096;
}
void RuntimeAudio::reset(bool stop_voices) noexcept {
    if (collecting_) return;
    pending_.clear(); batch_.clear();
    origin_tick_ = committed_tick_ = runtime_.tick(); origin_frame_ = mixer_.frame();
    if (stop_voices) mixer_.stop_all();
}
bool RuntimeAudio::queue(const public_runtime::TickContext& tick, ClipId clip, float gain, std::string* error) {
    if (error) error->clear();
    if (!valid() || !collecting_ || &tick.scene != &runtime_.scene() || tick.tick != runtime_.tick() + 1 ||
        pending_.size() >= max_pending_ || !mixer_.has_clip(clip) || !std::isfinite(gain) || gain < 0 || gain > 1)
        return fail(error, "audio event must be valid, bounded and queued by a bridged runtime tick");
    pending_.push_back({tick.tick, clip, gain}); return true;
}
AdvanceResult RuntimeAudio::advance(double elapsed, std::uint64_t now) {
    if (!valid() || collecting_ || runtime_.tick() != committed_tick_)
        return {{}, false, "audio bridge invalid, reentered or requires reset after external ticking/restore"};
    public_runtime::AdvanceResult result;
    { CollectGuard guard(collecting_); result = runtime_.advance(elapsed, now); }
    return finish(std::move(result));
}
AdvanceResult RuntimeAudio::step(std::uint64_t now) {
    if (!valid() || collecting_ || runtime_.tick() != committed_tick_)
        return {{}, false, "audio bridge invalid, reentered or requires reset after external ticking/restore"};
    public_runtime::AdvanceResult result;
    { CollectGuard guard(collecting_); result = runtime_.step(now); }
    return finish(std::move(result));
}
AdvanceResult RuntimeAudio::finish(public_runtime::AdvanceResult result) {
    AdvanceResult answer{std::move(result), true, {}};
    batch_.clear();
    for (const auto& event : pending_) {
        if (event.tick > runtime_.tick()) continue; // rejected scene/system tick
        const auto ticks = event.tick - origin_tick_ - 1;
        const auto offset = std::floor(static_cast<long double>(ticks) * runtime_.config().fixed_step_seconds *
                                       mixer_.config().sample_rate + 0.5L);
        if (offset < 0 || offset >= std::ldexp(1.0L, 64)) {
            answer.audio_accepted = false; answer.error = "runtime-to-audio frame overflow"; break;
        }
        const auto frames = static_cast<std::uint64_t>(offset);
        if (frames > std::numeric_limits<std::uint64_t>::max() - origin_frame_) {
            answer.audio_accepted = false; answer.error = "runtime-to-audio origin overflow"; break;
        }
        // A stalled simulation cannot schedule into already submitted audio.
        batch_.push_back({event.clip, std::max(origin_frame_ + frames, mixer_.frame()), event.gain});
    }
    if (answer.audio_accepted) answer.audio_accepted = mixer_.play(batch_, &answer.error);
    // Audio admission failure never rolls back a committed scene. The whole
    // audio batch is dropped and reported; the caller decides how to recover.
    pending_.clear(); batch_.clear(); committed_tick_ = runtime_.tick();
    return answer;
}
} // namespace vanta::public_audio
