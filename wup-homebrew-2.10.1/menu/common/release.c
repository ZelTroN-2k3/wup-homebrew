/* release: see release.h. Parses either a JSON array of releases (GitHub /releases or releases.json)
 * or a single release object (GitHub /releases/latest or latest.json) with jsmn. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "fs.h"
#include "wup_system.h"
#include "catalog.h"
#include "release.h"
#define JSMN_STATIC
#include "jsmn/jsmn.h"

static int is(const char *js, const jsmntok_t *t, const char *s) {
    return t->type == JSMN_STRING && (int)strlen(s) == t->end - t->start && !strncmp(js + t->start, s, (size_t)(t->end - t->start));
}
static void copy_raw(char *out, size_t n, const char *js, const jsmntok_t *t) {
    if (t->type != JSMN_STRING || n == 0) { if (n) out[0] = 0; return; }
    size_t k = (size_t)(t->end - t->start); if (k >= n) k = n - 1;
    memcpy(out, js + t->start, k); out[k] = 0;
}
/* Copy a JSON string while unescaping \n, \t, \", \\, \/ (and skipping \r) */
static void copy_unesc(char *out, size_t n, const char *js, const jsmntok_t *t) {
    if (t->type != JSMN_STRING || n == 0) { if (n) out[0] = 0; return; }
    size_t o = 0;
    for (int i = t->start; i < t->end && o + 1 < n; i++) {
        char c = js[i];
        if (c == '\\' && i + 1 < t->end) {
            char nx = js[++i];
            if (nx == 'n') out[o++] = '\n';
            else if (nx == 'r') continue;
            else if (nx == 't') out[o++] = ' ';
            else if (nx == '"' || nx == '\\' || nx == '/') out[o++] = nx;
            else if (nx == 'u' && i + 4 < t->end) { i += 4; }
            else out[o++] = nx;
        } else if (c != '\r') {
            out[o++] = c;
        }
    }
    out[o] = 0;
}
static int is_update_asset(const char *js, const jsmntok_t *t) {
    if (t->type != JSMN_STRING) return 0;
    size_t len = (size_t)(t->end - t->start);
    const char *s = js + t->start;
    if (len == strlen(RELEASE_ASSET) && !strncmp(s, RELEASE_ASSET, len)) return 1;
    /* Also accept versioned update zip names like "wup-homebrew-update-v2.10.1.zip" */
    if (len > 23 && !strncmp(s, "wup-homebrew-update", 19) && !strncmp(s + len - 4, ".zip", 4)) return 1;
    return 0;
}
static int skip(const jsmntok_t *t, int i) {          /* the token after i and everything inside it */
    int n = 1;
    for (int k = 0; k < n; k++) { if (t[i + k].type == JSMN_OBJECT) n += 2 * t[i + k].size; else if (t[i + k].type == JSMN_ARRAY) n += t[i + k].size; }
    return i + n;
}

static void parse_one(const char *js, const jsmntok_t *t, int obj_idx, int obj_end, release_t *rel) {
    memset(rel, 0, sizeof *rel);
    for (int i = obj_idx + 1; i < obj_end; i = skip(t, i + 1)) {
        if (is(js, &t[i], "tag_name")) {
            char tag[32]; copy_raw(tag, sizeof tag, js, &t[i + 1]);
            snprintf(rel->version, sizeof rel->version, "%s", tag[0] == 'v' || tag[0] == 'V' ? tag + 1 : tag);
        } else if (is(js, &t[i], "name")) {
            copy_unesc(rel->title, sizeof rel->title, js, &t[i + 1]);
        } else if (is(js, &t[i], "published_at")) {
            char dt[32]; copy_raw(dt, sizeof dt, js, &t[i + 1]);
            if (strlen(dt) >= 10) { memcpy(rel->date, dt, 10); rel->date[10] = 0; }
        } else if (is(js, &t[i], "body")) {
            copy_unesc(rel->notes, sizeof rel->notes, js, &t[i + 1]);
        } else if (is(js, &t[i], "assets") && t[i + 1].type == JSMN_ARRAY) {
            int a = i + 2;
            for (int e = 0; e < t[i + 1].size; e++) {
                int end = skip(t, a), mine = 0; char url[sizeof rel->url] = ""; uint32_t size = 0;
                for (int j = a + 1; j < end; j = skip(t, j + 1)) {
                    if (is(js, &t[j], "name")) mine = is_update_asset(js, &t[j + 1]);
                    else if (is(js, &t[j], "browser_download_url")) copy_unesc(url, sizeof url, js, &t[j + 1]);
                    else if (is(js, &t[j], "size")) size = (uint32_t)atol(js + t[j + 1].start);
                }
                if (mine && url[0]) { snprintf(rel->url, sizeof rel->url, "%s", url); rel->size_kb = (size + 1023) / 1024; }
                a = end;
            }
        }
    }
}

int release_list(release_t *out, int max, int *count) {
    if (count) *count = 0;
    if (!out || max <= 0) return CATALOG_EFORMAT;
    char *js; uint32_t len;
    int r = catalog_get_url(RELEASES_URL, "Accept: application/json, application/vnd.github+json, */*\r\n", &js, &len);
    if (r) return r;
    jsmn_parser jp; jsmn_init(&jp);
    int n = jsmn_parse(&jp, js, len, NULL, 0);
    jsmntok_t *t = n > 0 ? malloc((size_t)n * sizeof *t) : 0;
    if (!t) { free(js); return n > 0 ? CATALOG_ENOMEM : CATALOG_EFORMAT; }
    jsmn_init(&jp); n = jsmn_parse(&jp, js, len, t, (unsigned)n);
    int got = 0;
    if (n > 0 && t[0].type == JSMN_ARRAY) {
        int a = 1;
        for (int e = 0; e < t[0].size && got < max; e++) {
            int end = skip(t, a);
            if (t[a].type == JSMN_OBJECT) {
                parse_one(js, t, a, end, &out[got]);
                if (out[got].version[0]) got++;
            }
            a = end;
        }
    } else if (n > 0 && t[0].type == JSMN_OBJECT) {
        parse_one(js, t, 0, n, &out[0]);
        if (out[0].version[0]) got = 1;
    }
    free(t); free(js);
    if (count) *count = got;
    return got > 0 ? 0 : CATALOG_EFORMAT;
}

int release_check(release_t *rel) {
    memset(rel, 0, sizeof *rel);
    int n = 0;
    return release_list(rel, 1, &n);
}

/* the zip's two files into their slots: each one's first 4 KB is its header sector, the rest its image (written as it
   comes); the header is written last, once the image is whole and its CRC agrees (wup_system.h) */
typedef struct { int which, first, done; } slot_t;
static int s_begin(void *arg, const char *path, uint32_t size) {
    slot_t *x = arg;
    x->which = !strcmp(path, "kernel.bin") ? 1 : !strcmp(path, "homebrew_menu.bin") ? 2 : 0;
    x->first = 1;
    return x->which && size < 4096 + 64 ? CATALOG_EDAMAGED : 0;
}
static int s_data(void *arg, const uint8_t *d, uint32_t n) {
    slot_t *x = arg;
    if (!x->which) return 0;
    if (x->first) {                                   /* (pieces are 4 KB: the first is the header sector) */
        x->first = 0;
        if (n != 4096) return CATALOG_EDAMAGED;
        return (x->which == 1 ? wup_kernel_slot_begin(d) : wup_menu_slot_begin(d)) ? CATALOG_EDAMAGED : 0;
    }
    int w = wup_menu_slot_write(d, n);
    if (w) { char l[64]; snprintf(l, sizeof l, "[update] %s: writing failed (%d)\n", x->which == 1 ? "kernel" : "menu", w); wup_log(l); }
    return w ? CATALOG_EWRITE : 0;
}
static int s_end(void *arg) {
    slot_t *x = arg;
    if (!x->which) return 0;
    int e = wup_menu_slot_end();
    { char l[64]; snprintf(l, sizeof l, "[update] %s: %s (%d)\n", x->which == 1 ? "kernel" : "menu", e ? "not written" : "written", e); wup_log(l); }
    if (e) return CATALOG_EWRITE;
    x->done |= x->which;
    return 0;
}
int release_install(const release_t *rel, void (*progress)(int)) {
    int r = catalog_download(rel->url, rel->size_kb, progress);
    { char l[64]; snprintf(l, sizeof l, "[update] download: %d\n", r); wup_log(l); }
    if (r) return r;
    static const catalog_sink sink = { s_begin, s_data, s_end };
    slot_t x = { 0 };
    r = catalog_unzip(&sink, &x);
    { char l[64]; snprintf(l, sizeof l, "[update] unzip: %d (done %d)\n", r, x.done); wup_log(l); }
    if (!r && x.done != 3) r = CATALOG_EDAMAGED;      /* (both, or the release is not one of ours) */
    fs_remove(ZIP_FILE);
    return r;
}
