#include "vanta/package/blob_store.hpp"

#include <atomic>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "vanta/core/sha256.hpp"

namespace vanta::package {

namespace {

std::atomic<std::uint64_t> g_temporary_blob_id{0};

[[nodiscard]] bool valid_digest(std::string_view value) noexcept { return core::is_sha256_hex(value); }

#if defined(_WIN32)
enum class NativePathKind : std::uint8_t {
    missing,
    regular,
    directory,
    other,
};

[[nodiscard]] bool inspect_native_windows(const std::filesystem::path& path, NativePathKind& kind,
                                          std::string& diagnostic);
[[nodiscard]] std::optional<std::vector<std::byte>> read_native_windows(const std::filesystem::path& path,
                                                                          std::size_t max_bytes,
                                                                          std::string& diagnostic);
#endif

[[nodiscard]] std::optional<std::vector<std::byte>> read_bounded(const std::filesystem::path& path,
                                                                   std::size_t max_bytes,
                                                                   std::string& diagnostic) {
#if defined(_WIN32)
    std::string native_diagnostic;
    if (const auto native = read_native_windows(path, max_bytes, native_diagnostic); native.has_value()) {
        return native;
    }
#endif
    std::error_code status_error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(path, status_error);
    if (status_error || status.type() != std::filesystem::file_type::regular) {
        diagnostic = "content blob is not a regular file: " + path.string();
        return std::nullopt;
    }
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        diagnostic = "content blob could not be opened: " + path.string();
        return std::nullopt;
    }
    const std::streampos end = input.tellg();
    if (end < 0 || static_cast<std::uintmax_t>(end) > max_bytes ||
        static_cast<std::uintmax_t>(end) > std::numeric_limits<std::size_t>::max()) {
        diagnostic = "content blob exceeds its bounded read limit: " + path.string();
        return std::nullopt;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(end));
    input.seekg(0, std::ios::beg);
    if (!bytes.empty()) input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input && !bytes.empty()) {
        diagnostic = "content blob could not be read: " + path.string();
        return std::nullopt;
    }
    return bytes;
}

#if defined(_WIN32)
[[nodiscard]] bool write_native_windows(const std::filesystem::path& path, std::span<const std::byte> bytes,
                                         std::string& diagnostic);
#endif

[[nodiscard]] bool write_exact(const std::filesystem::path& path, std::span<const std::byte> bytes,
                               std::string& diagnostic) {
#if defined(_WIN32)
    std::string native_error;
    if (write_native_windows(path, bytes, native_error)) return true;
#endif
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
#if defined(_WIN32)
        diagnostic = "content blob could not be opened for writing: " + path.string() + "; native: " + native_error;
#else
        diagnostic = "content blob could not be opened for writing: " + path.string();
#endif
        return false;
    }
    if (!bytes.empty()) output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) {
#if defined(_WIN32)
        diagnostic = "content blob could not be written: " + path.string() + "; native: " + native_error;
#else
        diagnostic = "content blob could not be written: " + path.string();
#endif
        return false;
    }
    return true;
}

#if defined(_WIN32)
[[nodiscard]] std::wstring extended_path(const std::filesystem::path& path) {
    std::wstring value = path.wstring();
    std::replace(value.begin(), value.end(), L'/', L'\\');
    if (value.rfind(L"\\\\?\\", 0U) == 0U) return value;
    if (value.rfind(L"\\\\", 0U) == 0U) return std::wstring(L"\\\\?\\UNC\\") + value.substr(2U);
    if (value.size() >= 2U && value[1] == L':') return std::wstring(L"\\\\?\\") + value;
    return value;
}

[[nodiscard]] std::string win32_error(DWORD code) {
    return code == ERROR_SUCCESS ? "Windows operation failed without an error code"
                                 : std::system_category().message(static_cast<int>(code));
}

[[nodiscard]] bool inspect_native_windows(const std::filesystem::path& path, NativePathKind& kind,
                                          std::string& diagnostic) {
    const DWORD attributes = GetFileAttributesW(extended_path(path).c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
            kind = NativePathKind::missing;
            diagnostic.clear();
            return true;
        }
        diagnostic = "GetFileAttributesW: " + win32_error(code);
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        kind = NativePathKind::other;
    } else if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        kind = NativePathKind::directory;
    } else {
        kind = NativePathKind::regular;
    }
    diagnostic.clear();
    return true;
}

[[nodiscard]] std::optional<std::vector<std::byte>> read_native_windows(const std::filesystem::path& path,
                                                                          std::size_t max_bytes,
                                                                          std::string& diagnostic) {
    const HANDLE handle = CreateFileW(extended_path(path).c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        diagnostic = "CreateFileW: " + win32_error(GetLastError());
        return std::nullopt;
    }
    LARGE_INTEGER size{};
    if (GetFileSizeEx(handle, &size) == FALSE || size.QuadPart < 0) {
        diagnostic = "GetFileSizeEx: " + win32_error(GetLastError());
        (void)CloseHandle(handle);
        return std::nullopt;
    }
    const auto unsigned_size = static_cast<std::uint64_t>(size.QuadPart);
    if (unsigned_size > max_bytes || unsigned_size > std::numeric_limits<std::size_t>::max()) {
        diagnostic = "content blob exceeds its bounded read limit: " + path.string();
        (void)CloseHandle(handle);
        return std::nullopt;
    }

    std::vector<std::byte> bytes(static_cast<std::size_t>(unsigned_size));
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
            bytes.size() - offset, static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD read = 0U;
        if (ReadFile(handle, bytes.data() + offset, requested, &read, nullptr) == FALSE || read != requested) {
            diagnostic = "ReadFile: " + win32_error(GetLastError());
            (void)CloseHandle(handle);
            return std::nullopt;
        }
        offset += static_cast<std::size_t>(read);
    }
    (void)CloseHandle(handle);
    diagnostic.clear();
    return bytes;
}

[[nodiscard]] bool write_native_windows(const std::filesystem::path& path, std::span<const std::byte> bytes,
                                         std::string& diagnostic) {
    const std::wstring name = extended_path(path);
    const HANDLE handle = CreateFileW(name.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        diagnostic = "CreateFileW: " + win32_error(GetLastError());
        return false;
    }

    std::size_t offset = 0U;
    while (offset < bytes.size()) {
        const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
            bytes.size() - offset, static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD written = 0U;
        if (WriteFile(handle, bytes.data() + offset, requested, &written, nullptr) == FALSE || written != requested) {
            diagnostic = "WriteFile: " + win32_error(GetLastError());
            (void)CloseHandle(handle);
            return false;
        }
        offset += static_cast<std::size_t>(written);
    }
    if (FlushFileBuffers(handle) == FALSE) {
        diagnostic = "FlushFileBuffers: " + win32_error(GetLastError());
        (void)CloseHandle(handle);
        return false;
    }
    if (CloseHandle(handle) == FALSE) {
        diagnostic = "CloseHandle: " + win32_error(GetLastError());
        return false;
    }
    return true;
}

[[nodiscard]] bool publish_native_windows(const std::filesystem::path& temporary,
                                          const std::filesystem::path& destination,
                                          std::string& diagnostic) {
    const std::wstring temporary_name = extended_path(temporary);
    const std::wstring destination_name = extended_path(destination);
    if (MoveFileExW(temporary_name.c_str(), destination_name.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE) {
        return true;
    }
    const DWORD code = GetLastError();
    diagnostic = "MoveFileExW (" + std::to_string(code) + "): " + win32_error(code);
    return false;
}
#endif

} // namespace

BlobStore::BlobStore(BlobStoreOptions options) : options_(std::move(options)) {}

std::filesystem::path BlobStore::path_for(std::string_view sha256) const {
    if (!valid_digest(sha256) || options_.root.empty()) return {};
    return options_.root / "blobs" / "sha256" / std::string(sha256);
}

bool BlobStore::contains(std::string_view sha256) const noexcept {
    const std::filesystem::path path = path_for(sha256);
    if (path.empty()) return false;
    std::error_code error;
    return std::filesystem::symlink_status(path, error).type() == std::filesystem::file_type::regular && !error;
}

std::optional<std::vector<std::byte>> BlobStore::read(std::string_view sha256, std::string& diagnostic) const {
    diagnostic.clear();
    const std::filesystem::path path = path_for(sha256);
    if (path.empty()) {
        diagnostic = "content blob digest is not canonical lowercase SHA-256";
        return std::nullopt;
    }
    const auto bytes = read_bounded(path, options_.max_blob_bytes, diagnostic);
    if (!bytes.has_value()) return std::nullopt;
    if (core::sha256_hex(*bytes) != sha256) {
        diagnostic = "content blob digest does not match its path: " + path.string();
        return std::nullopt;
    }
    return bytes;
}

BlobWriteResult BlobStore::put(std::span<const std::byte> bytes) const {
    BlobWriteResult result{};
    if (options_.root.empty() || options_.max_blob_bytes == 0U || bytes.size() > options_.max_blob_bytes) {
        result.diagnostic = "content blob root or bounded size is invalid";
        return result;
    }
    result.sha256 = core::sha256_hex(bytes);
    result.bytes = static_cast<std::uint64_t>(bytes.size());
    const std::filesystem::path destination = path_for(result.sha256);
    const std::filesystem::path directory = destination.parent_path();
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        result.diagnostic = "content blob directory could not be created: " + error.message();
        return result;
    }

    const std::filesystem::file_status destination_status = std::filesystem::symlink_status(destination, error);
    std::filesystem::file_status effective_destination_status = destination_status;
#if defined(_WIN32)
    if (error) {
        NativePathKind native_kind{};
        std::string native_diagnostic;
        if (inspect_native_windows(destination, native_kind, native_diagnostic)) {
            switch (native_kind) {
            case NativePathKind::missing:
                effective_destination_status = std::filesystem::file_status(std::filesystem::file_type::not_found);
                error.clear();
                break;
            case NativePathKind::regular:
                effective_destination_status = std::filesystem::file_status(std::filesystem::file_type::regular);
                error.clear();
                break;
            case NativePathKind::directory:
                effective_destination_status = std::filesystem::file_status(std::filesystem::file_type::directory);
                error.clear();
                break;
            case NativePathKind::other:
                effective_destination_status = std::filesystem::file_status(std::filesystem::file_type::unknown);
                error.clear();
                break;
            }
        }
    }
#endif
    const bool destination_missing = effective_destination_status.type() == std::filesystem::file_type::not_found ||
                                     effective_destination_status.type() == std::filesystem::file_type::none;
    if (error && !destination_missing) {
        result.diagnostic = "content blob destination could not be inspected: " + error.message();
        return result;
    }
    if (!destination_missing && effective_destination_status.type() != std::filesystem::file_type::regular) {
        result.diagnostic = "immutable content blob path is not a regular file";
        return result;
    }
    if (!destination_missing) {
        std::string existing_error;
        const auto existing = read_bounded(destination, options_.max_blob_bytes, existing_error);
        if (!existing.has_value()) {
            result.diagnostic = "immutable content blob path is occupied by invalid bytes: " + existing_error;
            return result;
        }
        if (existing->size() != bytes.size() ||
            !std::equal(existing->begin(), existing->end(), bytes.begin(), bytes.end())) {
            result.diagnostic = "immutable content blob path contains different bytes";
            return result;
        }
        result.already_present = true;
        return result;
    }
    const std::uint64_t temporary_id = g_temporary_blob_id.fetch_add(1U, std::memory_order_relaxed);
    const std::filesystem::path temporary = directory / (result.sha256 + ".tmp-" + std::to_string(temporary_id));
    if (!write_exact(temporary, bytes, result.diagnostic)) {
        std::filesystem::remove(temporary, error);
        return result;
    }
#if defined(_WIN32)
    // The affected MSVC/filesystem combination can report a successful
    // operation while failing to publish this immutable blob through the
    // standard-library rename wrapper. Use the native write-through move first
    // so this boundary has a direct Win32 result and never mistakes a stale
    // error category for a successful publication.
    std::string native_error;
    if (publish_native_windows(temporary, destination, native_error)) {
        result.stored = true;
        return result;
    }
#endif
    std::filesystem::rename(temporary, destination, error);
    if (!error) {
        result.stored = true;
        return result;
    }
    const std::error_code rename_error = error;

    // A concurrent writer may have published the same digest between the
    // destination probe and rename. Revalidate that race without replacing it.
    std::filesystem::remove(temporary, error);
    std::string existing_error;
    const auto existing = read_bounded(destination, options_.max_blob_bytes, existing_error);
    if (existing.has_value() && existing->size() == bytes.size() &&
        std::equal(existing->begin(), existing->end(), bytes.begin(), bytes.end())) {
        result.already_present = true;
        return result;
    }
#if defined(_WIN32)
    result.diagnostic = "content blob could not be published atomically: " + native_error +
                       "; std::filesystem::rename (" + std::to_string(rename_error.value()) + "): " + rename_error.message() +
                       "; temporary=" + temporary.string() + "; destination=" + destination.string();
#else
    result.diagnostic = "content blob could not be published atomically: " + rename_error.message();
#endif
    return result;
}

} // namespace vanta::package
