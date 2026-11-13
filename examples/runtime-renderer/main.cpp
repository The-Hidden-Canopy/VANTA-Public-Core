#include "vanta/public_runtime/runtime.hpp"
#include "vanta/public_renderer/renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace rt = vanta::public_runtime;
namespace pr = vanta::public_renderer;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void require(const pr::Result& result) {
    if (!result) throw std::runtime_error(result.message);
}
void require(const rt::AdvanceResult& result) {
    if (!result.accepted) throw std::runtime_error(result.error);
}

pr::MeshData make_triangle() {
    return {{{{-0.16F, -0.22F, 0.5F}, {0, 0, 1}, {0, 1}},
             {{ 0.16F, -0.22F, 0.5F}, {0, 0, 1}, {1, 1}},
             {{ 0.00F,  0.22F, 0.5F}, {0, 0, 1}, {0.5F, 0}}},
            {0, 1, 2}, 7};
}
pr::TextureData make_texture() {
    return {2, 2, {255, 255, 255, 255, 192, 128, 64, 255,
                   192, 192, 192, 255, 255, 192, 128, 255}, false};
}
vanta::platform::InputEvent key_event(bool down, std::uint64_t timestamp) {
    vanta::platform::InputEvent event;
    event.timestamp = timestamp;
    event.type = down ? vanta::platform::InputEventType::key_down
                      : vanta::platform::InputEventType::key_up;
    event.payload = vanta::platform::KeyInput{68, 68, false};
    return event;
}

struct Capture {
    std::vector<pr::Pixel16> linear_pixels;
    std::uint64_t display_checksum{0};
    double bright_centroid_x{0};
    float max_linear_red{0};
};
Capture capture(const rt::Runtime& runtime, pr::Renderer& renderer,
                const pr::RenderOptions& options, const vanta::ui::UiDrawList& overlay) {
    const auto view = runtime.frame_view();
    require(view.instances.size() == 1, "scene must extract exactly its mesh-bearing child");
    const auto rendered = renderer.render(view, options, &overlay);
    require(rendered);
    require(rendered.statistics.scene_revision == runtime.scene().revision(),
            "render must consume the actual current scene revision");
    const auto& image = renderer.image();
    Capture result;
    result.linear_pixels = image.pixels;
    std::size_t bright_count = 0;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const auto red = pr::binary16_to_float(image.pixels[static_cast<std::size_t>(y) * image.width + x].channels[0]);
            result.max_linear_red = std::max(result.max_linear_red, red);
            if (red > 1.0F) { result.bright_centroid_x += x + 0.5; ++bright_count; }
        }
    }
    require(bright_count > 0, "rendered texture must preserve HDR in binary16 storage");
    result.bright_centroid_x /= static_cast<double>(bright_count);
    std::vector<std::uint8_t> display(static_cast<std::size_t>(image.width) * image.height * 4);
    require(pr::copy_rgba8(image, display));
    for (const auto byte : display) result.display_checksum = result.display_checksum * 131U + byte;
    return result;
}
} // namespace

int main() {
    try {
        rt::Runtime runtime;
        require(runtime.valid(), "runtime configuration rejected");

        // This is the real public scene owner, not a hand-constructed render list.
        rt::CommandBuffer parent_commands;
        rt::Transform parent_transform;
        parent_transform.position.x = -0.45F;
        require(parent_commands.create("moving parent", parent_transform), "parent command rejected");
        const auto parent_result = runtime.edit(parent_commands);
        require(parent_result.accepted && parent_result.created.size() == 1, "parent creation failed");
        const auto parent = parent_result.created[0];
        rt::CommandBuffer child_commands;
        rt::Transform child_transform;
        child_transform.position.x = 0.10F;
        require(child_commands.create("textured child", child_transform, parent,
                rt::MeshInstance{1, {1, 0.5F, 0.25F, 1}}), "child command rejected");
        const auto child_result = runtime.edit(child_commands);
        require(child_result.accepted && child_result.created.size() == 1, "child creation failed");
        const auto initial_scene = runtime.scene().snapshot();

        // A different backend can implement Renderer without altering Runtime.
        std::unique_ptr<pr::Renderer> renderer = std::make_unique<pr::ReferenceRenderer>();
        require(renderer->put_texture(7, make_texture()));
        require(renderer->put_mesh(1, make_triangle()));
        pr::RenderOptions options;
        options.width = 96; options.height = 64;
        options.lighting.ambient = 3; options.lighting.diffuse = 0;
        vanta::ui::UiDrawListBuilder ui({0, 0, 96, 64});
        require(ui.add_rect({4, 4, 24, 4}, {0, 0.75F, 1, 0.8F}), "UI overlay rejected");
        const auto overlay = std::move(ui).finish();
        const auto before = capture(runtime, *renderer, options, overlay);

        vanta::input::Context controls;
        controls.name = "example controls";
        vanta::input::Binding right;
        right.action = "move right";
        right.control = {vanta::input::ControlKind::key, 68, 0};
        controls.bindings.push_back(right);
        require(runtime.add_input_context(std::move(controls)), "input context registration failed");
        std::uint32_t presses = 0, releases = 0;
        require(runtime.add_system("parent movement",
            [parent, &presses, &releases](const rt::TickContext& tick, rt::CommandBuffer& commands,
                                       std::string& error) {
                const auto* action = tick.input.find("move right");
                if (!action) return true;
                if (action->pressed) ++presses;
                if (action->released) ++releases;
                if (!action->down) return true;
                const auto* node = tick.scene.find(parent);
                if (!node) { error = "parent entity disappeared"; return false; }
                auto transform = node->transform;
                transform.position.x += static_cast<float>(6.0 * tick.seconds);
                return commands.set_transform(parent, transform);
            }), "update system registration failed");
        require(runtime.start(), "runtime start failed");
        require(runtime.ingest_input(key_event(true, 100)), "platform key-down admission failed");
        const double step = runtime.config().fixed_step_seconds;
        const auto waiting = runtime.advance(step * 0.4, 100);
        require(waiting);
        require(waiting.ticks_completed == 0, "short display frame must retain input until a tick");
        const auto moving = runtime.advance(step * 2.6, 200);
        require(moving);
        require(moving.ticks_completed == 3 && presses == 1, "fixed steps must not duplicate the pressed edge");
        const auto after = capture(runtime, *renderer, options, overlay);
        require(after.bright_centroid_x > before.bright_centroid_x + 8.0,
                "mapped input must move the rendered child through its parent transform");
        require(after.linear_pixels != before.linear_pixels && after.display_checksum != before.display_checksum,
                "scene movement must change actual pixels, not only metadata");

        require(runtime.ingest_input(key_event(false, 300)), "platform key-up admission failed");
        require(runtime.advance(step, 300));
        require(releases == 1, "released edge not observed by the update system");
        const auto released = capture(runtime, *renderer, options, overlay);
        require(released.linear_pixels == after.linear_pixels, "released input must stop visual movement");
        require(runtime.set_paused(true), "pause rejected");
        const auto paused_tick = runtime.tick();
        require(runtime.advance(0.25, 400));
        require(runtime.tick() == paused_tick, "paused runtime advanced unexpectedly");
        require(runtime.ingest_input(key_event(true, 500)), "single-step input admission failed");
        require(runtime.step(500));
        require(runtime.tick() == paused_tick + 1 && presses == 2, "single-step did not execute exactly once");
        const auto stepped = capture(runtime, *renderer, options, overlay);
        require(stepped.bright_centroid_x > after.bright_centroid_x + 2.0,
                "single-step must change the rendered scene");
        const auto completed_ticks = runtime.tick();
        require(runtime.ingest_input(key_event(false, 600)), "cleanup input admission failed");
        require(runtime.advance(0, 600)); // Paused input drain, not another simulation tick.
        require(runtime.stop(), "runtime stop failed");
        require(runtime.restore(initial_scene), "scene restore failed");
        const auto restored = capture(runtime, *renderer, options, overlay);
        require(runtime.tick() == 0 && restored.linear_pixels == before.linear_pixels,
                "restored scene must produce the original image through the same renderer");

        require(renderer->erase_texture(7), "texture removal failed");
        const auto missing = renderer->render(runtime.frame_view(), options, &overlay);
        require(missing.code == pr::Error::missing_resource && renderer->image().pixels == restored.linear_pixels,
                "missing resource must reject without replacing the completed image");
        require(renderer->put_texture(7, make_texture()));
        require(renderer->render(runtime.frame_view(), options, &overlay));

        std::cout << "Public core end-to-end example passed\n"
                  << "Platform-shaped input -> mapping -> " << completed_ticks
                  << " fixed ticks -> scene hierarchy -> FrameView -> CPU renderer -> RGBA16F\n"
                  << "Bright-pixel centroid: " << before.bright_centroid_x << " -> "
                  << after.bright_centroid_x << " -> " << stepped.bright_centroid_x << '\n'
                  << "HDR red: " << after.max_linear_red << "; display checksums: "
                  << before.display_checksum << " -> " << after.display_checksum << '\n'
                  << "Release, pause, single-step, snapshot restore and missing-resource rejection checked.\n"
                  << "No window, filesystem output, GPU, network or private engine runtime used.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Public core example failed: " << error.what() << '\n';
        return 1;
    }
}
