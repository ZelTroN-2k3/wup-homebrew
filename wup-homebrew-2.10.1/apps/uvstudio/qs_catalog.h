/* qs_catalog.h — Online GitHub catalog & HTTPS downloader for F4HWN UV-K1 Firmwares & Overlay Apps
 * Mirrors https://armel.github.io/uvstudio/ (flash-catalog.js & app-catalog.js) using libwup BearSSL HTTPS. */
#pragma once
#include <stdint.h>
#include "qs_proto.h"

#define QS_CAT_MAX_FW   48
#define QS_CAT_MAX_APPS 64

typedef struct {
    char     filename[64];
    char     label[48];    /* e.g. "Fusion v8.0.0" */
    char     group[16];    /* "Fusion", "Service", "FieldOps", "Transfer", "Labs", "Stock" */
    char     version[16];
    uint32_t size;
    int      group_rank;   /* sort order matching flash-catalog.js */
    int      v_maj, v_min, v_pat;
    char     url[192];
} qs_cat_entry_t;

/* Populate built-in fallback lists immediately (works offline / before GitHub fetch) */
int qs_cat_load_fallback_fw(qs_cat_entry_t *out, int max_out);
int qs_cat_load_fallback_apps(qs_cat_entry_t *out, int max_out);

/* Live HTTPS fetch from GitHub API (armel/uv-k1-k5v3-firmware-custom) */
int qs_cat_fetch_fw(qs_cat_entry_t *out, int max_out, char *err, int err_cap);
int qs_cat_fetch_apps(qs_cat_entry_t *out, int max_out, const char *fw_ver_dir, char *err, int err_cap);

/* Download any URL over HTTPS directly to a file on GamePad flash (littlefs) with progress callback */
int qs_cat_download_file(const char *url, const char *dest_path, qs_progress_cb cb, void *ud, char *err, int err_cap);
