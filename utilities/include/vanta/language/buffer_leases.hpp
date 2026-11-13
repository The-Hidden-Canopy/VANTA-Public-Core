#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <span>
#include <vector>

#include "vanta/language/buffer.h"

namespace vanta::language {

inline constexpr std::size_t kMaxLanguageBufferBytes = 64U * 1024U * 1024U;

struct BufferLeaseRequest {
    std::uint32_t schema_version{0U};
    std::uint32_t stride{0U};
    std::uint32_t alignment{1U};
    std::uint32_t format{0U};
    bool read_only{true};
};

struct BufferLeaseView {
    std::span<const std::uint8_t> bytes{};
    vanta_language_buffer_metadata_v1 metadata{};

    [[nodiscard]] bool valid() const noexcept {
        return metadata.struct_size == sizeof(vanta_language_buffer_metadata_v1) &&
               metadata.read_only != 0U && bytes.size() == metadata.byte_length;
    }
};

class BufferLeaseRegistry final {
public:
    [[nodiscard]] std::uint64_t acquire(std::span<const std::uint8_t> bytes,
                                        const BufferLeaseRequest& request) {
        if (bytes.size() > kMaxLanguageBufferBytes || request.schema_version == 0U || request.stride == 0U ||
            request.alignment == 0U || (request.alignment & (request.alignment - 1U)) != 0U || !request.read_only) return 0U;
        const std::lock_guard lock(mutex_);
        if (next_generation_ == 0U) return 0U;
        const auto handle = next_generation_++;
        entries_.emplace(handle, Entry{std::vector<std::uint8_t>(bytes.begin(), bytes.end()),
                                        {sizeof(vanta_language_buffer_metadata_v1), request.schema_version, handle,
                                         bytes.size(), request.stride, request.alignment, request.format, 1U}});
        return handle;
    }

    [[nodiscard]] BufferLeaseView view(std::uint64_t handle) const noexcept;
    [[nodiscard]] bool release(std::uint64_t handle) noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    struct Entry { std::vector<std::uint8_t> bytes{}; vanta_language_buffer_metadata_v1 metadata{}; };
    mutable std::mutex mutex_{};
    std::map<std::uint64_t, Entry> entries_{};
    std::uint64_t next_generation_{1U};
};

} // namespace vanta::language
