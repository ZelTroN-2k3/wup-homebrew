/* folders: the 9 canonical Homebrew Menu & App Store folders, their colors, icons,
 * auto-classification for known apps, and user/store overrides persisted in /config/folders.txt. */
#pragma once
#include <stdint.h>

enum {
    FOLDER_GAMES = 0,
    FOLDER_MINIGAMES,
    FOLDER_SHAREWARE,
    FOLDER_SOFTWARES,
    FOLDER_UTILITIES,
    FOLDER_SYSTEM,
    FOLDER_DEVTOOLS,
    FOLDER_MULTIMEDIA,
    FOLDER_FREEWARE,
    FOLDERS_COUNT
};

typedef struct {
    const char *name;      /* canonical folder name (EN/FR identical) */
    uint32_t    color;     /* badge accent color (0xRRGGBB) */
    const char *symbol;    /* LVGL / WUP icon glyph */
} folder_info_t;

const folder_info_t *folder_info(int id);
int folder_from_name(const char *name);        /* 0..FOLDERS_COUNT-1, or -1 if unknown */
int folder_from_category(const char *cat);     /* always 0..FOLDERS_COUNT-1 (with fallback) */
int folder_for_pkg(const char *name, const char *title, const char *cat, const char *desc);

void folders_load(void);                       /* load overrides from /config/folders.txt */
int  folders_get_app(const char *path, const char *name);
void folders_set_app(const char *path, int folder_id);
void folders_set_slug(const char *slug, int folder_id);
void folders_forget_app(const char *path);
void folders_extract_slug(const char *path, char *out, int cap);
