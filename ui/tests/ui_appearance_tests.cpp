#include "vanta/ui/appearance.hpp"
#include "vanta/ui/dpi_transform.hpp"
#include "vanta/ui/frame_transform.hpp"
#include "vanta/ui/theme.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace vanta::ui;
namespace {
void require(bool value, const char* reason) { if (!value) throw std::runtime_error(reason); }
}
int main() {
    try {
        UiMenuColors colors;
        require(colors.valid() && colors.background.r == colors.background.g &&
                colors.background.g == colors.background.b, "neutral default menu colors");
        colors.background = {0.2F, 0.4F, 0.8F, 1};
        colors.foreground = {1, 0.8F, 0.2F, 1};
        require(colors.valid() && colors.background.b == 0.8F, "caller palette is accepted without tinting");
        for (float invalid : {-0.1F, 1.1F, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
            auto candidate = colors; candidate.background.r = invalid;
            require(!candidate.valid(), "invalid channel refused");
        }
        colors.background.a = 0.5F;
        require(!colors.valid(), "native colors must be opaque");
        UiTheme theme;
        require(theme.transition_seconds() == 0, "animation is not implicitly enabled");
        require(theme.rule_count() == 0 && theme.base().background.a == 0 && theme.base().foreground.r == 0,
                "no product rules, fill, or accent in default theme");
        require(theme.set_transition_seconds(0.25F) && theme.transition_seconds() == 0.25F,
                "caller may enable animation");
        UiFrame frame;
        UiDrawListBuilder builder({0, 0, 200, 100});
        require(builder.add_rect({10, 20, 40, 30}, {1, 1, 1, 1}), "build sample frame");
        frame.draw = std::move(builder).finish();
        frame.tree.root.bounds = {0, 0, 200, 100};
        frame.tree.root.has_clip_bounds = true;
        frame.tree.root.clip_bounds = frame.tree.root.bounds;
        auto scaled = frame.draw;
        scale_draw_list(scaled, dpi_ratio(192));
        require(scaled.vertices[0].position[0] == 20 && scaled.vertices[0].position[1] == 40 &&
                scaled.batches[0].clip.width == 400 && scaled.valid(), "DPI scales vertices and clips together");
        require(dpi_ratio(144) == 1.5F && logical_coordinate(300, dpi_ratio(144)) == 200, "fractional DPI input");
        const auto rect = physical_rect({12, 20, 80, 40}, 1.5F);
        require(rect.x == 18 && rect.y == 30 && rect.width == 120 && rect.height == 60, "physical bounds");
        require(logical_coordinate(12, 0) == 12 && physical_rect({1, 2, 3, 4}, 0).width == 3, "invalid DPI fallback");
        translate_frame(frame, 15, 34);
        require(frame.draw.vertices[0].position[0] == 25 && frame.draw.vertices[0].position[1] == 54 &&
                frame.draw.batches[0].clip.x == 15 && frame.draw.batches[0].clip.y == 34 &&
                frame.tree.root.bounds.x == 15 && frame.tree.root.clip_bounds.y == 34, "two-axis frame translation");
        UiDrawListBuilder extra({0, 0, 200, 34});
        require(extra.add_rect({0, 0, 200, 34}, {1, 1, 1, 1}), "build additional geometry");
        const auto source = std::move(extra).finish();
        const auto old_vertices = frame.draw.vertices.size();
        require(append_draw_list(frame.draw, source) && frame.draw.valid(), "append ordinary draw data");
        require(frame.draw.indices[frame.draw.indices.size() - source.indices.size()] >= old_vertices, "rebased indices");
        auto invalid = source; invalid.indices[0] = static_cast<std::uint32_t>(invalid.vertices.size());
        const auto count = frame.draw.vertices.size();
        require(!append_draw_list(frame.draw, invalid) && frame.draw.vertices.size() == count, "invalid source leaves destination unchanged");
        require(!append_draw_list(frame.draw, frame.draw) && frame.draw.vertices.size() == count, "self-append refused");
        std::cout << "generic UI appearance and transform checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
