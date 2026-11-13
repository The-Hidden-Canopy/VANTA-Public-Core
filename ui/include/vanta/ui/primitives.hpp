#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


namespace vanta::ui {

using WidgetId = std::uint64_t;
using UiTextureHandle = std::uint64_t;
using FontHandle = std::uint64_t;
using GlyphId = std::uint32_t;

inline constexpr WidgetId kInvalidWidgetId = 0;
inline constexpr UiTextureHandle kInvalidTextureHandle = 0;
inline constexpr FontHandle kInvalidFontHandle = 0;
inline constexpr std::size_t kMaxUiTreeNodes = 1U << 16U;
inline constexpr std::size_t kMaxUiTreeDepth = 256U;

struct UiSize {
    float width{0.0F};
    float height{0.0F};

    [[nodiscard]] bool finite() const noexcept;
    friend constexpr bool operator==(const UiSize&, const UiSize&) noexcept = default;
};

struct UiInsets {
    float left{0.0F};
    float top{0.0F};
    float right{0.0F};
    float bottom{0.0F};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] float horizontal() const noexcept { return left + right; }
    [[nodiscard]] float vertical() const noexcept { return top + bottom; }
    friend constexpr bool operator==(const UiInsets&, const UiInsets&) noexcept = default;
};

struct UiRect {
    float x{0.0F};
    float y{0.0F};
    float width{0.0F};
    float height{0.0F};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return width <= 0.0F || height <= 0.0F; }
    [[nodiscard]] float right() const noexcept { return x + width; }
    [[nodiscard]] float bottom() const noexcept { return y + height; }
    [[nodiscard]] bool contains(float px, float py) const noexcept;
    [[nodiscard]] UiRect intersect(const UiRect& other) const noexcept;
    friend constexpr bool operator==(const UiRect&, const UiRect&) noexcept = default;
};

struct UiColor {
    float r{1.0F};
    float g{1.0F};
    float b{1.0F};
    float a{1.0F};

    [[nodiscard]] bool finite() const noexcept;
    [[nodiscard]] UiColor with_alpha(float alpha) const noexcept;
    friend constexpr bool operator==(const UiColor&, const UiColor&) noexcept = default;
};

struct UiTransform2D {
    // Affine matrix in [m00, m01, m02, m10, m11, m12] form.
    std::array<float, 6> m{1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F};

    [[nodiscard]] static UiTransform2D identity() noexcept { return {}; }
    [[nodiscard]] static UiTransform2D translation(float x, float y) noexcept;
    [[nodiscard]] static UiTransform2D scale(float x, float y) noexcept;
    [[nodiscard]] static UiTransform2D rotation(float radians) noexcept;
    [[nodiscard]] bool finite() const noexcept;
    [[nodiscard]] std::array<float, 2> transform(float x, float y) const noexcept;
    [[nodiscard]] UiTransform2D operator*(const UiTransform2D& other) const noexcept;
    friend constexpr bool operator==(const UiTransform2D&, const UiTransform2D&) noexcept = default;
};

enum class UiLayoutDirection : std::uint8_t {
    leaf,
    row,
    column,
    stack,
    grid,
    anchors,
};

struct UiAnchorSpec {
    // Normalized edges within the parent's padded content rectangle.
    float min_x{0.0F};
    float min_y{0.0F};
    float max_x{1.0F};
    float max_y{1.0F};
    // Signed edge offsets let a child extend past an anchor or inset from it.
    float left{0.0F};
    float top{0.0F};
    float right{0.0F};
    float bottom{0.0F};

    [[nodiscard]] bool valid() const noexcept;
};

struct LayoutSpec {
    UiLayoutDirection direction{UiLayoutDirection::leaf};
    UiSize preferred_size{};
    UiSize min_size{};
    UiSize max_size{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    // Stack alignment uses normalized [0, 1] values: start, center, end.
    UiSize alignment{};
    UiAnchorSpec anchors{};
    UiInsets padding{};
    float gap{0.0F};
    float flex_grow{0.0F};
    std::uint16_t grid_columns{1U};
    UiSize scroll_offset{};
    bool clip_children{false};

    [[nodiscard]] bool valid() const noexcept;
};

enum class UiRole : std::uint8_t {
    root,
    panel,
    button,
    toggle,
    checkbox,
    radio,
    slider,
    progress,
    label,
    image,
    text_input,
    scroll_view,
    tree,
    list,
    table,
    tabs,
    menu,
    popup,
    tooltip,
    splitter,
    canvas,
    graph,
    timeline,
    inspector,
    viewport,
    overlay,
};

enum class InteractionFlags : std::uint32_t {
    none = 0,
    hoverable = 1U << 0U,
    focusable = 1U << 1U,
    draggable = 1U << 2U,
    editable = 1U << 3U,
};

[[nodiscard]] constexpr InteractionFlags operator|(InteractionFlags left, InteractionFlags right) noexcept {
    return static_cast<InteractionFlags>(static_cast<std::uint32_t>(left) |
                                         static_cast<std::uint32_t>(right));
}

[[nodiscard]] constexpr bool has_flag(InteractionFlags flags, InteractionFlags flag) noexcept {
    return (static_cast<std::uint32_t>(flags) & static_cast<std::uint32_t>(flag)) != 0U;
}

struct AccessibilityInfo {
    std::string name{};
    std::string description{};
    bool disabled{false};

    [[nodiscard]] bool valid() const noexcept { return name.size() <= 4096U && description.size() <= 16384U; }
};

struct UiNode {
    WidgetId id{kInvalidWidgetId};
    UiRole role{UiRole::panel};
    LayoutSpec layout{};
    InteractionFlags interaction{InteractionFlags::none};
    AccessibilityInfo accessibility{};
    UiRect bounds{};
    // Effective inherited clip computed by UiTree::layout. Consumers can use
    // it for draw clipping and hit testing without reconstructing ancestors.
    UiRect clip_bounds{};
    bool has_clip_bounds{false};
    std::vector<UiNode> children{};

    [[nodiscard]] bool valid() const noexcept;
};

struct UiLayoutResult {
    bool success{false};
    std::string message{};

    [[nodiscard]] bool laid_out() const noexcept { return success; }
};

struct UiTree {
    UiNode root{1, UiRole::root};

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] UiLayoutResult layout(UiRect bounds) noexcept;
};

struct UiVertex {
    std::array<float, 3> position{};
    std::array<float, 2> uv{};
    std::array<float, 4> color{};

    [[nodiscard]] bool finite() const noexcept;
};

enum class UiBlendMode : std::uint8_t {
    alpha,
};

struct UiDrawBatch {
    std::uint32_t first_index{0};
    std::uint32_t index_count{0};
    UiTextureHandle texture{kInvalidTextureHandle};
    UiRect clip{};
    UiBlendMode blend{UiBlendMode::alpha};
    std::int32_t z_order{0};

    friend constexpr bool operator==(const UiDrawBatch&, const UiDrawBatch&) noexcept = default;
};

struct UiDrawList {
    std::vector<UiVertex> vertices{};
    std::vector<std::uint32_t> indices{};
    std::vector<UiDrawBatch> batches{};

    [[nodiscard]] bool valid(std::string* message = nullptr) const;
    [[nodiscard]] std::size_t draw_count() const noexcept { return batches.size(); }
};

struct GlyphPlacement {
    GlyphId glyph{kInvalidFontHandle};
    UiTextureHandle atlas{kInvalidTextureHandle};
    UiRect bounds{};
    UiRect uv{0.0F, 0.0F, 1.0F, 1.0F};
    UiColor color{};

    [[nodiscard]] bool valid() const noexcept;
};

struct TextLayoutConstraints {
    float max_width{std::numeric_limits<float>::infinity()};
    float line_height{0.0F};

    [[nodiscard]] bool valid() const noexcept;
};

struct TextRun {
    FontHandle font{kInvalidFontHandle};
    std::u32string text{};
    UiColor color{};

    [[nodiscard]] bool valid() const noexcept { return font != kInvalidFontHandle && color.finite(); }
};

struct TextLayoutResult {
    std::vector<GlyphPlacement> glyphs{};
    UiSize measured_size{};

    [[nodiscard]] bool valid() const noexcept;
};

// The caller-owned text contract intentionally contains no DirectWrite or
// other platform types. A platform service may fill this result; the renderer
// only consumes glyph placements and an atlas handle.
struct FocusGraph {
    std::vector<WidgetId> traversal_order{};
    WidgetId focused{kInvalidWidgetId};
};

enum class CursorShape : std::uint8_t {
    arrow,
    text,
    resize_horizontal,
    resize_vertical,
    hand,
};

struct CursorRequest {
    CursorShape shape{CursorShape::arrow};
    bool visible{true};
};

struct UiFrame {
    UiTree tree{};
    UiDrawList draw{};
    FocusGraph focus{};
    CursorRequest cursor{};

    [[nodiscard]] bool valid(std::string* message = nullptr) const;
};

class UiDrawListBuilder {
public:
    explicit UiDrawListBuilder(UiRect viewport) noexcept;

    [[nodiscard]] bool push_clip(UiRect clip) noexcept;
    [[nodiscard]] bool pop_clip() noexcept;
    [[nodiscard]] bool push_transform(UiTransform2D transform) noexcept;
    [[nodiscard]] bool pop_transform() noexcept;
    [[nodiscard]] bool push_opacity(float opacity) noexcept;
    [[nodiscard]] bool pop_opacity() noexcept;
    void set_z_order(std::int32_t z_order) noexcept { z_order_ = z_order; }

    [[nodiscard]] bool add_rect(UiRect rect, UiColor color) noexcept;
    [[nodiscard]] bool add_rounded_rect(UiRect rect, float radius, UiColor color) noexcept;
    [[nodiscard]] bool add_border(UiRect rect, float thickness, UiColor color) noexcept;
    [[nodiscard]] bool add_line(std::array<float, 2> from, std::array<float, 2> to, float width,
                                UiColor color) noexcept;
    [[nodiscard]] bool add_polyline(std::span<const std::array<float, 2>> points, float width,
                                    UiColor color) noexcept;
    [[nodiscard]] bool add_image(UiRect rect, UiTextureHandle texture, UiRect uv, UiColor tint = {}) noexcept;
    [[nodiscard]] bool add_glyph(const GlyphPlacement& glyph) noexcept;
    [[nodiscard]] bool add_text(const TextLayoutResult& text) noexcept;

    [[nodiscard]] const UiDrawList& list() const noexcept { return list_; }
    [[nodiscard]] UiDrawList finish() && noexcept { return std::move(list_); }

private:
    [[nodiscard]] UiColor apply_color(UiColor color) const noexcept;
    [[nodiscard]] std::array<float, 2> apply_point(float x, float y) const noexcept;
    [[nodiscard]] UiRect current_clip() const noexcept { return clip_stack_.back(); }
    void ensure_batch(UiTextureHandle texture) noexcept;
    void append_quad(UiRect rect, UiRect uv, UiTextureHandle texture, UiColor color) noexcept;
    void append_polygon(std::span<const std::array<float, 2>> points, UiTextureHandle texture,
                        UiColor color) noexcept;

    UiDrawList list_{};
    std::vector<UiRect> clip_stack_{};
    std::vector<UiTransform2D> transform_stack_{};
    std::vector<float> opacity_stack_{};
    std::int32_t z_order_{0};
};

} // namespace vanta::ui
