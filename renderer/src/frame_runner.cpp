#include "vanta/public_renderer/frame_runner.hpp"

namespace vanta::public_renderer {
namespace {
struct ActiveGuard {
    bool& active;
    explicit ActiveGuard(bool& flag) noexcept : active(flag) { active=true; }
    ~ActiveGuard() { active=false; }
};
}
FrameRunner::FrameRunner(public_runtime::Runtime& runtime, Renderer& renderer) noexcept
    : runtime_(runtime),renderer_(renderer) {}
FrameRunResult FrameRunner::render_current(const FrameRequest& request) {
    return run(Operation::render,0,0,request);
}
FrameRunResult FrameRunner::advance(double elapsed,std::uint64_t now,const FrameRequest& request) {
    return run(Operation::advance,elapsed,now,request);
}
FrameRunResult FrameRunner::step(std::uint64_t now,const FrameRequest& request) {
    return run(Operation::step,0,now,request);
}
FrameRunResult FrameRunner::run(Operation operation,double elapsed,std::uint64_t now,const FrameRequest& request) {
    FrameRunResult result;
    result.tick=runtime_.tick();result.scene_revision=runtime_.scene().revision();
    if(active_ || !runtime_.valid()) {
        result.stage=FrameStage::rejected;
        result.error=active_?"frame runner cannot be called reentrantly":"frame runner requires a valid runtime";
        return result;
    }
    ActiveGuard guard(active_);
    if(operation!=Operation::render) {
        result.stage=FrameStage::update;
        result.update=operation==Operation::advance?runtime_.advance(elapsed,now):runtime_.step(now);
        result.tick=runtime_.tick();result.scene_revision=runtime_.scene().revision();
        if(!result.update->accepted) { result.error=result.update->error;return result; }
    }
    result.stage=FrameStage::render;
    const auto view=runtime_.frame_view();
    result.scene_revision=view.revision;
    result.rendering=renderer_.render(view,request.render,request.overlay);
    if(!result.rendering->succeeded()) { result.error=result.rendering->message;return result; }
    result.stage=FrameStage::display;
    result.display=copy_display8(renderer_.image(),request.destination,request.layout,request.display);
    if(!result.display->succeeded()) { result.error=result.display->message;return result; }
    result.stage=FrameStage::completed;
    return result;
}
} // namespace vanta::public_renderer
