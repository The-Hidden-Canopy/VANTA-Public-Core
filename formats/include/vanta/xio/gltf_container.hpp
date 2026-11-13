#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vanta::xio {
inline constexpr std::uint64_t kMaxGltfDocumentBytes = 512ULL * 1024ULL * 1024ULL;
struct GltfPayload {
    std::string json{};
    std::optional<std::vector<std::byte>> embedded_buffer{};
};
// Unpack a glTF JSON byte document or a GLB v2 JSON/BIN container.
// This does not validate JSON/schema, resolve files/URIs, or decode accessors.
// GLB JSON must be first and optional BIN second; later unknown chunks are ignored.
// On failure output is unchanged; error reports the reason.
[[nodiscard]] bool unpack_gltf_payload(std::span<const std::byte> bytes,
    std::uint64_t max_document_bytes, GltfPayload& output, std::string& error);
} // namespace vanta::xio
