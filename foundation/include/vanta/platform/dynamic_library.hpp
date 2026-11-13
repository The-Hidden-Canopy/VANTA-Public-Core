#pragma once

#include "vanta/platform/types.hpp"

#include <filesystem>
#include <string_view>

namespace vanta::platform {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary();

    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    DynamicLibrary(DynamicLibrary&& other) noexcept;
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;

    [[nodiscard]] static ResultValue<DynamicLibrary> open(const std::filesystem::path& path);
    [[nodiscard]] bool valid() const noexcept { return native_handle_ != nullptr; }
    [[nodiscard]] void* symbol(std::string_view name) const noexcept;
    void close() noexcept;

private:
    explicit DynamicLibrary(void* native_handle) : native_handle_(native_handle) {}

    void* native_handle_{nullptr};
};

} // namespace vanta::platform
