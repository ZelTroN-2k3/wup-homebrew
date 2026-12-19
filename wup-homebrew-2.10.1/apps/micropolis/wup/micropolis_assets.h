#pragma once
#include <stdint.h>

#define MP_NUM_TILES   960
#define MP_SFX_RATE    11025
#define MP_NUM_SNROS   8
#define MP_NUM_SFX     22
#define MP_NUM_SPRITES 61

typedef struct {
    uint8_t  type;
    uint8_t  frame;
    uint8_t  w;
    uint8_t  h;
    uint32_t off;
} mp_sprite_t;

typedef struct {
    int         id;
    const char *title;
    const char *desc;
    uint32_t    off;
    uint32_t    comp_len;
    uint32_t    raw_len;
} mp_snro_t;

typedef struct {
    const char *name;
    uint32_t    off;
    uint32_t    len;
} mp_sfx_t;

extern const uint16_t    mp_pal565[16];
extern const uint8_t     mp_tiles_4bpp[MP_NUM_TILES][128];
extern const uint16_t    mp_tile_avg565[MP_NUM_TILES];
extern const mp_sprite_t mp_sprites[MP_NUM_SPRITES];
extern const uint8_t     mp_sprite_pix[];
extern const mp_snro_t   mp_snros[MP_NUM_SNROS];
extern const uint8_t     mp_snro_blob[];
extern const mp_sfx_t    mp_sfx_table[MP_NUM_SFX];
extern const uint8_t     mp_sfx_blob[];
extern const uint32_t    mp_sfx_comp_len;
extern const uint32_t    mp_sfx_raw_len;
