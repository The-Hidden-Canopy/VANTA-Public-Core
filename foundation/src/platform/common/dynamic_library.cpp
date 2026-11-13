#include "vanta/platform/dynamic_library.hpp"

#include <string>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace vanta::platform {

namespace {

#if !defined(_WIN32)
[[nodiscard]] Result failure(std::string message) {
    return {ErrorCode::unavailable, std::move(message)};
}
#endif

} // namespace

DynamicLibrary::~DynamicLibrary() { close(); }

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : native_handle_(std::exchange(other.native_handle_, nullptr)) {}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    if (this != &other) {
        close();
        native_handle_ = std::exchange(other.native_handle_, nullptr);
    }
    return *this;
}

ResultValue<DynamicLibrary> DynamicLibrary::open(const std::filesystem::path& path) {
    if (path.empty()) return {{ErrorCode::invalid_argument, "dynamic library path must not be empty"}, {}};
#if defined(_WIN32)
    // Never resolve a requested DLL through the current directory or ambient
    // PATH. Bare names are accepted only from System32; an explicit plugin
    // path may resolve its colocated dependencies, then falls back to System32.
    DWORD search_flags = LOAD_LIBRARY_SEARCH_SYSTEM32;
    if (path.has_parent_path()) search_flags |= LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR;
    HMODULE library = LoadLibraryExW(path.c_str(), nullptr, search_flags);
    if (library == nullptr) {
        return {{ErrorCode::unavailable, "LoadLibraryExW with restricted search failed with error " +
                                             std::to_string(GetLastError())}, {}};
    }
    return {{}, DynamicLibrary(library)};
#else
    void* library = dlopen(path.string().c_str(), RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) {
        // dlerror() clears its state on read, so capture it exactly once.
        const char* const detail = dlerror();
        return {failure(detail == nullptr ? "dlopen failed" : detail), {}};
    }
    return {{}, DynamicLibrary(library)};
#endif
}

void* DynamicLibrary::symbol(std::string_view name) const noexcept {
    if (!valid() || name.empty()) return nullptr;
    const std::string symbol_name(name);
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(native_handle_), symbol_name.c_str()));
#else
    return dlsym(native_handle_, symbol_name.c_str());
#endif
}

void DynamicLibrary::close() noexcept {
    if (!valid()) return;
#if defined(_WIN32)
    (void)FreeLibrary(static_cast<HMODULE>(native_handle_));
#else
    (void)dlclose(native_handle_);
#endif
    native_handle_ = nullptr;
}

} // namespace vanta::platform
