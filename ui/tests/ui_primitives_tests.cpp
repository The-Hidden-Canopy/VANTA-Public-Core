#include "vanta/ui/primitives.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_layout_is_deterministic_and_scoped() {
    vanta::ui::UiTree tree{};
    tree.root.layout.direction = vanta::ui::UiLayoutDirection::column;
    tree.root.layout.padding = {10.0F, 8.0F, 10.0F, 8.0F};
    tree.root.layout.gap = 4.0F;

    vanta::ui::UiNode header{2, vanta::ui::UiRole::panel};
    header.layout.preferred_size = {0.0F, 24.0F};
    vanta::ui::UiNode body{3, vanta::ui::UiRole::panel};
    body.layout.flex_grow = 1.0F;
    body.layout.direction = vanta::ui::UiLayoutDirection::row;
    body.layout.gap = 6.0F;
    vanta::ui::UiNode left{4, vanta::ui::UiRole::list};
    left.layout.flex_grow = 1.0F;
    vanta::ui::UiNode right{5, vanta::ui::UiRole::inspector};
    right.layout.preferred_size = {120.0F, 0.0F};
    body.children.push_back(left);
    body.children.push_back(right);
    tree.root.children.push_back(header);
    tree.root.children.push_back(body);

    const auto result = tree.layout({0.0F, 0.0F, 640.0F, 360.0F});
    require(result.laid_out(), "valid tree must lay out");
    require(tree.root.bounds == vanta::ui::UiRect{0.0F, 0.0F, 640.0F, 360.0F},
            "root bounds must remain the requested viewport");
    require(tree.root.children[0].bounds == vanta::ui::UiRect{10.0F, 8.0F, 620.0F, 24.0F},
            "column layout must respect padding and preferred height");
    require(tree.root.children[1].bounds.y == 36.0F && tree.root.children[1].bounds.height == 316.0F,
            "flex child must receive the remaining height");
    require(tree.root.children[1].children[1].bounds.width == 120.0F,
            "row layout must preserve fixed inspector width");

    vanta::ui::UiNode duplicate{2, vanta::ui::UiRole::label};
    tree.root.children.push_back(duplicate);
    require(!tree.valid(), "duplicate widget IDs must be rejected");
}

void test_draw_list_batches_geometry_and_clips() {
    vanta::ui::UiDrawListBuilder builder({0.0F, 0.0F, 320.0F, 180.0F});
    require(builder.add_rect({10.0F, 10.0F, 40.0F, 20.0F}, {1.0F, 0.0F, 0.0F, 1.0F}),
            "rectangle should be accepted");
    require(builder.add_rect({60.0F, 10.0F, 40.0F, 20.0F}, {0.0F, 1.0F, 0.0F, 1.0F}),
            "adjacent rectangle should be accepted");
    require(builder.push_clip({20.0F, 5.0F, 50.0F, 40.0F}), "clip should be pushed");
    require(builder.add_rounded_rect({15.0F, 15.0F, 50.0F, 30.0F}, 6.0F, {0.0F, 0.0F, 1.0F, 0.8F}),
            "rounded rectangle should be accepted");
    require(builder.add_border({18.0F, 18.0F, 40.0F, 20.0F}, 2.0F, {1.0F, 1.0F, 0.0F, 1.0F}),
            "border should be accepted");
    require(builder.add_line({20.0F, 60.0F}, {80.0F, 70.0F}, 3.0F, {1.0F, 1.0F, 1.0F, 1.0F}),
            "line should be accepted");
    const std::array<std::array<float, 2>, 3> polyline{{{20.0F, 80.0F}, {40.0F, 95.0F}, {70.0F, 85.0F}}};
    require(builder.add_polyline(polyline, 2.0F, {1.0F, 0.5F, 0.0F, 1.0F}), "polyline should be accepted");
    require(builder.pop_clip(), "clip should be popped");
    require(builder.push_transform(vanta::ui::UiTransform2D::translation(100.0F, 20.0F)),
            "finite transform should be accepted");
    require(builder.push_opacity(0.5F), "opacity should be accepted");
    require(builder.add_image({0.0F, 0.0F, 24.0F, 24.0F}, 7, {0.0F, 0.0F, 1.0F, 1.0F}),
            "image should be accepted");
    require(builder.pop_opacity() && builder.pop_transform(), "draw state stacks should unwind");

    vanta::ui::TextLayoutResult text{};
    text.measured_size = {20.0F, 16.0F};
    text.glyphs.push_back({42, 7, {100.0F, 100.0F, 12.0F, 16.0F}, {0.0F, 0.0F, 0.25F, 1.0F}, {1, 1, 1, 1}});
    require(text.valid() && builder.add_text(text), "glyph placement should use the atlas texture contract");

    const vanta::ui::UiDrawList list = std::move(builder).finish();
    std::string message;
    require(list.valid(&message), "generated UI draw list must validate: " + message);
    require(list.batches.size() >= 3U, "clip and texture changes must split batches");
    require(list.batches.back().texture == 7U, "image and glyph batches must retain the texture handle");
    require(list.batches.front().index_count == 12U, "same-state rectangles must batch into one indexed draw");
    require(list.batches[1].clip == vanta::ui::UiRect{20.0F, 5.0F, 50.0F, 40.0F},
            "clip state must be intersected and carried into the batch");

    vanta::ui::UiDrawList malformed = list;
    malformed.indices.front() = static_cast<std::uint32_t>(malformed.vertices.size());
    require(!malformed.valid(), "out-of-range UI indices must fail closed");
}

void test_rounded_rect_follows_its_corners() {
    // Each corner arc must be centred inside the rectangle: the polygon spans
    // exactly the rectangle, touches each edge midpoint region, and never reaches
    // the sharp corner itself.
    const vanta::ui::UiRect rect{10.0F, 20.0F, 100.0F, 60.0F};
    constexpr float radius = 12.0F;
    vanta::ui::UiDrawListBuilder builder({0.0F, 0.0F, 200.0F, 200.0F});
    require(builder.add_rounded_rect(rect, radius, {1, 1, 1, 1}), "rounded rect accepted");
    const vanta::ui::UiDrawList list = std::move(builder).finish();
    float min_x = 1.0e9F, min_y = 1.0e9F, max_x = -1.0e9F, max_y = -1.0e9F;
    for (const auto& vertex : list.vertices) {
        min_x = std::min(min_x, vertex.position[0]);
        min_y = std::min(min_y, vertex.position[1]);
        max_x = std::max(max_x, vertex.position[0]);
        max_y = std::max(max_y, vertex.position[1]);
        const float cx = vertex.position[0] < rect.x + radius ? rect.x + radius : vertex.position[0] > rect.right() - radius ? rect.right() - radius : vertex.position[0];
        const float cy = vertex.position[1] < rect.y + radius ? rect.y + radius : vertex.position[1] > rect.bottom() - radius ? rect.bottom() - radius : vertex.position[1];
        const float dx = vertex.position[0] - cx;
        const float dy = vertex.position[1] - cy;
        require(std::sqrt(dx * dx + dy * dy) <= radius + 1.0e-3F, "every vertex lies on or inside the rounded outline");
    }
    // The filled area must match a true rounded rectangle (a mis-ordered arc
    // makes a skewed polygon with the same bounding box but a different area).
    double area = 0.0;
    for (std::size_t i = 0; i + 2U < list.indices.size(); i += 3U) {
        const auto& a = list.vertices[list.indices[i]].position;
        const auto& b = list.vertices[list.indices[i + 1U]].position;
        const auto& d = list.vertices[list.indices[i + 2U]].position;
        area += 0.5 * std::fabs(static_cast<double>(b[0] - a[0]) * (d[1] - a[1]) - static_cast<double>(d[0] - a[0]) * (b[1] - a[1]));
    }
    const double expected = static_cast<double>(rect.width) * rect.height - (4.0 - 3.14159265358979) * radius * radius;
    require(std::fabs(area - expected) < expected * 0.01, "the filled area matches a true rounded rectangle");
    require(std::fabs(min_x - rect.x) < 1.0e-3F && std::fabs(max_x - rect.right()) < 1.0e-3F &&
                std::fabs(min_y - rect.y) < 1.0e-3F && std::fabs(max_y - rect.bottom()) < 1.0e-3F,
            "the outline spans exactly the rectangle");
    for (const auto& corner : std::array<std::array<float, 2>, 4>{{{rect.x, rect.y}, {rect.right(), rect.y}, {rect.right(), rect.bottom()}, {rect.x, rect.bottom()}}}) {
        for (const auto& vertex : list.vertices) {
            const float dx = vertex.position[0] - corner[0];
            const float dy = vertex.position[1] - corner[1];
            require(std::sqrt(dx * dx + dy * dy) > 3.0F, "the sharp corner is cut away");
        }
    }
}

void test_text_and_boundary_contracts() {
    vanta::ui::TextRun run{9, U"VANTA", {0.8F, 0.9F, 1.0F, 1.0F}};
    require(run.valid(), "text runs must carry a font handle");
    require(vanta::ui::TextLayoutConstraints{}.valid(), "unbounded text width is a valid layout constraint");

    vanta::ui::UiDrawListBuilder builder({0.0F, 0.0F, 64.0F, 64.0F});
    require(!builder.add_image({0, 0, 10, 10}, 0, {0, 0, 1, 1}),
            "unbound/zero texture handles must not masquerade as images");
    require(!builder.push_opacity(1.5F), "opacity outside the normalized range must be rejected");
    require(!builder.pop_clip(), "popping the root clip must be rejected");
}

} // namespace

int main() {
    try {
        test_layout_is_deterministic_and_scoped();
        test_draw_list_batches_geometry_and_clips();
        test_rounded_rect_follows_its_corners();
        test_text_and_boundary_contracts();
        std::cout << "CPU UI primitive tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "CPU UI primitive tests failed: " << error.what() << '\n';
        return 1;
    }
}
