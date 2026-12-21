#pragma once
#include <stdint.h>
typedef struct {
    const char *filename;
    const unsigned char *comp_data;
    uint32_t comp_size;
    uint32_t raw_size;
    uint32_t crc32;
} bundled_core_t;
extern const bundled_core_t BUNDLED_CORES[];
extern const int BUNDLED_CORE_COUNT;
