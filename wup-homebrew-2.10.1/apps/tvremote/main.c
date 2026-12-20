/* TV Remote Pro v1.0 — Telecommande universelle infrarouge dediee pour Wii U GamePad (.wup)
 * - 29 appareils preprogrammes (TV Europe & Monde, Box TV/Lecteurs, Audio/Barres de son)
 * - 12 telecommandes personnalisees par apprentissage IR (42 touches chacune, import auto /config/learned0..7)
 * - Controle complet par boutons physiques du GamePad (Croix/Stick, A=OK, B=Retour, L/R=Vol, ZL/ZR=Ch, X=Muet, Y=Source)
 * - 4 onglets tactiles : 1. Telecom (couleurs R/V/J/B, Guide, Info, Sub), 2. Media & 123,
 *   3. Macros multi-appareils (6 macros editables) & Scanner Universel Power (TV-B-Gone), 4. Appareils & IR
 * - 3 themes (Sombre Pro / Clair Wii U / Nuit OLED) + Mode Nuit 15% + son 48 kHz & vibration.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wup.h"
#include "wup_hw.h"
#include "ir_db.h"

WUP_APP("TV Remote Pro");

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define CLOCK (*(volatile u32 *)0xf0000408u) /* ~997.3 kHz */
#define PREFS_PATH  "/save/tvremote/prefs.txt"
#define MACROS_PATH "/save/tvremote/macros.txt"

static u32 ms_, last_clk, frac;
static u32 clock_ms(void) {
    u32 c = CLOCK;
    frac += c - last_clk;
    last_clk = c;
    ms_ += frac / 997;
    frac %= 997;
    return ms_;
}

/* ============================================================================
 * Preferences & Themes (3 themes + Nuit 15% + son/vib)
 * ============================================================================ */
enum { THEME_DARK = 0, THEME_LIGHT = 1, THEME_NIGHT = 2, THEME_COUNT = 3 };

static struct {
    int theme;
    int night_dim;
    int device; /* 0..NBRANDS-1 = marque, NBRANDS..NBRANDS+MAX_LR-1 = perso IR */
} prefs = { THEME_DARK, 0, 0 };

typedef struct {
    const char *name;
    rgb24_t bg_top, bg_bot;
    px_t hdr_bg, card_bg, card_bdr, btn_bg, btn_bdr, btn_hi;
    px_t accent, ok, warn, err;
    px_t txt, txt_dim;
} theme_t;

static const theme_t THEMES[THEME_COUNT] = {
    {
        "Sombre",
        C24(0x0A, 0x10, 0x1E), C24(0x11, 0x1B, 0x31),
        RGB(0x0D, 0x15, 0x26), RGB(0x14, 0x20, 0x36), RGB(0x27, 0x3B, 0x5B),
        RGB(0x1C, 0x2B, 0x47), RGB(0x31, 0x48, 0x70), RGB(0x02, 0x84, 0xC7),
        RGB(0x22, 0xD3, 0xEE), RGB(0x10, 0xB9, 0x81), RGB(0xF5, 0x9E, 0x0B), RGB(0xEF, 0x44, 0x44),
        RGB(0xF1, 0xF5, 0xF9), RGB(0x94, 0xA3, 0xB8)
    },
    {
        "Clair",
        C24(0xEE, 0xF4, 0xFA), C24(0xDD, 0xE7, 0xF3),
        RGB(0xF8, 0xFA, 0xFC), RGB(0xFF, 0xFF, 0xFF), RGB(0xC6, 0xD5, 0xE6),
        RGB(0xEB, 0xF2, 0xF9), RGB(0xBD, 0xCE, 0xE2), RGB(0x00, 0x9A, 0xC7),
        RGB(0x00, 0x9A, 0xC7), RGB(0x05, 0x96, 0x69), RGB(0xD9, 0x77, 0x06), RGB(0xDC, 0x26, 0x26),
        RGB(0x0F, 0x17, 0x2A), RGB(0x64, 0x74, 0x8B)
    },
    {
        "OLED",
        C24(0x01, 0x03, 0x07), C24(0x05, 0x09, 0x13),
        RGB(0x04, 0x07, 0x0F), RGB(0x0A, 0x10, 0x1C), RGB(0x1D, 0x2A, 0x40),
        RGB(0x11, 0x1A, 0x2C), RGB(0x22, 0x33, 0x4F), RGB(0x03, 0x69, 0xA1),
        RGB(0x38, 0xBD, 0xF8), RGB(0x34, 0xD3, 0x99), RGB(0xFB, 0xBF, 0x24), RGB(0xF8, 0x71, 0x71),
        RGB(0xE2, 0xE8, 0xF0), RGB(0x7C, 0x8D, 0xA6)
    }
};

static const theme_t *cur_theme(void) { return &THEMES[prefs.theme]; }

/* ============================================================================
 * Audio clic discret 48 kHz (entier pur) & retour haptique
 * ============================================================================ */
static u32 haptic_until, ir_flash_until;
static int haptic_on;

static void feedback_click(u32 now, int dur_vib) {
    static int16_t click_buf[192 * 2];
    static int init;
    if (!init) {
        init = 1;
        for (int i = 0; i < 192; i++) {
            int env = 192 - i;
            int16_t v = (int16_t)(((i & 8) ? env : -env) * 9);
            click_buf[2 * i] = v;
            click_buf[2 * i + 1] = v;
        }
    }
    if (wup_audio_room() >= 192) wup_audio_queue(click_buf, 192);
    if (dur_vib > 0) {
        wup_rumble(1);
        haptic_on = 1;
        haptic_until = now + (u32)dur_vib;
    }
}

/* ============================================================================
 * Telecommandes apprises (12 emplacements x 42 touches, + import /config/learned0..7)
 * ============================================================================ */
#define MAX_LR   12
#define MAX_D    180
#define LR2_MAGIC 0x32524C54u /* "TLR2" */
#define OLD_MAGIC 0x314e524cu /* "LRN1" (ancien remote.c, 27 touches x 200) */

typedef struct {
    u32 magic;
    char name[24];
    u16 n[NKEYS];
    u16 us[NKEYS][MAX_D];
} lr_slot_t;

static lr_slot_t lr_cur;
static int lr_cur_id = -1;
static u8 lr_counts[MAX_LR];
static char lr_names[MAX_LR][24];

static void lr_path(char *out, int id) {
    snprintf(out, 40, "/save/tvremote/lr%d.bin", id);
}

static int lr_load_slot(int id) {
    if (id < 0 || id >= MAX_LR) return 0;
    if (lr_cur_id == id) return 1;
    memset(&lr_cur, 0, sizeof lr_cur);
    lr_cur.magic = LR2_MAGIC;
    snprintf(lr_cur.name, sizeof lr_cur.name, "Perso %d", id + 1);
    lr_cur_id = id;
    if (!wup_fs_ok()) return 0;

    char p[40];
    lr_path(p, id);
    if (fs_read(p, 0, &lr_cur, sizeof lr_cur) == (int)sizeof lr_cur && lr_cur.magic == LR2_MAGIC) {
        for (int k = 0; k < NKEYS; k++) if (lr_cur.n[k] > MAX_D) lr_cur.n[k] = 0;
        lr_cur.name[23] = 0;
        return 1;
    }

    /* Import transparent d'une ancienne telecommande du Homebrew Menu (/config/learned0..7) */
    if (id < 8) {
        char oldp[32];
        snprintf(oldp, sizeof oldp, "/config/learned%d", id);
        struct { u32 magic; char name[28]; u16 n[27]; u16 us[27][200]; } *old = malloc(sizeof *old);
        if (old) {
            if (fs_read(oldp, 0, old, sizeof *old) == (int)sizeof *old && old->magic == OLD_MAGIC) {
                lr_cur.magic = LR2_MAGIC;
                snprintf(lr_cur.name, sizeof lr_cur.name, "%.23s", old->name[0] ? old->name : lr_cur.name);
                for (int k = 0; k < 27; k++) {
                    int cnt = old->n[k] > MAX_D ? MAX_D : old->n[k];
                    lr_cur.n[k] = (u16)cnt;
                    for (int j = 0; j < cnt; j++) lr_cur.us[k][j] = old->us[k][j];
                }
                free(old);
                return 1;
            }
            free(old);
        }
    }
    return 0;
}

static void lr_save_current(void) {
    if (!wup_fs_ok() || lr_cur_id < 0) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/tvremote");
    char p[40];
    lr_path(p, lr_cur_id);
    lr_cur.magic = LR2_MAGIC;
    fs_write(p, &lr_cur, sizeof lr_cur);
    int c = 0;
    for (int k = 0; k < NKEYS; k++) if (lr_cur.n[k] > 0) c++;
    lr_counts[lr_cur_id] = (u8)c;
    snprintf(lr_names[lr_cur_id], 24, "%s", lr_cur.name);
}

static void lr_scan_all(void) {
    for (int i = 0; i < MAX_LR; i++) {
        snprintf(lr_names[i], 24, "Perso %d", i + 1);
        lr_counts[i] = 0;
        if (lr_load_slot(i)) {
            int c = 0;
            for (int k = 0; k < NKEYS; k++) if (lr_cur.n[k] > 0) c++;
            lr_counts[i] = (u8)c;
            snprintf(lr_names[i], 24, "%s", lr_cur.name);
        }
    }
    lr_cur_id = -1;
}

static const char *device_name(int dev) {
    if (dev >= 0 && dev < NBRANDS) return BRANDS[dev].name;
    int id = dev - NBRANDS;
    if (id >= 0 && id < MAX_LR) return lr_names[id];
    return "Samsung TV";
}

static int device_has_key(int dev, int k) {
    if (k < 0 || k >= NKEYS) return 0;
    if (dev >= 0 && dev < NBRANDS) return BRANDS[dev].code[k] >= 0;
    int id = dev - NBRANDS;
    if (id >= 0 && id < MAX_LR) {
        lr_load_slot(id);
        return lr_cur.n[k] > 0;
    }
    return 0;
}

static char last_action_msg[64] = "Pret - Pointez le haut du GamePad vers l'appareil";

static void send_device_key(int dev, int k, u32 now) {
    if (k < 0 || k >= NKEYS) return;
    if (dev >= 0 && dev < NBRANDS) {
        if (BRANDS[dev].code[k] < 0) return;
        ir_send_brand_key(dev, k);
    } else {
        int id = dev - NBRANDS;
        if (id < 0 || id >= MAX_LR) return;
        lr_load_slot(id);
        if (!lr_cur.n[k]) return;
        static u32 us[MAX_D];
        for (int i = 0; i < lr_cur.n[k]; i++) us[i] = lr_cur.us[k][i];
        wup_ir_send(38000, us, lr_cur.n[k]);
    }
    ir_flash_until = now + 260;
    snprintf(last_action_msg, sizeof last_action_msg, "IR >> %s : %s", device_name(dev), KEY_NAMES[k]);
}

/* ============================================================================
 * Macros multi-appareils (6 macros x 4 etapes editables, /save/tvremote/macros.txt)
 * ============================================================================ */
#define NMACROS 6
#define MSTEPS  4

typedef struct {
    char name[20];
    int nsteps;
    int dev[MSTEPS];
    int key[MSTEPS];
} macro_t;

static macro_t macros[NMACROS] = {
    { "Soiree Cine",   3, { 0, 24, 0,  0 }, { K_POWER, K_POWER, K_INPUT, K_VOLU } },
    { "Mode Jeu",      3, { 0, 0,  24, 0 }, { K_POWER, K_INPUT, K_POWER, K_OK   } },
    { "Tout Eteindre", 3, { 0, 19, 24, 0 }, { K_POWER, K_POWER, K_POWER, K_MUTE } },
    { "TV + Barre",    3, { 0, 24, 24, 0 }, { K_POWER, K_POWER, K_VOLU,  K_VOLU } },
    { "Box TV",        3, { 0, 19, 19, 0 }, { K_POWER, K_POWER, K_OK,    K_OK   } },
    { "Silence Total", 2, { 0, 24, 0,  0 }, { K_MUTE,  K_MUTE,  K_MUTE,  K_MUTE } },
};

static void macros_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/tvremote");
    char buf[768];
    int o = 0;
    for (int i = 0; i < NMACROS; i++) {
        o += snprintf(buf + o, sizeof buf - (size_t)o, "%d %d %d %d %d %d %d %d %d\n",
                      macros[i].nsteps,
                      macros[i].dev[0], macros[i].key[0],
                      macros[i].dev[1], macros[i].key[1],
                      macros[i].dev[2], macros[i].key[2],
                      macros[i].dev[3], macros[i].key[3]);
    }
    fs_write(MACROS_PATH, buf, (u32)o);
}

static void macros_load(void) {
    if (!wup_fs_ok()) return;
    char buf[768];
    int n = fs_read(MACROS_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int i = 0;
    for (char *l = strtok(buf, "\r\n"); l && i < NMACROS; l = strtok(NULL, "\r\n"), i++) {
        int ns, d0, k0, d1, k1, d2, k2, d3, k3;
        if (sscanf(l, "%d %d %d %d %d %d %d %d %d", &ns, &d0, &k0, &d1, &k1, &d2, &k2, &d3, &k3) == 9) {
            if (ns < 1) ns = 1;
            if (ns > MSTEPS) ns = MSTEPS;
            macros[i].nsteps = ns;
            int ds[4] = { d0, d1, d2, d3 }, ks[4] = { k0, k1, k2, k3 };
            for (int s = 0; s < 4; s++) {
                macros[i].dev[s] = (ds[s] >= 0 && ds[s] < NBRANDS + MAX_LR) ? ds[s] : 0;
                macros[i].key[s] = (ks[s] >= 0 && ks[s] < NKEYS) ? ks[s] : K_POWER;
            }
        }
    }
}

/* Execution asynchrone d'une macro (pause 450 ms entre etapes) */
static int macro_run_idx = -1, macro_run_step = 0;
static u32 macro_next_ms;
static int macro_edit_idx = -1; /* >=0 : edition des etapes de la macro */

static void macro_start(int idx, u32 now) {
    if (idx < 0 || idx >= NMACROS) return;
    macro_run_idx = idx;
    macro_run_step = 0;
    macro_next_ms = now;
}

/* ============================================================================
 * Scanner Universel Power (TV-B-Gone)
 * ============================================================================ */
static int scan_on = 0, scan_idx = 0, scan_last_sent = 0;
static u32 scan_next_ms = 0;

static void scan_advance_to_power(void) {
    for (int tries = 0; tries < NBRANDS; tries++) {
        if (BRANDS[scan_idx].code[K_POWER] >= 0) return;
        scan_idx = (scan_idx + 1) % NBRANDS;
    }
}

/* ============================================================================
 * Apprentissage IR (thread dedie pour ne pas figer l'UI)
 * ============================================================================ */
static volatile int ir_learn_state = 0; /* 0: pret, 1: ecoute, 2: ok, -1: rien/erreur */
static volatile int ir_learn_cnt = 0;
static u32 ir_learn_buf[MAX_D];
static int ir_learn_thread = -1;
static int learn_slot = 0, learn_key = K_POWER;

static void ir_learn_worker(void *unused) {
    (void)unused;
    int n = wup_ir_learn(ir_learn_buf, MAX_D, 5000);
    if (n > 0) {
        ir_learn_cnt = n;
        ir_learn_state = 2;
    } else {
        ir_learn_cnt = 0;
        ir_learn_state = -1;
    }
}

static void ir_learn_start(void) {
    if (ir_learn_state == 1) return;
    if (ir_learn_thread >= 0) { wup_thread_join(ir_learn_thread, 100); ir_learn_thread = -1; }
    ir_learn_state = 1;
    ir_learn_cnt = 0;
    ir_learn_thread = wup_thread_start(ir_learn_worker, NULL, 4096, -1);
    if (ir_learn_thread < 0) ir_learn_state = -1;
}

/* ============================================================================
 * Preferences save/load
 * ============================================================================ */
static void prefs_load(void) {
    if (!wup_fs_ok()) return;
    char buf[64];
    int n = fs_read(PREFS_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int t = 0, d = 0, nd = 0;
    if (sscanf(buf, "%d %d %d", &t, &d, &nd) >= 2) {
        if (t >= 0 && t < THEME_COUNT) prefs.theme = t;
        if (d >= 0 && d < NBRANDS + MAX_LR) prefs.device = d;
        prefs.night_dim = nd ? 1 : 0;
    }
}

static void prefs_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/tvremote");
    char buf[48];
    int n = snprintf(buf, sizeof buf, "%d %d %d\n", prefs.theme, prefs.device, prefs.night_dim);
    if (n > 0) fs_write(PREFS_PATH, buf, (u32)n);
}

static void apply_backlight(void) {
    wup_backlight(prefs.night_dim ? 15 : wup_backlight_level());
}

/* ============================================================================
 * Primitives UI + Hit-testing unifie
 * ============================================================================ */
typedef struct { int x, y, w, h; } rect_t;

static int in_r(int tx, int ty, rect_t r) {
    return tx >= r.x && tx < r.x + r.w && ty >= r.y && ty < r.y + r.h;
}

enum { TAB_MAIN = 0, TAB_MEDIA = 1, TAB_MACROS = 2, TAB_DEVICES = 3, TAB_COUNT = 4 };
static int cur_tab = TAB_MAIN;
static int dev_cat = 0; /* 0: TV, 1: Box, 2: Audio, 3: Perso IR */
static int dev_page = 0;

/* Bouton tactile standard avec style actif/inactif/couleur */
static void draw_btn(rect_t r, const char *lbl, const char *sub, px_t bg, px_t bdr, px_t tc, int rad, int enabled) {
    const theme_t *th = cur_theme();
    px_t fbg = enabled ? bg : gfx_mix(th->card_bg, bg, 90);
    px_t ftc = enabled ? tc : th->txt_dim;
    gfx_rrect(r.x, r.y, r.w, r.h, rad, fbg, 256);
    gfx_rrect_outline(r.x, r.y, r.w, r.h, rad, 1, enabled ? bdr : th->card_bdr);
    if (sub && sub[0]) {
        gfx_text_c(&font_body,  r.x + r.w / 2, r.y + r.h / 2 - 2, lbl, ftc);
        gfx_text_c(&font_small, r.x + r.w / 2, r.y + r.h / 2 + 18, sub, enabled ? gfx_mix(ftc, th->txt_dim, 90) : th->txt_dim);
    } else {
        const font_t *f = (r.h >= 52 && gfx_text_w(&font_body, lbl) < r.w - 14) ? &font_body : &font_small;
        gfx_text_c(f, r.x + r.w / 2, r.y + (r.h + f->ascent) / 2 - 2, lbl, ftc);
    }
}

/* Liste de zones cliquables construite a chaque rendu */
#define MAX_HITS 64
enum {
    ACT_NONE = 0, ACT_KEY, ACT_TAB, ACT_THEME, ACT_NIGHT, ACT_QUIT,
    ACT_MACRO_RUN, ACT_MACRO_EDIT, ACT_MACRO_BACK, ACT_MSTEP_DEV, ACT_MSTEP_KEY, ACT_MSTEP_CNT,
    ACT_SCAN_TOGGLE, ACT_SCAN_NEXT, ACT_SCAN_PICK,
    ACT_DEVCAT, ACT_DEV_PICK, ACT_DEV_PAGE,
    ACT_LR_SLOT, ACT_LR_USE, ACT_LR_KEY_PREV, ACT_LR_KEY_NEXT, ACT_LR_CAPTURE, ACT_LR_TEST, ACT_LR_CLEAR
};

static struct { rect_t r; int act, arg; } hits[MAX_HITS];
static int nhits;

static void add_hit(rect_t r, int act, int arg) {
    if (nhits < MAX_HITS) { hits[nhits].r = r; hits[nhits].act = act; hits[nhits].arg = arg; nhits++; }
}

/* ============================================================================
 * Rendu En-tete & Barre d'onglets
 * ============================================================================ */
static void draw_header(u32 now, const theme_t *th) {
    gfx_fill(0, 0, GFX_W, 52, th->hdr_bg);
    gfx_fill(0, 52, GFX_W, 1, th->card_bdr);

    /* Logo + Titre */
    gfx_rrect(14, 11, 30, 30, 8, th->accent, 256);
    gfx_circle(29, 22, 4, th->hdr_bg, 256);
    gfx_rrect(22, 29, 14, 7, 3, th->hdr_bg, 256);
    gfx_text(&font_label, 52, 35, "TV Remote Pro", th->txt);

    /* Pilule Appareil Actif (cliquable -> Onglet 4) */
    rect_t r_dev = { 244, 10, 218, 32 };
    gfx_rrect(r_dev.x, r_dev.y, r_dev.w, r_dev.h, 16, th->btn_bg, 256);
    gfx_rrect_outline(r_dev.x, r_dev.y, r_dev.w, r_dev.h, 16, 1, th->accent);
    char dtxt[32];
    snprintf(dtxt, sizeof dtxt, "%.19s v", device_name(prefs.device));
    gfx_text_c(&font_small, r_dev.x + r_dev.w / 2, r_dev.y + 22, dtxt, th->accent);
    add_hit(r_dev, ACT_TAB, TAB_DEVICES);

    /* Temoin d'emission IR en direct */
    int tx_on = (int)(ir_flash_until - now) > 0;
    gfx_circle(480, 26, 7, tx_on ? th->accent : th->card_bdr, 256);
    if (tx_on) gfx_text(&font_small, 492, 32, "IR >>", th->accent);

    /* Boutons rapides Theme & Nuit 15% */
    rect_t r_th = { 548, 10, 80, 32 };
    draw_btn(r_th, th->name, NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
    add_hit(r_th, ACT_THEME, 0);

    rect_t r_ng = { 636, 10, 72, 32 };
    draw_btn(r_ng, prefs.night_dim ? "15%" : "Nuit", NULL,
             prefs.night_dim ? th->btn_hi : th->btn_bg,
             prefs.night_dim ? th->accent : th->btn_bdr,
             prefs.night_dim ? RGB(255, 255, 255) : th->txt, 10, 1);
    add_hit(r_ng, ACT_NIGHT, 0);

    /* Batterie + Quitter */
    int chg = 0, batt = wup_battery(&chg);
    char bs[12];
    snprintf(bs, sizeof bs, "%d%%", batt >= 0 ? batt : 0);
    gfx_text(&font_small, 718, 32, bs, th->txt_dim);

    rect_t r_q = { 768, 10, 74, 32 };
    draw_btn(r_q, "Quitter", NULL, th->btn_bg, th->err, th->err, 10, 1);
    add_hit(r_q, ACT_QUIT, 0);
}

static void draw_tabs(const theme_t *th) {
    gfx_fill(0, 424, GFX_W, 56, th->hdr_bg);
    gfx_fill(0, 424, GFX_W, 1, th->card_bdr);
    static const char *const TABS[TAB_COUNT] = {
        "1. Telecom", "2. Media & 123", "3. Macros & Scan", "4. Appareils & IR"
    };
    int w = 202, gap = 8, x0 = 14;
    for (int i = 0; i < TAB_COUNT; i++) {
        rect_t r = { x0 + i * (w + gap), 432, w, 40 };
        int on = (cur_tab == i);
        draw_btn(r, TABS[i], NULL, on ? th->btn_hi : th->btn_bg,
                 on ? th->accent : th->btn_bdr,
                 on ? RGB(255, 255, 255) : th->txt, 12, 1);
        add_hit(r, ACT_TAB, i);
    }
}

/* ============================================================================
 * ONGLET 1 : Telecommande Principale (Power, D-Pad, Vol/Ch, Couleurs R/V/J/B)
 * ============================================================================ */
static void draw_tab_main(const theme_t *th) {
    int dev = prefs.device;

    /* ---- Colonne Gauche : Power, Source, Muet, Menu, Guide, Info, Sub, Format ---- */
    struct { rect_t r; int k; const char *lbl; const char *sub; int red; } lefts[] = {
        { { 18,  64, 114, 62 }, K_POWER,  "POWER",   NULL,  1 },
        { { 142, 64, 114, 62 }, K_INPUT,  "Source",  "Y",   0 },
        { { 18, 136, 114, 58 }, K_MUTE,   "Muet",    "X",   0 },
        { { 142,136, 114, 58 }, K_MENU,   "Menu",    NULL,  0 },
        { { 18, 204, 114, 56 }, K_GUIDE,  "Guide",   NULL,  0 },
        { { 142,204, 114, 56 }, K_INFO,   "Info",    NULL,  0 },
        { { 18, 270, 114, 54 }, K_SUB,    "Sous-t.", NULL,  0 },
        { { 142,270, 114, 54 }, K_ASPECT, "Format",  NULL,  0 },
    };
    for (unsigned i = 0; i < sizeof lefts / sizeof lefts[0]; i++) {
        int en = device_has_key(dev, lefts[i].k);
        px_t bg = lefts[i].red ? th->err : th->btn_bg;
        px_t tc = lefts[i].red ? RGB(255, 255, 255) : th->txt;
        draw_btn(lefts[i].r, lefts[i].lbl, lefts[i].sub, bg, lefts[i].red ? th->err : th->btn_bdr, tc, 14, en);
        add_hit(lefts[i].r, ACT_KEY, lefts[i].k);
    }

    /* Carte info raccourcis boutons physiques + statut IR */
    gfx_rrect(18, 336, 238, 76, 12, th->card_bg, 256);
    gfx_rrect_outline(18, 336, 238, 76, 12, 1, th->card_bdr);
    gfx_text(&font_small, 28, 358, "Boutons GamePad actifs :", th->accent);
    gfx_text(&font_small, 28, 378, "Croix=Nav  A=OK  B=Ret", th->txt_dim);
    gfx_text(&font_small, 28, 398, "L/R=Vol  ZL/ZR=Ch  X/Y", th->txt_dim);

    /* ---- Centre : D-Pad Circulaire + Retour/Accueil + 4 Boutons Couleur ---- */
    int cx = 427, cy = 178, R = 108;
    gfx_circle(cx, cy, R, th->card_bg, 256);
    gfx_rrect_outline(cx - R, cy - R, 2 * R, 2 * R, R, 2, th->card_bdr);

    struct { rect_t r; int k; const char *lbl; } dirs[4] = {
        { { cx - 32, cy - 96, 64, 50 }, K_UP,    "^" },
        { { cx - 32, cy + 46, 64, 50 }, K_DOWN,  "v" },
        { { cx - 96, cy - 26, 52, 52 }, K_LEFT,  "<" },
        { { cx + 44, cy - 26, 52, 52 }, K_RIGHT, ">" },
    };
    for (int i = 0; i < 4; i++) {
        int en = device_has_key(dev, dirs[i].k);
        draw_btn(dirs[i].r, dirs[i].lbl, NULL, th->btn_bg, th->btn_bdr, th->txt, 14, en);
        add_hit(dirs[i].r, ACT_KEY, dirs[i].k);
    }
    rect_t r_ok = { cx - 40, cy - 40, 80, 80 };
    draw_btn(r_ok, "OK", "A", th->btn_hi, th->accent, RGB(255, 255, 255), 40, device_has_key(dev, K_OK));
    add_hit(r_ok, ACT_KEY, K_OK);

    rect_t r_bck = { 286, 300, 134, 44 };
    rect_t r_hom = { 434, 300, 134, 44 };
    draw_btn(r_bck, "< Retour (B)", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, device_has_key(dev, K_BACK));
    draw_btn(r_hom, "Accueil", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, device_has_key(dev, K_HOME));
    add_hit(r_bck, ACT_KEY, K_BACK);
    add_hit(r_hom, ACT_KEY, K_HOME);

    /* Barre des 4 boutons couleur (Rouge, Vert, Jaune, Bleu) */
    static const int CKEYS[4] = { K_RED, K_GREEN, K_YELLOW, K_BLUE };
    static const char *const CLBLS[4] = { "Rouge", "Vert", "Jaune", "Bleu" };
    px_t ccols[4] = { RGB(0xDC, 0x26, 0x26), RGB(0x16, 0xA3, 0x4A), RGB(0xD9, 0x77, 0x06), RGB(0x25, 0x63, 0xEB) };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 286 + i * 72, 356, 66, 48 };
        int en = device_has_key(dev, CKEYS[i]);
        draw_btn(r, CLBLS[i], NULL, ccols[i], ccols[i], RGB(255, 255, 255), 12, en);
        add_hit(r, ACT_KEY, CKEYS[i]);
    }

    /* ---- Colonne Droite : Pilules VOL +/- et CH +/- + acces rapide 123 / Media ---- */
    for (int i = 0; i < 2; i++) {
        int px = 598 + i * 124, py = 64, pw = 114, ph = 276;
        gfx_rrect(px, py, pw, ph, 26, th->card_bg, 256);
        gfx_rrect_outline(px, py, pw, ph, 26, 2, th->card_bdr);

        rect_t r_up = { px + 10, py + 10, pw - 20, 84 };
        rect_t r_dn = { px + 10, py + ph - 94, pw - 20, 84 };
        int kup = i == 0 ? K_VOLU : K_CHU;
        int kdn = i == 0 ? K_VOLD : K_CHD;
        draw_btn(r_up, i == 0 ? "VOL +" : "CH +", i == 0 ? "R" : "ZR", th->btn_bg, th->btn_bdr, th->txt, 18, device_has_key(dev, kup));
        draw_btn(r_dn, i == 0 ? "VOL -" : "CH -", i == 0 ? "L" : "ZL", th->btn_bg, th->btn_bdr, th->txt, 18, device_has_key(dev, kdn));
        add_hit(r_up, ACT_KEY, kup);
        add_hit(r_dn, ACT_KEY, kdn);

        gfx_text_c(&font_body, px + pw / 2, py + ph / 2 + 6, i == 0 ? "VOL" : "CH", th->accent);
    }

    rect_t r_123 = { 598, 356, 114, 48 };
    rect_t r_med = { 722, 356, 114, 48 };
    draw_btn(r_123, "123", NULL, th->btn_bg, th->accent, th->accent, 14, 1);
    draw_btn(r_med, "Media >", NULL, th->btn_bg, th->accent, th->accent, 14, 1);
    add_hit(r_123, ACT_TAB, TAB_MEDIA);
    add_hit(r_med, ACT_TAB, TAB_MEDIA);
}

/* ============================================================================
 * ONGLET 2 : Pave Numerique 123 & Bloc Multimedia Complet
 * ============================================================================ */
static void draw_tab_media(const theme_t *th) {
    int dev = prefs.device;

    /* Carte Gauche : Pave numerique 0-9 */
    gfx_rrect(18, 64, 396, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(18, 64, 396, 348, 16, 1, th->card_bdr);
    gfx_text(&font_body, 34, 92, "PAVE NUMERIQUE (123)", th->accent);

    static const int NKS[12] = { K_1, K_2, K_3, K_4, K_5, K_6, K_7, K_8, K_9, K_DASH, K_0, K_ENTER };
    static const char *const NLS[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", "0", "OK" };
    for (int i = 0; i < 12; i++) {
        rect_t r = { 34 + (i % 3) * 124, 108 + (i / 3) * 74, 114, 64 };
        int en = device_has_key(dev, NKS[i]);
        draw_btn(r, NLS[i], NULL, i == 11 ? th->btn_hi : th->btn_bg,
                 i == 11 ? th->accent : th->btn_bdr,
                 i == 11 ? RGB(255, 255, 255) : th->txt, 14, en);
        add_hit(r, ACT_KEY, NKS[i]);
    }

    /* Carte Droite : Multimedia & Couleurs */
    gfx_rrect(430, 64, 406, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(430, 64, 406, 348, 16, 1, th->card_bdr);
    gfx_text(&font_body, 446, 92, "MULTIMEDIA & COULEURS", th->accent);

    /* Transport haut */
    static const int TKS[4] = { K_PREV, K_REW, K_FWD, K_NEXT };
    static const char *const TLS[4] = { "|<", "<<", ">>", ">|" };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 446 + i * 95, 108, 88, 60 };
        draw_btn(r, TLS[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 14, device_has_key(dev, TKS[i]));
        add_hit(r, ACT_KEY, TKS[i]);
    }

    /* Play / Pause / Stop */
    rect_t r_pl = { 446, 180, 120, 66 };
    rect_t r_pa = { 574, 180, 120, 66 };
    rect_t r_st = { 702, 180, 118, 66 };
    draw_btn(r_pl, "PLAY",  NULL, th->ok,   th->ok,   RGB(255, 255, 255), 14, device_has_key(dev, K_PLAY));
    draw_btn(r_pa, "PAUSE", NULL, th->warn, th->warn, RGB(255, 255, 255), 14, device_has_key(dev, K_PAUSE));
    draw_btn(r_st, "STOP",  NULL, th->err,  th->err,  RGB(255, 255, 255), 14, device_has_key(dev, K_STOP));
    add_hit(r_pl, ACT_KEY, K_PLAY);
    add_hit(r_pa, ACT_KEY, K_PAUSE);
    add_hit(r_st, ACT_KEY, K_STOP);

    /* Guide / Info / Sous-titres / Format */
    static const int EKS[4] = { K_GUIDE, K_INFO, K_SUB, K_ASPECT };
    static const char *const ELS[4] = { "Guide", "Info", "Sous-t.", "Format" };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 446 + i * 95, 260, 88, 56 };
        draw_btn(r, ELS[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 12, device_has_key(dev, EKS[i]));
        add_hit(r, ACT_KEY, EKS[i]);
    }

    /* 4 Couleurs */
    static const int CKS[4] = { K_RED, K_GREEN, K_YELLOW, K_BLUE };
    static const char *const CLS[4] = { "Rouge", "Vert", "Jaune", "Bleu" };
    px_t ccs[4] = { RGB(0xDC, 0x26, 0x26), RGB(0x16, 0xA3, 0x4A), RGB(0xD9, 0x77, 0x06), RGB(0x25, 0x63, 0xEB) };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 446 + i * 95, 330, 88, 62 };
        draw_btn(r, CLS[i], NULL, ccs[i], ccs[i], RGB(255, 255, 255), 14, device_has_key(dev, CKS[i]));
        add_hit(r, ACT_KEY, CKS[i]);
    }
}

/* ============================================================================
 * ONGLET 3 : 6 Macros Multi-Appareils & Scanner Universel Power (TV-B-Gone)
 * ============================================================================ */
static void draw_tab_macros(const theme_t *th) {
    /* Carte Gauche : Macros */
    gfx_rrect(18, 64, 480, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(18, 64, 480, 348, 16, 1, th->card_bdr);

    if (macro_edit_idx >= 0 && macro_edit_idx < NMACROS) {
        macro_t *m = &macros[macro_edit_idx];
        char hdr[48];
        snprintf(hdr, sizeof hdr, "EDITER : %s", m->name);
        gfx_text(&font_body, 34, 92, hdr, th->accent);

        rect_t r_cnt = { 290, 72, 102, 32 };
        char cs[20];
        snprintf(cs, sizeof cs, "%d etapes", m->nsteps);
        draw_btn(r_cnt, cs, NULL, th->btn_bg, th->accent, th->accent, 10, 1);
        add_hit(r_cnt, ACT_MSTEP_CNT, 0);

        rect_t r_bk = { 400, 72, 84, 32 };
        draw_btn(r_bk, "Valider", NULL, th->ok, th->ok, RGB(255, 255, 255), 10, 1);
        add_hit(r_bk, ACT_MACRO_BACK, 0);

        for (int s = 0; s < m->nsteps; s++) {
            int y = 118 + s * 68;
            char sl[16];
            snprintf(sl, sizeof sl, "#%d", s + 1);
            gfx_text(&font_body, 34, y + 34, sl, th->txt_dim);

            rect_t rd = { 66, y, 224, 54 };
            draw_btn(rd, device_name(m->dev[s]), "Appareil (clic)", th->btn_bg, th->btn_bdr, th->txt, 12, 1);
            add_hit(rd, ACT_MSTEP_DEV, s);

            rect_t rk = { 300, y, 184, 54 };
            draw_btn(rk, KEY_NAMES[m->key[s]], "Touche (clic)", th->btn_bg, th->accent, th->accent, 12, 1);
            add_hit(rk, ACT_MSTEP_KEY, s);
        }
    } else {
        gfx_text(&font_body, 34, 92, "MACROS MULTI-APPAREILS (1 CLIC)", th->accent);
        gfx_text(&font_small, 34, 112, last_action_msg, th->txt_dim);

        for (int i = 0; i < NMACROS; i++) {
            int col = i % 2, row = i / 2;
            int x = 32 + col * 228, y = 126 + row * 92;
            rect_t r_run = { x, y, 166, 78 };
            rect_t r_ed  = { x + 170, y, 50, 78 };
            char sub[32];
            snprintf(sub, sizeof sub, "%d actions IR", macros[i].nsteps);
            int running = (macro_run_idx == i);
            draw_btn(r_run, macros[i].name, sub,
                     running ? th->ok : th->btn_bg,
                     running ? th->ok : th->btn_bdr,
                     running ? RGB(255, 255, 255) : th->txt, 14, 1);
            draw_btn(r_ed, "Edit", NULL, th->btn_bg, th->accent, th->accent, 12, 1);
            add_hit(r_run, ACT_MACRO_RUN, i);
            add_hit(r_ed,  ACT_MACRO_EDIT, i);
        }
    }

    /* Carte Droite : Scanner Universel Power (TV-B-Gone) */
    gfx_rrect(512, 64, 324, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(512, 64, 324, 348, 16, 1, scan_on ? th->accent : th->card_bdr);
    gfx_text(&font_body, 528, 92, "SCAN POWER (TV-B-GONE)", th->accent);
    gfx_text(&font_small, 528, 114, "Teste tous les codes Power TV", th->txt_dim);

    /* Boite marque en cours */
    gfx_rrect(528, 128, 292, 86, 12, th->btn_bg, 256);
    gfx_rrect_outline(528, 128, 292, 86, 12, 1, scan_on ? th->accent : th->btn_bdr);
    gfx_text_c(&font_label, 674, 162, BRANDS[scan_idx].name, scan_on ? th->accent : th->txt);
    char sc_sub[40];
    snprintf(sc_sub, sizeof sc_sub, "Marque %d / %d  %s", scan_idx + 1, NBRANDS, scan_on ? "(SCAN ACTIF)" : "(En pause)");
    gfx_text_c(&font_small, 674, 186, sc_sub, th->txt_dim);

    /* Barre de progression */
    gfx_rrect(544, 198, 260, 8, 4, th->card_bg, 256);
    int pw = ((scan_idx + 1) * 260) / NBRANDS;
    if (pw > 0) gfx_rrect(544, 198, pw, 8, 4, th->accent, 256);

    rect_t r_st = { 528, 228, 292, 50 };
    draw_btn(r_st, scan_on ? "Pause Scan" : "Demarrer Scan Auto", NULL,
             scan_on ? th->warn : th->btn_hi,
             scan_on ? th->warn : th->accent,
             RGB(255, 255, 255), 14, 1);
    add_hit(r_st, ACT_SCAN_TOGGLE, 0);

    rect_t r_nx = { 528, 288, 292, 46 };
    draw_btn(r_nx, "Tester marque suivante >", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    add_hit(r_nx, ACT_SCAN_NEXT, 0);

    rect_t r_ok = { 528, 344, 292, 52 };
    draw_btn(r_ok, "Ca a marche ! Choisir", NULL, th->ok, th->ok, RGB(255, 255, 255), 14, 1);
    add_hit(r_ok, ACT_SCAN_PICK, 0);
}

/* ============================================================================
 * ONGLET 4 : 29 Appareils (TV / Box / Audio) & 12 Telecommandes Perso IR
 * ============================================================================ */
static void draw_tab_devices(const theme_t *th) {
    static const char *const CATS[4] = { "TV Europe/Monde (19)", "Box & Lecteurs (5)", "Audio & Barres (5)", "Apprentissage IR (12)" };
    int w = 198, gap = 10, x0 = 18;
    for (int i = 0; i < 4; i++) {
        rect_t r = { x0 + i * (w + gap), 62, w, 38 };
        int on = (dev_cat == i);
        draw_btn(r, CATS[i], NULL, on ? th->btn_hi : th->btn_bg,
                 on ? th->accent : th->btn_bdr,
                 on ? RGB(255, 255, 255) : th->txt, 12, 1);
        add_hit(r, ACT_DEVCAT, i);
    }

    if (dev_cat < 3) {
        /* Liste des appareils de la categorie */
        int list[32], cnt = 0;
        for (int i = 0; i < NBRANDS; i++) if (BRANDS[i].cat == dev_cat) list[cnt++] = i;
        int per_page = 12;
        int pages = (cnt + per_page - 1) / per_page;
        if (dev_page >= pages) dev_page = 0;
        int start = dev_page * per_page;
        static const char *const PNAMES[] = { "Samsung", "NEC", "Sony", "RC-5", "Panasonic", "JVC", "Sharp" };

        for (int k = 0; k < per_page && start + k < cnt; k++) {
            int bi = list[start + k];
            int col = k % 3, row = k / 3;
            rect_t r = { 18 + col * 278, 112 + row * 66, 266, 56 };
            int sel = (prefs.device == bi);
            char sub[32];
            snprintf(sub, sizeof sub, "%s%s", PNAMES[BRANDS[bi].proto], sel ? "  [ACTIF]" : "");
            draw_btn(r, BRANDS[bi].name, sub,
                     sel ? th->btn_hi : th->card_bg,
                     sel ? th->accent : th->card_bdr,
                     sel ? RGB(255, 255, 255) : th->txt, 14, 1);
            add_hit(r, ACT_DEV_PICK, bi);
        }

        if (pages > 1) {
            rect_t rp = { 18, 378, 140, 36 };
            rect_t rn = { 696, 378, 140, 36 };
            draw_btn(rp, "< Page prec.", NULL, th->btn_bg, th->btn_bdr, th->txt, 10, dev_page > 0);
            draw_btn(rn, "Page suiv. >", NULL, th->btn_bg, th->btn_bdr, th->txt, 10, dev_page + 1 < pages);
            add_hit(rp, ACT_DEV_PAGE, -1);
            add_hit(rn, ACT_DEV_PAGE, +1);
            char ps[24];
            snprintf(ps, sizeof ps, "Page %d / %d", dev_page + 1, pages);
            gfx_text_c(&font_small, GFX_W / 2, 401, ps, th->txt_dim);
        }
        return;
    }

    /* Mode Apprentissage IR (12 emplacements perso) */
    gfx_rrect(18, 110, 412, 304, 16, th->card_bg, 256);
    gfx_rrect_outline(18, 110, 412, 304, 16, 1, th->card_bdr);
    gfx_text(&font_body, 34, 136, "12 TELECOMMANDES PERSO", th->accent);

    for (int i = 0; i < MAX_LR; i++) {
        int col = i % 3, row = i / 3;
        rect_t r = { 30 + col * 130, 148 + row * 64, 122, 54 };
        int sel = (learn_slot == i);
        int active = (prefs.device == NBRANDS + i);
        char sub[20];
        snprintf(sub, sizeof sub, "%d/42%s", lr_counts[i], active ? " *" : "");
        draw_btn(r, lr_names[i], sub,
                 sel ? th->btn_hi : th->btn_bg,
                 sel ? th->accent : th->btn_bdr,
                 sel ? RGB(255, 255, 255) : th->txt, 12, 1);
        add_hit(r, ACT_LR_SLOT, i);
    }

    /* Panneau droit : capture & test de la touche selectionnee */
    lr_load_slot(learn_slot);
    gfx_rrect(444, 110, 392, 304, 16, th->card_bg, 256);
    gfx_rrect_outline(444, 110, 392, 304, 16, 1, th->card_bdr);
    char lhdr[48];
    snprintf(lhdr, sizeof lhdr, "APPRENTISSAGE : %s", lr_cur.name);
    gfx_text(&font_body, 460, 136, lhdr, th->accent);

    /* Selecteur de touche (< Touche >) */
    rect_t r_kp = { 460, 152, 54, 48 };
    rect_t r_kn = { 766, 152, 54, 48 };
    draw_btn(r_kp, "<", NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    draw_btn(r_kn, ">", NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    add_hit(r_kp, ACT_LR_KEY_PREV, 0);
    add_hit(r_kn, ACT_LR_KEY_NEXT, 0);

    gfx_rrect(522, 152, 236, 48, 12, th->btn_bg, 256);
    gfx_rrect_outline(522, 152, 236, 48, 12, 1, lr_cur.n[learn_key] ? th->ok : th->btn_bdr);
    char kbuf[40];
    snprintf(kbuf, sizeof kbuf, "%s (%d/%d)", KEY_NAMES[learn_key], learn_key + 1, NKEYS);
    gfx_text_c(&font_body, 640, 183, kbuf, lr_cur.n[learn_key] ? th->ok : th->txt);

    /* Statut capture IR */
    const char *st_s = "Pointez la telecommande en haut (30 cm)";
    px_t st_c = th->txt_dim;
    char st_dyn[64];
    if (ir_learn_state == 1) {
        st_s = "ECOUTE IR EN COURS... Appuyez !";
        st_c = th->warn;
    } else if (ir_learn_state == 2) {
        snprintf(st_dyn, sizeof st_dyn, "Capture OK ! (%d impulsions sauvees)", ir_learn_cnt);
        st_s = st_dyn; st_c = th->ok;
    } else if (ir_learn_state == -1) {
        st_s = "Aucun signal capte (reessayez plus pres)";
        st_c = th->err;
    } else if (lr_cur.n[learn_key] > 0) {
        snprintf(st_dyn, sizeof st_dyn, "Touche enregistree (%u impulsions)", (unsigned)lr_cur.n[learn_key]);
        st_s = st_dyn; st_c = th->ok;
    }
    gfx_text_c(&font_small, 640, 224, st_s, st_c);

    rect_t r_cap = { 460, 240, 360, 52 };
    draw_btn(r_cap, ir_learn_state == 1 ? "Ecoute IR (5s)..." : "Capturer IR cette touche (5s)", NULL,
             ir_learn_state == 1 ? th->warn : th->btn_hi,
             ir_learn_state == 1 ? th->warn : th->accent,
             RGB(255, 255, 255), 14, 1);
    add_hit(r_cap, ACT_LR_CAPTURE, 0);

    rect_t r_tst = { 460, 302, 114, 46 };
    rect_t r_use = { 582, 302, 126, 46 };
    rect_t r_clr = { 716, 302, 104, 46 };
    draw_btn(r_tst, "Tester",   NULL, th->btn_bg, th->btn_bdr, th->txt, 12, lr_cur.n[learn_key] > 0);
    draw_btn(r_use, "Utiliser", NULL, th->ok,     th->ok,      RGB(255, 255, 255), 12, 1);
    draw_btn(r_clr, "Effacer",  NULL, th->btn_bg, th->err,     th->err, 12, lr_cur.n[learn_key] > 0);
    add_hit(r_tst, ACT_LR_TEST, 0);
    add_hit(r_use, ACT_LR_USE, 0);
    add_hit(r_clr, ACT_LR_CLEAR, 0);

    gfx_text_c(&font_small, 640, 384, "Import auto des /config/learned0..7 inclus", th->txt_dim);
}

/* ============================================================================
 * Rendu complet
 * ============================================================================ */
static void draw_screen(u32 now) {
    const theme_t *th = cur_theme();
    nhits = 0;
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);
    draw_header(now, th);
    if (cur_tab == TAB_MAIN) draw_tab_main(th);
    else if (cur_tab == TAB_MEDIA) draw_tab_media(th);
    else if (cur_tab == TAB_MACROS) draw_tab_macros(th);
    else draw_tab_devices(th);
    draw_tabs(th);
    gfx_present_all();
}

/* ============================================================================
 * Boucle principale
 * ============================================================================ */
int main(void) {
    last_clk = CLOCK;
    wup_screen();
    wup_audio_open();

    prefs_load();
    macros_load();
    lr_scan_all();
    apply_backlight();

    u32 now = clock_ms();
    draw_screen(now);

    unsigned held = wup_buttons();
    int touch_prev = 0;
    u32 rep_ms = 0, stick_ms = 0, last_flash_state = 0;
    int dirty = 0;

    for (;;) {
        wup_sleep(16);
        now = clock_ms();

        /* Arret non bloquant de la vibration */
        if (haptic_on && (int)(now - haptic_until) >= 0) {
            wup_rumble(0);
            haptic_on = 0;
        }

        /* Extinction du temoin IR */
        u32 flash_on = ((int)(ir_flash_until - now) > 0) ? 1u : 0u;
        if (flash_on != last_flash_state) {
            last_flash_state = flash_on;
            dirty = 1;
        }

        /* Fin de capture IR dans le thread */
        if (ir_learn_state == 2 && ir_learn_thread >= 0) {
            wup_thread_join(ir_learn_thread, 200);
            ir_learn_thread = -1;
            lr_load_slot(learn_slot);
            int c = ir_learn_cnt > MAX_D ? MAX_D : ir_learn_cnt;
            lr_cur.n[learn_key] = (u16)c;
            for (int i = 0; i < c; i++) lr_cur.us[learn_key][i] = (u16)(ir_learn_buf[i] > 65535u ? 65535u : ir_learn_buf[i]);
            lr_save_current();
            feedback_click(now, 60);
            dirty = 1;
        } else if (ir_learn_state == -1 && ir_learn_thread >= 0) {
            wup_thread_join(ir_learn_thread, 200);
            ir_learn_thread = -1;
            dirty = 1;
        }

        /* Execution pas-a-pas d'une macro multi-appareils */
        if (macro_run_idx >= 0 && (int)(now - macro_next_ms) >= 0) {
            macro_t *m = &macros[macro_run_idx];
            if (macro_run_step < m->nsteps) {
                send_device_key(m->dev[macro_run_step], m->key[macro_run_step], now);
                feedback_click(now, 25);
                macro_run_step++;
                macro_next_ms = now + 480;
                dirty = 1;
            } else {
                macro_run_idx = -1;
                dirty = 1;
            }
        }

        /* Execution automatique du Scanner Universel Power (TV-B-Gone) */
        if (scan_on && (int)(now - scan_next_ms) >= 0) {
            scan_advance_to_power();
            send_device_key(scan_idx, K_POWER, now);
            scan_last_sent = scan_idx;
            feedback_click(now, 20);
            scan_idx = (scan_idx + 1) % NBRANDS;
            scan_advance_to_power();
            scan_next_ms = now + 750;
            dirty = 1;
        }

        /* Entrees physiques du GamePad (pilotage TV meme dans le noir !) */
        unsigned b = wup_buttons();
        unsigned pressed = b & ~held;
        held = b;

        if (pressed & (WUP_HOME | WUP_TV)) break;
        if (pressed & WUP_PLUS)  { cur_tab = (cur_tab + 1) % TAB_COUNT; macro_edit_idx = -1; feedback_click(now, 15); dirty = 1; }
        if (pressed & WUP_MINUS) { cur_tab = (cur_tab + TAB_COUNT - 1) % TAB_COUNT; macro_edit_idx = -1; feedback_click(now, 15); dirty = 1; }

        if (cur_tab == TAB_MAIN || cur_tab == TAB_MEDIA) {
            int pkey = -1;
            if (pressed & WUP_UP)    pkey = K_UP;
            else if (pressed & WUP_DOWN)  pkey = K_DOWN;
            else if (pressed & WUP_LEFT)  pkey = K_LEFT;
            else if (pressed & WUP_RIGHT) pkey = K_RIGHT;
            else if (pressed & WUP_A)     pkey = K_OK;
            else if (pressed & WUP_B)     pkey = K_BACK;
            else if (pressed & WUP_X)     pkey = K_MUTE;
            else if (pressed & WUP_Y)     pkey = K_INPUT;
            else if (pressed & WUP_R)     pkey = K_VOLU;
            else if (pressed & WUP_L)     pkey = K_VOLD;
            else if (pressed & WUP_ZR)    pkey = K_CHU;
            else if (pressed & WUP_ZL)    pkey = K_CHD;

            if (pkey >= 0) {
                send_device_key(prefs.device, pkey, now);
                feedback_click(now, 25);
                rep_ms = now + 420;
                dirty = 1;
            } else if ((b & (WUP_L | WUP_R | WUP_ZL | WUP_ZR | WUP_UP | WUP_DOWN | WUP_LEFT | WUP_RIGHT)) && (int)(now - rep_ms) >= 0) {
                int rkey = (b & WUP_R) ? K_VOLU : (b & WUP_L) ? K_VOLD :
                           (b & WUP_ZR) ? K_CHU : (b & WUP_ZL) ? K_CHD :
                           (b & WUP_UP) ? K_UP : (b & WUP_DOWN) ? K_DOWN :
                           (b & WUP_LEFT) ? K_LEFT : K_RIGHT;
                send_device_key(prefs.device, rkey, now);
                rep_ms = now + 220;
                dirty = 1;
            }

            /* Stick gauche -> navigation TV */
            if ((int)(now - stick_ms) >= 0) {
                int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
                int sk = sy > 520 ? K_UP : sy < -520 ? K_DOWN : sx < -520 ? K_LEFT : sx > 520 ? K_RIGHT : -1;
                if (sk >= 0) {
                    send_device_key(prefs.device, sk, now);
                    feedback_click(now, 15);
                    stick_ms = now + 280;
                    dirty = 1;
                }
            }
        }

        /* Entrees tactiles */
        int tx = 0, ty = 0;
        int touched = wup_touch(&tx, &ty);
        if (touched && !touch_prev) {
            for (int i = 0; i < nhits; i++) {
                if (!in_r(tx, ty, hits[i].r)) continue;
                int act = hits[i].act, arg = hits[i].arg;
                if (act == ACT_QUIT) goto quit_app;
                if (act == ACT_KEY) {
                    send_device_key(prefs.device, arg, now);
                    feedback_click(now, 25);
                    dirty = 1;
                } else if (act == ACT_TAB) {
                    cur_tab = arg; macro_edit_idx = -1; scan_on = 0;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_THEME) {
                    prefs.theme = (prefs.theme + 1) % THEME_COUNT;
                    prefs_save(); feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_NIGHT) {
                    prefs.night_dim = !prefs.night_dim;
                    apply_backlight(); prefs_save(); feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_MACRO_RUN) {
                    macro_start(arg, now); feedback_click(now, 25); dirty = 1;
                } else if (act == ACT_MACRO_EDIT) {
                    macro_edit_idx = arg; feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_MACRO_BACK) {
                    macros_save(); macro_edit_idx = -1; feedback_click(now, 20); dirty = 1;
                } else if (act == ACT_MSTEP_CNT && macro_edit_idx >= 0) {
                    macros[macro_edit_idx].nsteps = (macros[macro_edit_idx].nsteps % MSTEPS) + 1;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_MSTEP_DEV && macro_edit_idx >= 0) {
                    macros[macro_edit_idx].dev[arg] = (macros[macro_edit_idx].dev[arg] + 1) % (NBRANDS + MAX_LR);
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_MSTEP_KEY && macro_edit_idx >= 0) {
                    macros[macro_edit_idx].key[arg] = (macros[macro_edit_idx].key[arg] + 1) % NKEYS;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_SCAN_TOGGLE) {
                    scan_on = !scan_on; scan_next_ms = now;
                    feedback_click(now, 20); dirty = 1;
                } else if (act == ACT_SCAN_NEXT) {
                    scan_on = 0; scan_idx = (scan_idx + 1) % NBRANDS; scan_advance_to_power();
                    send_device_key(scan_idx, K_POWER, now);
                    scan_last_sent = scan_idx;
                    feedback_click(now, 25); dirty = 1;
                } else if (act == ACT_SCAN_PICK) {
                    scan_on = 0;
                    prefs.device = scan_last_sent; prefs_save();
                    cur_tab = TAB_MAIN; feedback_click(now, 50); dirty = 1;
                } else if (act == ACT_DEVCAT) {
                    dev_cat = arg; dev_page = 0; ir_learn_state = 0;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_DEV_PICK) {
                    prefs.device = arg; prefs_save();
                    feedback_click(now, 30); dirty = 1;
                } else if (act == ACT_DEV_PAGE) {
                    dev_page += arg; if (dev_page < 0) dev_page = 0;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_LR_SLOT) {
                    learn_slot = arg; ir_learn_state = 0;
                    feedback_click(now, 15); dirty = 1;
                } else if (act == ACT_LR_KEY_PREV) {
                    learn_key = (learn_key + NKEYS - 1) % NKEYS; ir_learn_state = 0;
                    feedback_click(now, 10); dirty = 1;
                } else if (act == ACT_LR_KEY_NEXT) {
                    learn_key = (learn_key + 1) % NKEYS; ir_learn_state = 0;
                    feedback_click(now, 10); dirty = 1;
                } else if (act == ACT_LR_CAPTURE) {
                    ir_learn_start(); feedback_click(now, 20); dirty = 1;
                } else if (act == ACT_LR_TEST) {
                    send_device_key(NBRANDS + learn_slot, learn_key, now);
                    feedback_click(now, 25); dirty = 1;
                } else if (act == ACT_LR_USE) {
                    prefs.device = NBRANDS + learn_slot; prefs_save();
                    cur_tab = TAB_MAIN; feedback_click(now, 35); dirty = 1;
                } else if (act == ACT_LR_CLEAR) {
                    lr_load_slot(learn_slot);
                    lr_cur.n[learn_key] = 0;
                    lr_save_current(); ir_learn_state = 0;
                    feedback_click(now, 20); dirty = 1;
                }
                break;
            }
        }
        touch_prev = touched;

        if (dirty) {
            draw_screen(now);
            dirty = 0;
        }
    }

quit_app:
    wup_rumble(0);
    wup_backlight(wup_backlight_level());
    if (ir_learn_thread >= 0) wup_thread_join(ir_learn_thread, 500);
    return 0;
}
