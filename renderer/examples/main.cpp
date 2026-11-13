#include "vanta/public_renderer/frame_runner.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>

namespace pr = vanta::public_renderer;
namespace rt = vanta::public_runtime;
int main() {
    try {
        // Applications can replace this implementation behind the same interface.
        std::unique_ptr<pr::Renderer> renderer = std::make_unique<pr::ReferenceRenderer>();
        const pr::MeshData triangle{{{{-0.8F,-0.8F,0.5F},{0,0,1},{0,0}},
            {{0.8F,-0.8F,0.5F},{0,0,1},{1,0}},{{0,0.8F,0.5F},{0,0,1},{0.5F,1}}},{0,1,2},0};
        const auto uploaded = renderer->put_mesh(1,triangle);
        if(!uploaded) throw std::runtime_error(uploaded.message);
        rt::Runtime runtime;
        rt::CommandBuffer commands;
        if(!commands.create("public triangle",{}, {},rt::MeshInstance{1,{1,0.5F,0.25F,1}}))
            throw std::runtime_error("scene command rejected");
        const auto created=runtime.edit(commands);
        if(!created.accepted || created.created.size()!=1) throw std::runtime_error("scene creation failed");
        const auto entity=created.created[0];
        if(!runtime.add_system("move triangle",[entity](const rt::TickContext& tick,rt::CommandBuffer& output,std::string& error) {
            const auto* node=tick.scene.find(entity);
            if(!node) {error="triangle is missing";return false;}
            auto transform=node->transform;transform.position.x+=static_cast<float>(6*tick.seconds);
            return output.set_transform(entity,transform);
        })) throw std::runtime_error("system registration failed");
        pr::FrameRunner runner(runtime,*renderer);
        pr::FrameRequest request;request.render.width=64;request.render.height=64;
        request.render.lighting.ambient=2;request.render.lighting.diffuse=0;
        request.layout={64*4+16,pr::DisplayFormat::bgra8,pr::DisplayRowOrder::bottom_up};
        std::vector<std::uint8_t> display(request.layout.row_stride_bytes*64,31);
        request.destination=display;
        vanta::ui::UiDrawListBuilder ui({0,0,64,64});
        if(!ui.add_rect({4,4,12,8},{0,0.8F,1,0.75F})) throw std::runtime_error("UI construction failed");
        const auto overlay=std::move(ui).finish();request.overlay=&overlay;
        auto rendered=runner.render_current(request);
        if(!rendered) throw std::runtime_error(rendered.error);
        const float center=pr::binary16_to_float(renderer->image().pixels[32*64+32].channels[0]);
        if(center<=1) throw std::runtime_error("HDR did not survive binary16 storage");
        const auto initial=display;
        if(!runtime.start()) throw std::runtime_error("runtime start failed");
        rendered=runner.advance(runtime.config().fixed_step_seconds*2,1,request);
        if(!rendered) throw std::runtime_error(rendered.error);
        if(!rendered.update || rendered.update->ticks_completed!=2 || display==initial)
            throw std::runtime_error("fixed ticks did not change displayed pixels");
        for(std::size_t y=0;y<64;++y) for(std::size_t p=64*4;p<request.layout.row_stride_bytes;++p)
            if(display[y*request.layout.row_stride_bytes+p]!=31) throw std::runtime_error("display padding was overwritten");
        std::uint64_t checksum=0;for(auto byte:display) checksum=checksum*131U+byte;
        std::cout<<"Public frame runner: runtime -> scene -> CPU renderer -> padded bottom-up BGRA8\n"
                 <<"HDR red at center: "<<center<<", display checksum: "<<checksum
                 <<", completed ticks: "<<rendered.tick<<", scene revision: "<<rendered.scene_revision
                 <<", shaded samples: "<<rendered.rendering->statistics.shaded_samples<<'\n';
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
