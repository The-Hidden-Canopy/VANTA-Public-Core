#include "vanta/public_renderer/renderer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace vanta::public_renderer {

std::uint16_t float_to_binary16(float value) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    const auto bits = std::bit_cast<std::uint32_t>(value);
    const auto sign = (bits >> 16U) & 0x8000U;
    const auto raw_exponent = (bits >> 23U) & 0xffU;
    auto mantissa = bits & 0x7fffffU;
    if (raw_exponent == 255U) {
        return static_cast<std::uint16_t>(sign | 0x7c00U |
            (mantissa == 0U ? 0U : ((mantissa >> 13U) | 0x0200U)));
    }
    const int exponent = static_cast<int>(raw_exponent) - 127 + 15;
    if (exponent >= 31) return static_cast<std::uint16_t>(sign | 0x7c00U);
    if (exponent <= 0) {
        if (exponent < -10) return static_cast<std::uint16_t>(sign);
        mantissa |= 0x800000U;
        const auto shift = static_cast<unsigned>(14 - exponent);
        auto rounded = mantissa >> shift;
        const auto remainder = mantissa & ((1U << shift) - 1U);
        const auto halfway = 1U << (shift - 1U);
        if (remainder > halfway || (remainder == halfway && (rounded & 1U))) ++rounded;
        return static_cast<std::uint16_t>(sign | rounded);
    }
    auto rounded = (static_cast<std::uint32_t>(exponent) << 10U) | (mantissa >> 13U);
    const auto remainder = mantissa & 0x1fffU;
    if (remainder > 0x1000U || (remainder == 0x1000U && (rounded & 1U))) ++rounded;
    return static_cast<std::uint16_t>(sign | rounded);
}

float binary16_to_float(std::uint16_t value) noexcept {
    const auto sign = static_cast<std::uint32_t>(value & 0x8000U) << 16U;
    const auto exponent = (value >> 10U) & 0x1fU;
    auto mantissa = static_cast<std::uint32_t>(value & 0x03ffU);
    if (exponent == 0U) {
        if (mantissa == 0U) return std::bit_cast<float>(sign);
        int e = -14;
        while ((mantissa & 0x400U) == 0U) { mantissa <<= 1U; --e; }
        return std::bit_cast<float>(sign | (static_cast<std::uint32_t>(e + 127) << 23U) |
                                    ((mantissa & 0x3ffU) << 13U));
    }
    if (exponent == 31U) return std::bit_cast<float>(sign | 0x7f800000U | (mantissa << 13U));
    return std::bit_cast<float>(sign | ((static_cast<std::uint32_t>(exponent) + 112U) << 23U) |
                                (mantissa << 13U));
}

namespace {
using Mat4 = public_runtime::Mat4;
using Color = public_runtime::Color;
using V4 = std::array<double, 4>;
constexpr double kHalfMax = 65504.0;

Result fail(Error code, const char* message) { return {code, message}; }
RenderResult render_fail(Error code, const char* message) {
    RenderResult result; result.code = code; result.message = message; return result;
}
bool bounded(float value, float maximum) {
    return std::isfinite(value) && value >= 0.0F && value <= maximum;
}
bool valid_matrix(const Mat4& m) {
    return std::all_of(m.elements.begin(), m.elements.end(), [](float x) { return std::isfinite(x); });
}
bool valid_color(const Color& c) {
    return bounded(c.r, 1) && bounded(c.g, 1) && bounded(c.b, 1) && bounded(c.a, 1);
}
V4 multiply(const Mat4& matrix, V4 vector) {
    V4 result{};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 4; ++c) result[r] += matrix.elements[r * 4 + c] * vector[c];
    return result;
}
double srgb_to_linear(double value) {
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}
double linear_to_srgb(double value) {
    return value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}
Pixel16 encode(V4 value) {
    Pixel16 result;
    for (std::size_t c = 0; c < 4; ++c)
        result.channels[c] = float_to_binary16(static_cast<float>(std::clamp(value[c], 0.0, c == 3 ? 1.0 : kHalfMax)));
    return result;
}
V4 decode(Pixel16 value) {
    return {binary16_to_float(value.channels[0]), binary16_to_float(value.channels[1]),
            binary16_to_float(value.channels[2]), binary16_to_float(value.channels[3])};
}
bool valid_limits(const Limits& l) {
    return l.max_extent > 0 && l.max_extent <= 16384 && l.max_pixels > 0 && l.max_pixels <= 64U * 1024U * 1024U &&
        l.max_meshes > 0 && l.max_meshes <= 4096 && l.max_vertices > 0 && l.max_vertices <= 4U * 1024U * 1024U &&
        l.max_indices > 0 && l.max_indices <= 12U * 1024U * 1024U && l.max_textures > 0 && l.max_textures <= 4096 &&
        l.max_texture_bytes > 0 && l.max_texture_bytes <= 1024U * 1024U * 1024U &&
        l.max_instances > 0 && l.max_instances <= 65536 && l.max_triangles > 0 && l.max_triangles <= 1024U * 1024U &&
        l.max_raster_samples > 0 && l.max_raster_samples <= 1024ULL * 1024ULL * 1024ULL;
}

struct ClipVertex { V4 clip{}, color{}; std::array<double, 2> uv{}; };
ClipVertex interpolate(const ClipVertex& a, const ClipVertex& b, double t) {
    ClipVertex result;
    for (std::size_t c = 0; c < 4; ++c) {
        result.clip[c] = a.clip[c] + (b.clip[c] - a.clip[c]) * t;
        result.color[c] = a.color[c] + (b.color[c] - a.color[c]) * t;
    }
    for (std::size_t c = 0; c < 2; ++c) result.uv[c] = a.uv[c] + (b.uv[c] - a.uv[c]) * t;
    return result;
}
double distance(const V4& p, int plane) {
    switch (plane) {
    case 0: return p[0] + p[3]; case 1: return p[3] - p[0];
    case 2: return p[1] + p[3]; case 3: return p[3] - p[1];
    case 4: return p[2]; default: return p[3] - p[2];
    }
}
struct Polygon { std::array<ClipVertex, 12> vertices{}; std::size_t count{0}; bool valid{true}; };
Polygon clip_triangle(const std::array<ClipVertex, 3>& triangle) {
    Polygon polygon;
    std::copy(triangle.begin(), triangle.end(), polygon.vertices.begin()); polygon.count = 3;
    for (int plane = 0; plane < 6 && polygon.count > 0; ++plane) {
        Polygon next;
        const auto append = [&next](const ClipVertex& vertex) {
            if (next.count == next.vertices.size()) { next.valid = false; return false; }
            next.vertices[next.count++] = vertex;
            return true;
        };
        for (std::size_t i = 0; i < polygon.count; ++i) {
            const auto& a = polygon.vertices[i];
            const auto& b = polygon.vertices[(i + 1) % polygon.count];
            const double da = distance(a.clip, plane), db = distance(b.clip, plane);
            if (da >= 0 && !append(a)) return next;
            // An endpoint exactly on the plane is already emitted as itself.
            // Do not duplicate it as an intersection (which also bounds storage).
            if (da != 0 && db != 0 && ((da >= 0) != (db >= 0)) &&
                !append(interpolate(a, b, da / (da - db)))) return next;
        }
        polygon = next; // A triangle clipped by six planes has at most nine vertices.
    }
    return polygon;
}

struct ScreenVertex {
    double x{}, y{}, z{}, inverse_w{1};
    V4 color{};
    std::array<double, 2> uv{};
};
double edge(const ScreenVertex& a, const ScreenVertex& b, double x, double y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}
bool top_left(const ScreenVertex& a, const ScreenVertex& b) {
    const double dy = b.y - a.y, dx = b.x - a.x;
    return dy < 0 || (dy == 0 && dx > 0);
}
V4 sample(const TextureData* texture, double u, double v) {
    if (!texture) return {1, 1, 1, 1};
    const auto x = std::min(static_cast<std::uint32_t>(std::clamp(u, 0.0, 1.0) * texture->width), texture->width - 1);
    const auto y = std::min(static_cast<std::uint32_t>(std::clamp(v, 0.0, 1.0) * texture->height), texture->height - 1);
    const std::size_t at = (static_cast<std::size_t>(y) * texture->width + x) * 4;
    V4 result{};
    for (std::size_t c = 0; c < 4; ++c) {
        result[c] = texture->rgba8[at + c] / 255.0;
        if (c < 3 && texture->srgb) result[c] = srgb_to_linear(result[c]);
    }
    return result;
}

// A transactional frame owns scratch storage. Failure never publishes it.
struct Raster {
    FrameImage image;
    std::vector<float> depth;
    Statistics stats;
    std::uint64_t sample_limit;

    Result triangle(std::array<ScreenVertex, 3> v, const TextureData* texture,
                    bool use_depth, std::array<double, 4> clip) {
        double area = edge(v[0], v[1], v[2].x, v[2].y);
        if (!std::isfinite(area)) return fail(Error::numerical_failure, "nonfinite triangle area");
        if (area == 0) return {};
        if (area < 0) { std::swap(v[1], v[2]); area = -area; }
        const double left = std::max({0.0, clip[0], std::min({v[0].x, v[1].x, v[2].x})});
        const double right = std::min({static_cast<double>(image.width), clip[2], std::max({v[0].x, v[1].x, v[2].x})});
        const double top = std::max({0.0, clip[1], std::min({v[0].y, v[1].y, v[2].y})});
        const double bottom = std::min({static_cast<double>(image.height), clip[3], std::max({v[0].y, v[1].y, v[2].y})});
        if (left >= right || top >= bottom) return {};
        const auto x0 = static_cast<std::uint32_t>(std::floor(left));
        const auto x1 = static_cast<std::uint32_t>(std::ceil(right));
        const auto y0 = static_cast<std::uint32_t>(std::floor(top));
        const auto y1 = static_cast<std::uint32_t>(std::ceil(bottom));
        const std::uint64_t candidates = static_cast<std::uint64_t>(x1 - x0) * (y1 - y0);
        if (candidates > sample_limit - stats.candidate_samples)
            return fail(Error::capacity_exceeded, "frame raster sample budget exceeded");
        stats.candidate_samples += candidates;
        const std::array<bool, 3> include{top_left(v[1], v[2]), top_left(v[2], v[0]), top_left(v[0], v[1])};
        for (auto y = y0; y < y1; ++y) for (auto x = x0; x < x1; ++x) {
            const double px = x + 0.5, py = y + 0.5;
            if (px < clip[0] || px >= clip[2] || py < clip[1] || py >= clip[3]) continue;
            std::array<double, 3> weights{edge(v[1], v[2], px, py), edge(v[2], v[0], px, py), edge(v[0], v[1], px, py)};
            bool inside = true;
            for (std::size_t i = 0; i < 3; ++i) if (weights[i] < 0 || (weights[i] == 0 && !include[i])) inside = false;
            if (!inside) continue;
            for (auto& w : weights) w /= area;
            const double z = weights[0] * v[0].z + weights[1] * v[1].z + weights[2] * v[2].z;
            const std::size_t at = static_cast<std::size_t>(y) * image.width + x;
            if (!std::isfinite(z)) return fail(Error::numerical_failure, "nonfinite interpolated depth");
            // Compare the same FP32 value that is stored. Comparing the double
            // interpolant against its rounded float can admit equal geometry.
            const float depth_value = static_cast<float>(std::clamp(z, 0.0, 1.0));
            if (use_depth && (z < -1e-7 || z > 1.0000001 || depth_value >= depth[at])) continue;
            double reciprocal = 0, u = 0, tv = 0;
            V4 color{};
            for (std::size_t i = 0; i < 3; ++i) {
                const double q = weights[i] * v[i].inverse_w;
                reciprocal += q; u += q * v[i].uv[0]; tv += q * v[i].uv[1];
                for (std::size_t c = 0; c < 4; ++c) color[c] += q * v[i].color[c];
            }
            if (!(reciprocal > 0) || !std::isfinite(reciprocal))
                return fail(Error::numerical_failure, "invalid perspective interpolation");
            const auto texel = sample(texture, u / reciprocal, tv / reciprocal);
            for (std::size_t c = 0; c < 4; ++c) color[c] = (color[c] / reciprocal) * texel[c];
            if (!std::all_of(color.begin(), color.end(), [](double q) { return std::isfinite(q); }))
                return fail(Error::numerical_failure, "nonfinite shaded color");
            color[3] = std::clamp(color[3], 0.0, 1.0);
            if (color[3] == 0) continue;
            if (use_depth && color[3] >= 1.0) depth[at] = depth_value;
            if (color[3] < 1.0) {
                const auto dst = decode(image.pixels[at]);
                const double a = color[3] + dst[3] * (1.0 - color[3]);
                for (std::size_t c = 0; c < 3; ++c)
                    color[c] = (color[c] * color[3] + dst[c] * dst[3] * (1.0 - color[3])) / a;
                color[3] = a;
            }
            image.pixels[at] = encode(color); ++stats.shaded_samples;
        }
        return {};
    }
};

std::optional<std::array<double, 9>> normal_matrix(const Mat4& matrix) {
    const auto& m = matrix.elements;
    const double a=m[0], b=m[1], c=m[2], d=m[4], e=m[5], f=m[6], g=m[8], h=m[9], i=m[10];
    std::array<double,9> n{e*i-f*h, f*g-d*i, d*h-e*g, c*h-b*i, a*i-c*g, b*g-a*h, b*f-c*e, c*d-a*f, a*e-b*d};
    const double determinant = a*n[0]+b*n[1]+c*n[2];
    if (determinant == 0 || !std::isfinite(determinant)) return std::nullopt;
    for (auto& value : n) value /= determinant;
    return n;
}
} // namespace

struct ReferenceRenderer::Impl {
    explicit Impl(Limits value) : limits(value) {}
    Limits limits;
    std::unordered_map<std::uint32_t, MeshData> meshes;
    std::unordered_map<TextureId, TextureData> textures;
    std::size_t vertices{0}, indices{0}, texture_bytes{0};
    FrameImage completed;
};
ReferenceRenderer::ReferenceRenderer(Limits limits) {
    if (!valid_limits(limits)) throw std::invalid_argument("invalid reference renderer limits");
    impl_ = std::make_unique<Impl>(limits);
}
ReferenceRenderer::~ReferenceRenderer() = default;
const FrameImage& ReferenceRenderer::image() const noexcept { return impl_->completed; }

Result ReferenceRenderer::put_mesh(std::uint32_t id, const MeshData& mesh) {
    if (id == 0 || mesh.vertices.empty() || mesh.indices.empty() || mesh.indices.size() % 3 != 0)
        return fail(Error::invalid_argument, "mesh requires a nonzero id and triangle-list vertices/indices");
    const auto existing = impl_->meshes.find(id);
    const auto old_vertices = existing == impl_->meshes.end() ? 0 : existing->second.vertices.size();
    const auto old_indices = existing == impl_->meshes.end() ? 0 : existing->second.indices.size();
    if ((existing == impl_->meshes.end() && impl_->meshes.size() >= impl_->limits.max_meshes) ||
        mesh.vertices.size() > impl_->limits.max_vertices - (impl_->vertices - old_vertices) ||
        mesh.indices.size() > impl_->limits.max_indices - (impl_->indices - old_indices))
        return fail(Error::capacity_exceeded, "mesh resource budget exceeded");
    for (const auto& v : mesh.vertices)
        if (!v.position.finite() || !v.normal.finite() || std::hypot(v.normal.x, v.normal.y, v.normal.z) == 0 ||
            !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1]))
            return fail(Error::invalid_argument, "mesh vertex is nonfinite or has a zero normal");
    for (auto index : mesh.indices) if (index >= mesh.vertices.size())
        return fail(Error::invalid_argument, "mesh index is outside vertex storage");
    MeshData owned = mesh;
    impl_->meshes.insert_or_assign(id, std::move(owned));
    impl_->vertices = impl_->vertices - old_vertices + mesh.vertices.size();
    impl_->indices = impl_->indices - old_indices + mesh.indices.size();
    return {};
}
Result ReferenceRenderer::put_texture(TextureId id, const TextureData& texture) {
    if (id == 0 || texture.width == 0 || texture.height == 0 || texture.width > impl_->limits.max_extent ||
        texture.height > impl_->limits.max_extent ||
        static_cast<std::uint64_t>(texture.width) * texture.height * 4 != texture.rgba8.size())
        return fail(Error::invalid_argument, "texture requires a nonzero id and an exact bounded RGBA8 image");
    const auto existing = impl_->textures.find(id);
    const auto old_bytes = existing == impl_->textures.end() ? 0 : existing->second.rgba8.size();
    if ((existing == impl_->textures.end() && impl_->textures.size() >= impl_->limits.max_textures) ||
        texture.rgba8.size() > impl_->limits.max_texture_bytes - (impl_->texture_bytes - old_bytes))
        return fail(Error::capacity_exceeded, "texture resource budget exceeded");
    TextureData owned = texture;
    impl_->textures.insert_or_assign(id, std::move(owned));
    impl_->texture_bytes = impl_->texture_bytes - old_bytes + texture.rgba8.size();
    return {};
}
bool ReferenceRenderer::erase_mesh(std::uint32_t id) {
    const auto found = impl_->meshes.find(id); if (found == impl_->meshes.end()) return false;
    impl_->vertices -= found->second.vertices.size(); impl_->indices -= found->second.indices.size();
    impl_->meshes.erase(found); return true;
}
bool ReferenceRenderer::erase_texture(TextureId id) {
    const auto found = impl_->textures.find(id); if (found == impl_->textures.end()) return false;
    impl_->texture_bytes -= found->second.rgba8.size(); impl_->textures.erase(found); return true;
}

RenderResult ReferenceRenderer::render(const public_runtime::FrameView& frame, const RenderOptions& options,
                                      const ui::UiDrawList* overlay) {
    const auto& limits = impl_->limits;
    const auto pixel_count = static_cast<std::uint64_t>(options.width) * options.height;
    const auto& lighting = options.lighting;
    if (options.width == 0 || options.height == 0 || options.width > limits.max_extent || options.height > limits.max_extent ||
        pixel_count > limits.max_pixels || !valid_color(options.clear) || !valid_matrix(options.camera.clip_from_world) ||
        !bounded(lighting.ambient,64) || !bounded(lighting.diffuse,64) || !lighting.direction_to_light.finite() || frame.revision == 0)
        return render_fail(Error::invalid_argument, "invalid frame extent, camera, clear color, revision or lighting");
    const double light_length = std::hypot(static_cast<double>(lighting.direction_to_light.x), lighting.direction_to_light.y, lighting.direction_to_light.z);
    if (light_length == 0) return render_fail(Error::invalid_argument, "light direction must be nonzero");
    if (frame.instances.size() > limits.max_instances) return render_fail(Error::capacity_exceeded, "instance budget exceeded");
    std::size_t triangle_count = 0;
    for (const auto& instance : frame.instances) {
        if (!instance.entity.valid() || !valid_color(instance.mesh.color) || !valid_matrix(instance.world_matrix) ||
            instance.world_matrix.elements[12] != 0 || instance.world_matrix.elements[13] != 0 ||
            instance.world_matrix.elements[14] != 0 || instance.world_matrix.elements[15] != 1)
            return render_fail(Error::invalid_argument, "invalid scene instance or non-affine object matrix");
        const auto mesh = impl_->meshes.find(instance.mesh.mesh_id);
        if (mesh == impl_->meshes.end()) return render_fail(Error::missing_resource, "scene mesh id is not registered");
        if (mesh->second.texture_id != 0 && !impl_->textures.contains(mesh->second.texture_id))
            return render_fail(Error::missing_resource, "mesh texture id is not registered");
        if (!normal_matrix(instance.world_matrix)) return render_fail(Error::invalid_argument, "object transform is singular");
        if (mesh->second.indices.size()/3 > limits.max_triangles-triangle_count)
            return render_fail(Error::capacity_exceeded, "frame triangle budget exceeded");
        triangle_count += mesh->second.indices.size()/3;
    }
    if (overlay) {
        if (overlay->vertices.size() > limits.max_vertices || overlay->indices.size() > limits.max_indices ||
            overlay->batches.size() > limits.max_triangles)
            return render_fail(Error::capacity_exceeded, "UI geometry budget exceeded");
        if (!overlay->valid()) return render_fail(Error::invalid_argument, "invalid UI draw list");
        for (const auto& vertex : overlay->vertices)
            if (!bounded(vertex.color[0],65504) || !bounded(vertex.color[1],65504) ||
                !bounded(vertex.color[2],65504) || !bounded(vertex.color[3],1))
                return render_fail(Error::invalid_argument, "UI color outside supported range");
        for (const auto& batch : overlay->batches) {
            if (batch.blend != ui::UiBlendMode::alpha) return render_fail(Error::invalid_argument, "unsupported UI blend mode");
            if (batch.index_count % 3 != 0) return render_fail(Error::invalid_argument, "UI batches must contain triangles");
            if (batch.texture != 0 && !impl_->textures.contains(batch.texture))
                return render_fail(Error::missing_resource, "UI texture id is not registered");
            if (batch.index_count/3 > limits.max_triangles-triangle_count)
                return render_fail(Error::capacity_exceeded, "UI triangle budget exceeded");
            triangle_count += batch.index_count/3;
        }
    }
    Raster raster{{options.width, options.height, std::vector<Pixel16>(static_cast<std::size_t>(pixel_count),
        encode({options.clear.r,options.clear.g,options.clear.b,options.clear.a}))},
        std::vector<float>(static_cast<std::size_t>(pixel_count),std::numeric_limits<float>::infinity()),
        {frame.revision,triangle_count,0,0,0},limits.max_raster_samples};
    const std::array<double,4> full_clip{0,0,static_cast<double>(options.width),static_cast<double>(options.height)};
    for (const auto& instance : frame.instances) {
        const auto& mesh = impl_->meshes.at(instance.mesh.mesh_id);
        const TextureData* texture = mesh.texture_id == 0 ? nullptr : &impl_->textures.at(mesh.texture_id);
        const auto normals = *normal_matrix(instance.world_matrix);
        for (std::size_t index = 0; index < mesh.indices.size(); index += 3) {
            std::array<ClipVertex,3> vertices{};
            for (std::size_t corner = 0; corner < 3; ++corner) {
                const auto& v = mesh.vertices[mesh.indices[index+corner]];
                auto& out = vertices[corner];
                out.clip = multiply(options.camera.clip_from_world, multiply(instance.world_matrix,{v.position.x,v.position.y,v.position.z,1}));
                const double nx=normals[0]*v.normal.x+normals[1]*v.normal.y+normals[2]*v.normal.z;
                const double ny=normals[3]*v.normal.x+normals[4]*v.normal.y+normals[5]*v.normal.z;
                const double nz=normals[6]*v.normal.x+normals[7]*v.normal.y+normals[8]*v.normal.z;
                const double length=std::hypot(nx,ny,nz);
                if (!(length > 0) || !std::isfinite(length)) return render_fail(Error::numerical_failure,"invalid transformed normal");
                const double cosine=std::max(0.0,(nx/length)*(lighting.direction_to_light.x/light_length)+
                    (ny/length)*(lighting.direction_to_light.y/light_length)+(nz/length)*(lighting.direction_to_light.z/light_length));
                const double intensity=lighting.ambient+lighting.diffuse*cosine;
                out.color={instance.mesh.color.r*intensity,instance.mesh.color.g*intensity,instance.mesh.color.b*intensity,instance.mesh.color.a};
                out.uv={v.uv[0],v.uv[1]};
            }
            const auto polygon=clip_triangle(vertices);
            if (!polygon.valid) return render_fail(Error::numerical_failure,"clipping exceeded bounded polygon storage");
            for (std::size_t i=1; i+1<polygon.count; ++i) {
                std::array<ScreenVertex,3> screen{};
                const std::array<std::size_t,3> corners{0,i,i+1};
                bool visible=true;
                for (std::size_t j=0;j<3;++j) {
                    const auto& v=polygon.vertices[corners[j]];
                    if (!(v.clip[3]>0)) { visible=false; break; }
                    const double iw=1.0/v.clip[3];
                    screen[j]={(v.clip[0]*iw+1)*options.width*0.5,(1-v.clip[1]*iw)*options.height*0.5,
                               v.clip[2]*iw,iw,v.color,v.uv};
                }
                if (!visible) continue;
                ++raster.stats.clipped_triangles;
                const auto result=raster.triangle(screen,texture,true,full_clip);
                if (!result) return render_fail(result.code,result.message.c_str());
            }
        }
    }
    if (overlay) {
        std::vector<const ui::UiDrawBatch*> batches;
        batches.reserve(overlay->batches.size());
        for (const auto& batch:overlay->batches) batches.push_back(&batch);
        std::stable_sort(batches.begin(),batches.end(),[](auto* a,auto* b){return a->z_order<b->z_order;});
        for (const auto* batch:batches) {
            const auto* texture=batch->texture==0?nullptr:&impl_->textures.at(batch->texture);
            const std::array<double,4> clip{batch->clip.x,batch->clip.y,
                static_cast<double>(batch->clip.x)+batch->clip.width,static_cast<double>(batch->clip.y)+batch->clip.height};
            for(std::size_t index=batch->first_index;index<static_cast<std::size_t>(batch->first_index)+batch->index_count;index+=3) {
                std::array<ScreenVertex,3> screen{};
                for(std::size_t corner=0;corner<3;++corner) {
                    const auto& v=overlay->vertices[overlay->indices[index+corner]];
                    screen[corner]={v.position[0],v.position[1],0,1,
                        {v.color[0],v.color[1],v.color[2],v.color[3]},{v.uv[0],v.uv[1]}};
                }
                const auto result=raster.triangle(screen,texture,false,clip);
                if(!result) return render_fail(result.code,result.message.c_str());
            }
        }
    }
    RenderResult result; result.statistics=raster.stats;
    impl_->completed=std::move(raster.image);
    return result;
}

Result copy_display8(const FrameImage& image,std::span<std::uint8_t> destination,
                     DisplayLayout layout,DisplayOptions options) {
    const auto pixels=static_cast<std::uint64_t>(image.width)*image.height;
    constexpr auto maximum=std::numeric_limits<std::size_t>::max();
    if(image.width==0 || image.height==0 || pixels!=image.pixels.size() ||
       pixels>maximum/sizeof(Pixel16) || image.width>maximum/4 || !bounded(options.exposure,64))
        return fail(Error::invalid_argument,"invalid image or exposure");
    if((layout.format!=DisplayFormat::rgba8 && layout.format!=DisplayFormat::bgra8) ||
       (layout.row_order!=DisplayRowOrder::top_down && layout.row_order!=DisplayRowOrder::bottom_up))
        return fail(Error::invalid_argument,"invalid display format or row order");
    const auto row_bytes=static_cast<std::size_t>(image.width)*4;
    const auto stride=layout.row_stride_bytes==0?row_bytes:layout.row_stride_bytes;
    const auto preceding_rows=static_cast<std::size_t>(image.height)-1;
    if(stride<row_bytes || preceding_rows>(maximum-row_bytes)/stride)
        return fail(Error::invalid_argument,"invalid or overflowing display stride");
    const auto required=preceding_rows*stride+row_bytes;
    if(destination.size()<required)
        return fail(Error::invalid_argument,"display destination is too small");
    const auto* source_begin=reinterpret_cast<const std::uint8_t*>(image.pixels.data());
    const auto* source_end=source_begin+image.pixels.size()*sizeof(Pixel16);
    // std::less supplies a total order even for unrelated object pointers.
    const std::less<const void*> before;
    if(before(destination.data(),source_end) && before(source_begin,destination.data()+required))
        return fail(Error::invalid_argument,"display destination overlaps the source image");
    for(const auto& pixel:image.pixels) for(auto channel:pixel.channels)
        if(!std::isfinite(binary16_to_float(channel)))
            return fail(Error::invalid_argument,"image contains nonfinite binary16 values");
    for(std::size_t y=0;y<image.height;++y) {
        const auto destination_y=layout.row_order==DisplayRowOrder::top_down?y:image.height-1-y;
        auto* row=destination.data()+destination_y*stride;
        for(std::size_t x=0;x<image.width;++x) {
            const auto color=decode(image.pixels[y*image.width+x]);
            for(std::size_t c=0;c<4;++c) {
                double value=std::max(0.0,color[c]);
                if(c<3) {
                    value*=options.exposure;
                    if(options.reinhard_tone_map) value=value/(1+value);
                    if(options.srgb_encode) value=linear_to_srgb(value);
                }
                const auto output_channel=layout.format==DisplayFormat::bgra8 && c<3?2-c:c;
                row[x*4+output_channel]=static_cast<std::uint8_t>(std::lround(std::clamp(value,0.0,1.0)*255));
            }
        }
    }
    return {};
}
Result copy_rgba8(const FrameImage& image,std::span<std::uint8_t> destination,DisplayOptions options) {
    const auto pixels=static_cast<std::uint64_t>(image.width)*image.height;
    if(pixels>std::numeric_limits<std::size_t>::max()/4 || destination.size()!=static_cast<std::size_t>(pixels)*4)
        return fail(Error::invalid_argument,"invalid packed display destination size");
    return copy_display8(image,destination,{},options);
}

std::optional<Mat4> perspective(float fov,float aspect,float near_plane,float far_plane) noexcept {
    if(!std::isfinite(fov)||fov<=0||fov>=3.14159265F||!std::isfinite(aspect)||aspect<=0||
        !std::isfinite(near_plane)||near_plane<=0||!std::isfinite(far_plane)||far_plane<=near_plane) return std::nullopt;
    const double f=1/std::tan(static_cast<double>(fov)/2), n=near_plane, z=far_plane;
    Mat4 result; result.elements={static_cast<float>(f/aspect),0,0,0, 0,static_cast<float>(f),0,0,
        0,0,static_cast<float>(z/(n-z)),static_cast<float>((z*n)/(n-z)), 0,0,-1,0};
    if(!valid_matrix(result)) return std::nullopt;
    return result;
}
std::optional<Mat4> look_at(core::Vec3 eye,core::Vec3 target,core::Vec3 up) noexcept {
    if(!eye.finite()||!target.finite()||!up.finite()) return std::nullopt;
    double zx=static_cast<double>(eye.x)-target.x,zy=static_cast<double>(eye.y)-target.y,zz=static_cast<double>(eye.z)-target.z;
    const double length=std::hypot(zx,zy,zz); if(!(length>0)) return std::nullopt;
    zx/=length;zy/=length;zz/=length;
    double xx=up.y*zz-up.z*zy,xy=up.z*zx-up.x*zz,xz=up.x*zy-up.y*zx;
    const double xl=std::hypot(xx,xy,xz);if(!(xl>0)) return std::nullopt;
    xx/=xl;xy/=xl;xz/=xl;
    const double yx=zy*xz-zz*xy,yy=zz*xx-zx*xz,yz=zx*xy-zy*xx;
    Mat4 result;result.elements={static_cast<float>(xx),static_cast<float>(xy),static_cast<float>(xz),static_cast<float>(-(xx*eye.x+xy*eye.y+xz*eye.z)),
        static_cast<float>(yx),static_cast<float>(yy),static_cast<float>(yz),static_cast<float>(-(yx*eye.x+yy*eye.y+yz*eye.z)),
        static_cast<float>(zx),static_cast<float>(zy),static_cast<float>(zz),static_cast<float>(-(zx*eye.x+zy*eye.y+zz*eye.z)),0,0,0,1};
    if(!valid_matrix(result)) return std::nullopt;
    return result;
}

} // namespace vanta::public_renderer
