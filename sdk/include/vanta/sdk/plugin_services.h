#ifndef VANTA_SDK_PLUGIN_SERVICES_H
#define VANTA_SDK_PLUGIN_SERVICES_H

// Public plugin service tables. Trusted local callbacks with caller-owned buffers.
#include <stdint.h>

#include "vanta/sdk/plugin_abi.h"

// Engine-side C++ binders are declared separately in plugin_services.hpp.
// This public header contains only the capability-specific C ABI tables.

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// Importer service (v1)
// ---------------------------------------------------------------------------

#define VANTA_PLUGIN_QUERY_IMPORTER_SERVICE_V1_SYMBOL "vanta_plugin_query_importer_service_v1"

typedef struct vanta_plugin_importer_service_v1 {
    uint32_t struct_size;
    // Describes the source formats this importer accepts as plugin-owned
    // NUL-terminated text written into text_out (truncation is a failure).
    int32_t (*describe_input)(void* state, char* text_out, uint32_t text_capacity, uint32_t* text_size);
    // Converts a bounded source byte buffer into application-owned product bytes.
    // The host supplies copied state; the plugin never sees a application state.
    int32_t (*import_bytes)(void* state, const uint8_t* source_bytes, uint32_t source_size,
                            uint8_t* product_bytes, uint32_t product_capacity, uint32_t* product_size);
} vanta_plugin_importer_service_v1;

typedef const vanta_plugin_importer_service_v1* (*vanta_plugin_query_importer_service_v1_fn)(void);

// ---------------------------------------------------------------------------
// Tool/panel service (v1)
// ---------------------------------------------------------------------------

#define VANTA_PLUGIN_QUERY_TOOL_SERVICE_V1_SYMBOL "vanta_plugin_query_tool_service_v1"

typedef struct vanta_plugin_tool_service_v1 {
    uint32_t struct_size;
    int32_t (*describe_panel)(void* state, char* text_out, uint32_t text_capacity, uint32_t* text_size);
    // Executes a bounded JSON request and writes a bounded JSON result. The
    // request is a copied snapshot; the result is proposed data, never a
    // direct mutation of engine authority.
    int32_t (*execute_command)(void* state, const uint8_t* request_bytes, uint32_t request_size,
                               uint8_t* result_bytes, uint32_t result_capacity, uint32_t* result_size);
} vanta_plugin_tool_service_v1;

typedef const vanta_plugin_tool_service_v1* (*vanta_plugin_query_tool_service_v1_fn)(void);

// ---------------------------------------------------------------------------
// Sensor service (v1)
// ---------------------------------------------------------------------------

#define VANTA_PLUGIN_QUERY_SENSOR_SERVICE_V1_SYMBOL "vanta_plugin_query_sensor_service_v1"

typedef struct vanta_plugin_sensor_service_v1 {
    uint32_t struct_size;
    int32_t (*describe)(void* state, char* text_out, uint32_t text_capacity, uint32_t* text_size);
    // Produces one bounded sample frame for a monotonically increasing sample
    // index. The host decides which samples become engine observations.
    int32_t (*sample)(void* state, uint64_t sample_index, double time_seconds, uint8_t* sample_bytes,
                      uint32_t sample_capacity, uint32_t* sample_size);
} vanta_plugin_sensor_service_v1;

typedef const vanta_plugin_sensor_service_v1* (*vanta_plugin_query_sensor_service_v1_fn)(void);

// ---------------------------------------------------------------------------
// Inference backend service (v1)
// ---------------------------------------------------------------------------

#define VANTA_PLUGIN_QUERY_INFERENCE_SERVICE_V1_SYMBOL "vanta_plugin_query_inference_service_v1"

typedef struct vanta_plugin_inference_service_v1 {
    uint32_t struct_size;
    // Loads a bounded model byte image and returns an opaque per-instance
    // model handle chosen by the plugin.
    int32_t (*load_model)(void* state, const uint8_t* model_bytes, uint32_t model_size, uint32_t* model_handle);
    int32_t (*run_inference)(void* state, uint32_t model_handle, const uint8_t* input_bytes, uint32_t input_size,
                             uint8_t* output_bytes, uint32_t output_capacity, uint32_t* output_size);
    int32_t (*unload_model)(void* state, uint32_t model_handle);
} vanta_plugin_inference_service_v1;

typedef const vanta_plugin_inference_service_v1* (*vanta_plugin_query_inference_service_v1_fn)(void);

// ---------------------------------------------------------------------------
// Build/cook service (v1)
// ---------------------------------------------------------------------------

#define VANTA_PLUGIN_QUERY_BUILD_COOK_SERVICE_V1_SYMBOL "vanta_plugin_query_build_cook_service_v1"

typedef struct vanta_plugin_build_cook_service_v1 {
    uint32_t struct_size;
    int32_t (*describe_target)(void* state, char* text_out, uint32_t text_capacity, uint32_t* text_size);
    // Cooks a bounded source product into bounded cooked product bytes. The
    // durable cooked format stays application-owned; this is a transform, not a
    // bypass of the cook pipeline authority.
    int32_t (*cook_bytes)(void* state, const uint8_t* source_bytes, uint32_t source_size,
                          uint8_t* cooked_bytes, uint32_t cooked_capacity, uint32_t* cooked_size);
    // Rejects a cooked byte image the plugin cannot vouch for.
    int32_t (*validate_cooked)(void* state, const uint8_t* cooked_bytes, uint32_t cooked_size);
} vanta_plugin_build_cook_service_v1;

typedef const vanta_plugin_build_cook_service_v1* (*vanta_plugin_query_build_cook_service_v1_fn)(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // VANTA_SDK_PLUGIN_SERVICES_H
