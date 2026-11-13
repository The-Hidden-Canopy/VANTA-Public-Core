#include "vanta/public_audio/runtime_audio.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace pa = vanta::public_audio;
namespace rt = vanta::public_runtime;
namespace {
void require(bool value, const std::string& message) { if (!value) throw std::runtime_error(message); }
void u16(std::vector<std::byte>& out, unsigned x) {
    out.push_back(static_cast<std::byte>(x & 255)); out.push_back(static_cast<std::byte>((x >> 8) & 255));
}
void u32(std::vector<std::byte>& out, unsigned x) { u16(out, x & 65535); u16(out, x >> 16); }
void tag(std::vector<std::byte>& out, const char* x) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>(x[i])); }
std::vector<std::byte> quiet_wave_fixture() {
    // Ordinary 0.2-second, -26 dBFS test tone with a short fade. This is sample
    // fixture construction, not a synthesizer or proprietary engine code.
    constexpr unsigned frames = 9600;
    std::vector<std::byte> out;
    tag(out, "RIFF"); u32(out, 36 + frames * 2); tag(out, "WAVE");
    tag(out, "fmt "); u32(out, 16); u16(out, 1); u16(out, 1); u32(out, 48000);
    u32(out, 96000); u16(out, 2); u16(out, 16); tag(out, "data"); u32(out, frames * 2);
    for (unsigned i = 0; i < frames; ++i) {
        const auto fade = std::min({1.0, i / 240.0, (frames - 1 - i) / 240.0});
        const auto value = static_cast<int>(std::lround(1638.0 * fade * std::sin(i * (2 * 3.141592653589793 * 440 / 48000))));
        u16(out, static_cast<unsigned>(value) & 65535U);
    }
    return out;
}
}
int main(int argc, char** argv) {
    try {
        bool play = false;
        std::filesystem::path wave_path;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--play") play = true;
            else if (arg == "--wave" && i + 1 < argc) wave_path = argv[++i];
            else throw std::runtime_error("usage: vanta_public_audio_demo [--play] [--wave 48000Hz.wav]");
        }
        auto bytes = quiet_wave_fixture();
        if (!wave_path.empty()) {
            std::ifstream file(wave_path, std::ios::binary | std::ios::ate);
            require(static_cast<bool>(file), "could not open WAVE file");
            const auto size = file.tellg();
            require(size >= 0 && size <= 64 * 1024 * 1024, "WAVE file exceeds byte budget");
            bytes.resize(static_cast<std::size_t>(size)); file.seekg(0);
            require(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))), "WAVE read failed");
        }
        std::string error;
        pa::Clip imported;
        require(pa::decode_wave(bytes, imported, &error), error);
        pa::Mixer mixer;
        const auto clip = mixer.add_clip(imported, &error);
        require(clip != 0, error);
        rt::Runtime runtime;
        rt::CommandBuffer create;
        require(create.create("audio-trigger object", {}), "create command failed");
        const auto created = runtime.edit(create);
        require(created.accepted && created.created.size() == 1, "scene object creation failed");
        const auto entity = created.created.front();
        vanta::input::Context controls; controls.name = "audio example controls";
        vanta::input::Binding trigger; trigger.action = "play sound";
        trigger.control = {vanta::input::ControlKind::key, 32, 0}; controls.bindings.push_back(trigger);
        require(runtime.add_input_context(std::move(controls), &error), error);
        pa::RuntimeAudio audio(runtime, mixer);
        require(runtime.add_system("move object and play imported clip",
            [&](const rt::TickContext& tick, rt::CommandBuffer& commands, std::string& why) {
                const auto* action = tick.input.find("play sound");
                if (!action || !action->pressed) return true;
                auto transform = tick.scene.find(entity)->transform;
                transform.position.x += 1;
                return commands.set_transform(entity, transform) && audio.queue(tick, clip, 1, &why);
            }, &error), error);
        std::unique_ptr<pa::Output> output;
        if (play) { output = pa::open_default_output(mixer.config(), &error); require(output != nullptr, error); }
        require(runtime.start(false, &error), error);
        vanta::platform::InputEvent event;
        event.timestamp = 1; event.type = vanta::platform::InputEventType::key_down;
        event.payload = vanta::platform::KeyInput{32, 32, false};
        require(runtime.ingest_input(event, &error), error);
        std::vector<float> block(800 * 2);
        double energy = 0;
        const auto ticks = std::max<std::size_t>(60, (imported.samples.size() / imported.channels + 799) / 800);
        for (std::size_t i = 0; i < ticks; ++i) {
            const auto advanced = audio.advance(runtime.config().fixed_step_seconds, i + 1);
            require(advanced.runtime.accepted, advanced.runtime.error);
            require(advanced.audio_accepted, advanced.error);
            require(mixer.render(block, &error), error);
            for (const float sample : block) energy += static_cast<double>(sample) * sample;
            if (output) require(output->submit(block, &error), error);
        }
        if (output) require(output->drain(&error), error);
        require(runtime.scene().find(entity)->transform.position.x == 1, "input did not commit the actual scene command exactly once");
        require(mixer.voice_count() == 0, "one-shot sound did not finish");
        if (wave_path.empty()) require(energy > 0, "imported fixture did not reach PCM output");
        std::cout << "WAVE import -> runtime input/system -> committed scene + audio -> stereo PCM: "
                  << mixer.frame() << " frames, energy=" << energy << '\n';
        std::cout << (output ? "Default Windows device accepted and completed playback. Acoustic audibility is not measured.\n"
                             : "Headless pass. Use --play for quiet default-device playback.\n");
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
