#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "vanta/public_runtime/scene.hpp"
#include "vanta/ui/primitives.hpp"

namespace vanta::public_renderer {

// IEEE 754 binary16, round to nearest, ties to even. Storage conversions do
// not imply native half-precision arithmetic. NaNs are quieted on encoding.
[[nodiscard]] std::uint16_t float_to_binary16(float value) noexcept;
[[nodiscard]] float binary16_to_float(std::uint16_t value) noexcept;
struct Pixel16 {
    std::array<std::uint16_t, 4> channels{};
    friend bool operator==(const Pixel16&, const Pixel16&) = default;
};
static_assert(sizeof(Pixel16) == 8);
struct FrameImage {
    std::uint32_t width{0}, height{0};
    // Top-left origin; linear straight-alpha RGBA in binary16 storage.
    // This native-memory layout is not a serialized interchange format.
    std::vector<Pixel16> pixels;
};
enum class Error { none, invalid_argument, missing_resource, capacity_exceeded, numerical_failure, platform_failure };
struct Result {
    Error code{Error::none};
    std::string message;
    [[nodiscard]] bool succeeded() const noexcept { return code == Error::none; }
    explicit operator bool() const noexcept { return succeeded(); }
};
using TextureId = std::uint64_t; // 0 means opaque white, including UI batches.
struct Vertex {
    core::Vec3 position{};
    core::Vec3 normal{0, 0, 1};
    std::array<float, 2> uv{};
};
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // Triangle list; either winding accepted.
    TextureId texture_id{0};
};
struct TextureData {
    std::uint32_t width{0}, height{0};
    std::vector<std::uint8_t> rgba8; // Top-left origin, tightly packed.
    bool srgb{true}; // RGB only. Alpha is linear. Nearest/clamp sampling.
};
struct Limits {
    std::uint32_t max_extent{2048};
    std::size_t max_pixels{2048U * 2048U};
    std::size_t max_meshes{128}, max_vertices{262144}, max_indices{786432};
    std::size_t max_textures{64}, max_texture_bytes{64U * 1024U * 1024U};
    std::size_t max_instances{4096}, max_triangles{262144};
    // Candidate pixel tests, including overdraw and UI, not just visible pixels.
    std::uint64_t max_raster_samples{32U * 1024U * 1024U};
};
struct Camera {
    // Row-major, column vectors. NDC depth [0,1]. Identity is orthographic.
    public_runtime::Mat4 clip_from_world{};
};
struct Lighting {
    core::Vec3 direction_to_light{0, 0, 1};
    float ambient{0.2F}, diffuse{0.8F}; // Linear, each in [0,64].
};
struct RenderOptions {
    std::uint32_t width{640}, height{480};
    public_runtime::Color clear{0.02F, 0.02F, 0.02F, 1.0F};
    Camera camera{};
    Lighting lighting{};
};
struct Statistics {
    std::uint64_t scene_revision{0};
    std::size_t input_triangles{0}, clipped_triangles{0};
    std::uint64_t candidate_samples{0}, shaded_samples{0};
};
struct RenderResult : Result { Statistics statistics{}; };
struct DisplayOptions {
    float exposure{1.0F}; // Linear multiplier in [0,64].
    bool reinhard_tone_map{true};
    bool srgb_encode{true};
};

// Replaceable backend seam. Calls are externally serialized. Failures preserve
// the last completed image. Standard allocation exceptions may propagate.
class Renderer {
public:
    virtual ~Renderer() = default;
    virtual Result put_mesh(std::uint32_t id, const MeshData& mesh) = 0;
    virtual Result put_texture(TextureId id, const TextureData& texture) = 0;
    virtual bool erase_mesh(std::uint32_t id) = 0;
    virtual bool erase_texture(TextureId id) = 0;
    virtual RenderResult render(const public_runtime::FrameView&, const RenderOptions&,
                                const ui::UiDrawList* overlay = nullptr) = 0;
    [[nodiscard]] virtual const FrameImage& image() const noexcept = 0;
};

// CPU triangle rasterizer: homogeneous clipping, perspective-correct attributes,
// depth testing, Gouraud diffuse lighting, nearest textures and straight alpha.
// Opaque fragments write depth. Translucent fragments do not: caller orders
// translucent geometry back to front after opaque geometry. No implicit sort.
class ReferenceRenderer final : public Renderer {
public:
    explicit ReferenceRenderer(Limits limits = {});
    ~ReferenceRenderer() override;
    ReferenceRenderer(const ReferenceRenderer&) = delete;
    ReferenceRenderer& operator=(const ReferenceRenderer&) = delete;
    Result put_mesh(std::uint32_t id, const MeshData& mesh) override;
    Result put_texture(TextureId id, const TextureData& texture) override;
    bool erase_mesh(std::uint32_t id) override;
    bool erase_texture(TextureId id) override;
    RenderResult render(const public_runtime::FrameView&, const RenderOptions&,
                        const ui::UiDrawList* overlay = nullptr) override;
    [[nodiscard]] const FrameImage& image() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class DisplayFormat : std::uint8_t { rgba8, bgra8 };
enum class DisplayRowOrder : std::uint8_t { top_down, bottom_up };
struct DisplayLayout {
    std::size_t row_stride_bytes{0}; // 0 selects width*4; otherwise at least width*4.
    DisplayFormat format{DisplayFormat::rgba8};
    DisplayRowOrder row_order{DisplayRowOrder::top_down};
};
// Copies into a caller-owned display surface. Destination must contain all pixel
// rows; final-row padding is optional. Padding and trailing bytes are unchanged.
// Alpha stays linear/straight. Source and destination must not overlap. Invalid
// layout, exposure or nonfinite pixels reject before any destination byte changes.
// No allocation, native window or filesystem side effects on success.
[[nodiscard]] Result copy_display8(const FrameImage&, std::span<std::uint8_t> destination,
                                   DisplayLayout layout = {}, DisplayOptions options = {});
// Tightly packed, top-down RGBA compatibility helper. Destination size must equal
// width*height*4. Shares copy_display8's validation and conversion behavior.
[[nodiscard]] Result copy_rgba8(const FrameImage&, std::span<std::uint8_t> destination,
                                DisplayOptions options = {});
[[nodiscard]] std::optional<public_runtime::Mat4> perspective(float vertical_fov_radians,
    float aspect, float near_plane, float far_plane) noexcept;
[[nodiscard]] std::optional<public_runtime::Mat4> look_at(core::Vec3 eye, core::Vec3 target,
                                                       core::Vec3 up = {0, 1, 0}) noexcept;

} // namespace vanta::public_renderer
