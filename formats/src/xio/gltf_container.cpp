#include "vanta/xio/gltf_container.hpp"
#include <cstring>
#include <utility>

namespace vanta::xio {
namespace {
[[nodiscard]] std::uint32_t read_u32_le(const std::byte* bytes) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[0])) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[1])) << 8U) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[2])) << 16U) |
           (static_cast<std::uint32_t>(std::to_integer<unsigned char>(bytes[3])) << 24U);
}
}

[[nodiscard]] bool unpack_gltf_payload(std::span<const std::byte> bytes, std::uint64_t max_document_bytes,
                                       GltfPayload& output, std::string& error) {
    GltfPayload payload;
    error.clear();
    if (max_document_bytes == 0 || max_document_bytes > kMaxGltfDocumentBytes) {
        error = "glTF import budget is invalid";
        return false;
    }
    if (bytes.size() > max_document_bytes) {
        error = "glTF document exceeds its import budget";
        return false;
    }
    if (bytes.empty()) { error = "glTF document is empty"; return false; }
    if (bytes.size() < 4U || std::memcmp(bytes.data(), "glTF", 4U) != 0) {
        if (!bytes.empty()) payload.json.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        output = std::move(payload);
        return true;
    }

    constexpr std::uint32_t kGlbVersion = 2U;
    constexpr std::uint32_t kJsonChunk = 0x4E4F534AU;
    constexpr std::uint32_t kBinChunk = 0x004E4942U;
    if (bytes.size() < 12U) {
        error = "GLB header is truncated";
        return false;
    }
    const std::uint32_t version = read_u32_le(bytes.data() + 4U);
    const std::uint32_t declared_length = read_u32_le(bytes.data() + 8U);
    if (version != kGlbVersion) {
        error = "only GLB version 2 is supported";
        return false;
    }
    if (static_cast<std::uint64_t>(declared_length) != bytes.size()) {
        error = "GLB length does not match the file size";
        return false;
    }

    bool found_json = false;
    std::size_t chunk_index = 0;
    std::size_t cursor = 12U;
    while (cursor < bytes.size()) {
        if (bytes.size() - cursor < 8U) {
            error = "GLB chunk header is truncated";
            return false;
        }
        const std::uint32_t chunk_length = read_u32_le(bytes.data() + cursor);
        const std::uint32_t chunk_type = read_u32_le(bytes.data() + cursor + 4U);
        cursor += 8U;
        if (static_cast<std::uint64_t>(chunk_length) > bytes.size() - cursor) {
            error = "GLB chunk exceeds the file size";
            return false;
        }
        if (chunk_length % 4U != 0U) {
            error = "GLB chunk length is not four-byte aligned";
            return false;
        }
        if (chunk_index == 0 && chunk_type != kJsonChunk) {
            error = "GLB first chunk must be JSON";
            return false;
        }
        const std::byte* chunk = bytes.data() + cursor;
        if (chunk_type == kJsonChunk) {
            if (found_json) {
                error = "GLB contains duplicate JSON chunks";
                return false;
            }
            found_json = true;
            payload.json.assign(reinterpret_cast<const char*>(chunk), chunk_length);
            while (!payload.json.empty() && (payload.json.back() == '\0' || payload.json.back() == ' ' ||
                                             payload.json.back() == '\t' || payload.json.back() == '\r' ||
                                             payload.json.back() == '\n')) {
                payload.json.pop_back();
            }
        } else if (chunk_type == kBinChunk) {
            if (chunk_index != 1) {
                error = "GLB BIN chunk must immediately follow JSON";
                return false;
            }
            if (payload.embedded_buffer.has_value()) {
                error = "GLB contains duplicate BIN chunks";
                return false;
            }
            payload.embedded_buffer = std::vector<std::byte>(chunk, chunk + chunk_length);
        }
        cursor += chunk_length;
        ++chunk_index;
    }
    if (!found_json || payload.json.empty()) {
        error = "GLB has no JSON chunk";
        return false;
    }
    output = std::move(payload);
    return true;
}

} // namespace vanta::xio
