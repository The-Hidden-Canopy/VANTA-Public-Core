#ifndef VANTA_PUBLIC_SERVICES_H
#define VANTA_PUBLIC_SERVICES_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Standalone public ABI. Not binary-compatible with any private-engine ABI.
   Caller-owned byte buffers; trusted synchronous in-process callbacks only. */
#define VANTA_PUBLIC_SERVICES_ABI 1u
#define VANTA_PUBLIC_SERVICE_OK 0u
#define VANTA_PUBLIC_SERVICE_UNSUPPORTED 1u
#define VANTA_PUBLIC_SERVICE_INVALID 2u
#define VANTA_PUBLIC_SERVICE_CAPACITY 3u
#define VANTA_PUBLIC_SERVICE_FAILED 4u
typedef uint32_t (*vanta_public_invoke_fn)(void* user_data,
 uint64_t service_id, uint32_t method_id,
 const uint8_t* request, uint32_t request_size,
 uint8_t* response, uint32_t response_capacity, uint32_t* response_size);
typedef struct vanta_public_services_v1 {
 uint32_t struct_size;
 uint32_t abi_version;
 void* user_data;
 vanta_public_invoke_fn invoke;
} vanta_public_services_v1;
/* The application owns user_data and function lifetime. No retained authority,
   schema catalog, transport protocol, allocation transfer or hidden runtime. */
#ifdef __cplusplus
}
#endif
#endif
