/* wup_vfs.c: Direct LittleFS 16 KB-block BPAK virtual filesystem for Blake Stone (.BS1).
 * Serves all 10 .BS1 data files directly from bs1data.pak with zero flash extraction,
 * and transparently forwards saves/config (/save/bstone/) to real LittleFS stdio. */
#define WUP_VFS_NO_MACROS
#include "wup_vfs.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"

#define BPAK_BLOCK_MAX   16384u
#define BPAK_CACHE_SLOTS 2
#define BPAK_MAX_FILES   16
#define BPAK_MAX_HANDLES 6
#define BPAK_MAGIC_HANDLE 0x4250414Bu

typedef struct {
    char     name[16];
    uint32_t raw_size;
    uint32_t first_block;
    uint32_t num_blocks;
    uint32_t pad;
} bpak_file_t;

typedef struct {
    uint32_t offset;
    uint32_t comp_size_flags;
} bpak_block_t;

typedef struct {
    uint32_t magic;
    int      used;
    int      file_idx;
    uint32_t pos;
} bpak_handle_t;

static int           pak_open = 0;
static lfs_file_t    pak_lf;
static struct lfs_file_config pak_lcfg;
static uint8_t       pak_lbuf[256] __attribute__((aligned(4)));
static uint32_t      pak_num_files = 0;
static uint32_t      pak_block_size = 0;
static uint32_t      pak_total_blocks = 0;
static bpak_file_t   pak_files[BPAK_MAX_FILES];
static bpak_block_t *pak_blocks = NULL;
static int           vswap_idx = -1;

static uint8_t       blk_cache[BPAK_CACHE_SLOTS][BPAK_BLOCK_MAX];
static int           blk_slot_id[BPAK_CACHE_SLOTS];
static uint32_t      blk_slot_lru[BPAK_CACHE_SLOTS];
static uint32_t      blk_lru_clock = 1;
static uint8_t       blk_comp[BPAK_BLOCK_MAX];
static bpak_handle_t handles[BPAK_MAX_HANDLES];
static int           vfs_sem = -1;

static void vfs_lock(void)   { if (vfs_sem > 0) wup_sem_wait(vfs_sem, -1); }
static void vfs_unlock(void) { if (vfs_sem > 0) wup_sem_signal(vfs_sem); }

static const char *base_name(const char *path) {
    const char *s = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') s = p + 1;
    }
    return s;
}

static int find_pak_file(const char *path) {
    if (!pak_open || !path) return -1;
    /* Do not intercept /save/ paths (e.g. config.bs1, savegam*.bs1) */
    if (strncmp(path, "/save/", 6) == 0) return -1;
    const char *bn = base_name(path);
    char low[20];
    size_t n = strlen(bn);
    if (n == 0 || n >= sizeof(low)) return -1;
    for (size_t i = 0; i <= n; i++) low[i] = (char)tolower((unsigned char)bn[i]);
    for (uint32_t i = 0; i < pak_num_files; i++) {
        if (strcmp(low, pak_files[i].name) == 0) return (int)i;
    }
    return -1;
}

static int is_bpak_handle(FILE *stream) {
    uintptr_t p = (uintptr_t)stream;
    uintptr_t lo = (uintptr_t)&handles[0];
    uintptr_t hi = (uintptr_t)&handles[BPAK_MAX_HANDLES];
    return (p >= lo && p < hi);
}

static const uint8_t *load_block_locked(uint32_t global_blk, uint32_t raw_len) {
    if (global_blk >= pak_total_blocks) return NULL;
    for (int i = 0; i < BPAK_CACHE_SLOTS; i++) {
        if (blk_slot_id[i] == (int)global_blk) {
            blk_slot_lru[i] = blk_lru_clock++;
            return blk_cache[i];
        }
    }
    int victim = 0;
    uint32_t oldest = blk_slot_lru[0];
    for (int i = 1; i < BPAK_CACHE_SLOTS; i++) {
        if (blk_slot_id[i] < 0) { victim = i; break; }
        if (blk_slot_lru[i] < oldest) { oldest = blk_slot_lru[i]; victim = i; }
    }
    const bpak_block_t *b = &pak_blocks[global_blk];
    uint32_t stored = b->comp_size_flags & 0x7FFFFFFFu;
    uint32_t is_comp = (b->comp_size_flags >> 31) & 1u;

    if (lfs_file_seek(&fs_lfs, &pak_lf, (lfs_soff_t)b->offset, LFS_SEEK_SET) < 0)
        return NULL;

    if (is_comp) {
        if (stored > sizeof(blk_comp) ||
            lfs_file_read(&fs_lfs, &pak_lf, blk_comp, stored) != (lfs_ssize_t)stored)
            return NULL;
        unsigned out_len = raw_len;
        if (wup_inflate(blk_cache[victim], &out_len, blk_comp, stored) != 0)
            return NULL;
    } else {
        if (stored > BPAK_BLOCK_MAX ||
            lfs_file_read(&fs_lfs, &pak_lf, blk_cache[victim], stored) != (lfs_ssize_t)stored)
            return NULL;
    }
    blk_slot_id[victim] = (int)global_blk;
    blk_slot_lru[victim] = blk_lru_clock++;
    return blk_cache[victim];
}

static size_t read_pak_file_locked(int idx, uint32_t offset, void *dst, size_t len) {
    if (idx < 0 || (uint32_t)idx >= pak_num_files) return 0;
    const bpak_file_t *fe = &pak_files[idx];
    if (offset >= fe->raw_size) return 0;
    if (offset + len > fe->raw_size) len = fe->raw_size - offset;

    uint8_t *out = (uint8_t *)dst;
    size_t done = 0;
    uint32_t pos = offset;
    while (done < len) {
        uint32_t lblk = pos / pak_block_size;
        uint32_t boff = pos % pak_block_size;
        uint32_t b_raw = fe->raw_size - lblk * pak_block_size;
        if (b_raw > pak_block_size) b_raw = pak_block_size;
        const uint8_t *cb = load_block_locked(fe->first_block + lblk, b_raw);
        if (!cb) break;
        uint32_t take = b_raw - boff;
        if (take > len - done) take = (uint32_t)(len - done);
        memcpy(out + done, cb + boff, take);
        done += take;
        pos  += take;
    }
    return done;
}

int wup_vfs_init(const char *pak_path) {
    if (pak_open) return 0;
    memset(&pak_lcfg, 0, sizeof pak_lcfg);
    pak_lcfg.buffer = pak_lbuf;
    if (lfs_file_opencfg(&fs_lfs, &pak_lf, pak_path, LFS_O_RDONLY, &pak_lcfg) != 0)
        return -1;

    uint32_t hdr[4];
    if (lfs_file_read(&fs_lfs, &pak_lf, hdr, 16) != 16 || memcmp(&hdr[0], "BPAK", 4) != 0) {
        lfs_file_close(&fs_lfs, &pak_lf);
        return -2;
    }
    pak_num_files    = hdr[1];
    pak_block_size   = hdr[2];
    pak_total_blocks = hdr[3];
    if (pak_num_files == 0 || pak_num_files > BPAK_MAX_FILES ||
        pak_block_size > BPAK_BLOCK_MAX || pak_total_blocks == 0 || pak_total_blocks > 2048) {
        lfs_file_close(&fs_lfs, &pak_lf);
        return -3;
    }
    uint32_t fsz = pak_num_files * (uint32_t)sizeof(bpak_file_t);
    if (lfs_file_read(&fs_lfs, &pak_lf, pak_files, fsz) != (lfs_ssize_t)fsz) {
        lfs_file_close(&fs_lfs, &pak_lf);
        return -4;
    }
    uint32_t bsz = pak_total_blocks * (uint32_t)sizeof(bpak_block_t);
    pak_blocks = (bpak_block_t *)malloc(bsz);
    if (!pak_blocks || lfs_file_read(&fs_lfs, &pak_lf, pak_blocks, bsz) != (lfs_ssize_t)bsz) {
        free(pak_blocks); pak_blocks = NULL;
        lfs_file_close(&fs_lfs, &pak_lf);
        return -5;
    }
    for (int i = 0; i < BPAK_CACHE_SLOTS; i++) { blk_slot_id[i] = -1; blk_slot_lru[i] = 0; }
    memset(handles, 0, sizeof handles);
    vswap_idx = -1;
    for (uint32_t i = 0; i < pak_num_files; i++) {
        if (strcmp(pak_files[i].name, "vswap.bs1") == 0) vswap_idx = (int)i;
    }
    if (vfs_sem <= 0) vfs_sem = wup_sem_new(1, 1);
    pak_open = 1;
    return 0;
}

void wup_vfs_shutdown(void) {
    if (!pak_open) return;
    vfs_lock();
    lfs_file_close(&fs_lfs, &pak_lf);
    free(pak_blocks);
    pak_blocks = NULL;
    pak_open = 0;
    vfs_unlock();
}

size_t wup_vfs_vswap_size(void) {
    if (!pak_open || vswap_idx < 0) return 0;
    return pak_files[vswap_idx].raw_size;
}

size_t wup_vfs_read_vswap(uint32_t offset, void *dst, size_t len) {
    if (!pak_open || vswap_idx < 0 || !dst || len == 0) return 0;
    vfs_lock();
    size_t r = read_pak_file_locked(vswap_idx, offset, dst, len);
    vfs_unlock();
    return r;
}

FILE *wup_fopen(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
    if (mode[0] == 'r') {
        int idx = find_pak_file(path);
        if (idx >= 0) {
            vfs_lock();
            for (int i = 0; i < BPAK_MAX_HANDLES; i++) {
                if (!handles[i].used) {
                    handles[i].magic = BPAK_MAGIC_HANDLE;
                    handles[i].used = 1;
                    handles[i].file_idx = idx;
                    handles[i].pos = 0;
                    vfs_unlock();
                    return (FILE *)&handles[i];
                }
            }
            vfs_unlock();
            return NULL;
        }
    }
    return fopen(path, mode);
}

size_t wup_fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!stream || size == 0 || nmemb == 0) return 0;
    if (is_bpak_handle(stream)) {
        bpak_handle_t *h = (bpak_handle_t *)stream;
        vfs_lock();
        size_t want = size * nmemb;
        size_t got = read_pak_file_locked(h->file_idx, h->pos, ptr, want);
        h->pos += (uint32_t)got;
        vfs_unlock();
        return got / size;
    }
    return fread(ptr, size, nmemb, stream);
}

size_t wup_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!stream || is_bpak_handle(stream)) return 0;
    return fwrite(ptr, size, nmemb, stream);
}

int wup_fseek(FILE *stream, long offset, int whence) {
    if (!stream) return -1;
    if (is_bpak_handle(stream)) {
        bpak_handle_t *h = (bpak_handle_t *)stream;
        uint32_t sz = pak_files[h->file_idx].raw_size;
        int64_t np = 0;
        if (whence == SEEK_SET) np = offset;
        else if (whence == SEEK_CUR) np = (int64_t)h->pos + offset;
        else if (whence == SEEK_END) np = (int64_t)sz + offset;
        if (np < 0) np = 0;
        if (np > (int64_t)sz) np = (int64_t)sz;
        h->pos = (uint32_t)np;
        return 0;
    }
    return fseek(stream, offset, whence);
}

long wup_ftell(FILE *stream) {
    if (!stream) return -1;
    if (is_bpak_handle(stream)) {
        bpak_handle_t *h = (bpak_handle_t *)stream;
        return (long)h->pos;
    }
    return ftell(stream);
}

int wup_fclose(FILE *stream) {
    if (!stream) return 0;
    if (is_bpak_handle(stream)) {
        bpak_handle_t *h = (bpak_handle_t *)stream;
        vfs_lock();
        h->used = 0;
        vfs_unlock();
        return 0;
    }
    return fclose(stream);
}

int wup_fgetc(FILE *stream) {
    if (!stream) return EOF;
    if (is_bpak_handle(stream)) {
        unsigned char c = 0;
        if (wup_fread(&c, 1, 1, stream) != 1) return EOF;
        return (int)c;
    }
    return fgetc(stream);
}

int wup_feof(FILE *stream) {
    if (!stream) return 1;
    if (is_bpak_handle(stream)) {
        bpak_handle_t *h = (bpak_handle_t *)stream;
        return (h->pos >= pak_files[h->file_idx].raw_size) ? 1 : 0;
    }
    return feof(stream);
}

int wup_stat(const char *path, struct stat *st) {
    if (!path || !st) return -1;
    int idx = find_pak_file(path);
    if (idx >= 0) {
        memset(st, 0, sizeof(*st));
        st->st_size = (off_t)pak_files[idx].raw_size;
        st->st_mode = S_IFREG | 0444;
        return 0;
    }
    /* LittleFS stat check */
    struct lfs_info info;
    if (lfs_stat(&fs_lfs, path, &info) == 0) {
        memset(st, 0, sizeof(*st));
        st->st_size = (off_t)info.size;
        st->st_mode = (info.type == LFS_TYPE_DIR) ? (S_IFDIR | 0755) : (S_IFREG | 0644);
        return 0;
    }
    return -1;
}

int wup_remove(const char *path) {
    if (!path) return -1;
    if (find_pak_file(path) >= 0) return 0;
    return (lfs_remove(&fs_lfs, path) == 0) ? 0 : -1;
}
