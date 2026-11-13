#include "support.hpp"
#include "vanta/public_audio_render/loop.hpp"
#include "vanta/public_audio_render/output_pump.hpp"
#include <array>
#include <iostream>

namespace {
class MemoryOutput final : public example::pa::Output {
public:
    std::size_t frames{0};double energy{0};unsigned submissions{0},drains{0};
    bool submit(std::span<const float> pcm,std::string* error=nullptr) override {
        if(error) error->clear();
        frames+=pcm.size()/2;energy+=example::energy(pcm);++submissions;return true;
    }
    bool drain(std::string* error=nullptr) override {if(error) error->clear();++drains;return true;}
};
}
int main() {
    try {
        namespace av=vanta::public_audio_render;
        example::rt::Runtime runtime(example::runtime_config());
        example::pa::Mixer mixer;example::pr::ReferenceRenderer renderer;
        av::Loop loop(runtime,mixer,renderer);
        example::pa::Clip imported;
        example::require(example::pa::decode_wave(example::wave_fixture(),imported),"decode coordinator fixture");
        const auto clip=mixer.add_clip(imported);example::require(clip!=0,"store coordinator clip");
        example::rt::CommandBuffer create;
        example::require(create.create("coordinated object",{}, {},example::rt::MeshInstance{1,{1,0.5F,0.25F,1}}),"queue object");
        const auto made=runtime.edit(create);example::require(made.accepted,"create object");const auto entity=made.created[0];
        example::require(renderer.put_mesh(1,example::triangle()).succeeded(),"upload mesh");
        example::require(runtime.add_system("move and sound",[&](const example::rt::TickContext& tick,example::rt::CommandBuffer& commands,std::string& error) {
            auto transform=tick.scene.find(entity)->transform;transform.position.x+=0.15F;
            return commands.set_transform(entity,transform) && loop.queue(tick,clip,0.5F,&error);
        }),"register coordinated system");
        std::vector<std::uint8_t> pixels(32*24*4);
        example::pr::FrameRequest target;target.render.width=32;target.render.height=24;target.destination=pixels;
        example::check(loop.render_current(target));const auto before=pixels;
        example::require(runtime.start(),"start coordinator runtime");
        const auto frame=loop.advance(0.01,1,target);
        if(!frame) throw std::runtime_error(frame.error);
        example::require(runtime.tick()==1 && !frame.video->update && pixels!=before,"coordinator ticks exactly once and updates pixels");
        MemoryOutput output;std::array<float,480*2> scratch{};
        av::OutputPump pump(mixer,output,scratch);
        example::require(pump.pump(480).succeeded() && pump.pump(480).succeeded() && pump.finish().succeeded(),"deliver coordinator PCM");
        example::require(output.frames==960 && output.energy>0 && output.submissions==2 && output.drains==1 &&
                         mixer.voice_count()==0 && runtime.tick()==1,"voice reaches output exactly once without reticking");
        std::cout<<"Reusable coordinator: one committed tick, changed pixels, 960 stereo PCM frames submitted in two blocks and drained once (memory output).\n";
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
