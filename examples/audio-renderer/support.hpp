#pragma once

#include "vanta/public_audio/runtime_audio.hpp"
#include "vanta/public_renderer/frame_runner.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace example {
namespace pa=vanta::public_audio;
namespace pr=vanta::public_renderer;
namespace rt=vanta::public_runtime;
inline void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
inline void check(const pa::AdvanceResult& result) {
    if(!result.runtime.accepted) throw std::runtime_error(result.runtime.error);
    if(!result.audio_accepted) throw std::runtime_error(result.error);
}
inline void check(const pr::FrameRunResult& result) {
    if(!result) throw std::runtime_error(result.error);
    require(!result.update.has_value(),"video must not advance the shared runtime");
}
inline std::vector<std::byte> wave_fixture() {
    // A tiny synthetic PCM16 fixture, not a synthesizer or a bundled asset.
    std::vector<std::byte> bytes;
    const auto u16=[&](unsigned value) {
        bytes.push_back(static_cast<std::byte>(value&255U));
        bytes.push_back(static_cast<std::byte>((value>>8U)&255U));
    };
    const auto u32=[&](unsigned value) {u16(value&65535U);u16(value>>16U);};
    const auto tag=[&](const char* name) {for(int i=0;i<4;++i) bytes.push_back(static_cast<std::byte>(name[i]));};
    constexpr unsigned frames=960;
    tag("RIFF");u32(36+frames*2);tag("WAVE");tag("fmt ");u32(16);
    u16(1);u16(1);u32(48000);u32(96000);u16(2);u16(16);tag("data");u32(frames*2);
    for(unsigned i=0;i<frames;++i) u16((i/32)%2==0?8192U:57344U);
    return bytes;
}
inline rt::RuntimeConfig runtime_config() {
    rt::RuntimeConfig config;config.fixed_step_seconds=0.01;config.max_frame_seconds=0.1;
    return config;
}
inline pr::MeshData triangle() {
    return {{{{-0.2F,-0.35F,0.5F},{0,0,1},{0,0}},{{0.2F,-0.35F,0.5F},{0,0,1},{1,0}},
              {{0,0.35F,0.5F},{0,0,1},{0.5F,1}}},{0,1,2},0};
}
inline double energy(std::span<const float> samples) {
    double sum=0;for(const auto sample:samples) sum+=static_cast<double>(sample)*sample;return sum;
}
// Shared example/test setup, not an engine API. Every object and both clocks
// remain caller-owned. Only audio.advance/step may advance this runtime.
struct Scene {
    rt::Runtime runtime{runtime_config()};
    pa::Mixer mixer;
    pa::RuntimeAudio audio;
    pr::ReferenceRenderer renderer;
    pr::FrameRunner graphics;
    std::vector<std::uint8_t> display=std::vector<std::uint8_t>(32*24*4,0);
    vanta::core::EntityId entity{};
    pa::ClipId clip{0};
    rt::SceneSnapshot initial{};
    bool every_tick{false};
    std::uint64_t reject_tick{0};
    unsigned sounds_per_tick{1};
    explicit Scene(pa::Config config={}) : mixer(config),audio(runtime,mixer),graphics(runtime,renderer) {
        pa::Clip imported;std::string error;
        require(pa::decode_wave(wave_fixture(),imported,&error),"decode WAVE fixture");
        clip=mixer.add_clip(imported,&error);require(clip!=0,"store imported clip");
        rt::CommandBuffer commands;rt::Transform transform;transform.position.x=-0.3F;
        require(commands.create("audio-render object",transform,{},rt::MeshInstance{1,{1,0.5F,0.25F,1}}),"queue scene object");
        const auto created=runtime.edit(commands);require(created.accepted && created.created.size()==1,"create scene object");
        entity=created.created[0];initial=runtime.scene().snapshot();
        require(renderer.put_mesh(1,triangle()).succeeded(),"upload public mesh");
        vanta::input::Context controls;controls.name="combined example";
        vanta::input::Binding binding;binding.action="trigger";
        binding.control={vanta::input::ControlKind::key,32,0};controls.bindings.push_back(binding);
        require(runtime.add_input_context(std::move(controls)),"register controls");
        require(runtime.add_system("move and sound",[this](const rt::TickContext& tick,rt::CommandBuffer& output,std::string& error) {
            const auto* input=tick.input.find("trigger");
            if(!every_tick && (!input || !input->pressed)) return true;
            const auto* node=tick.scene.find(entity);
            if(!node) {error="scene object is missing";return false;}
            auto transform=node->transform;transform.position.x+=0.15F;
            if(!output.set_transform(entity,transform)) return false;
            for(unsigned i=0;i<sounds_per_tick;++i) if(!audio.queue(tick,clip,0.5F,&error)) return false;
            return true;
        }),"register combined system");
        require(runtime.add_system("optional test rejection",[this](const rt::TickContext& tick,rt::CommandBuffer&,std::string& error) {
            if(reject_tick!=0 && tick.tick==reject_tick) {error="test rejected the tick";return false;}
            return true;
        }),"register rejection hook");
    }
    Scene(const Scene&)=delete;Scene& operator=(const Scene&)=delete;
    [[nodiscard]] pr::FrameRequest target() {
        pr::FrameRequest request;request.render.width=32;request.render.height=24;
        request.render.lighting.ambient=2;request.render.lighting.diffuse=0;
        request.layout.format=pr::DisplayFormat::bgra8;request.destination=display;return request;
    }
    void key(bool down,std::uint64_t timestamp) {
        vanta::platform::InputEvent input;input.timestamp=timestamp;
        input.type=down?vanta::platform::InputEventType::key_down:vanta::platform::InputEventType::key_up;
        input.payload=vanta::platform::KeyInput{32,32,false};require(runtime.ingest_input(input),"queue platform key");
    }
    [[nodiscard]] std::vector<float> mix(std::size_t frames) {
        std::vector<float> samples(frames*2);std::string error;
        require(mixer.render(samples,&error),"render PCM block");return samples;
    }
};
} // namespace example
