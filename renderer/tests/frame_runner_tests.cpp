#include "vanta/public_renderer/frame_runner.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace pr=vanta::public_renderer;
namespace rt=vanta::public_runtime;
void require(bool value,const char* text) { if(!value) throw std::runtime_error(text); }
void ok(const pr::FrameRunResult& result) { if(!result) throw std::runtime_error(result.error); }
pr::MeshData triangle() {
    return {{{{-0.3F,-0.4F,0.5F},{0,0,1},{0,0}},{{0.3F,-0.4F,0.5F},{0,0,1},{1,0}},
              {{0,0.4F,0.5F},{0,0,1},{0.5F,1}}},{0,1,2},0};
}
rt::RuntimeConfig config() {
    rt::RuntimeConfig result;result.fixed_step_seconds=0.1;result.max_frame_seconds=0.5;return result;
}
vanta::core::EntityId create(rt::Runtime& runtime) {
    rt::CommandBuffer commands;
    require(commands.create("moving triangle",{}, {},rt::MeshInstance{1,{1,0.5F,0.25F,1}}),"create command");
    const auto result=runtime.edit(commands);require(result.accepted && result.created.size()==1,"create scene");
    return result.created[0];
}
pr::FrameRequest request(std::span<std::uint8_t> bytes) {
    pr::FrameRequest result;result.render.width=32;result.render.height=24;
    result.render.clear={0,0,0,1};result.render.lighting.ambient=2;result.render.lighting.diffuse=0;
    result.layout={136,pr::DisplayFormat::bgra8,pr::DisplayRowOrder::bottom_up};result.destination=bytes;
    return result;
}
class ProbeRenderer final : public pr::Renderer {
public:
    pr::ReferenceRenderer implementation;
    unsigned calls{0};bool throw_next{false};
    pr::Result put_mesh(std::uint32_t id,const pr::MeshData& mesh) override { return implementation.put_mesh(id,mesh); }
    pr::Result put_texture(pr::TextureId id,const pr::TextureData& texture) override { return implementation.put_texture(id,texture); }
    bool erase_mesh(std::uint32_t id) override { return implementation.erase_mesh(id); }
    bool erase_texture(pr::TextureId id) override { return implementation.erase_texture(id); }
    pr::RenderResult render(const rt::FrameView& view,const pr::RenderOptions& options,const vanta::ui::UiDrawList* overlay=nullptr) override {
        ++calls;if(throw_next) {throw_next=false;throw std::runtime_error("test backend exception");}
        return implementation.render(view,options,overlay);
    }
    const pr::FrameImage& image() const noexcept override { return implementation.image(); }
};
void lifecycle_tests() {
    rt::Runtime runtime(config());const auto id=create(runtime);
    ProbeRenderer renderer;require(renderer.put_mesh(1,triangle()).succeeded(),"upload");
    pr::FrameRunner runner(runtime,renderer);
    std::vector<std::uint8_t> bytes(136*24,29);const auto target=request(bytes);
    bool nested_rejected=false;
    require(runtime.add_system("move",[&](const rt::TickContext& tick,rt::CommandBuffer& commands,std::string&) {
        const auto nested=runner.render_current(target);
        nested_rejected=nested.stage==pr::FrameStage::rejected && !nested.update && !nested.rendering && !nested.display;
        auto transform=tick.scene.find(id)->transform;transform.position.x+=0.1F;
        return commands.set_transform(id,transform);
    }),"register movement");
    const auto first=runner.render_current(target);ok(first);
    require(!first.update && first.rendering && first.display && first.tick==0,"stopped render does not tick");
    require(first.scene_revision==runtime.scene().revision() && first.rendering->statistics.scene_revision==first.scene_revision,
            "metadata tracks actual frame view");
    const auto initial=bytes;
    require(runtime.start(),"start");
    auto result=runner.advance(0.04,1,target);ok(result);
    require(result.update && result.update->ticks_completed==0 && bytes==initial,"zero-step frame still displays current scene");
    const auto calls=renderer.calls;result=runner.advance(0.06,2,target);ok(result);
    require(result.tick==1 && result.update->ticks_completed==1 && bytes!=initial,"tick changes displayed pixels");
    require(nested_rejected && renderer.calls==calls+1,"nested call does not render");
    for(std::size_t y=0;y<24;++y) for(std::size_t i=128;i<136;++i)
        require(bytes[y*136+i]==29,"runner preserves display padding");
    const auto completed=bytes;const auto image=renderer.image().pixels;
    require(renderer.erase_mesh(1),"remove mesh");
    result=runner.advance(0.1,3,target);
    require(result.stage==pr::FrameStage::render && result.update->accepted && result.tick==2 &&
            result.rendering->code==pr::Error::missing_resource && !result.display,"render failure reports committed tick");
    require(bytes==completed && renderer.image().pixels==image,"render failure preserves image and display");
    require(renderer.put_mesh(1,triangle()).succeeded(),"repair resource");
    result=runner.render_current(target);ok(result);
    require(!result.update && runtime.tick()==2 && bytes!=completed,"render-only retry does not double tick");
    const auto before_display_failure=bytes;
    auto short_target=target;short_target.destination=std::span(bytes).first(4);
    result=runner.advance(0.1,4,short_target);
    require(result.stage==pr::FrameStage::display && result.update->accepted && result.rendering->succeeded() &&
            result.display && !result.display->succeeded() && result.tick==3,"display failure has separate stage");
    require(bytes==before_display_failure,"failed display leaves destination unchanged");
    result=runner.render_current(target);ok(result);require(runtime.tick()==3,"display retry does not tick");
    require(runtime.set_paused(true),"pause");const auto paused=bytes;
    result=runner.advance(0.5,5,target);ok(result);
    require(result.update->ticks_completed==0 && result.tick==3 && bytes==paused,"paused frame still renders");
    result=runner.step(6,target);ok(result);
    require(result.update->ticks_completed==1 && result.tick==4 && bytes!=paused,"single step reaches display");
    const auto render_calls=renderer.calls;result=runner.step(5,target);
    require(result.stage==pr::FrameStage::update && !result.update->accepted && !result.rendering && !result.display &&
            renderer.calls==render_calls,"backward timestamp skips render and display");
    require(runtime.stop(),"stop");result=runner.advance(0.1,7,target);
    require(result.stage==pr::FrameStage::update && !result.rendering,"stopped update fails honestly");
    renderer.throw_next=true;bool threw=false;
    try {(void)runner.render_current(target);} catch(const std::runtime_error&) {threw=true;}
    require(threw,"backend exception propagates");ok(runner.render_current(target));
    rt::RuntimeConfig invalid_config;invalid_config.fixed_step_seconds=0;
    rt::Runtime invalid(invalid_config);pr::FrameRunner invalid_runner(invalid,renderer);
    require(invalid_runner.render_current(target).stage==pr::FrameStage::rejected,"invalid runtime rejected");
}
void partial_update_tests() {
    rt::Runtime runtime(config());const auto id=create(runtime);
    ProbeRenderer renderer;require(renderer.put_mesh(1,triangle()).succeeded(),"upload partial test");
    pr::FrameRunner runner(runtime,renderer);std::vector<std::uint8_t> bytes(136*24,11);const auto target=request(bytes);
    ok(runner.render_current(target));const auto saved=bytes;const auto saved_image=renderer.image().pixels;
    require(runtime.add_system("reject second tick",[id](const rt::TickContext& tick,rt::CommandBuffer& commands,std::string& error) {
        if(tick.tick==2) {error="requested test rejection";return false;}
        auto transform=tick.scene.find(id)->transform;transform.position.x=0.25F;
        return commands.set_transform(id,transform);
    }),"register partial test");
    require(runtime.start(),"start partial test");const auto calls=renderer.calls;
    const auto result=runner.advance(0.2,1,target);
    require(result.stage==pr::FrameStage::update && result.update && !result.update->accepted && result.update->ticks_completed==1 &&
            result.tick==1 && !runtime.running(),"earlier ticks remain committed on later failure");
    require(!result.rendering && !result.display && renderer.calls==calls && bytes==saved && renderer.image().pixels==saved_image,
            "rejected update skips downstream work");
    ok(runner.render_current(target));require(bytes!=saved && runtime.tick()==1,"explicit current render reveals committed tick without advancing");
}
int main() {
    try {lifecycle_tests();partial_update_tests();std::cout<<"public frame runner contracts passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
