/* w_file_stdc.c: Direct LittleFS 16 KB block-compressed DPAK reader for DOOM on Wii U GamePad.
 * Bypasses picolibc tinystdio (#undef __FAST_BUFIO byte-by-byte fread!) and calls
 * lfs_file_seek() + lfs_file_read() directly for full-speed 4 KB DMA flash reads. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "m_misc.h"
#include "w_file.h"
#include "z_zone.h"

#ifdef __WUP__
#include "wup.h"
#include "wup_doom.h"

#define DPAK_BLOCK_MAX   16384u
#define DPAK_CACHE_SLOTS 2

typedef struct {
    uint32_t offset;
    uint32_t comp_size_flags;
} dpak_block_t;

typedef struct {
    wad_file_t    wad;
    FILE         *fstream;
    lfs_file_t    lf;
    struct lfs_file_config lcfg;
    uint8_t       lbuf[256] __attribute__((aligned(4)));
    int           is_dpak;
    uint32_t      raw_size;
    uint32_t      block_size;
    uint32_t      num_blocks;
    dpak_block_t *blocks;
} stdc_wad_file_t;

static uint8_t  dpak_cache[DPAK_CACHE_SLOTS][DPAK_BLOCK_MAX];
static int      dpak_slot_blk[DPAK_CACHE_SLOTS];
static uint32_t dpak_slot_lru[DPAK_CACHE_SLOTS];
static uint32_t dpak_lru_clock = 1;
static uint8_t  dpak_comp[DPAK_BLOCK_MAX];

uint32_t wup_prof_fs_us   = 0;
uint32_t wup_prof_inf_us  = 0;
uint32_t wup_prof_wad_cnt = 0;

extern wad_file_class_t stdc_wad_file;

static const uint8_t *dpak_load_block(stdc_wad_file_t *sw, uint32_t blk) {
    if (blk >= sw->num_blocks) return NULL;
    for (int i = 0; i < DPAK_CACHE_SLOTS; i++) {
        if (dpak_slot_blk[i] == (int)blk) {
            dpak_slot_lru[i] = dpak_lru_clock++;
            return dpak_cache[i];
        }
    }
    uint32_t t0 = wup_us();
    wup_prof_wad_cnt++;

    int victim = 0;
    uint32_t oldest = dpak_slot_lru[0];
    for (int i = 1; i < DPAK_CACHE_SLOTS; i++) {
        if (dpak_slot_blk[i] < 0) { victim = i; break; }
        if (dpak_slot_lru[i] < oldest) { oldest = dpak_slot_lru[i]; victim = i; }
    }

    const dpak_block_t *b = &sw->blocks[blk];
    uint32_t stored = b->comp_size_flags & 0x7FFFFFFFu;
    uint32_t is_comp = (b->comp_size_flags >> 31) & 1u;
    uint32_t raw_len = sw->raw_size - blk * sw->block_size;
    if (raw_len > sw->block_size) raw_len = sw->block_size;

    if (lfs_file_seek(&fs_lfs, &sw->lf, (lfs_soff_t)b->offset, LFS_SEEK_SET) < 0)
        return NULL;

    if (is_comp) {
        if (stored > sizeof(dpak_comp) ||
            lfs_file_read(&fs_lfs, &sw->lf, dpak_comp, stored) != (lfs_ssize_t)stored)
            return NULL;
        uint32_t t1 = wup_us();
        wup_prof_fs_us += (t1 - t0);
        unsigned out_len = raw_len;
        if (wup_inflate(dpak_cache[victim], &out_len, dpak_comp, stored) != 0)
            return NULL;
        wup_prof_inf_us += (wup_us() - t1);
    } else {
        if (stored > DPAK_BLOCK_MAX ||
            lfs_file_read(&fs_lfs, &sw->lf, dpak_cache[victim], stored) != (lfs_ssize_t)stored)
            return NULL;
        wup_prof_fs_us += (wup_us() - t0);
    }
    dpak_slot_blk[victim] = (int)blk;
    dpak_slot_lru[victim] = dpak_lru_clock++;
    return dpak_cache[victim];
}

static wad_file_t *W_StdC_OpenFile(char *path) {
    const char *pak = wup_doom_pak_path();
    int use_pak = (pak && pak[0] &&
        (strstr(pak, ".pak") || strstr(pak, ".PAK")) &&
        (strcmp(path, pak) == 0 || strstr(path, ".pak") || strstr(path, ".PAK") ||
         strstr(path, "hexen.wad") || strstr(path, "HEXEN.WAD")));

    stdc_wad_file_t *result = (stdc_wad_file_t *)malloc(sizeof(stdc_wad_file_t));
    if (!result) return NULL;
    memset(result, 0, sizeof(*result));
    result->wad.file_class = &stdc_wad_file;
    result->wad.mapped = NULL;

    if (use_pak) {
        result->lcfg.buffer = result->lbuf;
        if (lfs_file_opencfg(&fs_lfs, &result->lf, pak, LFS_O_RDONLY, &result->lcfg) != 0) {
            free(result);
            return NULL;
        }
        uint32_t hdr[4];
        if (lfs_file_read(&fs_lfs, &result->lf, hdr, 16) != 16 || memcmp(&hdr[0], "DPAK", 4) != 0) {
            lfs_file_close(&fs_lfs, &result->lf);
            free(result);
            return NULL;
        }
        result->raw_size   = hdr[1];
        result->block_size = hdr[2];
        result->num_blocks = hdr[3];
        if (result->block_size > DPAK_BLOCK_MAX || result->num_blocks == 0 || result->num_blocks > 4096) {
            lfs_file_close(&fs_lfs, &result->lf);
            free(result);
            return NULL;
        }
        uint32_t tsz = result->num_blocks * (uint32_t)sizeof(dpak_block_t);
        result->blocks = (dpak_block_t *)malloc(tsz);
        if (!result->blocks ||
            lfs_file_read(&fs_lfs, &result->lf, result->blocks, tsz) != (lfs_ssize_t)tsz) {
            free(result->blocks);
            lfs_file_close(&fs_lfs, &result->lf);
            free(result);
            return NULL;
        }
        for (int i = 0; i < DPAK_CACHE_SLOTS; i++) {
            dpak_slot_blk[i] = -1;
            dpak_slot_lru[i] = 0;
        }
        result->is_dpak = 1;
        result->wad.length = result->raw_size;
    } else {
        FILE *fstream = fopen(path, "rb");
        if (!fstream) { free(result); return NULL; }
        result->fstream = fstream;
        result->wad.length = M_FileLength(fstream);
    }

    return &result->wad;
}

static void W_StdC_CloseFile(wad_file_t *wad) {
    stdc_wad_file_t *sw = (stdc_wad_file_t *)wad;
    if (sw->is_dpak) lfs_file_close(&fs_lfs, &sw->lf);
    else if (sw->fstream) fclose(sw->fstream);
    free(sw->blocks);
    free(sw);
}

size_t W_StdC_Read(wad_file_t *wad, unsigned int offset, void *buffer, size_t buffer_len) {
    stdc_wad_file_t *sw = (stdc_wad_file_t *)wad;
    if (!sw->is_dpak) {
        fseek(sw->fstream, (long)offset, SEEK_SET);
        return fread(buffer, 1, buffer_len, sw->fstream);
    }
    if (offset >= sw->raw_size) return 0;
    if (offset + buffer_len > sw->raw_size) buffer_len = sw->raw_size - offset;

    uint8_t *out = (uint8_t *)buffer;
    size_t done = 0;
    uint32_t pos = offset;
    while (done < buffer_len) {
        uint32_t blk  = pos / sw->block_size;
        uint32_t boff = pos % sw->block_size;
        uint32_t b_raw = sw->raw_size - blk * sw->block_size;
        if (b_raw > sw->block_size) b_raw = sw->block_size;
        const uint8_t *cblk = dpak_load_block(sw, blk);
        if (!cblk) break;
        uint32_t take = b_raw - boff;
        if (take > buffer_len - done) take = (uint32_t)(buffer_len - done);
        memcpy(out + done, cblk + boff, take);
        done += take;
        pos  += take;
    }
    return done;
}

wad_file_class_t stdc_wad_file = {
    W_StdC_OpenFile,
    W_StdC_CloseFile,
    W_StdC_Read,
};
#endif
