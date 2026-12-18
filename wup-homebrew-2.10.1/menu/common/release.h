/* release: wup-homebrew's updates (Settings > System > Software Update).
 *
 * Reads RELEASES_URL — either a JSON array of releases (GitHub /releases or custom releases.json)
 * or a single release object (GitHub /releases/latest or latest.json).
 * Each release has tag_name ("v2.10.1"), name, published_at, body (changelog summary), and an asset
 * matching "wup-homebrew-update*.zip" containing kernel.bin + homebrew_menu.bin (made by mkrelease.py / build_store_and_release.py). */
#pragma once
#include <stdint.h>

#ifndef RELEASES_URL
#define RELEASES_URL "https://freelance-addons.net/wup/releases.json"
#endif
#define RELEASE_ASSET "wup-homebrew-update.zip"
#define RELEASES_MAX  12

typedef struct {
    char version[24];            /* the tag, without a leading "v" */
    char title[80];              /* release name/title */
    char date[16];               /* "YYYY-MM-DD" */
    char notes[512];             /* changelog / summary (unescaped newlines) */
    char url[320];               /* asset download URL ("": nothing to install) */
    uint32_t size_kb;
} release_t;

int release_list(release_t *out, int max, int *count);             /* 0, or < 0 (catalog_why) */
int release_check(release_t *r);                                   /* newest release only: 0, or < 0 */
int release_install(const release_t *r, void (*progress)(int));    /* 0, or < 0 (catalog_why) */
