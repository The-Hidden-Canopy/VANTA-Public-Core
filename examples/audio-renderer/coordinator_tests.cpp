#include "support.hpp"
#include "vanta/public_audio_render/loop.hpp"
#include <algorithm>
#include <functional>
#include <iostream>

using namespace example;
namespace av=vanta::public_audio_render;
struct ProbeRenderer final : pr::Renderer {
    pr::ReferenceRenderer implementation;unsigned calls{0};bool throw_next{false};
    pr::Result put_mesh(std::uint32_t id,const pr::MeshData& mesh) override {return implementation.put_mesh(id,mesh);}
    pr::Result put_texture(pr::TextureId id,const pr::TextureData& texture) override {return implementation.put_texture(id,texture);}
    bool erase_mesh(std::uint32_t id) override {return implementation.erase_mesh(id);}
    bool erase_texture(pr::TextureId id) override {return implementation.erase_texture(id);}
    pr::RenderResult render(const rt::FrameView& view,const pr::RenderOptions& options,const vanta::ui::UiDrawList* overlay=nullptr) override {
        ++calls;if(throw_next) {throw_next=false;throw std::runtime_error("test backend exception");}
        return implementation.render(view,options,overlay);
    }
    const pr::FrameImage& image() const noexcept override {return implementation.image();}
};
struct Fixture {
    rt::Runtime runtime{runtime_config()};pa::Mixer mixer;ProbeRenderer renderer;av::Loop loop;
    std::vector<std::uint8_t> display=std::vector<std::uint8_t>(32*24*4,0);
    vanta::core::EntityId entity{};pa::ClipId clip{0};rt::SceneSnapshot initial{};
    unsigned sounds{1};std::uint64_t reject_tick{0};std::function<void(const rt::TickContext&)> hook;
    explicit Fixture(pa::Config config={},std::size_t pending=256) : mixer(config),loop(runtime,mixer,renderer,pending) {
        pa::Clip imported;require(pa::decode_wave(wave_fixture(),imported),"decode");clip=mixer.add_clip(imported);require(clip!=0,"clip");
        rt::CommandBuffer commands;require(commands.create("coordinator test",{}, {},rt::MeshInstance{1,{1,0.5F,0.25F,1}}),"queue entity");
        const auto made=runtime.edit(commands);require(made.accepted && made.created.size()==1,"entity");entity=made.created[0];initial=runtime.scene().snapshot();
        require(renderer.put_mesh(1,triangle()).succeeded(),"mesh");
        require(runtime.add_system("scene and sound",[this](const rt::TickContext& tick,rt::CommandBuffer& commands,std::string& error) {
            if(hook) hook(tick);
            auto transform=tick.scene.find(entity)->transform;transform.position.x+=0.15F;
            if(!commands.set_transform(entity,transform)) return false;
            for(unsigned i=0;i<sounds;++i) if(!loop.queue(tick,clip,0.5F,&error)) return false;
            if(tick.tick==reject_tick) {error="test tick rejection";return false;}
            return true;
        }),"system");
    }
    pr::FrameRequest target() {pr::FrameRequest request;request.render.width=32;request.render.height=24;request.destination=display;return request;}
    void start(bool paused=false) {require(runtime.start(paused),"start");}
};
void require_ok(const av::Result& result) {if(!result) throw std::runtime_error(result.error);require(!result.video->update,"coordinator never lets video tick");}
void stages_and_retries() {
    Fixture f;check(f.loop.render_current(f.target()));const auto initial=f.display;f.start();
    auto result=f.loop.advance(0.004,1,f.target());require_ok(result);
    require(result.audio->runtime.ticks_completed==0 && f.mixer.voice_count()==0 && f.display==initial,"zero-step coordinator frame");
    require(f.renderer.erase_mesh(1),"erase mesh");result=f.loop.advance(0.006,2,f.target());
    require(!result && result.audio->runtime.accepted && result.audio->audio_accepted && result.video &&
            result.video->stage==pr::FrameStage::render && f.runtime.tick()==1 && f.mixer.voice_count()==1,"video failure keeps committed scene and voice");
    require(f.display==initial && f.renderer.put_mesh(1,triangle()).succeeded(),"repair without losing display");
    check(f.loop.render_current(f.target()));require(f.display!=initial && f.runtime.tick()==1 && f.mixer.voice_count()==1,"render-only repair does not double tick");
    const auto pixels=f.display;auto short_target=f.target();short_target.destination=std::span(f.display).first(4);
    result=f.loop.advance(0.01,3,short_target);
    require(!result && result.video && result.video->stage==pr::FrameStage::display && f.runtime.tick()==2 &&
            f.mixer.voice_count()==2 && f.display==pixels,"display failure exposes independent commit");
    check(f.loop.render_current(f.target()));require(f.runtime.tick()==2 && f.mixer.voice_count()==2 && f.mixer.frame()==0,"display retry does not affect audio cursor");
}
void update_failures() {
    Fixture partial;partial.reject_tick=2;partial.start();const auto result=partial.loop.advance(0.02,1,partial.target());
    require(!result && result.audio && !result.audio->runtime.accepted && result.audio->runtime.ticks_completed==1 &&
            result.audio->audio_accepted && !result.video && partial.renderer.calls==0 && partial.mixer.voice_count()==1,"partial update skips video but keeps committed sound");
    check(partial.loop.render_current(partial.target()));
    std::vector<float> pcm(960*2);require(partial.mixer.render(pcm),"partial PCM");
    require(std::all_of(pcm.begin(),pcm.end(),[](float sample){return std::abs(sample)==0.125F;}),"rejected tick produces no second sound");
    pa::Config limited;limited.max_voices=1;Fixture capacity(limited);capacity.sounds=2;capacity.start();
    const auto audio_error=capacity.loop.advance(0.01,1,capacity.target());
    require(!audio_error && audio_error.audio->runtime.accepted && !audio_error.audio->audio_accepted && !audio_error.video &&
            capacity.runtime.tick()==1 && capacity.mixer.voice_count()==0 && capacity.renderer.calls==0,"audio admission error skips automatic video");
    check(capacity.loop.render_current(capacity.target()));require(capacity.runtime.tick()==1,"explicit audio-error video recovery does not tick");
    Fixture pending({},1);pending.sounds=2;pending.start();const auto overflow=pending.loop.advance(0.01,1,pending.target());
    require(!overflow && !overflow.audio->runtime.accepted && !overflow.video && pending.runtime.tick()==0 &&
            pending.mixer.voice_count()==0 && pending.runtime.scene().snapshot()==pending.initial,"pending overflow preserves initial scene");
}
void reentry_and_exception_tests() {
    Fixture f;bool rejected=false;
    f.hook=[&](const rt::TickContext& tick) {
        const auto nested=f.loop.advance(0.01,1,f.target());
        const auto video=f.loop.render_current(f.target());
        rejected=!nested && !nested.audio && !nested.video && video.stage==pr::FrameStage::rejected && !f.loop.reset(false);
        require(tick.tick==f.runtime.tick()+1,"nested calls leave current tick unchanged");
    };
    f.start();require_ok(f.loop.advance(0.01,1,f.target()));
    require(rejected && f.runtime.tick()==1 && f.mixer.voice_count()==1 && f.renderer.calls==1,"coordinator blocks reentry across both stages");
    f.hook={};f.renderer.throw_next=true;bool threw=false;
    try {(void)f.loop.advance(0.01,2,f.target());} catch(const std::runtime_error&) {threw=true;}
    require(threw && f.runtime.tick()==2 && f.mixer.voice_count()==2,"backend exception does not undo committed update");
    check(f.loop.render_current(f.target()));require(f.runtime.tick()==2 && f.mixer.voice_count()==2,"exception releases guard for render-only retry");
    require(f.loop.reset() && f.mixer.voice_count()==0,"explicit reset succeeds outside callback");
}
void paused_step_restore_tests() {
    Fixture f;f.start(true);require_ok(f.loop.step(1,f.target()));
    const auto paused=f.loop.advance(0.1,2,f.target());require_ok(paused);
    require(paused.audio->runtime.ticks_completed==0 && f.runtime.tick()==1 && f.mixer.voice_count()==1,"pause does not repeat sound");
    require(f.runtime.restore(f.initial),"restore");const auto stale=f.loop.step(3,f.target());
    require(!stale && stale.audio && !stale.audio->audio_accepted && !stale.video,"restore rejects until reset");
    require(f.loop.reset() && f.mixer.voice_count()==0,"restore reset stops old voice");require_ok(f.loop.step(4,f.target()));
    require(f.runtime.tick()==1 && f.mixer.voice_count()==1,"reset reanchors single step");
}
int main() {
    try {stages_and_retries();update_failures();reentry_and_exception_tests();paused_step_restore_tests();
        std::cout<<"Reusable audio/render coordinator contracts passed\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
