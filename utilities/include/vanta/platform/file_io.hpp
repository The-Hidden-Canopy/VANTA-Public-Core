#pragma once

#include "vanta/platform/types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace vanta::platform {

enum class FileAccess : std::uint8_t {
    read,
    write,
    read_write,
};

struct FileOpenOptions {
    FileAccess access{FileAccess::read};
    bool create{false};
    bool truncate{false};
};

class NativeFile {
public:
    NativeFile() = default;
    ~NativeFile();

    NativeFile(const NativeFile&) = delete;
    NativeFile& operator=(const NativeFile&) = delete;
    NativeFile(NativeFile&& other) noexcept;
    NativeFile& operator=(NativeFile&& other) noexcept;

    [[nodiscard]] static ResultValue<NativeFile> open(const std::filesystem::path& path,
                                                      FileOpenOptions options = {});

    [[nodiscard]] bool valid() const noexcept { return native_handle_ != nullptr; }
    [[nodiscard]] ResultValue<std::size_t> read(std::span<std::byte> destination) noexcept;
    [[nodiscard]] ResultValue<std::size_t> write(std::span<const std::byte> source) noexcept;
    [[nodiscard]] ResultValue<std::uint64_t> size() const noexcept;
    [[nodiscard]] Result seek(std::uint64_t offset) noexcept;
    [[nodiscard]] Result flush_data() noexcept;
    [[nodiscard]] Result flush_metadata() noexcept;
    void close() noexcept;

private:
    explicit NativeFile(void* native_handle) : native_handle_(native_handle) {}

    void* native_handle_{nullptr};
};

} // namespace vanta::platform
