#ifndef VANTA_LANGUAGE_VALUE_H
#define VANTA_LANGUAGE_VALUE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct vanta_language_entity_id_v1 {
    uint32_t index;
    uint32_t generation;
} vanta_language_entity_id_v1;

typedef struct vanta_language_vec3_v1 {
    float x;
    float y;
    float z;
} vanta_language_vec3_v1;

typedef struct vanta_language_string_v1 {
    const char* ptr;
    uint64_t length;
} vanta_language_string_v1;

#ifdef __cplusplus
}
#endif

#endif
