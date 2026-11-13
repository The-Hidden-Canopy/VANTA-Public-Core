#include "vanta/platform/file_io.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

namespace vanta::platform {
namespace {

[[nodiscard]] Result failure(ErrorCode code, std::string message) {
    return {code, std::move(message)};
}

#if defined(_WIN32)
[[nodiscard]] std::wstring extended_path(const std::filesystem::path& path) {
    std::wstring value = path.wstring();
    std::replace(value.begin(), value.end(), L'/', L'\\');
    if (value.rfind(L"\\\\?\\", 0U) == 0U || value.rfind(L"\\\\.\\", 0U) == 0U) return value;
    if (value.rfind(L"\\\\", 0U) == 0U) return std::wstring(L"\\\\?\\UNC\\") + value.substr(2U);
    if (value.size() >= 3U && value[1] == L':' && (value[2] == L'\\' || value[2] == L'/')) {
        return std::wstring(L"\\\\?\\") + value;
    }
    return value;
}

[[nodiscard]] std::string win32_error(const char* operation) {
    return std::string(operation) + " failed with error " + std::to_string(GetLastError());
}

#endif

} // namespace

NativeFile::~NativeFile() { close(); }

NativeFile::NativeFile(NativeFile&& other) noexcept : native_handle_(std::exchange(other.native_handle_, nullptr)) {}

NativeFile& NativeFile::operator=(NativeFile&& other) noexcept {
    if (this != &other) {
        close();
        native_handle_ = std::exchange(other.native_handle_, nullptr);
    }
    return *this;
}

ResultValue<NativeFile> NativeFile::open(const std::filesystem::path& path, FileOpenOptions options) {
    if (path.empty()) return {{ErrorCode::invalid_argument, "native file path must not be empty"}, {}};
#if defined(_WIN32)
    DWORD access = 0;
    switch (options.access) {
    case FileAccess::read:
        access = GENERIC_READ;
        break;
    case FileAccess::write:
        access = GENERIC_WRITE;
        break;
    case FileAccess::read_write:
        access = GENERIC_READ | GENERIC_WRITE;
        break;
    }
    const DWORD disposition = options.truncate ? CREATE_ALWAYS : (options.create ? OPEN_ALWAYS : OPEN_EXISTING);
    const std::wstring native_path = extended_path(path);
    HANDLE handle = CreateFileW(native_path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {{ErrorCode::io_error, win32_error("CreateFileW")}, {}};
    return {{}, NativeFile(handle)};
#else
    // Same semantics as the Win32 dispositions above: create without
    // truncate opens an existing file in place (positioned writes, not
    // append mode, which would ignore seek) or creates an empty one.
    FILE* file = nullptr;
    if (options.access == FileAccess::read) {
        file = std::fopen(path.string().c_str(), "rb");
    } else if (options.truncate) {
        file = std::fopen(path.string().c_str(), options.access == FileAccess::write ? "wb" : "w+b");
    } else {
        file = std::fopen(path.string().c_str(), "r+b");
        if (file == nullptr && options.create && errno == ENOENT) file = std::fopen(path.string().c_str(), "w+b");
    }
    if (file == nullptr) {
        return {{ErrorCode::io_error, std::string("fopen failed: ") + std::strerror(errno)}, {}};
    }
    return {{}, NativeFile(file)};
#endif
}


ResultValue<std::size_t> NativeFile::read(std::span<std::byte> destination) noexcept {
    if (!valid()) return {{ErrorCode::closed, "native file is closed"}, 0};
    if (destination.empty()) return {{}, 0};
#if defined(_WIN32)
    if (destination.size() > std::numeric_limits<DWORD>::max()) {
        return {{ErrorCode::invalid_argument, "native file read exceeds the platform transfer limit"}, 0};
    }
    DWORD count = 0;
    if (ReadFile(static_cast<HANDLE>(native_handle_), destination.data(), static_cast<DWORD>(destination.size()),
                 &count, nullptr) == 0) {
        return {{ErrorCode::io_error, win32_error("ReadFile")}, 0};
    }
    return {{}, static_cast<std::size_t>(count)};
#else
    const std::size_t count = std::fread(destination.data(), 1, destination.size(), static_cast<FILE*>(native_handle_));
    if (count == 0 && std::ferror(static_cast<FILE*>(native_handle_)) != 0) {
        return {{ErrorCode::io_error, std::string("fread failed: ") + std::strerror(errno)}, 0};
    }
    return {{}, count};
#endif
}

ResultValue<std::size_t> NativeFile::write(std::span<const std::byte> source) noexcept {
    if (!valid()) return {{ErrorCode::closed, "native file is closed"}, 0};
    if (source.empty()) return {{}, 0};
#if defined(_WIN32)
    if (source.size() > std::numeric_limits<DWORD>::max()) {
        return {{ErrorCode::invalid_argument, "native file write exceeds the platform transfer limit"}, 0};
    }
    DWORD count = 0;
    if (WriteFile(static_cast<HANDLE>(native_handle_), source.data(), static_cast<DWORD>(source.size()), &count,
                  nullptr) == 0) {
        return {{ErrorCode::io_error, win32_error("WriteFile")}, 0};
    }
    return {{}, static_cast<std::size_t>(count)};
#else
    const std::size_t count = std::fwrite(source.data(), 1, source.size(), static_cast<FILE*>(native_handle_));
    if (count != source.size()) {
        return {{ErrorCode::io_error, std::string("fwrite failed: ") + std::strerror(errno)}, count};
    }
    return {{}, count};
#endif
}

ResultValue<std::uint64_t> NativeFile::size() const noexcept {
    if (!valid()) return {{ErrorCode::closed, "native file is closed"}, 0};
#if defined(_WIN32)
    LARGE_INTEGER value{};
    if (GetFileSizeEx(static_cast<HANDLE>(native_handle_), &value) == 0 || value.QuadPart < 0) {
        return {{ErrorCode::io_error, win32_error("GetFileSizeEx")}, 0};
    }
    return {{}, static_cast<std::uint64_t>(value.QuadPart)};
#else
    FILE* file = static_cast<FILE*>(native_handle_);
    const long current = std::ftell(file);
    if (current < 0 || std::fseek(file, 0, SEEK_END) != 0) {
        return {{ErrorCode::io_error, "could not seek to determine native file size"}, 0};
    }
    const long end = std::ftell(file);
    (void)std::fseek(file, current, SEEK_SET);
    if (end < 0) return {{ErrorCode::io_error, "could not determine native file size"}, 0};
    return {{}, static_cast<std::uint64_t>(end)};
#endif
}

Result NativeFile::seek(std::uint64_t offset) noexcept {
    if (!valid()) return failure(ErrorCode::closed, "native file is closed");
#if defined(_WIN32)
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max())) {
        return failure(ErrorCode::invalid_argument, "native file offset exceeds the platform range");
    }
    LARGE_INTEGER distance{};
    distance.QuadPart = static_cast<LONGLONG>(offset);
    if (SetFilePointerEx(static_cast<HANDLE>(native_handle_), distance, nullptr, FILE_BEGIN) == 0) {
        return failure(ErrorCode::io_error, win32_error("SetFilePointerEx"));
    }
    return {};
#else
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<long>::max()) ||
        std::fseek(static_cast<FILE*>(native_handle_), static_cast<long>(offset), SEEK_SET) != 0) {
        return failure(ErrorCode::io_error, "could not seek native file");
    }
    return {};
#endif
}

Result NativeFile::flush_data() noexcept {
    if (!valid()) return failure(ErrorCode::closed, "native file is closed");
#if defined(_WIN32)
    if (FlushFileBuffers(static_cast<HANDLE>(native_handle_)) == 0) {
        return failure(ErrorCode::io_error, win32_error("FlushFileBuffers"));
    }
    return {};
#else
    FILE* file = static_cast<FILE*>(native_handle_);
    if (std::fflush(file) != 0) {
        return failure(ErrorCode::io_error, std::string("fflush failed: ") + std::strerror(errno));
    }
    if (::fsync(fileno(file)) != 0) {
        return failure(ErrorCode::io_error, std::string("fsync failed: ") + std::strerror(errno));
    }
    return {};
#endif
}

Result NativeFile::flush_metadata() noexcept {
    // The platform contract keeps data and metadata flushes separate even on
    // systems whose native primitive combines them. Callers can therefore
    // make the durability boundary explicit without depending on Win32.
    return flush_data();
}

void NativeFile::close() noexcept {
    if (!valid()) return;
#if defined(_WIN32)
    (void)CloseHandle(static_cast<HANDLE>(native_handle_));
#else
    (void)std::fclose(static_cast<FILE*>(native_handle_));
#endif
    native_handle_ = nullptr;
}

} // namespace vanta::platform
