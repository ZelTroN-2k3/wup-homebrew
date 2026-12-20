#pragma once
#include <stdint.h>
typedef struct { const char *name; uint32_t off, comp_len, raw_len; } dn1_entry_t;
#define DN1_BUNDLE_COUNT 56
extern const dn1_entry_t dn1_entries[DN1_BUNDLE_COUNT];
extern const uint8_t dn1_blob[];
