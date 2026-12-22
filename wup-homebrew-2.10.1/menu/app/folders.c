/* folders.c: shared 9-folder categorization & persistence (/config/folders.txt) */
#include <stdio.h>
#include <string.h>
#include "wup_lvgl.h"
#include "fs.h"
#include "littlefs/lfs.h"
#include "folders.h"

#define FOLDERS_FILE "/config/folders.txt"
#define OVERRIDES_MAX 64

static const folder_info_t k_folders[FOLDERS_COUNT] = {
    { "Games",      0x2563eb, WUP_SYMBOL_GAMEPAD  },
    { "Mini-games", 0x8b5cf6, WUP_SYMBOL_PUZZLE   },
    { "Shareware",  0xf97316, LV_SYMBOL_CHARGE    },
    { "Softwares",  0x6366f1, WUP_SYMBOL_CUBE     },
    { "Utilities",  0x06b6d4, WUP_SYMBOL_CLOCK    },
    { "System",     0xef4444, WUP_SYMBOL_CHIP     },
    { "Dev-Tools",  0xeab308, WUP_SYMBOL_TERMINAL },
    { "Multimedia", 0xec4899, LV_SYMBOL_AUDIO     },
    { "Freeware",   0x10b981, LV_SYMBOL_DOWNLOAD  },
};

typedef struct { char slug[40]; uint8_t folder; } override_t;
static override_t ov_list[OVERRIDES_MAX];
static int ov_count;
static int ov_loaded;

static int ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : (unsigned char)*a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : (unsigned char)*b;
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static int ci_has(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nl && p[i]) {
            int ca = (p[i] >= 'A' && p[i] <= 'Z') ? p[i] + 32 : (unsigned char)p[i];
            int cb = (needle[i] >= 'A' && needle[i] <= 'Z') ? needle[i] + 32 : (unsigned char)needle[i];
            if (ca != cb) break;
            i++;
        }
        if (i == nl) return 1;
    }
    return 0;
}

const folder_info_t *folder_info(int id) {
    if (id < 0 || id >= FOLDERS_COUNT) id = FOLDER_GAMES;
    return &k_folders[id];
}

int folder_from_name(const char *name) {
    if (!name || !name[0]) return -1;
    for (int i = 0; i < FOLDERS_COUNT; i++)
        if (ci_eq(name, k_folders[i].name)) return i;
    /* Friendly aliases for external / libget repositories */
    if (ci_eq(name, "game") || ci_eq(name, "jeux")) return FOLDER_GAMES;
    if (ci_eq(name, "minigame") || ci_eq(name, "minigames") || ci_eq(name, "mini_games") || ci_eq(name, "puzzle")) return FOLDER_MINIGAMES;
    if (ci_eq(name, "share") || ci_eq(name, "demo")) return FOLDER_SHAREWARE;
    if (ci_eq(name, "software") || ci_eq(name, "app") || ci_eq(name, "apps")) return FOLDER_SOFTWARES;
    if (ci_eq(name, "tool") || ci_eq(name, "tools") || ci_eq(name, "util") || ci_eq(name, "utility")) return FOLDER_UTILITIES;
    if (ci_eq(name, "sys")) return FOLDER_SYSTEM;
    if (ci_eq(name, "dev") || ci_eq(name, "devtools") || ci_eq(name, "dev_tools") || ci_eq(name, "debug")) return FOLDER_DEVTOOLS;
    if (ci_eq(name, "media") || ci_eq(name, "music") || ci_eq(name, "audio") || ci_eq(name, "art")) return FOLDER_MULTIMEDIA;
    if (ci_eq(name, "free") || ci_eq(name, "opensource")) return FOLDER_FREEWARE;
    return -1;
}

int folder_from_category(const char *cat) {
    int id = folder_from_name(cat);
    return id >= 0 ? id : FOLDER_SOFTWARES;
}

int folder_for_pkg(const char *name, const char *title, const char *cat, const char *desc) {
    /* Upstream ravensclawx "Doom" ("Knee-Deep in the Dead. Rip and tear!") ships with a misclassified category */
    if ((desc && ci_has(desc, "knee-deep")) || (desc && ci_has(desc, "rip and tear")))
        return FOLDER_FREEWARE;
    if (name && ci_eq(name, "doom") && (!cat || (!ci_eq(cat, "Shareware") && !ci_eq(cat, "Freeware"))))
        return FOLDER_FREEWARE;
    (void)title;
    return folder_from_category(cat);
}

void folders_extract_slug(const char *path, char *out, int cap) {
    out[0] = 0;
    if (!path || !path[0] || cap < 2) return;
    const char *p = path;
    if (!strncmp(p, "/apps/", 6)) p += 6;
    else {
        const char *sl = strrchr(p, '/');
        if (sl) p = sl + 1;
    }
    int n = 0;
    while (p[n] && p[n] != '/' && n + 1 < cap) {
        char c = p[n];
        out[n] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        n++;
    }
    out[n] = 0;
    if (n > 4 && !strcmp(out + n - 4, ".wup")) out[n - 4] = 0;
}

static void folders_save(void) {
    char buf[OVERRIDES_MAX * 56];
    size_t n = 0;
    for (int i = 0; i < ov_count && n + 60 < sizeof buf; i++)
        n += (size_t)snprintf(buf + n, sizeof buf - n, "%s=%s\n", ov_list[i].slug, k_folders[ov_list[i].folder].name);
    lfs_mkdir(&fs_lfs, "/config");
    fs_write(FOLDERS_FILE, buf, (uint32_t)n);
}

void folders_load(void) {
    ov_count = 0;
    ov_loaded = 1;
    char buf[OVERRIDES_MAX * 56];
    int n = fs_read(FOLDERS_FILE, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    for (char *l = strtok(buf, "\r\n"); l && ov_count < OVERRIDES_MAX; l = strtok(NULL, "\r\n")) {
        char *eq = strchr(l, '=');
        if (!eq || eq == l) continue;
        *eq = 0;
        int f = folder_from_name(eq + 1);
        if (f < 0) continue;
        snprintf(ov_list[ov_count].slug, sizeof ov_list[ov_count].slug, "%s", l);
        ov_list[ov_count].folder = (uint8_t)f;
        ov_count++;
    }
}

/* Built-in classification for the 26 known apps so apps already installed on Flash
 * land in the right folder immediately after updating to v2.10.8. */
typedef struct { const char *key; uint8_t folder; } known_t;
static const known_t k_known[] = {
    /* Games (5) */
    { "air_hockey",     FOLDER_GAMES }, { "airhockey",    FOLDER_GAMES },
    { "fruit_ninja",    FOLDER_GAMES }, { "fruitninja",   FOLDER_GAMES },
    { "mini_golf",      FOLDER_GAMES }, { "minigolf",     FOLDER_GAMES }, { "mini-golf", FOLDER_GAMES },
    { "rhythm_pad",     FOLDER_GAMES }, { "rhythmgame",   FOLDER_GAMES }, { "rhythm",    FOLDER_GAMES },
    { "tower_defense",  FOLDER_GAMES }, { "towerdefense", FOLDER_GAMES },
    /* Mini-games (11) */
    { "2048",           FOLDER_MINIGAMES }, { "game2048",     FOLDER_MINIGAMES },
    { "casse_briques",  FOLDER_MINIGAMES }, { "breakout",     FOLDER_MINIGAMES }, { "casse-briques", FOLDER_MINIGAMES },
    { "demineur",       FOLDER_MINIGAMES }, { "minesweeper",  FOLDER_MINIGAMES },
    { "flappy",         FOLDER_MINIGAMES },
    { "puissance",      FOLDER_MINIGAMES }, { "boardgames",   FOLDER_MINIGAMES }, { "morpion", FOLDER_MINIGAMES },
    { "simon",          FOLDER_MINIGAMES },
    { "snake",          FOLDER_MINIGAMES },
    { "space_invaders", FOLDER_MINIGAMES }, { "spaceinvaders",FOLDER_MINIGAMES },
    { "sudoku",         FOLDER_MINIGAMES },
    { "tetris",         FOLDER_MINIGAMES },
    { "tilt_maze",      FOLDER_MINIGAMES }, { "tiltmaze",     FOLDER_MINIGAMES },
    /* Shareware (8) */
    { "keen",           FOLDER_SHAREWARE },
    { "doom",           FOLDER_SHAREWARE },
    { "heretic",        FOLDER_SHAREWARE },
    { "hexen",          FOLDER_SHAREWARE },
    { "blake",          FOLDER_SHAREWARE }, { "bstone",       FOLDER_SHAREWARE },
    { "raptor",         FOLDER_SHAREWARE },
    { "jazz",           FOLDER_SHAREWARE },
    { "wolf",           FOLDER_SHAREWARE },
    /* Games (2 new) */
    { "pinball",        FOLDER_GAMES },
    { "echecs",         FOLDER_GAMES }, { "chess",        FOLDER_GAMES },
    /* Freeware (3) */
    { "micropolis",     FOLDER_FREEWARE }, { "simcity",      FOLDER_FREEWARE },
    { "prince",         FOLDER_FREEWARE }, { "pop",          FOLDER_FREEWARE },
    { "tyrian",         FOLDER_FREEWARE },
    /* Multimedia (2) */
    { "piano",          FOLDER_MULTIMEDIA }, { "synth",       FOLDER_MULTIMEDIA },
    { "sketchpad",      FOLDER_MULTIMEDIA }, { "paint",       FOLDER_MULTIMEDIA },
    /* Utilities (5) */
    { "pc_stream",      FOLDER_UTILITIES }, { "pcstream",     FOLDER_UTILITIES },
    { "tv_remote",      FOLDER_UTILITIES }, { "tvremote",     FOLDER_UTILITIES },
    { "moonlight",      FOLDER_UTILITIES },
    { "horloge",        FOLDER_UTILITIES }, { "deskclock",    FOLDER_UTILITIES }, { "clock", FOLDER_UTILITIES },
    { "sulphon",        FOLDER_UTILITIES },
    { "heliotrack",     FOLDER_UTILITIES },
    /* Softwares (3) */
    { "retroarch",      FOLDER_SOFTWARES },
    { "multi_emu",      FOLDER_SOFTWARES }, { "multi-emu",  FOLDER_SOFTWARES }, { "multiemu", FOLDER_SOFTWARES },
    { "calc_pro",       FOLDER_SOFTWARES }, { "calcpro",      FOLDER_SOFTWARES },
    /* System (1) */
    { "system_monitor", FOLDER_SYSTEM    }, { "sysmon",       FOLDER_SYSTEM    },
    /* Dev-Tools (1) */
    { "net_sensor",     FOLDER_DEVTOOLS  }, { "devlab",       FOLDER_DEVTOOLS  },
};

int folders_get_app(const char *path, const char *name) {
    if (!ov_loaded) folders_load();
    char slug[40];
    folders_extract_slug(path, slug, sizeof slug);
    for (int i = 0; i < ov_count; i++)
        if (ci_eq(ov_list[i].slug, slug)) return ov_list[i].folder;
    for (unsigned i = 0; i < sizeof k_known / sizeof k_known[0]; i++) {
        if ((slug[0] && ci_has(slug, k_known[i].key)) || (name && name[0] && ci_has(name, k_known[i].key)))
            return k_known[i].folder;
    }
    return FOLDER_GAMES;
}

void folders_set_slug(const char *slug, int folder_id) {
    if (!slug || !slug[0] || folder_id < 0 || folder_id >= FOLDERS_COUNT) return;
    if (!ov_loaded) folders_load();
    char s[40];
    int n = 0;
    for (; slug[n] && n + 1 < (int)sizeof s; n++)
        s[n] = (slug[n] >= 'A' && slug[n] <= 'Z') ? (char)(slug[n] + 32) : slug[n];
    s[n] = 0;
    for (int i = 0; i < ov_count; i++) {
        if (ci_eq(ov_list[i].slug, s)) {
            ov_list[i].folder = (uint8_t)folder_id;
            folders_save();
            return;
        }
    }
    if (ov_count < OVERRIDES_MAX) {
        snprintf(ov_list[ov_count].slug, sizeof ov_list[ov_count].slug, "%s", s);
        ov_list[ov_count].folder = (uint8_t)folder_id;
        ov_count++;
        folders_save();
    }
}

void folders_set_app(const char *path, int folder_id) {
    char slug[40];
    folders_extract_slug(path, slug, sizeof slug);
    folders_set_slug(slug, folder_id);
}

void folders_forget_app(const char *path) {
    if (!ov_loaded) folders_load();
    char slug[40];
    folders_extract_slug(path, slug, sizeof slug);
    for (int i = 0; i < ov_count; i++) {
        if (ci_eq(ov_list[i].slug, slug)) {
            for (int k = i; k < ov_count - 1; k++) ov_list[k] = ov_list[k + 1];
            ov_count--;
            folders_save();
            return;
        }
    }
}
