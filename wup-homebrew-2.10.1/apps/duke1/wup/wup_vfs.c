/* wup_vfs.c: In-memory compressed ROM VFS for Duke Nukem 1 Episode 1 Shareware (/rom/...).
 * Any /save/... path passes straight through to libwup's LittleFS <stdio.h>. */
#define WUP_VFS_IMPL
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "wup.h"
#include "dn1_bundle.h"

#define ROM_SLOTS 4

typedef struct {
    int      used;
    uint8_t *data;
    long     size;
    long     pos;
} rom_file_t;

static rom_file_t rom_slots[ROM_SLOTS];

static int is_rom_fp(FILE *f) {
    uintptr_t p = (uintptr_t)f;
    return (p >= (uintptr_t)&rom_slots[0] && p < (uintptr_t)&rom_slots[ROM_SLOTS]);
}

static int ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

int wup_vfs_has_rom(const char *name) {
    if (!name) return 0;
    const char *base = name;
    const char *sl = strrchr(name, '/');
    if (sl) base = sl + 1;
    for (int i = 0; i < DN1_BUNDLE_COUNT; i++) {
        if (ci_eq(dn1_entries[i].name, base)) return 1;
    }
    return 0;
}

FILE *wup_vfs_fopen(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
    if (strncmp(path, "/rom/", 5) == 0 && mode[0] == 'r') {
        const char *name = path + 5;
        int idx = -1;
        for (int i = 0; i < DN1_BUNDLE_COUNT; i++) {
            if (ci_eq(dn1_entries[i].name, name)) { idx = i; break; }
        }
        if (idx < 0) return NULL;
        int sl = -1;
        for (int i = 0; i < ROM_SLOTS; i++) {
            if (!rom_slots[i].used) { sl = i; break; }
        }
        if (sl < 0) return NULL;
        const dn1_entry_t *e = &dn1_entries[idx];
        uint8_t *buf = (uint8_t *)malloc(e->raw_len ? e->raw_len : 1);
        if (!buf) return NULL;
        unsigned out_len = e->raw_len;
        if (wup_inflate(buf, &out_len, dn1_blob + e->off, e->comp_len) != 0) {
            free(buf);
            return NULL;
        }
        rom_slots[sl].used = 1;
        rom_slots[sl].data = buf;
        rom_slots[sl].size = (long)out_len;
        rom_slots[sl].pos  = 0;
        return (FILE *)&rom_slots[sl];
    }
    return fopen(path, mode);
}

int wup_vfs_fclose(FILE *f) {
    if (!f) return EOF;
    if (is_rom_fp(f)) {
        rom_file_t *rf = (rom_file_t *)f;
        if (rf->data) { free(rf->data); rf->data = NULL; }
        rf->used = 0;
        return 0;
    }
    return fclose(f);
}

size_t wup_vfs_fread(void *ptr, size_t size, size_t nmemb, FILE *f) {
    if (!f || !ptr || !size || !nmemb) return 0;
    if (is_rom_fp(f)) {
        rom_file_t *rf = (rom_file_t *)f;
        long avail = rf->size - rf->pos;
        if (avail <= 0) return 0;
        size_t req = size * nmemb;
        size_t got = (req <= (size_t)avail) ? req : (size_t)avail;
        size_t items = got / size;
        size_t bytes = items * size;
        if (bytes > 0) {
            memcpy(ptr, rf->data + rf->pos, bytes);
            rf->pos += (long)bytes;
        }
        return items;
    }
    return fread(ptr, size, nmemb, f);
}

int wup_vfs_fgetc(FILE *f) {
    if (!f) return EOF;
    if (is_rom_fp(f)) {
        rom_file_t *rf = (rom_file_t *)f;
        if (rf->pos >= rf->size) return EOF;
        return (int)rf->data[rf->pos++];
    }
    return fgetc(f);
}

int wup_vfs_fseek(FILE *f, long offset, int whence) {
    if (!f) return -1;
    if (is_rom_fp(f)) {
        rom_file_t *rf = (rom_file_t *)f;
        long np = rf->pos;
        if (whence == SEEK_SET)      np = offset;
        else if (whence == SEEK_CUR) np = rf->pos + offset;
        else if (whence == SEEK_END) np = rf->size + offset;
        if (np < 0) np = 0;
        if (np > rf->size) np = rf->size;
        rf->pos = np;
        return 0;
    }
    return fseek(f, offset, whence);
}

long wup_vfs_ftell(FILE *f) {
    if (!f) return -1;
    if (is_rom_fp(f)) {
        return ((rom_file_t *)f)->pos;
    }
    return ftell(f);
}
