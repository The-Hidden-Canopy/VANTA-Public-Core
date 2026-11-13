#include "vanta/sdk/plugin_abi.h"
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// Local contract conformance host; it is not an application host or sandbox.
class Library {
public:
    explicit Library(const char* path) {
#ifdef _WIN32
        handle_ = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
#else
        handle_ = dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
        if (!handle_) throw std::runtime_error("plugin load failed");
    }
    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    template<class T> T symbol(const char* name) {
#ifdef _WIN32
        auto result = GetProcAddress(handle_, name);
#else
        auto result = dlsym(handle_, name);
#endif
        if (!result) throw std::runtime_error("plugin symbol missing");
        return reinterpret_cast<T>(result);
    }
private:
#ifdef _WIN32
    HMODULE handle_{};
#else
    void* handle_{};
#endif
};

static bool compatible(const vanta_plugin_descriptor_v1* d, uint32_t version) {
    return d && d->struct_size >= sizeof(*d) && d->abi_version == version &&
        d->api_version.major == 0 && d->api_version.minor == 1 &&
        d->kind_mask && !(d->kind_mask & ~VANTA_PLUGIN_KNOWN_KIND_MASK);
}

int main(int argc, char** argv) {
    try {
        if (argc != 2) return 2;
        for (int reload = 0; reload < 3; ++reload) {
            Library library(argv[1]);
            const auto query = library.symbol<vanta_plugin_query_abi_v1_fn>(VANTA_PLUGIN_QUERY_ABI_V1_SYMBOL);
            const auto create = library.symbol<vanta_plugin_create_abi_v1_fn>(VANTA_PLUGIN_CREATE_ABI_V1_SYMBOL);
            const auto destroy = library.symbol<vanta_plugin_destroy_abi_v1_fn>(VANTA_PLUGIN_DESTROY_ABI_V1_SYMBOL);
            auto descriptor = query();
            if (!compatible(descriptor, VANTA_PLUGIN_ABI_VERSION) || compatible(descriptor, 99)) return 3;
            auto truncated = *descriptor;
            truncated.struct_size = 1;
            if (compatible(&truncated, VANTA_PLUGIN_ABI_VERSION)) return 4;
            void* state = create();
            if (!state) return 5;
            destroy(state); // Plugin allocator frees its state before library unload.
        }
        std::cout << "external C plugin create/destroy/unload/reload passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
