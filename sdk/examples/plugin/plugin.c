#include <stdlib.h>
#include "vanta/sdk/plugin_abi.h"
#include "vanta/sdk/plugin_services.h"

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

static const vanta_plugin_descriptor_v1 descriptor = {
    sizeof(vanta_plugin_descriptor_v1), {0, 1, 0}, VANTA_PLUGIN_ABI_VERSION,
    "external-tool", "0.1.0", VANTA_PLUGIN_KIND_TOOL
};

EXPORT const vanta_plugin_descriptor_v1* vanta_plugin_query_abi_v1(void) { return &descriptor; }
EXPORT void* vanta_plugin_create_abi_v1(void) { return calloc(1, sizeof(int)); }
EXPORT void vanta_plugin_destroy_abi_v1(void* state) { free(state); }
