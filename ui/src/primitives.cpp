#include "vanta/ui/primitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <utility>

namespace vanta::ui {

namespace {

constexpr std::size_t kRoundedCornerSegments = 8;

[[nodiscard]] bool finite(float value) noexcept { return std::isfinite(value); }


[[nodiscard]] float clamp_dimension(float value, float minimum, float maximum) noexcept {
    return std::clamp(value, minimum, std::max(minimum, maximum));
}

[[nodiscard]] UiSize clamp_size(UiSize size, const LayoutSpec& spec) noexcept {
    return {clamp_dimension(size.width, spec.min_size.width, spec.max_size.width),
            clamp_dimension(size.height, spec.min_size.height, spec.max_size.height)};
}

[[nodiscard]] UiSize content_size(const UiNode& node) noexcept {
    return {std::max(0.0F, node.bounds.width - node.layout.padding.horizontal()),
            std::max(0.0F, node.bounds.height - node.layout.padding.vertical())};
}

[[nodiscard]] UiRect content_rect(const UiNode& node) noexcept {
    const UiInsets& padding = node.layout.padding;
    return {node.bounds.x + padding.left, node.bounds.y + padding.top,
            std::max(0.0F, node.bounds.width - padding.horizontal()),
            std::max(0.0F, node.bounds.height - padding.vertical())};
}

[[nodiscard]] float aligned_origin(float origin, float extent, float child_extent, float alignment) noexcept {
    return origin + std::max(0.0F, extent - child_extent) * alignment;
}

void layout_node(UiNode& node, UiRect bounds, UiRect inherited_clip) noexcept {
    node.bounds = bounds;
    node.clip_bounds = inherited_clip.intersect(bounds);
    node.has_clip_bounds = true;
    if (node.children.empty()) return;

    const UiRect content = content_rect(node);
    const UiSize available = content_size(node);
    const UiRect scrolled_content{content.x - node.layout.scroll_offset.width,
                                  content.y - node.layout.scroll_offset.height,
                                  content.width, content.height};
    const UiRect child_clip = node.layout.clip_children ? inherited_clip.intersect(content) : inherited_clip;
    const bool row = node.layout.direction == UiLayoutDirection::row;
    const bool column = node.layout.direction == UiLayoutDirection::column;

    if (node.layout.direction == UiLayoutDirection::stack) {
        for (UiNode& child : node.children) {
            const UiSize preferred = child.layout.preferred_size;
            const UiSize desired{preferred.width > 0.0F ? preferred.width : available.width,
                                 preferred.height > 0.0F ? preferred.height : available.height};
            const UiSize size = clamp_size(desired, child.layout);
            const UiRect child_bounds{aligned_origin(scrolled_content.x, available.width, size.width,
                                                      child.layout.alignment.width),
                                      aligned_origin(scrolled_content.y, available.height, size.height,
                                                      child.layout.alignment.height),
                                      size.width, size.height};
            layout_node(child, child_bounds, child_clip);
        }
        return;
    }

    if (node.layout.direction == UiLayoutDirection::grid) {
        const std::size_t columns = node.layout.grid_columns;
        const std::size_t rows = (node.children.size() + columns - 1U) / columns;
        const float gap = node.layout.gap;
        const float cell_width = std::max(0.0F, (available.width - gap * static_cast<float>(columns - 1U)) /
                                                   static_cast<float>(columns));
        const float cell_height = rows == 0U ? 0.0F
                                              : std::max(0.0F, (available.height - gap * static_cast<float>(rows - 1U)) /
                                                                  static_cast<float>(rows));
        for (std::size_t index = 0U; index < node.children.size(); ++index) {
            UiNode& child = node.children[index];
            const float cell_x = scrolled_content.x + static_cast<float>(index % columns) * (cell_width + gap);
            const float cell_y = scrolled_content.y + static_cast<float>(index / columns) * (cell_height + gap);
            const UiSize preferred = child.layout.preferred_size;
            const UiSize desired{preferred.width > 0.0F ? preferred.width : cell_width,
                                 preferred.height > 0.0F ? preferred.height : cell_height};
            const UiSize size = clamp_size(desired, child.layout);
            layout_node(child,
                        {aligned_origin(cell_x, cell_width, size.width, child.layout.alignment.width),
                         aligned_origin(cell_y, cell_height, size.height, child.layout.alignment.height),
                         size.width, size.height},
                        child_clip);
        }
        return;
    }

    if (node.layout.direction == UiLayoutDirection::anchors) {
        for (UiNode& child : node.children) {
            const UiAnchorSpec& anchor = child.layout.anchors;
            const float left = scrolled_content.x + anchor.min_x * available.width + anchor.left;
            const float top = scrolled_content.y + anchor.min_y * available.height + anchor.top;
            const float right = scrolled_content.x + anchor.max_x * available.width - anchor.right;
            const float bottom = scrolled_content.y + anchor.max_y * available.height - anchor.bottom;
            UiSize desired{std::max(0.0F, right - left), std::max(0.0F, bottom - top)};
            const UiSize preferred = child.layout.preferred_size;
            if (preferred.width > 0.0F) desired.width = std::min(desired.width, preferred.width);
            if (preferred.height > 0.0F) desired.height = std::min(desired.height, preferred.height);
            const UiSize size = clamp_size(desired, child.layout);
            layout_node(child, {left, top, size.width, size.height}, child_clip);
        }
        return;
    }

    if (!row && !column) {
        float cursor_y = scrolled_content.y;
        for (UiNode& child : node.children) {
            const UiSize preferred = child.layout.preferred_size;
            const UiSize desired{preferred.width > 0.0F ? preferred.width : available.width,
                                 preferred.height > 0.0F ? preferred.height : available.height};
            const UiSize size = clamp_size(desired, child.layout);
            layout_node(child, {scrolled_content.x, cursor_y, std::min(size.width, available.width), size.height},
                        child_clip);
            cursor_y += size.height + std::max(0.0F, node.layout.gap);
        }
        return;
    }

    const float main_extent = row ? available.width : available.height;
    const float cross_extent = row ? available.height : available.width;
    const float gap = std::max(0.0F, node.layout.gap);
    const float gaps = gap * static_cast<float>(node.children.size() > 0U ? node.children.size() - 1U : 0U);

    float fixed = 0.0F;
    float flex = 0.0F;
    for (const UiNode& child : node.children) {
        const float preferred = row ? child.layout.preferred_size.width : child.layout.preferred_size.height;
        if (preferred > 0.0F) {
            fixed += preferred;
        } else {
            flex += std::max(0.0F, child.layout.flex_grow);
        }
    }
    const float remaining = std::max(0.0F, main_extent - gaps - fixed);
    float cursor = row ? scrolled_content.x : scrolled_content.y;
    for (UiNode& child : node.children) {
        const float preferred_main = row ? child.layout.preferred_size.width : child.layout.preferred_size.height;
        const float preferred_cross = row ? child.layout.preferred_size.height : child.layout.preferred_size.width;
        const float main = preferred_main > 0.0F
                               ? preferred_main
                               : (flex > 0.0F ? remaining * std::max(0.0F, child.layout.flex_grow) / flex : 0.0F);
        const float cross = preferred_cross > 0.0F ? preferred_cross : cross_extent;
        const UiSize clamped = clamp_size(row ? UiSize{main, cross} : UiSize{cross, main}, child.layout);
        const float child_main = row ? clamped.width : clamped.height;
        const float child_cross = row ? clamped.height : clamped.width;
        const UiRect child_bounds = row
                                        ? UiRect{cursor, scrolled_content.y, child_main, std::min(child_cross, cross_extent)}
                                        : UiRect{scrolled_content.x, cursor, std::min(child_cross, cross_extent), child_main};
        layout_node(child, child_bounds, child_clip);
        cursor += child_main + gap;
    }
}

[[nodiscard]] bool validate_node(const UiNode& node, std::vector<WidgetId>& ids, std::size_t& node_count,
                                 std::size_t depth) noexcept {
    if (depth > kMaxUiTreeDepth || node_count >= kMaxUiTreeNodes) return false;
    ++node_count;
    if (!node.valid()) return false;
    if (std::find(ids.begin(), ids.end(), node.id) != ids.end()) return false;
    ids.push_back(node.id);
    for (const UiNode& child : node.children) {
        if (!validate_node(child, ids, node_count, depth + 1U)) return false;
    }
    return true;
}

[[nodiscard]] const char* draw_list_error(bool condition, std::string* message, const char* text) noexcept {
    if (!condition && message != nullptr) *message = text;
    return condition ? nullptr : text;
}

} // namespace

bool UiSize::finite() const noexcept { return ::vanta::ui::finite(width) && ::vanta::ui::finite(height); }

bool UiInsets::valid() const noexcept {
    return finite(left) && finite(top) && finite(right) && finite(bottom) && left >= 0.0F && top >= 0.0F &&
           right >= 0.0F && bottom >= 0.0F;
}

bool UiRect::valid() const noexcept {
    return finite(x) && finite(y) && finite(width) && finite(height) && width >= 0.0F && height >= 0.0F;
}

bool UiRect::contains(float px, float py) const noexcept {
    return valid() && px >= x && py >= y && px < right() && py < bottom();
}

UiRect UiRect::intersect(const UiRect& other) const noexcept {
    if (!valid() || !other.valid()) return {};
    const float left = std::max(x, other.x);
    const float top = std::max(y, other.y);
    const float right_edge = std::min(right(), other.right());
    const float bottom_edge = std::min(bottom(), other.bottom());
    return {left, top, std::max(0.0F, right_edge - left), std::max(0.0F, bottom_edge - top)};
}

bool UiColor::finite() const noexcept {
    return ::vanta::ui::finite(r) && ::vanta::ui::finite(g) && ::vanta::ui::finite(b) && ::vanta::ui::finite(a);
}

UiColor UiColor::with_alpha(float alpha) const noexcept { return {r, g, b, alpha}; }

UiTransform2D UiTransform2D::translation(float x, float y) noexcept { return {1.0F, 0.0F, x, 0.0F, 1.0F, y}; }

UiTransform2D UiTransform2D::scale(float x, float y) noexcept { return {x, 0.0F, 0.0F, 0.0F, y, 0.0F}; }

UiTransform2D UiTransform2D::rotation(float radians) noexcept {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return {c, -s, 0.0F, s, c, 0.0F};
}

bool UiTransform2D::finite() const noexcept {
    for (float value : m) {
        if (!::vanta::ui::finite(value)) return false;
    }
    return true;
}

std::array<float, 2> UiTransform2D::transform(float x, float y) const noexcept {
    return {m[0] * x + m[1] * y + m[2], m[3] * x + m[4] * y + m[5]};
}

UiTransform2D UiTransform2D::operator*(const UiTransform2D& other) const noexcept {
    return {m[0] * other.m[0] + m[1] * other.m[3],
            m[0] * other.m[1] + m[1] * other.m[4],
            m[0] * other.m[2] + m[1] * other.m[5] + m[2],
            m[3] * other.m[0] + m[4] * other.m[3],
            m[3] * other.m[1] + m[4] * other.m[4],
            m[3] * other.m[2] + m[4] * other.m[5] + m[5]};
}

bool LayoutSpec::valid() const noexcept {
    const bool max_width_valid = (finite(max_size.width) || std::isinf(max_size.width)) && max_size.width >= 0.0F;
    const bool max_height_valid = (finite(max_size.height) || std::isinf(max_size.height)) && max_size.height >= 0.0F;
    const auto direction_valid = direction == UiLayoutDirection::leaf || direction == UiLayoutDirection::row ||
                                 direction == UiLayoutDirection::column || direction == UiLayoutDirection::stack ||
                                 direction == UiLayoutDirection::grid || direction == UiLayoutDirection::anchors;
    return direction_valid && preferred_size.finite() && min_size.finite() && alignment.finite() &&
           alignment.width >= 0.0F && alignment.width <= 1.0F && alignment.height >= 0.0F && alignment.height <= 1.0F &&
           anchors.valid() && scroll_offset.finite() && scroll_offset.width >= 0.0F && scroll_offset.height >= 0.0F &&
           (clip_children || (scroll_offset.width == 0.0F && scroll_offset.height == 0.0F)) &&
           grid_columns > 0U && grid_columns <= 1024U && max_width_valid && max_height_valid && padding.valid() &&
           finite(gap) && finite(flex_grow) && gap >= 0.0F && flex_grow >= 0.0F && min_size.width <= max_size.width &&
           min_size.height <= max_size.height && min_size.width >= 0.0F && min_size.height >= 0.0F &&
           preferred_size.width >= 0.0F && preferred_size.height >= 0.0F;
}

bool UiAnchorSpec::valid() const noexcept {
    return finite(min_x) && finite(min_y) && finite(max_x) && finite(max_y) && finite(left) && finite(top) &&
           finite(right) && finite(bottom) && min_x >= 0.0F && min_y >= 0.0F && max_x <= 1.0F && max_y <= 1.0F &&
           min_x <= max_x && min_y <= max_y;
}

bool UiNode::valid() const noexcept {
    if (id == kInvalidWidgetId || !layout.valid() || !accessibility.valid() || !bounds.valid() ||
        (has_clip_bounds && !clip_bounds.valid())) return false;
    for (const UiNode& child : children) {
        if (!child.valid()) return false;
    }
    return true;
}

bool UiTree::valid() const noexcept {
    std::vector<WidgetId> ids;
    std::size_t node_count = 0U;
    return validate_node(root, ids, node_count, 0U);
}

UiLayoutResult UiTree::layout(UiRect bounds) noexcept {
    if (!bounds.valid() || !root.layout.valid() || !valid()) {
        return {false, "UI layout requires finite bounds and a valid root layout"};
    }
    layout_node(root, bounds, bounds);
    return {valid(), valid() ? std::string{} : "UI layout produced an invalid tree"};
}

bool UiVertex::finite() const noexcept {
    for (float value : position) {
        if (!::vanta::ui::finite(value)) return false;
    }
    for (float value : uv) {
        if (!::vanta::ui::finite(value)) return false;
    }
    for (float value : color) {
        if (!::vanta::ui::finite(value)) return false;
    }
    return true;
}

bool UiDrawList::valid(std::string* message) const {
    constexpr std::size_t kMaximumUiVertices = 1U << 24U;
    constexpr std::size_t kMaximumUiIndices = 1U << 24U;
    constexpr std::size_t kMaximumUiBatches = 1U << 20U;
    if (vertices.size() > kMaximumUiVertices || indices.size() > kMaximumUiIndices || batches.size() > kMaximumUiBatches ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max() ||
        indices.size() > std::numeric_limits<std::uint32_t>::max() ||
        vertices.size() > std::numeric_limits<std::size_t>::max() / sizeof(UiVertex)) {
        if (message != nullptr) *message = "UI draw list exceeds its bounded index or upload contract";
        return false;
    }
    if (const char* error = draw_list_error(!vertices.empty() || indices.empty(), message,
                                            "UI draw indices exist without vertices")) {
        (void)error;
        return false;
    }
    for (const UiVertex& vertex : vertices) {
        if (!vertex.finite()) {
            if (message != nullptr) *message = "UI draw list contains a non-finite vertex";
            return false;
        }
    }
    for (const std::uint32_t index : indices) {
        if (index >= vertices.size()) {
            if (message != nullptr) *message = "UI draw list index exceeds its vertex array";
            return false;
        }
    }
    std::uint32_t expected_first = 0;
    for (const UiDrawBatch& batch : batches) {
        if (!batch.clip.valid() || batch.index_count == 0U || batch.first_index != expected_first ||
            batch.first_index > indices.size() || batch.index_count > indices.size() - batch.first_index) {
            if (message != nullptr) *message = "UI draw batches must cover contiguous non-empty index ranges";
            return false;
        }
        expected_first += batch.index_count;
    }
    if (expected_first != indices.size()) {
        if (message != nullptr) *message = "UI draw batches do not cover the complete index array";
        return false;
    }
    return true;
}

bool GlyphPlacement::valid() const noexcept {
    return glyph != 0U && atlas != kInvalidTextureHandle && bounds.valid() && uv.valid() && color.finite();
}

bool TextLayoutConstraints::valid() const noexcept {
    return (finite(max_width) || std::isinf(max_width)) && max_width > 0.0F && finite(line_height) &&
           line_height >= 0.0F;
}

bool TextLayoutResult::valid() const noexcept {
    if (!measured_size.finite()) return false;
    for (const GlyphPlacement& glyph : glyphs) {
        if (!glyph.valid()) return false;
    }
    return true;
}

bool UiFrame::valid(std::string* message) const {
    if (!tree.valid()) {
        if (message != nullptr) *message = "UI frame contains an invalid or duplicate widget tree";
        return false;
    }
    if (!draw.valid(message)) return false;
    return true;
}

UiDrawListBuilder::UiDrawListBuilder(UiRect viewport) noexcept {
    clip_stack_.push_back(viewport.valid() ? viewport : UiRect{});
    transform_stack_.push_back(UiTransform2D::identity());
    opacity_stack_.push_back(1.0F);
}

bool UiDrawListBuilder::push_clip(UiRect clip) noexcept {
    if (!clip.valid()) return false;
    clip_stack_.push_back(current_clip().intersect(clip));
    return true;
}

bool UiDrawListBuilder::pop_clip() noexcept {
    if (clip_stack_.size() <= 1U) return false;
    clip_stack_.pop_back();
    return true;
}

bool UiDrawListBuilder::push_transform(UiTransform2D transform) noexcept {
    if (!transform.finite()) return false;
    transform_stack_.push_back(transform_stack_.back() * transform);
    return true;
}

bool UiDrawListBuilder::pop_transform() noexcept {
    if (transform_stack_.size() <= 1U) return false;
    transform_stack_.pop_back();
    return true;
}

bool UiDrawListBuilder::push_opacity(float opacity) noexcept {
    if (!finite(opacity) || opacity < 0.0F || opacity > 1.0F) return false;
    opacity_stack_.push_back(opacity_stack_.back() * opacity);
    return true;
}

bool UiDrawListBuilder::pop_opacity() noexcept {
    if (opacity_stack_.size() <= 1U) return false;
    opacity_stack_.pop_back();
    return true;
}

UiColor UiDrawListBuilder::apply_color(UiColor color) const noexcept {
    color.a *= opacity_stack_.back();
    return {std::clamp(color.r, 0.0F, 1.0F), std::clamp(color.g, 0.0F, 1.0F), std::clamp(color.b, 0.0F, 1.0F),
            std::clamp(color.a, 0.0F, 1.0F)};
}

std::array<float, 2> UiDrawListBuilder::apply_point(float x, float y) const noexcept {
    return transform_stack_.back().transform(x, y);
}

void UiDrawListBuilder::ensure_batch(UiTextureHandle texture) noexcept {
    if (!list_.batches.empty()) {
        UiDrawBatch& previous = list_.batches.back();
        if (previous.texture == texture && previous.clip == current_clip() && previous.blend == UiBlendMode::alpha &&
            previous.z_order == z_order_ && previous.first_index + previous.index_count == list_.indices.size()) {
            return;
        }
    }
    list_.batches.push_back({static_cast<std::uint32_t>(list_.indices.size()), 0U, texture, current_clip(),
                             UiBlendMode::alpha, z_order_});
}

void UiDrawListBuilder::append_quad(UiRect rect, UiRect uv, UiTextureHandle texture, UiColor color) noexcept {
    if (!rect.valid() || rect.empty() || !uv.valid() || uv.empty() || current_clip().empty() || !color.finite()) return;
    const std::array<std::array<float, 2>, 4> points{{
        apply_point(rect.x, rect.y),
        apply_point(rect.right(), rect.y),
        apply_point(rect.right(), rect.bottom()),
        apply_point(rect.x, rect.bottom()),
    }};
    const std::uint32_t base = static_cast<std::uint32_t>(list_.vertices.size());
    ensure_batch(texture);
    const float z = std::clamp(static_cast<float>(z_order_) / 100000.0F, -0.99F, 0.99F);
    const std::array<std::array<float, 2>, 4> uvs{{
        {uv.x, uv.y}, {uv.right(), uv.y}, {uv.right(), uv.bottom()}, {uv.x, uv.bottom()}}};
    for (std::size_t index = 0; index < points.size(); ++index) {
        list_.vertices.push_back({{points[index][0], points[index][1], z}, uvs[index], {color.r, color.g, color.b, color.a}});
    }
    list_.indices.insert(list_.indices.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    list_.batches.back().index_count += 6U;
}

void UiDrawListBuilder::append_polygon(std::span<const std::array<float, 2>> points, UiTextureHandle texture,
                                       UiColor color) noexcept {
    if (points.size() < 3U || current_clip().empty() || !color.finite()) return;
    const std::uint32_t base = static_cast<std::uint32_t>(list_.vertices.size());
    ensure_batch(texture);
    const float z = std::clamp(static_cast<float>(z_order_) / 100000.0F, -0.99F, 0.99F);
    for (const auto& point : points) {
        const auto transformed = apply_point(point[0], point[1]);
        list_.vertices.push_back({{transformed[0], transformed[1], z}, {0.0F, 0.0F},
                                  {color.r, color.g, color.b, color.a}});
    }
    for (std::size_t index = 1; index + 1U < points.size(); ++index) {
        list_.indices.insert(list_.indices.end(), {base, base + static_cast<std::uint32_t>(index),
                                                   base + static_cast<std::uint32_t>(index + 1U)});
        list_.batches.back().index_count += 3U;
    }
}

bool UiDrawListBuilder::add_rect(UiRect rect, UiColor color) noexcept {
    if (!rect.valid() || !color.finite()) return false;
    append_quad(rect, {0.0F, 0.0F, 1.0F, 1.0F}, kInvalidTextureHandle, apply_color(color));
    return true;
}

bool UiDrawListBuilder::add_rounded_rect(UiRect rect, float radius, UiColor color) noexcept {
    if (!rect.valid() || !color.finite() || !finite(radius) || radius < 0.0F) return false;
    if (radius <= 0.0F) return add_rect(rect, color);
    const float r = std::min(radius, std::min(rect.width, rect.height) * 0.5F);
    static const std::array<std::array<float, 2>, kRoundedCornerSegments * 4U> unit_directions = [] {
        std::array<std::array<float, 2>, kRoundedCornerSegments * 4U> directions{};
        std::size_t count = 0U;
        for (std::size_t corner = 0U; corner < 4U; ++corner) {
            // Clockwise from the top-left corner (screen y points down): that arc runs
            // from the left of its centre (pi) round to the top (3 pi / 2), and each
            // following corner starts a quarter turn later.
            const float start = std::numbers::pi_v<float> + static_cast<float>(corner) * std::numbers::pi_v<float> * 0.5F;
            for (std::size_t segment = 0; segment < kRoundedCornerSegments; ++segment) {
                const float angle = start + (std::numbers::pi_v<float> * 0.5F) *
                                               static_cast<float>(segment) /
                                               static_cast<float>(kRoundedCornerSegments - 1U);
                directions[count++] = {std::cos(angle), std::sin(angle)};
            }
        }
        return directions;
    }();
    std::array<std::array<float, 2>, kRoundedCornerSegments * 4U> points{};
    const std::array<std::array<float, 2>, 4> centers{{
        {rect.x + r, rect.y + r}, {rect.right() - r, rect.y + r},
        {rect.right() - r, rect.bottom() - r}, {rect.x + r, rect.bottom() - r}}};
    std::size_t point_count = 0;
    for (std::size_t corner = 0; corner < centers.size(); ++corner) {
        for (std::size_t segment = 0; segment < kRoundedCornerSegments; ++segment) {
            const auto& unit = unit_directions[point_count];
            points[point_count++] = {centers[corner][0] + unit[0] * r,
                                     centers[corner][1] + unit[1] * r};
        }
    }
    append_polygon(std::span<const std::array<float, 2>>(points.data(), point_count), kInvalidTextureHandle,
                   apply_color(color));
    return true;
}

bool UiDrawListBuilder::add_border(UiRect rect, float thickness, UiColor color) noexcept {
    if (!rect.valid() || !color.finite() || !finite(thickness) || thickness <= 0.0F) return false;
    const float horizontal = std::min(thickness, rect.width * 0.5F);
    const float vertical = std::min(thickness, rect.height * 0.5F);
    return add_rect({rect.x, rect.y, rect.width, vertical}, color) &&
           add_rect({rect.x, rect.bottom() - vertical, rect.width, vertical}, color) &&
           add_rect({rect.x, rect.y + vertical, horizontal, std::max(0.0F, rect.height - 2.0F * vertical)}, color) &&
           add_rect({rect.right() - horizontal, rect.y + vertical, horizontal,
                     std::max(0.0F, rect.height - 2.0F * vertical)}, color);
}

bool UiDrawListBuilder::add_line(std::array<float, 2> from, std::array<float, 2> to, float width,
                                 UiColor color) noexcept {
    if (!color.finite() || !finite(width) || width <= 0.0F) return false;
    const float dx = to[0] - from[0];
    const float dy = to[1] - from[1];
    const float length = std::sqrt(dx * dx + dy * dy);
    if (!finite(length) || length <= std::numeric_limits<float>::epsilon()) return false;
    const float half = width * 0.5F;
    const float nx = -dy / length * half;
    const float ny = dx / length * half;
    const std::array<std::array<float, 2>, 4> points{{
        {from[0] + nx, from[1] + ny}, {to[0] + nx, to[1] + ny},
        {to[0] - nx, to[1] - ny}, {from[0] - nx, from[1] - ny}}};
    append_polygon(points, kInvalidTextureHandle, apply_color(color));
    return true;
}

bool UiDrawListBuilder::add_polyline(std::span<const std::array<float, 2>> points, float width,
                                     UiColor color) noexcept {
    if (points.size() < 2U) return false;
    bool success = true;
    for (std::size_t index = 1; index < points.size(); ++index) {
        success = add_line(points[index - 1U], points[index], width, color) && success;
    }
    return success;
}

bool UiDrawListBuilder::add_image(UiRect rect, UiTextureHandle texture, UiRect uv, UiColor tint) noexcept {
    if (texture == kInvalidTextureHandle || !rect.valid() || !uv.valid() || !tint.finite()) return false;
    append_quad(rect, uv, texture, apply_color(tint));
    return true;
}

bool UiDrawListBuilder::add_glyph(const GlyphPlacement& glyph) noexcept {
    if (!glyph.valid()) return false;
    return add_image(glyph.bounds, glyph.atlas, glyph.uv, glyph.color);
}

bool UiDrawListBuilder::add_text(const TextLayoutResult& text) noexcept {
    if (!text.valid()) return false;
    bool success = true;
    for (const GlyphPlacement& glyph : text.glyphs) {
        success = add_glyph(glyph) && success;
    }
    return success;
}

} // namespace vanta::ui
