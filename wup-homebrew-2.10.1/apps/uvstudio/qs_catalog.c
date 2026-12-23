/* qs_catalog.c — Live GitHub F4HWN Firmware & App Catalog over HTTPS (BearSSL / wup_https.h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "wup.h"
#include "wup_https.h"
#include "fs.h"
#include "qs_catalog.h"

#define RAW_BASE "https://raw.githubusercontent.com/armel/uv-k1-k5v3-firmware-custom/main/archive"
#define API_FW   "https://api.github.com/repos/armel/uv-k1-k5v3-firmware-custom/contents/archive?ref=main"
#define API_APPS_FMT "https://api.github.com/repos/armel/uv-k1-k5v3-firmware-custom/contents/archive/apps/%s?ref=main"

static const char *GH_HEADERS =
    "User-Agent: UVStudio-WUP/1.2\r\n"
    "Accept: application/vnd.github.v3+json\r\n";

/* ===================== Filename Parser (mirrors flash-catalog.js) ===================== */
static int ci_starts(const char *s, const char *pref) {
    while (*pref) {
        if (tolower((unsigned char)*s++) != tolower((unsigned char)*pref++)) return 0;
    }
    return 1;
}

static int ci_ends(const char *s, const char *suf) {
    size_t sl = strlen(s), fl = strlen(suf);
    if (sl < fl) return 0;
    return ci_starts(s + sl - fl, suf);
}

static int ci_contains(const char *s, const char *sub) {
    size_t fl = strlen(sub);
    for (; *s; s++) {
        size_t i = 0;
        while (i < fl && s[i] && tolower((unsigned char)s[i]) == tolower((unsigned char)sub[i])) i++;
        if (i == fl) return 1;
    }
    return 0;
}

static int parse_fw_entry(const char *name, uint32_t size, const char *url, qs_cat_entry_t *e) {
    if (!name || !ci_ends(name, ".bin")) return 0;
    if (ci_contains(name, ".beta") || ci_contains(name, ".sa818") || ci_contains(name, "development")) return 0;

    memset(e, 0, sizeof(*e));
    strncpy(e->filename, name, sizeof(e->filename) - 1);
    e->size = size;
    if (url && url[0]) strncpy(e->url, url, sizeof(e->url) - 1);
    else snprintf(e->url, sizeof(e->url), "%s/%s", RAW_BASE, name);

    /* Extract vX.Y.Z version */
    const char *vp = NULL;
    for (const char *p = name; *p; p++) {
        if ((*p == '.' || *p == '_' || *p == '-') && (p[1] == 'v' || p[1] == 'V') && isdigit((unsigned char)p[2])) {
            vp = p + 2;
            break;
        }
    }
    if (!vp) return 0;
    int maj = 0, min = 0, pat = 0;
    sscanf(vp, "%d.%d.%d", &maj, &min, &pat);
    e->v_maj = maj; e->v_min = min; e->v_pat = pat;
    snprintf(e->version, sizeof(e->version), "%d.%d.%d", maj, min, pat);

    if (ci_starts(name, "f4hwn.")) {
        if (maj < 5) return 0;
        if (ci_contains(name, "fusion"))       { strcpy(e->group, "Fusion");   e->group_rank = 0; }
        else if (ci_contains(name, "service")) { strcpy(e->group, "Service");  e->group_rank = 1; }
        else if (ci_contains(name, "fieldops")){ strcpy(e->group, "FieldOps"); e->group_rank = 2; }
        else if (ci_contains(name, "transfer")){ strcpy(e->group, "Transfer"); e->group_rank = 3; }
        else if (ci_contains(name, "labs"))    { strcpy(e->group, "Labs");     e->group_rank = 4; }
        else return 0;
        snprintf(e->label, sizeof(e->label), "F4HWN %s v%s", e->group, e->version);
        return 1;
    }
    if (ci_starts(name, "quansheng.k1.stock.")) {
        strcpy(e->group, "Stock");
        e->group_rank = 5;
        snprintf(e->label, sizeof(e->label), "Stock UV-K1 v%s", e->version);
        return 1;
    }
    return 0;
}

static int cmp_fw_entries(const void *pa, const void *pb) {
    const qs_cat_entry_t *a = (const qs_cat_entry_t *)pa;
    const qs_cat_entry_t *b = (const qs_cat_entry_t *)pb;
    if (a->group_rank != b->group_rank) return a->group_rank - b->group_rank;
    if (a->v_maj != b->v_maj) return b->v_maj - a->v_maj;
    if (a->v_min != b->v_min) return b->v_min - a->v_min;
    if (a->v_pat != b->v_pat) return b->v_pat - a->v_pat;
    return strcmp(a->filename, b->filename);
}

static int cmp_app_entries(const void *pa, const void *pb) {
    const qs_cat_entry_t *a = (const qs_cat_entry_t *)pa;
    const qs_cat_entry_t *b = (const qs_cat_entry_t *)pb;
    return strcmp(a->filename, b->filename);
}

/* ===================== Built-in Fallback Catalogs ===================== */
int qs_cat_load_fallback_fw(qs_cat_entry_t *out, int max_out) {
    static const struct { const char *name; uint32_t sz; } FW[] = {
        { "f4hwn.fusion.v8.0.0.bin",                118335 },
        { "f4hwn.fusion.v7.0.0.bin",                117562 },
        { "f4hwn.fusion.v6.3.0.bin",                107688 },
        { "f4hwn.fusion.v6.2.0.bin",                107676 },
        { "f4hwn.fusion.v6.1.0.bin",                107644 },
        { "f4hwn.fusion.v6.0.0.bin",                106980 },
        { "f4hwn.fusion.v5.9.0.bin",                111584 },
        { "f4hwn.service.v7.0.0.bin",               119130 },
        { "f4hwn.fieldops.v6.3.0.bin",              114056 },
        { "f4hwn.transfer.v6.3.0.bin",              115824 },
        { "f4hwn.labs.v6.3.0.bin",                  117832 },
        { "quansheng.k1.stock.firmware.v7.03.01.bin", 71268 },
    };
    int n = 0;
    for (int i = 0; i < (int)(sizeof(FW) / sizeof(FW[0])) && n < max_out; i++) {
        if (parse_fw_entry(FW[i].name, FW[i].sz, NULL, &out[n])) n++;
    }
    return n;
}

int qs_cat_load_fallback_apps(qs_cat_entry_t *out, int max_out) {
    static const struct { const char *name; uint32_t sz; } APPS[] = {
        { "ACARSRX.app", 4032 },     { "AFScope.app", 5566 },    { "AFSpectro.app", 4324 },
        { "AISRX.app", 4487 },       { "APRSDIGI.app", 3552 },   { "APRSEdit.app", 7102 },
        { "APRSRX.app", 7840 },      { "APRSTX.app", 7321 },     { "ATISRX.app", 3492 },
        { "Beacon.app", 4107 },      { "BroadcastFM.app", 2435 },{ "ChannelBook.app", 4946 },
        { "CWDecode.app", 4651 },    { "CWKeyer.app", 3935 },    { "CWTrainer.app", 6883 },
        { "EPIRB406.app", 5022 },    { "FlashMap.app", 4935 },   { "FoxHunt.app", 3269 },
        { "GeoNav.app", 3963 },      { "KISSTNC.app", 4027 },    { "POCSAGRX.app", 4184 },
        { "QRMap.app", 2931 },       { "Resistor.app", 3205 },   { "SigFinder.app", 3669 },
        { "SondeM10.app", 4580 },    { "SondeRS41.app", 4510 },  { "Spectrum3D.app", 4275 },
        { "SSTV.app", 6466 },        { "SystemInfo.app", 5316 }, { "ToneCall.app", 2912 },
        { "Breakout.app", 3043 },    { "Snake.app", 3102 },      { "Tetris.app", 3968 },
    };
    int n = 0;
    for (int i = 0; i < (int)(sizeof(APPS) / sizeof(APPS[0])) && n < max_out; i++) {
        qs_cat_entry_t *e = &out[n++];
        memset(e, 0, sizeof(*e));
        strncpy(e->filename, APPS[i].name, sizeof(e->filename) - 1);
        strncpy(e->label, APPS[i].name, sizeof(e->label) - 1);
        strcpy(e->group, "v7.0.0");
        e->size = APPS[i].sz;
        snprintf(e->url, sizeof(e->url), "%s/apps/v7.0.0/%s", RAW_BASE, APPS[i].name);
    }
    return n;
}

/* ===================== Streaming GitHub Contents JSON Extractor ===================== */
/* Extracts {"name":"...", "size":123, "download_url":"..."} items from GitHub API JSON
 * without needing a huge RAM buffer (works in small streaming chunks!). */
typedef struct {
    int             is_apps;
    qs_cat_entry_t *out;
    int             max_out;
    int             count;
    char            acc[2048];
    int             acc_len;
    char            cur_name[64];
    char            cur_url[192];
    uint32_t        cur_size;
} json_stream_t;

static int extract_json_str(const char *s, const char *key, char *dst, int cap) {
    const char *p = strstr(s, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    if (*p != '"') return 0;
    p++;
    int k = 0;
    while (*p && *p != '"' && k < cap - 1) {
        if (*p == '\\' && p[1]) p++;
        dst[k++] = *p++;
    }
    dst[k] = 0;
    return k > 0;
}

static int extract_json_u32(const char *s, const char *key, uint32_t *out) {
    const char *p = strstr(s, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    if (!isdigit((unsigned char)*p)) return 0;
    *out = (uint32_t)strtoul(p, NULL, 10);
    return 1;
}

static void flush_json_obj(json_stream_t *js) {
    if (!js->cur_name[0] || js->count >= js->max_out) {
        js->cur_name[0] = 0; js->cur_url[0] = 0; js->cur_size = 0;
        return;
    }
    if (!js->is_apps) {
        if (parse_fw_entry(js->cur_name, js->cur_size, js->cur_url, &js->out[js->count])) {
            js->count++;
        }
    } else if (ci_ends(js->cur_name, ".app")) {
        qs_cat_entry_t *e = &js->out[js->count++];
        memset(e, 0, sizeof(*e));
        strncpy(e->filename, js->cur_name, sizeof(e->filename) - 1);
        strncpy(e->label, js->cur_name, sizeof(e->label) - 1);
        e->size = js->cur_size;
        if (js->cur_url[0]) strncpy(e->url, js->cur_url, sizeof(e->url) - 1);
    }
    js->cur_name[0] = 0; js->cur_url[0] = 0; js->cur_size = 0;
}

static int on_json_body(void *arg, const uint8_t *data, size_t n, long long total) {
    (void)total;
    json_stream_t *js = (json_stream_t *)arg;
    for (size_t i = 0; i < n; i++) {
        char c = (char)data[i];
        if (js->acc_len < (int)sizeof(js->acc) - 1) {
            js->acc[js->acc_len++] = c;
            js->acc[js->acc_len] = 0;
        }
        /* Whenever we see a complete object separator or buffer nears full, scan fields */
        if (c == '}' || js->acc_len >= (int)sizeof(js->acc) - 64) {
            char tmp[192]; uint32_t sz = 0;
            if (!js->cur_name[0] && extract_json_str(js->acc, "\"name\"", tmp, sizeof(tmp)))
                strncpy(js->cur_name, tmp, sizeof(js->cur_name) - 1);
            if (!js->cur_size && extract_json_u32(js->acc, "\"size\"", &sz))
                js->cur_size = sz;
            if (!js->cur_url[0] && extract_json_str(js->acc, "\"download_url\"", tmp, sizeof(tmp))) {
                strncpy(js->cur_url, tmp, sizeof(js->cur_url) - 1);
                flush_json_obj(js);
            } else if (c == '}' && strstr(js->acc, "\"_links\"")) {
                flush_json_obj(js);
            }
            /* Keep tail 128 chars in case a key spans chunk boundaries */
            if (js->acc_len > 128) {
                memmove(js->acc, js->acc + js->acc_len - 128, 128);
                js->acc_len = 128;
                js->acc[128] = 0;
            }
        }
    }
    return 0;
}

static int ensure_https_ready(char *err, int err_cap) {
    if (!wup_net_online() && wup_net_init() != 0) {
        snprintf(err, (size_t)err_cap, "Wi-Fi hors ligne (connectez dans le Menu)");
        return -1;
    }
    if (!wup_time_known()) {
        wup_net_time();
        if (!wup_time_known()) wup_https_time();
    }
    if (!wup_time_known()) {
        snprintf(err, (size_t)err_cap, "Heure reseau inconnue (TLS impossible)");
        return -1;
    }
    return 0;
}

static void fmt_https_err(int r, char *err, int err_cap) {
    if (r == WUP_HTTPS_ENOTIME)      snprintf(err, (size_t)err_cap, "Horloge non synchronisee");
    else if (r == WUP_HTTPS_EDNS)    snprintf(err, (size_t)err_cap, "Erreur DNS (pas d'Internet ?)");
    else if (r == WUP_HTTPS_ECONNECT)snprintf(err, (size_t)err_cap, "Connexion GitHub impossible");
    else if (r == WUP_HTTPS_ETLS)    snprintf(err, (size_t)err_cap, "Erreur TLS (%d)", wup_https_tls_error());
    else if (r == 403)               snprintf(err, (size_t)err_cap, "GitHub API limite (403) -> liste secours");
    else                             snprintf(err, (size_t)err_cap, "Erreur HTTPS (%d)", r);
}

int qs_cat_fetch_fw(qs_cat_entry_t *out, int max_out, char *err, int err_cap) {
    if (ensure_https_ready(err, err_cap) != 0) return -1;
    json_stream_t *js = (json_stream_t *)calloc(1, sizeof(json_stream_t));
    if (!js) { snprintf(err, (size_t)err_cap, "Memoire insuffisante"); return -1; }
    js->is_apps = 0; js->out = out; js->max_out = max_out;

    wup_https_opts opts = { 0 };
    opts.headers = GH_HEADERS;
    opts.timeout_ms = 15000;
    int r = wup_https_get(API_FW, &opts, on_json_body, js);
    int n = js->count;
    free(js);
    if (r != 200) {
        fmt_https_err(r, err, err_cap);
        return -1;
    }
    if (n > 1) qsort(out, (size_t)n, sizeof(qs_cat_entry_t), cmp_fw_entries);
    return n;
}

int qs_cat_fetch_apps(qs_cat_entry_t *out, int max_out, const char *fw_ver_dir, char *err, int err_cap) {
    if (ensure_https_ready(err, err_cap) != 0) return -1;
    json_stream_t *js = (json_stream_t *)calloc(1, sizeof(json_stream_t));
    if (!js) { snprintf(err, (size_t)err_cap, "Memoire insuffisante"); return -1; }
    js->is_apps = 1; js->out = out; js->max_out = max_out;

    char url[192];
    snprintf(url, sizeof(url), API_APPS_FMT, (fw_ver_dir && fw_ver_dir[0]) ? fw_ver_dir : "v8.0.0");

    wup_https_opts opts = { 0 };
    opts.headers = GH_HEADERS;
    opts.timeout_ms = 15000;
    int r = wup_https_get(url, &opts, on_json_body, js);
    int n = js->count;
    free(js);
    if (r != 200) {
        fmt_https_err(r, err, err_cap);
        return -1;
    }
    if (n > 1) qsort(out, (size_t)n, sizeof(qs_cat_entry_t), cmp_app_entries);
    return n;
}

/* ===================== HTTPS File Downloader to LittleFS ===================== */
typedef struct {
    qs_progress_cb cb;
    void          *ud;
    uint32_t       done;
    int            failed;
} dl_ctx_t;

static int on_dl_body(void *arg, const uint8_t *data, size_t n, long long total) {
    dl_ctx_t *d = (dl_ctx_t *)arg;
    if (fs_stream_write(data, (uint32_t)n) != 0) { d->failed = 1; return 1; }
    d->done += (uint32_t)n;
    if (d->cb) {
        int tot = total > 0 ? (int)total : (int)(d->done + 4096u);
        d->cb((int)d->done, tot, "Telechargement HTTPS GitHub...", d->ud);
    }
    return 0;
}

int qs_cat_download_file(const char *url, const char *dest_path, qs_progress_cb cb, void *ud, char *err, int err_cap) {
    if (ensure_https_ready(err, err_cap) != 0) return -1;
    if (!wup_fs_ok() || fs_stream_open(dest_path) != 0) {
        snprintf(err, (size_t)err_cap, "Impossible d'ecrire %s", dest_path);
        return -1;
    }
    dl_ctx_t dl = { cb, ud, 0, 0 };
    wup_https_opts opts = { 0 };
    opts.headers = "User-Agent: UVStudio-WUP/1.2\r\n";
    opts.timeout_ms = 20000;
    int r = wup_https_get(url, &opts, on_dl_body, &dl);
    int cr = fs_stream_close();
    if (r != 200 || dl.failed || cr != 0 || dl.done == 0) {
        fs_remove(dest_path);
        fmt_https_err(r, err, err_cap);
        return -1;
    }
    return 0;
}
