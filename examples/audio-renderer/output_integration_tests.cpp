#include "support.hpp"
#include "vanta/public_audio_render/loop.hpp"

#include <algorithm>
#include <iostream>
#include <limits>

using namespace example;
namespace av=vanta::public_audio_render;
namespace {
// Models both definite rejection and an ambiguous post-accept failure. Output's
// bool contract does not prove that false/exception means no audio was accepted.
class MemoryOutput final : public pa::Output {
public:
    enum class Failure { none, before_accept, after_accept, throw_after_accept };
    Failure failure{Failure::none};bool fail_drain{false};
    unsigned submit_calls{0},drain_calls{0};std::vector<float> accepted;
    bool submit(std::span<const float> block,std::string* error=nullptr) override {
        ++submit_calls;if(error) error->clear();
        if(failure==Failure::before_accept) {if(error) *error="test rejected before acceptance";return false;}
        accepted.insert(accepted.end(),block.begin(),block.end());
        if(failure==Failure::throw_after_accept) throw std::runtime_error("test exception after acceptance");
        if(failure==Failure::after_accept) {if(error) *error="test failure after acceptance";return false;}
        return true;
    }
    bool drain(std::string* error=nullptr) override {
        ++drain_calls;if(error) error->clear();
        if(fail_drain) {if(error) *error="test completion failure";return false;}
        return true;
    }
};
struct Fixture {
    rt::Runtime runtime{runtime_config()};pa::Mixer mixer;pr::ReferenceRenderer renderer;
    av::Loop loop;pa::Clip imported;pa::ClipId clip{0};vanta::core::EntityId entity{};
    std::vector<std::uint8_t> display=std::vector<std::uint8_t>(32*24*4,0);
    explicit Fixture(std::size_t pending=256) : loop(runtime,mixer,renderer,pending) {
        require(pa::decode_wave(wave_fixture(),imported),"decode output fixture");clip=mixer.add_clip(imported);require(clip!=0,"store output clip");
        rt::CommandBuffer commands;require(commands.create("output object",{}, {},rt::MeshInstance{1,{1,0.5F,0.25F,1}}),"queue output object");
        const auto made=runtime.edit(commands);require(made.accepted && made.created.size()==1,"create output object");entity=made.created[0];
        require(renderer.put_mesh(1,triangle()).succeeded(),"output mesh");
        require(runtime.add_system("committed sound",[this](const rt::TickContext& tick,rt::CommandBuffer& commands,std::string& error) {
            auto transform=tick.scene.find(entity)->transform;transform.position.x+=0.15F;
            return commands.set_transform(entity,transform) && loop.queue(tick,clip,0.5F,&error);
        }),"output system");
    }
    pr::FrameRequest target() {pr::FrameRequest request;request.render.width=32;request.render.height=24;request.destination=display;return request;}
    void first_tick() {require(runtime.start(),"start output fixture");const auto result=loop.advance(0.01,1,target());if(!result) throw std::runtime_error(result.error);}
    std::vector<float> block() {std::vector<float> samples(480*2);require(mixer.render(samples),"mix output block");return samples;}
};
void delivered_pcm_and_video_retry() {
    Fixture f;MemoryOutput output;f.first_tick();
    auto pcm=f.block();require(output.submit(pcm),"submit first PCM block");
    require(f.renderer.erase_mesh(1),"remove video resource");
    require(f.loop.render_current(f.target()).stage==pr::FrameStage::render,"video retry failure");
    require(f.renderer.put_mesh(1,triangle()).succeeded(),"repair video resource");check(f.loop.render_current(f.target()));
    require(f.runtime.tick()==1 && f.mixer.frame()==480 && output.submit_calls==1,"video recovery does not advance or resubmit audio");
    pcm=f.block();require(output.submit(pcm) && output.drain(),"submit remaining PCM and drain");
    require(output.accepted.size()==f.imported.samples.size()*2 && output.submit_calls==2 && output.drain_calls==1 &&
            f.mixer.voice_count()==0 && f.runtime.tick()==1,"one imported voice delivered exactly once");
    for(std::size_t frame=0;frame<f.imported.samples.size();++frame)
        require(output.accepted[frame*2]==f.imported.samples[frame]*0.5F &&
                output.accepted[frame*2+1]==f.imported.samples[frame]*0.5F,"delivered stereo equals imported mono at requested gain");
}
void failed_submission_is_not_replayed() {
    for(const auto failure:{MemoryOutput::Failure::before_accept,MemoryOutput::Failure::after_accept,MemoryOutput::Failure::throw_after_accept}) {
        Fixture f;MemoryOutput output;output.failure=failure;f.first_tick();const auto pcm=f.block();
        bool succeeded=false,threw=false;
        try {succeeded=output.submit(pcm);} catch(const std::runtime_error&) {threw=true;}
        require(!succeeded && (threw==(failure==MemoryOutput::Failure::throw_after_accept)),"backend failure observed");
        const auto retained=output.accepted;
        require(retained.size()==(failure==MemoryOutput::Failure::before_accept?0U:pcm.size()),"failure does not uniquely determine acceptance");
        // Explicit host policy: stop this output path, do not replay an uncertain
        // block. A video retry is safe and does not touch the device or mixer.
        check(f.loop.render_current(f.target()));
        require(f.runtime.tick()==1 && f.mixer.frame()==480 && output.submit_calls==1 && output.accepted==retained,
                "render-only recovery cannot replay an uncertain output block");
        require(f.loop.reset() && f.mixer.voice_count()==0 && f.mixer.frame()==480,"reset cancels future voices without pretending to rewind PCM");
        require(output.accepted==retained,"reset does not erase already accepted backend samples");
    }
    Fixture f;MemoryOutput output;output.fail_drain=true;f.first_tick();const auto pcm=f.block();
    require(output.submit(pcm) && !output.drain(),"completion failure after successful submission");
    check(f.loop.render_current(f.target()));
    require(output.submit_calls==1 && output.accepted==pcm,"drain failure never implies permission to resubmit accepted PCM");
}
void clock_and_state_admission() {
    Fixture f;MemoryOutput output;
    auto result=f.loop.advance(0.01,1,f.target());
    require(!result && result.audio && !result.audio->runtime.accepted && !result.video && f.runtime.tick()==0,"stopped runtime skips output stages");
    require(f.runtime.start(),"start admission fixture");
    result=f.loop.advance(-1,1,f.target());require(!result && !result.video,"negative elapsed rejected before video");
    result=f.loop.advance(std::numeric_limits<double>::quiet_NaN(),1,f.target());require(!result && !result.video,"nonfinite elapsed rejected before video");
    result=f.loop.advance(0.004,10,f.target());require(result.succeeded() && result.audio->runtime.ticks_completed==0,"fractional time retained");
    result=f.loop.advance(0.1,9,f.target());require(!result && !result.video && f.runtime.tick()==0,"backward timestamp rejects without ticking");
    result=f.loop.advance(0.006,11,f.target());require(result.succeeded() && f.runtime.tick()==1,"bad timestamp does not consume fractional progress");
    const auto pcm=f.block();require(output.submit(pcm) && output.submit_calls==1 && energy(output.accepted)>0,"valid recovery reaches output once");
    Fixture invalid(0);require(!invalid.loop.valid(),"invalid pending budget exposed");
    result=invalid.loop.advance(0.01,1,invalid.target());require(!result && !result.video,"invalid coordinator skips output");
}
} // namespace
int main() {
    try {delivered_pcm_and_video_retry();failed_submission_is_not_replayed();clock_and_state_admission();
        std::cout<<"Audio/render Output-interface integration contracts passed; memory-only backend.\n";return 0;}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
