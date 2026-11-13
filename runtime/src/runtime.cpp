#include "vanta/public_runtime/runtime.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

namespace vanta::public_runtime {
namespace {
bool fail(std::string* error, const char* text) { if (error) *error=text; return false; }
struct UpdatingGuard {
    bool& flag;
    explicit UpdatingGuard(bool& value) : flag(value) { flag=true; }
    ~UpdatingGuard() { flag=false; }
};
}
bool RuntimeConfig::valid() const noexcept {
    return std::isfinite(fixed_step_seconds) && fixed_step_seconds >= 1.0e-6 && fixed_step_seconds <= 1.0 &&
           std::isfinite(max_frame_seconds) && max_frame_seconds >= fixed_step_seconds && max_frame_seconds <= 10.0 &&
           max_steps_per_frame > 0 && max_steps_per_frame <= 1024 && max_systems > 0 && max_systems <= 256 &&
           max_commands_per_tick > 0 && max_commands_per_tick <= kMaxCommandsPerBatch;
}
Runtime::Runtime(RuntimeConfig config, SceneLimits limits) : config_(config),scene_(limits) {}
bool Runtime::valid() const noexcept { return config_.valid() && scene_.valid() && mapper_.valid(); }
double Runtime::interpolation_alpha() const noexcept {
    return valid() ? std::clamp(accumulator_/config_.fixed_step_seconds,0.0,1.0) : 0.0;
}
bool Runtime::add_system(std::string name, UpdateSystem system, std::string* error) {
    if (error) error->clear();
    if (!valid() || running_ || updating_) return fail(error,"systems may only be registered on a valid stopped runtime");
    if (!system || name.empty() || name.size()>128 || name.find('\0')!=std::string::npos || systems_.size()>=config_.max_systems)
        return fail(error,"invalid system or system limit reached");
    if (std::any_of(systems_.begin(),systems_.end(),[&](const System& s){return s.name==name;}))
        return fail(error,"duplicate system name");
    systems_.push_back({std::move(name),std::move(system)}); return true;
}
bool Runtime::add_input_context(input::Context context, std::string* error) {
    if (error) error->clear();
    if (!valid() || running_ || updating_) return fail(error,"input contexts may only be added while stopped");
    return mapper_.add_context(std::move(context),error);
}
bool Runtime::queue_input(input::RawEvent event, std::string* error) {
    if (error) error->clear();
    if (!valid() || updating_) return fail(error,"input cannot be queued during a tick or on an invalid runtime");
    return mapper_.queue(event,error);
}
bool Runtime::ingest_input(const platform::InputEvent& event, std::string* error) {
    if (error) error->clear();
    if (!valid() || updating_) return fail(error,"input cannot be ingested during a tick or on an invalid runtime");
    return mapper_.ingest(event,error);
}
bool Runtime::start(bool paused, std::string* error) {
    if (error) error->clear();
    if (!valid() || running_ || updating_) return fail(error,"runtime cannot start in its current state");
    running_=true; paused_=paused; accumulator_=0; return true;
}
bool Runtime::stop() noexcept {
    if (updating_) return false;
    running_=false; paused_=false; accumulator_=0; return true;
}
bool Runtime::set_paused(bool paused) noexcept {
    if (!running_ || updating_) return false;
    if (paused_ == paused) return true; // Reapplying UI state must not discard elapsed time.
    paused_=paused; accumulator_=0; return true;
}
bool Runtime::timestamp_ok(std::uint64_t timestamp, std::string& error) const {
    if (have_timestamp_ && timestamp<last_timestamp_) { error="input clock must be monotonic"; return false; }
    return true;
}
bool Runtime::execute_tick(std::uint64_t timestamp, AdvanceResult& result) {
    if (tick_==std::numeric_limits<std::uint64_t>::max()) { result.error="runtime tick exhausted"; return false; }
    UpdatingGuard guard(updating_);
    try {
        const auto frame=mapper_.evaluate(timestamp);
        CommandBuffer commands(config_.max_commands_per_tick);
        const TickContext context{scene_,frame,tick_+1,config_.fixed_step_seconds};
        for (const auto& system : systems_) {
            std::string diagnostic;
            if (!system.update(context,commands,diagnostic)) {
                result.error=system.name+": "+(diagnostic.empty()?"system rejected tick":diagnostic);
                return false;
            }
        }
        // Allocate reporting capacity before committing the scene. Appending
        // trivial EntityIds afterwards cannot turn a committed tick into an
        // allocation-failure report.
        result.created.reserve(result.created.size()+commands.commands().size());
        auto commit=scene_.apply(commands);
        if (!commit.accepted) { result.error=std::move(commit.error); return false; }
        ++tick_; ++result.ticks_completed;
        result.created.insert(result.created.end(),commit.created.begin(),commit.created.end());
        return true;
    } catch (const std::exception& e) { result.error=std::string("system/tick exception: ")+e.what(); }
      catch (...) { result.error="unknown system/tick exception"; }
    return false;
}
AdvanceResult Runtime::advance(double elapsed, std::uint64_t now) {
    AdvanceResult result;
    if (!valid() || !running_ || updating_) { result.error="runtime must be running and not inside a callback"; return result; }
    if (!std::isfinite(elapsed) || elapsed<0) { result.error="elapsed time must be finite and nonnegative"; return result; }
    if (!timestamp_ok(now,result.error)) return result;
    have_timestamp_=true; last_timestamp_=now;
    if (paused_) { (void)mapper_.evaluate(now); accumulator_=0; result.accepted=true; return result; }
    const double admitted=std::min(elapsed,config_.max_frame_seconds);
    result.dropped_seconds=elapsed-admitted;
    accumulator_+=admitted;
    const double epsilon=config_.fixed_step_seconds*1.0e-9;
    while (accumulator_+epsilon>=config_.fixed_step_seconds && result.ticks_completed<config_.max_steps_per_frame) {
        if (!execute_tick(now,result)) { running_=false; accumulator_=0; return result; }
        accumulator_=std::max(0.0,accumulator_-config_.fixed_step_seconds);
    }
    if (accumulator_+epsilon>=config_.fixed_step_seconds) {
        const auto whole=std::floor((accumulator_+epsilon)/config_.fixed_step_seconds);
        const double dropped=whole*config_.fixed_step_seconds;
        result.dropped_seconds+=std::min(dropped,accumulator_);
        accumulator_=std::max(0.0,accumulator_-dropped);
    }
    result.accepted=true; return result;
}
AdvanceResult Runtime::step(std::uint64_t now) {
    AdvanceResult result;
    if (!valid() || !running_ || !paused_ || updating_) { result.error="single-step requires a paused running runtime"; return result; }
    if (!timestamp_ok(now,result.error)) return result;
    have_timestamp_=true; last_timestamp_=now;
    if (!execute_tick(now,result)) { running_=false; accumulator_=0; return result; }
    accumulator_=0; result.accepted=true; return result;
}
SceneResult Runtime::edit(const CommandBuffer& commands) {
    if (updating_ || (running_ && !paused_)) return {false,"scene edits require a stopped or paused runtime",{}};
    return scene_.apply(commands);
}
bool Runtime::restore(const SceneSnapshot& snapshot, std::string* error) {
    if (error) error->clear();
    if (updating_ || (running_ && !paused_)) return fail(error,"scene restore requires a stopped or paused runtime");
    if (!scene_.restore(snapshot,error)) return false;
    tick_=0; accumulator_=0; return true;
}
} // namespace vanta::public_runtime

