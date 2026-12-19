/* file.c (Wii U GamePad libwup edition):
 *  - Transparently reads all 68 Tyrian 2.1 data files from a single 16 KB block-compressed
 *    tyrian21.pak archive (2.04 MB on flash, 16 KB RAM cache, 1 shared FILE*).
 *  - Stores user configuration and saved games in /save/tyrian_2000/. */
#include "file.h"
#include "opentyr.h"
#include "SDL.h"
#include "wup.h"
#include "wup_tyrian.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const char *customDataDirPath = NULL;

enum { ERRNUM_EOF = -1 };

/* ---------------- Block-Compressed TPAK Reader ---------------- */
#define TPAK_BLOCK_MAX 16384u

typedef struct {
    char name[28];
    uint32_t raw_size;
    uint32_t first_block;
    uint32_t num_blocks;
} tpak_entry_t;

typedef struct {
    uint32_t offset;
    uint32_t comp_size_flags; /* bit 31 = compressed, bits 0..30 = stored size */
} tpak_block_t;

static FILE *pak_fp = NULL;
static uint32_t pak_file_count = 0;
static uint32_t pak_block_size = TPAK_BLOCK_MAX;
static tpak_entry_t *pak_entries = NULL;
static tpak_block_t *pak_blocks = NULL;
static uint8_t pak_cache[TPAK_BLOCK_MAX];
static uint8_t pak_comp_buf[TPAK_BLOCK_MAX];
static int pak_cache_block = -1;
static int pak_ready = 0;

static int tpak_init(void) {
    if (pak_ready) return 1;
    const char *pp = wup_tyrian_pak_path();
    if (!pp || !pp[0]) return 0;
    pak_fp = fopen(pp, "rb");
    if (!pak_fp) return 0;

    uint32_t hdr[4];
    if (fread(hdr, 4, 4, pak_fp) != 4 || memcmp(&hdr[0], "TPAK", 4) != 0) {
        fclose(pak_fp); pak_fp = NULL;
        return 0;
    }
    pak_file_count = hdr[1];
    pak_block_size = hdr[2];
    uint32_t toc_offset = hdr[3];
    if (pak_file_count == 0 || pak_file_count > 256 || pak_block_size > TPAK_BLOCK_MAX) {
        fclose(pak_fp); pak_fp = NULL;
        return 0;
    }

    fseek(pak_fp, (long)toc_offset, SEEK_SET);
    pak_entries = (tpak_entry_t *)malloc(pak_file_count * sizeof(tpak_entry_t));
    if (!pak_entries || fread(pak_entries, sizeof(tpak_entry_t), pak_file_count, pak_fp) != pak_file_count) {
        free(pak_entries); pak_entries = NULL;
        fclose(pak_fp); pak_fp = NULL;
        return 0;
    }

    uint32_t total_blocks = 0;
    for (uint32_t i = 0; i < pak_file_count; i++) {
        uint32_t endb = pak_entries[i].first_block + pak_entries[i].num_blocks;
        if (endb > total_blocks) total_blocks = endb;
    }
    pak_blocks = (tpak_block_t *)malloc(total_blocks * sizeof(tpak_block_t));
    if (!pak_blocks || fread(pak_blocks, sizeof(tpak_block_t), total_blocks, pak_fp) != total_blocks) {
        free(pak_blocks); pak_blocks = NULL;
        free(pak_entries); pak_entries = NULL;
        fclose(pak_fp); pak_fp = NULL;
        return 0;
    }

    pak_cache_block = -1;
    pak_ready = 1;
    return 1;
}

static int tpak_find(const char *filename) {
    if (!tpak_init() || !filename) return -1;
    char lower[32];
    size_t n = strlen(filename);
    if (n >= sizeof lower) n = sizeof lower - 1;
    for (size_t i = 0; i < n; i++) lower[i] = (char)tolower((unsigned char)filename[i]);
    lower[n] = '\0';
    for (uint32_t i = 0; i < pak_file_count; i++) {
        if (strcmp(pak_entries[i].name, lower) == 0) return (int)i;
    }
    return -1;
}

static int tpak_load_block(int gblk, uint32_t expected_raw) {
    if (pak_cache_block == gblk) return 1;
    const tpak_block_t *b = &pak_blocks[gblk];
    uint32_t stored = b->comp_size_flags & 0x7FFFFFFFu;
    uint32_t is_comp = (b->comp_size_flags >> 31) & 1u;

    if (fseek(pak_fp, (long)b->offset, SEEK_SET) != 0) return 0;
    if (is_comp) {
        if (stored > sizeof(pak_comp_buf)) return 0;
        if (fread(pak_comp_buf, 1, stored, pak_fp) != stored) return 0;
        unsigned out_len = expected_raw;
        if (wup_inflate(pak_cache, &out_len, pak_comp_buf, stored) != 0) return 0;
    } else {
        if (stored > sizeof(pak_cache)) return 0;
        if (fread(pak_cache, 1, stored, pak_fp) != stored) return 0;
    }
    pak_cache_block = gblk;
    return 1;
}

/* ---------------- OpenTyrian File API ---------------- */
static File make_err_file(int err) {
    File f;
    f.f = NULL; f.errnum = err; f.error = true;
    f.pak_entry = -1; f.pak_pos = 0;
    return f;
}

bool findDataFiles(void) {
    return tpak_find("tyrian1.lvl") >= 0;
}

bool dataFileExists(const char *filename) {
    return tpak_find(filename) >= 0;
}

File dataFileOpen(const char *filename, const char *mode) {
    (void)mode;
    int idx = tpak_find(filename);
    if (idx < 0) return make_err_file(ENOENT);
    File f;
    f.f = NULL;
    f.errnum = 0;
    f.error = false;
    f.pak_entry = idx;
    f.pak_pos = 0;
    return f;
}

bool userFileExists(const char *filename) {
    File file = userFileOpen(filename, "rb");
    bool ok = !file.error;
    fileClose(&file);
    return ok;
}

File userFileOpen(const char *filename, const char *mode) {
    char path[256];
    snprintf(path, sizeof path, "%s/%s", wup_tyrian_savedir(), filename);
    errno = 0;
    FILE *fp = fopen(path, mode);
    File f;
    f.f = fp;
    f.errnum = fp ? 0 : errno;
    f.error = (fp == NULL);
    f.pak_entry = -1;
    f.pak_pos = 0;
    return f;
}

void fileSetPosition(File *file, long position) {
    if (file->error) return;
    if (file->pak_entry >= 0) {
        if (position < 0) { file->errnum = EINVAL; file->error = true; return; }
        file->pak_pos = (uint32_t)position;
        return;
    }
    errno = 0;
    if (fseek(file->f, position, SEEK_SET) == 0) return;
    file->errnum = errno;
    file->error = true;
}

long fileGetPosition(File *file) {
    if (file->error) return 0;
    if (file->pak_entry >= 0) return (long)file->pak_pos;
    errno = 0;
    long pos = ftell(file->f);
    if (pos >= 0) return pos;
    file->errnum = errno;
    file->error = true;
    return 0;
}

long fileGetLength(File *file) {
    if (file->error) return 0;
    if (file->pak_entry >= 0) return (long)pak_entries[file->pak_entry].raw_size;
    errno = 0;
    long pos = ftell(file->f);
    if (pos >= 0 && fseek(file->f, 0, SEEK_END) == 0) {
        long len = ftell(file->f);
        if (len >= 0 && fseek(file->f, pos, SEEK_SET) == 0) return len;
    }
    file->errnum = errno;
    file->error = true;
    return 0;
}

static size_t tpak_read(File *file, void *data, size_t size) {
    const tpak_entry_t *e = &pak_entries[file->pak_entry];
    if (file->pak_pos >= e->raw_size) return 0;
    uint32_t avail = e->raw_size - file->pak_pos;
    if (size > avail) size = avail;

    uint8_t *dst = (uint8_t *)data;
    size_t done = 0;
    while (done < size) {
        uint32_t lb = file->pak_pos / pak_block_size;
        uint32_t boff = file->pak_pos % pak_block_size;
        uint32_t b_raw = e->raw_size - lb * pak_block_size;
        if (b_raw > pak_block_size) b_raw = pak_block_size;

        if (!tpak_load_block((int)(e->first_block + lb), b_raw)) {
            file->errnum = EIO;
            file->error = true;
            return done;
        }
        uint32_t take = b_raw - boff;
        if (take > size - done) take = (uint32_t)(size - done);
        memcpy(dst + done, pak_cache + boff, take);
        done += take;
        file->pak_pos += take;
    }
    return done;
}

size_t fileReadAtMost(File *file, void *data, size_t size) {
    if (file->error) return 0;
    if (file->pak_entry >= 0) return tpak_read(file, data, size);
    errno = 0;
    size_t r = fread(data, 1, size, file->f);
    if (r == size) return r;
    file->errnum = errno;
    file->error = ferror(file->f) != 0;
    return r;
}

void fileReadExactly(File *file, void *data, size_t size) {
    if (file->error) { memset(data, 0, size); return; }
    size_t r = (file->pak_entry >= 0) ? tpak_read(file, data, size) : fread(data, 1, size, file->f);
    if (r == size) return;
    file->errnum = (file->errnum == 0) ? ERRNUM_EOF : file->errnum;
    file->error = true;
    memset((uint8_t *)data + r, 0, size - r);
}

void fileWrite(File *file, const void *data, size_t size) {
    if (file->error || file->pak_entry >= 0 || !file->f) return;
    errno = 0;
    size_t w = fwrite(data, 1, size, file->f);
    if (w == size) return;
    file->errnum = errno;
    file->error = true;
}

void fileFlush(File *file) {
    if (file->error || file->pak_entry >= 0 || !file->f) return;
    fflush(file->f);
}

void fileClose(File *file) {
    if (file->pak_entry >= 0) {
        file->pak_entry = -1;
        file->pak_pos = 0;
        return;
    }
    if (!file->f) return;
    fclose(file->f);
    file->f = NULL;
}

const char *fileGetError(File *file) {
    if (file->errnum == ERRNUM_EOF) return "Unexpected end of file";
    return file->errnum ? strerror(file->errnum) : (file->error ? "Unknown error" : "OK");
}
