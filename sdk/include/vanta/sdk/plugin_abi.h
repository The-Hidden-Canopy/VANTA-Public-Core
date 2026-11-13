#ifndef VANTA_SDK_PLUGIN_ABI_H
#define VANTA_SDK_PLUGIN_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VANTA_PLUGIN_ABI_VERSION 1u
#define VANTA_PLUGIN_QUERY_ABI_V1_SYMBOL "vanta_plugin_query_abi_v1"
#define VANTA_PLUGIN_CREATE_ABI_V1_SYMBOL "vanta_plugin_create_abi_v1"
#define VANTA_PLUGIN_DESTROY_ABI_V1_SYMBOL "vanta_plugin_destroy_abi_v1"
#define VANTA_PLUGIN_KIND_IMPORTER (1u << 0u)
#define VANTA_PLUGIN_KIND_SENSOR (1u << 1u)
#define VANTA_PLUGIN_KIND_INFERENCE_BACKEND (1u << 2u)
#define VANTA_PLUGIN_KIND_TOOL (1u << 3u)
#define VANTA_PLUGIN_KIND_GAME_MODULE (1u << 4u)
#define VANTA_PLUGIN_KIND_BUILD_COOK (1u << 5u)
#define VANTA_PLUGIN_KNOWN_KIND_MASK \
    (VANTA_PLUGIN_KIND_IMPORTER | VANTA_PLUGIN_KIND_SENSOR | VANTA_PLUGIN_KIND_INFERENCE_BACKEND | \
     VANTA_PLUGIN_KIND_TOOL | VANTA_PLUGIN_KIND_GAME_MODULE | VANTA_PLUGIN_KIND_BUILD_COOK)

typedef struct vanta_plugin_api_version {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
} vanta_plugin_api_version;

// This record is intentionally limited to fixed-width integers and
// NUL-terminated plugin-owned text. The size prefix is the only extension
// mechanism; a host must not read fields beyond the advertised prefix.
typedef struct vanta_plugin_descriptor_v1 {
    uint32_t struct_size;
    vanta_plugin_api_version api_version;
    uint32_t abi_version;
    const char* name;
    const char* version;
    uint32_t kind_mask;
} vanta_plugin_descriptor_v1;

typedef const vanta_plugin_descriptor_v1* (*vanta_plugin_query_abi_v1_fn)(void);
typedef void* (*vanta_plugin_create_abi_v1_fn)(void);
typedef void (*vanta_plugin_destroy_abi_v1_fn)(void* state);

#ifdef __cplusplus
}
#endif

#endif
