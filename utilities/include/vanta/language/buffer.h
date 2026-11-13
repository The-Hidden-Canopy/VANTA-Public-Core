#ifndef VANTA_LANGUAGE_BUFFER_H
#define VANTA_LANGUAGE_BUFFER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vanta_language_buffer_metadata_v1 {
    uint32_t struct_size;
    uint32_t schema_version;
    uint64_t lease_generation;
    uint64_t byte_length;
    uint32_t stride;
    uint32_t alignment;
    uint32_t format;
    uint32_t read_only;
} vanta_language_buffer_metadata_v1;

#ifdef __cplusplus
}
#endif

#endif
