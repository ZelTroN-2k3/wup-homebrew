/* WUP System Monitor: Moniteur materiel complet (Batterie & courbe, Analyse Flash 8 Mo,
 * Test LCD pixels morts / mire, Controles materiels & Telemetrie capteurs) pour Wii U GamePad. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "wup.h"
#include "wup_hw.h"
#include "fs.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("WUP System Monitor");

#define C_BG      RGB(11, 14, 22)
#define C_PANEL   RGB(20, 26, 40)
#define C_CARD    RGB(28, 36, 54)
#define C_BDR     RGB(54, 68, 98)
#define C_RED     RGB(239, 68, 68)
#define C_GREEN   RGB(16, 185, 129)
#define C_BLUE    RGB(59, 130, 246)
#define C_CYAN    RGB(14, 165, 233)
#define C_AMBER   RGB(245, 158, 11)
#define C_PURPLE  RGB(139, 92, 246)
#define C_TXT     RGB(241, 245, 249)
#define C_SUB     RGB(148, 163, 184)

static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void snd_tap(void) { sfx_tone(780, 920, 16, 100, 0); }

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg) {
    gfx_rrect(x, y, w, h, 9, bg, 256);
    gfx_rrect_outline(x, y, w, h, 9, 1, gfx_mix(bg, RGB(255, 255, 255), 50));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

/* ---- Battery profiles, persistence & health session ---- */
#define BATT_CFG_PATH "/save/sysmon/batt.txt"
typedef struct {
    const char *code;
    const char *short_lbl;
    const char *label;
    int mah;
    int wh_x10;      /* ex. 56 = 5.6 Wh */
    int base_min;    /* autonomie 100% a luminosite moyenne (80%) */
    int chg_min;     /* temps charge 0->100% approximatif */
} batt_prof_t;

static const batt_prof_t BATT_PROFS[3] = {
    { "WUP-012", "1500", "WUP-012 (1500 mAh)", 1500,  56, 180, 150 },
    { "WUP-013", "2550", "WUP-013 (2550 mAh)", 2550,  95, 305, 240 },
    { "ARR-002", "3600", "ARR-002 (3600 mAh)", 3600, 133, 410, 320 },
};
static int batt_prof = 2; /* 0: WUP-012 1500, 1: WUP-013 2550, 2: ARR-002 3600 */

static void batt_cfg_load(void) {
    if (!wup_fs_ok()) return;
    char buf[32];
    int n = fs_read(BATT_CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int v = atoi(buf);
    if (v >= 0 && v < 3) batt_prof = v;
}

static void batt_cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/sysmon");
    char buf[16];
    int n = snprintf(buf, sizeof buf, "%d\n", batt_prof);
    if (n > 0) fs_write(BATT_CFG_PATH, buf, (uint32_t)n);
}

/* ---- Battery history & discharge benchmark ---- */
#define HIST_N 160
static uint8_t bat_hist[HIST_N];
static int bat_n = 0;
static int bench_start_bat = -1;
static uint32_t bench_start_s = 0;

/* ---- Flash directory breakdown ---- */
typedef struct { const char *path; const char *label; px_t color; uint32_t bytes; int files; } dir_stat_t;
static dir_stat_t dstats[7] = {
    { "/apps",    "/apps",    RGB(59, 130, 246),  0, 0 },
    { "/save",    "/save",    RGB(245, 158, 11),  0, 0 },
    { "/.get",    "/.get",    RGB(139, 92, 246),  0, 0 },
    { "/photos",  "/photos",  RGB(236, 72, 153),  0, 0 },
    { "/nfc",     "/nfc",     RGB(16, 185, 129),  0, 0 },
    { "/remotes", "/remotes", RGB(14, 165, 233),  0, 0 },
    { "/config",  "/config",  RGB(148, 163, 184), 0, 0 },
};
typedef struct { char name[36]; uint32_t kb; } app_sz_t;
static app_sz_t top_apps[48];
static int top_n = 0, top_scroll = 0;
static uint32_t fs_tot_kb = 0, fs_use_kb = 0;
static int fs_scanned = 0;

static void walk_dir(const char *dir, int depth, uint32_t *bytes, int *files) {
    static char pbuf[5][160];
    if (depth >= 5) return;
    lfs_dir_t d; struct lfs_info inf;
    if (lfs_dir_open(&fs_lfs, &d, dir)) return;
    while (lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
        if (!strcmp(inf.name, ".") || !strcmp(inf.name, "..")) continue;
        if (inf.type == LFS_TYPE_REG) { *bytes += inf.size; (*files)++; continue; }
        if (strlen(dir) + strlen(inf.name) + 2 >= sizeof pbuf[0]) continue;
        snprintf(pbuf[depth], sizeof pbuf[0], "%s/%s", dir, inf.name);
        walk_dir(pbuf[depth], depth + 1, bytes, files);
    }
    lfs_dir_close(&fs_lfs, &d);
}

static void scan_flash(void) {
    fs_scanned = 1;
    if (!wup_fs_ok()) return;
    fs_tot_kb = fs_size_kb();
    fs_use_kb = fs_used_kb();
    for (int i = 0; i < 7; i++) {
        dstats[i].bytes = 0; dstats[i].files = 0;
        walk_dir(dstats[i].path, 0, &dstats[i].bytes, &dstats[i].files);
    }
    top_n = 0; top_scroll = 0;
    lfs_dir_t d; struct lfs_info inf;
    if (!lfs_dir_open(&fs_lfs, &d, "/apps")) {
        while (top_n < 48 && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
            if (inf.name[0] == '.') continue;
            uint32_t b = 0; int f = 0;
            if (inf.type == LFS_TYPE_DIR) {
                char p[128]; snprintf(p, sizeof p, "/apps/%s", inf.name);
                walk_dir(p, 0, &b, &f);
            } else b = inf.size;
            snprintf(top_apps[top_n].name, sizeof top_apps[0].name, "%s", inf.name);
            top_apps[top_n].kb = (b + 1023) / 1024;
            top_n++;
        }
        lfs_dir_close(&fs_lfs, &d);
    }
    for (int a = 1; a < top_n; a++)
        for (int b = a; b > 0 && top_apps[b].kb > top_apps[b - 1].kb; b--) {
            app_sz_t t = top_apps[b]; top_apps[b] = top_apps[b - 1]; top_apps[b - 1] = t;
        }
}

/* ---- State ---- */
static int tab = 0;
static int lcd_mode = -1; /* -1 = off, 0..6 = full-screen pattern */
static int bl_pct = 80, led_pct = 0, rumble_on = 0, sbar_on = 0;
static char fw_str[32] = "Inconnu";

static void draw_header(void) {
    gfx_fill(0, 0, GFX_W, 54, C_PANEL);
    gfx_fill(0, 53, GFX_W, 1, C_BDR);
    gfx_rrect(14, 10, 34, 34, 9, C_RED, 256);
    gfx_text_c(&font_body, 31, 34, "S", RGB(255, 255, 255));
    gfx_text(&font_body, 56, 34, "System Monitor", C_TXT);

    static const char *const tnames[4] = { "Batterie", "Flash 8 Mo", "Test LCD", "Capteurs" };
    for (int i = 0; i < 4; i++) {
        int tx = 236 + i * 130;
        int on = (tab == i);
        gfx_rrect(tx, 9, 122, 36, 10, on ? C_RED : C_CARD, 256);
        if (!on) gfx_rrect_outline(tx, 9, 122, 36, 10, 1, C_BDR);
        gfx_text_c(&font_small, tx + 61, 32, tnames[i], on ? RGB(255, 255, 255) : C_SUB);
    }
    gfx_text(&font_small, GFX_W - 92, 32, "L/R  HOME", C_SUB);
}

/* ---- Dessins vectoriels fideles des batteries Wii U GamePad (WUP-012 / WUP-013 / ARR-002) ---- */
static void draw_wire_conn(int cx, int cy, int horiz) {
    /* Connecteur noir 4 broches + 4 pins metalliques */
    if (horiz) {
        gfx_rrect(cx, cy, 26, 20, 4, RGB(24, 26, 32), 256);
        gfx_rrect_outline(cx, cy, 26, 20, 4, 1, RGB(76, 84, 102));
        for (int i = 0; i < 4; i++) gfx_fill(cx + 3, cy + 3 + i * 4, 6, 2, RGB(180, 190, 208));
    } else {
        gfx_rrect(cx, cy, 22, 24, 4, RGB(24, 26, 32), 256);
        gfx_rrect_outline(cx, cy, 22, 24, 4, 1, RGB(76, 84, 102));
        for (int i = 0; i < 4; i++) gfx_fill(cx + 3 + i * 4, cy + 3, 2, 6, RGB(180, 190, 208));
    }
}

static void draw_battery_pack(int prof, int x, int y, int bat, int chg, uint32_t anim_ms) {
    px_t bcol = bat <= 15 ? C_RED : bat <= 35 ? C_AMBER : C_GREEN;
    px_t shell_hi, shell_lo, shell_bd;
    if (prof == 0) { /* WUP-012 1500mAh : gris clair compact + encoche droite + fils en haut a droite */
        shell_hi = RGB(204, 210, 220);
        shell_lo = RGB(166, 174, 188);
        shell_bd = RGB(112, 120, 136);

        /* Corps principal compact */
        int bx = x + 36, by = y + 18, bw = 114, bh = 144;
        /* 2 ergots superieurs */
        gfx_rrect(bx + 8,      by - 5, 14, 8, 2, shell_hi, 256);
        gfx_rrect(bx + bw - 22, by - 5, 14, 8, 2, shell_hi, 256);
        /* Excroissance laterale droite (- / +) */
        gfx_rrect(bx + bw - 8, by + 68, 26, 46, 6, shell_lo, 256);
        gfx_rrect_outline(bx + bw - 8, by + 68, 26, 46, 6, 1, shell_bd);
        d2_ring(bx + bw + 6, by + 81, 5, 1, RGB(110, 118, 132), 256);
        gfx_fill(bx + bw + 4, by + 81, 5, 1, RGB(96, 104, 118));
        d2_ring(bx + bw + 6, by + 101, 5, 1, RGB(110, 118, 132), 256);
        gfx_fill(bx + bw + 4, by + 101, 5, 1, RGB(96, 104, 118));
        gfx_fill(bx + bw + 6, by + 99, 1, 5, RGB(96, 104, 118));

        /* Boitier principal */
        gfx_rrect(bx, by, bw, bh, 8, shell_hi, 256);
        gfx_rrect_outline(bx, by, bw, bh, 8, 2, shell_bd);

        /* 4 fils colores sortant de l'excroissance vers connecteur en haut a droite */
        int wx0 = bx + bw + 17, wy0 = by + 86;
        int cx = bx + bw + 46, cy = by - 6;
        d2_line(wx0, wy0 + 6, cx + 4,  cy + 23, 2, RGB(220, 42, 48),  256); /* Rouge + */
        d2_line(wx0, wy0 + 2, cx + 8,  cy + 23, 2, RGB(130, 136, 148), 256); /* Gris */
        d2_line(wx0, wy0 - 2, cx + 13, cy + 23, 2, RGB(28, 30, 36),   256); /* Noir - */
        d2_line(wx0, wy0 - 6, cx + 17, cy + 23, 2, RGB(242, 245, 250), 256); /* Blanc NTC */
        draw_wire_conn(cx, cy, 0);

        /* Etiquette noire Nintendo WUP-012 */
        int lx = bx + 10, ly = by + 12, lw = bw - 20, lh = bh - 24;
        gfx_rrect(lx, ly, lw, lh, 5, RGB(20, 22, 28), 256);
        gfx_text_c(&font_small, lx + lw / 2, ly + 18, "Wii U", RGB(242, 246, 252));
        gfx_fill(lx + 8, ly + 23, lw - 16, 1, RGB(120, 128, 146));
        gfx_text_c(&font_small, lx + lw / 2, ly + 40, "WUP-012", RGB(210, 218, 232));
        gfx_text_c(&font_small, lx + lw / 2, ly + 58, "1500mAh", C_AMBER);
        gfx_text_c(&font_small, lx + lw / 2, ly + 74, "3.7V 5.6Wh", C_SUB);
        /* Pastille bleue Li-ion */
        gfx_rrect(lx + lw - 34, ly + 82, 26, 22, 3, RGB(16, 146, 218), 256);
        gfx_text_c(&font_small, lx + lw - 21, ly + 98, "Li", RGB(255, 255, 255));
        /* Jauge interne en direct */
        gfx_rrect(lx + 8, ly + 84, 44, 18, 4, RGB(34, 42, 58), 256);
        int fw = (40 * bat) / 100;
        if (fw > 2) gfx_rrect(lx + 10, ly + 86, fw, 14, 3, bcol, 256);
        gfx_rrect(lx + 10, ly + 108, lw - 20, 8, 2, RGB(230, 234, 240), 256);
    } else if (prof == 1) { /* WUP-013 2550mAh : boitier officiel large gris fonce */
        shell_hi = RGB(126, 134, 148);
        shell_lo = RGB(96, 104, 118);
        shell_bd = RGB(72, 80, 96);

        int bx = x + 46, by = y + 22, bw = 138, bh = 140;
        /* Tete connecteur en haut a droite */
        gfx_rrect(bx + bw - 48, by - 10, 34, 14, 5, shell_hi, 256);
        /* 2 ergots a gauche */
        gfx_rrect(bx - 5, by + 34, 7, 14, 2, shell_hi, 256);
        gfx_rrect(bx - 5, by + 98, 7, 14, 2, shell_hi, 256);

        gfx_rrect(bx, by, bw, bh, 8, shell_hi, 256);
        gfx_rrect_outline(bx, by, bw, bh, 8, 2, shell_bd);

        /* 4 fils vers connecteur en haut a gauche */
        int cx = bx - 22, cy = by - 16;
        d2_line(bx + bw - 44, by - 6, cx + 25, cy + 4,  2, RGB(242, 245, 250), 256);
        d2_line(bx + bw - 40, by - 4, cx + 25, cy + 8,  2, RGB(140, 146, 158), 256);
        d2_line(bx + bw - 36, by - 2, cx + 25, cy + 12, 2, RGB(28, 30, 36),    256);
        d2_line(bx + bw - 32, by,     cx + 25, cy + 16, 2, RGB(224, 42, 48),   256);
        draw_wire_conn(cx, cy, 1);

        int lx = bx + 12, ly = by + 12, lw = bw - 24, lh = bh - 24;
        gfx_rrect(lx, ly, lw, lh, 5, RGB(18, 20, 26), 256);
        gfx_text_c(&font_small, lx + lw / 2, ly + 18, "Wii U", RGB(242, 246, 252));
        gfx_fill(lx + 10, ly + 23, lw - 20, 1, RGB(116, 124, 142));
        gfx_text_c(&font_small, lx + lw / 2, ly + 40, "WUP-013", RGB(210, 218, 232));
        gfx_text_c(&font_small, lx + lw / 2, ly + 58, "2550mAh", C_CYAN);
        gfx_text_c(&font_small, lx + lw / 2, ly + 74, "3.7V 9.5Wh", C_SUB);
        gfx_rrect(lx + lw - 36, ly + 82, 28, 22, 3, RGB(16, 146, 218), 256);
        gfx_text_c(&font_small, lx + lw - 22, ly + 98, "Li", RGB(255, 255, 255));
        gfx_rrect(lx + 8, ly + 84, 58, 18, 4, RGB(34, 42, 58), 256);
        int fw = (54 * bat) / 100;
        if (fw > 2) gfx_rrect(lx + 10, ly + 86, fw, 14, 3, bcol, 256);
        gfx_rrect(lx + 14, ly + 108, lw - 28, 6, 2, RGB(196, 204, 218), 256);
    } else { /* ARR-002 3600mAh : fidele a la photo ! Boitier gris etendu, 2 ergots gauche, tete (-)(+) en haut, connecteur haut-gauche */
        shell_hi = RGB(158, 164, 174);
        shell_lo = RGB(126, 132, 144);
        shell_bd = RGB(86, 94, 108);

        int bx = x + 48, by = y + 24, bw = 138, bh = 138;
        /* Tete superieure (- / +) a droite du sommet */
        gfx_rrect(bx + bw - 68, by - 14, 42, 18, 6, shell_hi, 256);
        gfx_rrect_outline(bx + bw - 68, by - 14, 42, 18, 6, 1, shell_bd);
        d2_ring(bx + bw - 56, by - 5, 4, 1, RGB(92, 98, 112), 256);
        d2_ring(bx + bw - 38, by - 5, 4, 1, RGB(92, 98, 112), 256);
        /* 2 ergots sur le bord gauche (comme photo ARR-002) */
        gfx_rrect(bx - 5, by + 30, 7, 14, 2, shell_hi, 256);
        gfx_rrect(bx - 5, by + 88, 7, 14, 2, shell_hi, 256);
        /* Epaulement inferieur gauche */
        gfx_rrect(bx + 4, by + 106, bw - 4, 32, 8, shell_hi, 256);

        /* Corps principal ARR-002 */
        gfx_rrect(bx, by, bw, bh, 8, shell_hi, 256);
        gfx_rrect_outline(bx, by, bw, bh, 8, 2, shell_bd);

        /* 4 fils colores sortant de la tete vers connecteur noir en haut a gauche */
        int cx = bx - 22, cy = by - 18;
        d2_line(bx + bw - 66, by - 10, cx + 25, cy + 4,  2, RGB(244, 246, 252), 256); /* Blanc */
        d2_line(bx + bw - 64, by - 7,  cx + 25, cy + 8,  2, RGB(130, 136, 148), 256); /* Gris */
        d2_line(bx + bw - 62, by - 4,  cx + 25, cy + 12, 2, RGB(24, 26, 32),    256); /* Noir */
        d2_line(bx + bw - 60, by - 1,  cx + 25, cy + 16, 2, RGB(224, 42, 48),   256); /* Rouge */
        draw_wire_conn(cx, cy, 1);

        /* Grande etiquette noire ARR-002 */
        int lx = bx + 12, ly = by + 10, lw = bw - 24, lh = bh - 20;
        gfx_rrect(lx, ly, lw, lh, 5, RGB(18, 20, 26), 256);
        gfx_text_c(&font_small, lx + lw / 2, ly + 17, "Wii U", RGB(244, 248, 255));
        gfx_fill(lx + 10, ly + 22, lw - 20, 1, RGB(124, 132, 150));
        gfx_text_c(&font_small, lx + lw / 2, ly + 39, "ARR-002", RGB(214, 222, 236));
        gfx_text_c(&font_small, lx + lw / 2, ly + 57, "3600mAh", C_GREEN);
        gfx_text_c(&font_small, lx + lw / 2, ly + 73, "3.7V 13.3Wh", C_SUB);
        /* Pastille bleue Li-ion 00 */
        gfx_rrect(lx + lw - 36, ly + 80, 28, 22, 3, RGB(16, 146, 218), 256);
        gfx_text_c(&font_small, lx + lw - 22, ly + 96, "Li", RGB(255, 255, 255));
        /* Jauge interne animee */
        gfx_rrect(lx + 8, ly + 82, 58, 18, 4, RGB(34, 42, 58), 256);
        int fw = (54 * bat) / 100;
        if (fw > 2) gfx_rrect(lx + 10, ly + 84, fw, 14, 3, bcol, 256);
        /* Cartouche PWF603202 en bas */
        gfx_rrect_outline(lx + 14, ly + 105, lw - 28, 10, 2, 1, RGB(180, 188, 204));
        gfx_fill(lx + 20, ly + 109, lw - 40, 2, RGB(180, 188, 204));
    }

    /* Animation d'onde de charge si sur secteur en charge */
    if (chg) {
        int pulse = (int)((anim_ms / 180u) % 3u);
        px_t pc = pulse == 0 ? C_GREEN : pulse == 1 ? RGB(84, 240, 178) : C_CYAN;
        gfx_rrect(x + 196, y + 146, 62, 22, 8, RGB(14, 44, 32), 256);
        gfx_rrect_outline(x + 196, y + 146, 62, 22, 8, 1, pc);
        gfx_text_c(&font_small, x + 227, y + 162, "CHG+", pc);
    }
}

static void render_tab_battery(uint32_t up_s, uint32_t anim_ms) {
    const batt_prof_t *bp = &BATT_PROFS[batt_prof];
    int chg = 0, bat = wup_battery(&chg);
    if (bat < 0) bat = 0;
    int ac = wup_power_ac(), hp = wup_headphones(), vol = (wup_volume() * 100) / 255;
    int rssi = wup_wifi_rssi();
    const volatile uint8_t *rep = wup_input_report();
    uint8_t adc_raw = rep ? rep[5] : 0;
    /* Tension estimee Li-Ion 1S (3.30V a 0% .. 4.20V a 100%, +0.08V en charge) */
    int mv = 3300 + (bat * 900) / 100 + (chg ? 80 : 0);
    if (mv > 4220) mv = 4220;
    int uic_lv = (bat * 6 + 50) / 100;
    if (uic_lv > 6) uic_lv = 6;

    /* Facteur luminosite sur l'autonomie (10% -> +22%, 80% -> 100%, 100% -> -12%) */
    int bl_mult = 128 - (bl_pct * 35) / 100; /* ~124 a 10%, ~100 a 80%, ~93 a 100% */
    int est_min = (bat * bp->base_min * bl_mult) / 10000;
    int rem_mah = (bat * bp->mah) / 100;
    int rem_wh10 = (bat * bp->wh_x10) / 100;

    /* ---- Carte Gauche : Dessin vectoriel de la batterie + Selecteur 1500 / 2550 / 3600 ---- */
    gfx_rrect(16, 64, 282, 248, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 64, 282, 248, 14, 1, C_BDR);
    draw_btn(24, 72, 30, 26, "<", C_CARD, C_TXT);
    draw_btn(260, 72, 30, 26, ">", C_CARD, C_TXT);
    gfx_text_c(&font_small, 157, 90, bp->label, C_CYAN);

    draw_battery_pack(batt_prof, 24, 102, bat, chg, anim_ms);

    /* 3 pastilles de selection rapide en bas de la carte batterie */
    for (int i = 0; i < 3; i++) {
        int bx = 26 + i * 90;
        int on = (batt_prof == i);
        draw_btn(bx, 278, 84, 26, BATT_PROFS[i].short_lbl, on ? C_CYAN : C_CARD,
                 on ? RGB(255, 255, 255) : C_SUB);
    }

    /* ---- Carte Centre : Pourcentage, Autonomie, UIC/ADC & Courbe en direct ---- */
    gfx_rrect(308, 64, 294, 248, 14, C_PANEL, 256);
    gfx_rrect_outline(308, 64, 294, 248, 14, 1, C_BDR);
    gfx_text(&font_body, 320, 90, "Jauge & Autonomie", C_TXT);
    draw_btn(518, 72, 74, 24, "RAZ Test", C_CARD, C_AMBER);

    px_t bcol = bat <= 15 ? C_RED : bat <= 35 ? C_AMBER : C_GREEN;
    char bstr[16]; snprintf(bstr, sizeof bstr, "%d%%", bat);
    gfx_text(&font_big, 320, 138, bstr, bcol);

    gfx_text(&font_small, 434, 114, chg ? "En charge (AC)" : ac ? "Secteur (Plein)" : "Sur batterie",
             chg ? C_GREEN : C_SUB);
    char est[48], cap[48];
    if (chg) {
        int cmin = ((100 - bat) * bp->chg_min) / 100;
        snprintf(est, sizeof est, "Fin charge : ~%dh%02d", cmin / 60, cmin % 60);
    } else {
        snprintf(est, sizeof est, "Autonomie : ~%dh%02d", est_min / 60, est_min % 60);
    }
    snprintf(cap, sizeof cap, "%d mAh | %d.%d Wh", rem_mah, rem_wh10 / 10, rem_wh10 % 10);
    gfx_text(&font_small, 434, 134, est, C_TXT);
    gfx_text(&font_small, 434, 152, cap, C_CYAN);

    /* Barre de progression */
    gfx_rrect(320, 162, 270, 12, 6, C_CARD, 256);
    int bw = (270 * bat) / 100;
    if (bw > 6) gfx_rrect(320, 162, bw, 12, 6, bcol, 256);

    /* Telemetrie UIC brute & Test sante session */
    char uic_s[64], ben_s[64];
    snprintf(uic_s, sizeof uic_s, "UIC:%d/6 | ADC:0x%02X | ~%d.%02dV",
             uic_lv, (unsigned)adc_raw, mv / 1000, (mv % 1000) / 10);
    gfx_text(&font_small, 320, 192, uic_s, C_SUB);

    uint32_t dt_s = (up_s >= bench_start_s) ? (up_s - bench_start_s) : 0;
    int delta_b = (bench_start_bat >= 0) ? (bat - bench_start_bat) : 0;
    if (dt_s >= 120 && delta_b < 0 && !chg) {
        int rate_x10 = (int)(((-delta_b) * 36000u) / dt_s); /* %/h x 10 */
        const char *hlth = (rate_x10 <= 220) ? "Excellente" : (rate_x10 <= 380) ? "Bonne" : "Faible";
        snprintf(ben_s, sizeof ben_s, "Test %um: %d%% (%d.%d%%/h %s)",
                 (unsigned)(dt_s / 60), delta_b, rate_x10 / 10, rate_x10 % 10, hlth);
    } else {
        snprintf(ben_s, sizeof ben_s, "Test %um%02us | Delta: %+d%%",
                 (unsigned)(dt_s / 60), (unsigned)(dt_s % 60), delta_b);
    }
    gfx_text(&font_small, 320, 212, ben_s, C_AMBER);

    /* Courbe en direct */
    int gx = 320, gy = 222, gw = 270, gh = 80;
    gfx_rrect(gx, gy, gw, gh, 8, C_BG, 256);
    for (int k = 1; k < 4; k++) gfx_fill(gx, gy + (gh * k) / 4, gw, 1, RGB(26, 34, 52));
    if (bat_n >= 2) {
        for (int i = 1; i < bat_n; i++) {
            int x0 = gx + ((i - 1) * (gw - 8)) / (HIST_N - 1) + 4;
            int x1 = gx + (i * (gw - 8)) / (HIST_N - 1) + 4;
            int y0 = gy + gh - 6 - (bat_hist[i - 1] * (gh - 12)) / 100;
            int y1 = gy + gh - 6 - (bat_hist[i] * (gh - 12)) / 100;
            d2_line(x0, y0, x1, y1, 2, bcol, 256);
        }
    }
    gfx_text(&font_small, gx + 6, gy + 16, "100%", C_SUB);
    gfx_text(&font_small, gx + 6, gy + gh - 5, "0%", C_SUB);

    /* ---- Carte Droite : Etat Systeme ---- */
    gfx_rrect(612, 64, 226, 248, 14, C_PANEL, 256);
    gfx_rrect_outline(612, 64, 226, 248, 14, 1, C_BDR);
    gfx_text(&font_body, 624, 90, "Etat Systeme", C_CYAN);

    char l1[40], l2[40], l3[40], l4[40], l5[40];
    snprintf(l1, sizeof l1, "FW : %s", fw_str);
    snprintf(l2, sizeof l2, "Up : %02u:%02u:%02u", (unsigned)(up_s / 3600), (unsigned)((up_s / 60) % 60), (unsigned)(up_s % 60));
    snprintf(l3, sizeof l3, "Vol: %d%% | Casq:%s", vol, hp ? "OUI" : "NON");
    snprintf(l4, sizeof l4, "WiFi: %s", rssi < 0 ? "Connecte" : "Hors ligne");
    snprintf(l5, sizeof l5, "RSSI: %d dBm", rssi);
    gfx_text(&font_small, 624, 118, l1, C_TXT);
    gfx_text(&font_small, 624, 142, l2, C_TXT);
    gfx_text(&font_small, 624, 166, l3, C_TXT);
    gfx_text(&font_small, 624, 190, l4, rssi < 0 ? C_GREEN : C_SUB);
    if (rssi < 0) gfx_text(&font_small, 624, 212, l5, C_CYAN);
    snprintf(l1, sizeof l1, "Pack: %s (%dmAh)", bp->code, bp->mah);
    gfx_text(&font_small, 624, 242, l1, C_AMBER);
    gfx_text(&font_small, 624, 268, "LCD : 854x480 60Hz", C_SUB);
    gfx_text(&font_small, 624, 290, "CPU : ARM926EJ-S", C_SUB);

    /* ---- Carte Basse : Controles Materiels Rapides ---- */
    gfx_rrect(16, 322, GFX_W - 32, 144, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 322, GFX_W - 32, 144, 14, 1, C_BDR);
    gfx_text(&font_body, 32, 348, "Controles Materiels Rapides", C_AMBER);

    char bls[24]; snprintf(bls, sizeof bls, "Luminosite : %d%%", bl_pct);
    gfx_text(&font_small, 32, 382, bls, C_TXT);
    draw_btn(32, 396, 82, 46, "- 10%", C_CARD, C_TXT);
    draw_btn(122, 396, 82, 46, "+ 10%", C_CARD, C_TXT);

    char lds[24]; snprintf(lds, sizeof lds, "LED HOME : %d%%", led_pct);
    gfx_text(&font_small, 236, 382, lds, C_TXT);
    draw_btn(236, 396, 174, 46, "Cycle LED (0..100%)", led_pct ? C_CYAN : C_CARD, C_TXT);

    gfx_text(&font_small, 442, 382, "Vibreur Moteur", C_TXT);
    draw_btn(442, 396, 174, 46, rumble_on ? "VIBREUR : ACTIF" : "Tester Vibreur", rumble_on ? C_RED : C_CARD, C_TXT);

    gfx_text(&font_small, 646, 382, "Sensor Bar IR", C_TXT);
    draw_btn(646, 396, 174, 46, sbar_on ? "IR BAR : ON" : "IR BAR : OFF", sbar_on ? C_GREEN : C_CARD, C_TXT);
}

static void render_tab_flash(void) {
    if (!fs_scanned) scan_flash();

    /* Top summary card */
    gfx_rrect(16, 66, GFX_W - 32, 92, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, GFX_W - 32, 92, 14, 1, C_BDR);
    uint32_t free_kb = fs_tot_kb > fs_use_kb ? fs_tot_kb - fs_use_kb : 0;
    int pct = fs_tot_kb ? (int)((fs_use_kb * 100u) / fs_tot_kb) : 0;
    char hdr[96];
    snprintf(hdr, sizeof hdr, "Flash LittleFS : %u Ko utilises / %u Ko total (%u Ko libres - %d%%)",
             (unsigned)fs_use_kb, (unsigned)fs_tot_kb, (unsigned)free_kb, pct);
    gfx_text(&font_body, 32, 98, hdr, C_TXT);
    draw_btn(GFX_W - 140, 76, 108, 32, "Actualiser", C_BLUE, RGB(255, 255, 255));

    /* Segmented bar */
    int bx = 32, by = 118, bw = GFX_W - 64, bh = 22;
    gfx_rrect(bx, by, bw, bh, 8, C_BG, 256);
    int cx = bx;
    for (int i = 0; i < 7; i++) {
        uint32_t kb = (dstats[i].bytes + 1023) / 1024;
        if (!kb || !fs_tot_kb) continue;
        int sw = (int)((uint64_t)kb * (uint64_t)bw / fs_tot_kb);
        if (sw < 4) sw = 4;
        if (cx + sw > bx + bw) sw = bx + bw - cx;
        if (sw > 0) { gfx_fill(cx, by + 2, sw, bh - 4, dstats[i].color); cx += sw + 1; }
    }

    /* Left: Directories breakdown */
    gfx_rrect(16, 170, 400, 296, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 170, 400, 296, 14, 1, C_BDR);
    gfx_text(&font_body, 32, 198, "Repartition par dossier", C_CYAN);
    for (int i = 0; i < 7; i++) {
        int ry = 212 + i * 35;
        uint32_t kb = (dstats[i].bytes + 1023) / 1024;
        gfx_rrect(32, ry + 6, 12, 12, 4, dstats[i].color, 256);
        gfx_text(&font_small, 52, ry + 18, dstats[i].label, C_TXT);
        char info[48]; snprintf(info, sizeof info, "%u Ko (%d fich.)", (unsigned)kb, dstats[i].files);
        int iw = gfx_text_w(&font_small, info);
        gfx_text(&font_small, 398 - iw, ry + 18, info, C_SUB);
        gfx_fill(52, ry + 26, 346, 4, C_BG);
        int w = fs_tot_kb ? (int)((uint64_t)kb * 346u / fs_tot_kb) : 0;
        if (w > 346) w = 346;
        if (w > 0) gfx_fill(52, ry + 26, w, 4, dstats[i].color);
    }

    /* Right: Largest installed apps */
    gfx_rrect(430, 170, 408, 296, 14, C_PANEL, 256);
    gfx_rrect_outline(430, 170, 408, 296, 14, 1, C_BDR);
    char ahdr[48]; snprintf(ahdr, sizeof ahdr, "Applications /apps (%d)", top_n);
    gfx_text(&font_body, 446, 198, ahdr, C_AMBER);
    draw_btn(734, 178, 42, 28, "Up", C_CARD, C_TXT);
    draw_btn(782, 178, 42, 28, "Dn", C_CARD, C_TXT);

    for (int i = 0; i < 7 && top_scroll + i < top_n; i++) {
        int idx = top_scroll + i;
        int ry = 216 + i * 34;
        gfx_rrect(444, ry, 380, 28, 7, C_CARD, 256);
        gfx_text(&font_small, 456, ry + 19, top_apps[idx].name, C_TXT);
        char sz[24];
        if (top_apps[idx].kb >= 1024) snprintf(sz, sizeof sz, "%u.%u Mo", (unsigned)(top_apps[idx].kb / 1024), (unsigned)((top_apps[idx].kb % 1024) * 10 / 1024));
        else snprintf(sz, sizeof sz, "%u Ko", (unsigned)top_apps[idx].kb);
        int sw = gfx_text_w(&font_small, sz);
        gfx_text(&font_small, 814 - sw, ry + 19, sz, C_CYAN);
    }
}

static void render_tab_lcd(void) {
    gfx_rrect(16, 66, GFX_W - 32, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, GFX_W - 32, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 32, 98, "Test Ecran LCD — Detection Pixels Morts & Uniformite", C_TXT);
    gfx_text(&font_small, 32, 124, "Touchez une mire pour passer en plein ecran. En plein ecran : toucher / A = suivant, B = quitter.", C_SUB);

    static const struct { const char *name; px_t col; px_t fg; } pats[7] = {
        { "Rouge Pur",    RGB(255, 0, 0),     RGB(255, 255, 255) },
        { "Vert Pur",     RGB(0, 255, 0),     RGB(10, 20, 10)    },
        { "Bleu Pur",     RGB(0, 0, 255),     RGB(255, 255, 255) },
        { "Blanc Pur",    RGB(255, 255, 255), RGB(15, 20, 30)    },
        { "Noir Pur",     RGB(0, 0, 0),       RGB(220, 225, 235) },
        { "Grille / Mire",RGB(40, 52, 76),    RGB(255, 255, 255) },
        { "Degrade RGB",  RGB(90, 40, 140),   RGB(255, 255, 255) },
    };
    for (int i = 0; i < 7; i++) {
        int col = i % 4, row = i / 4;
        int bx = 36 + col * 198, by = 154 + row * 124;
        gfx_rrect(bx, by, 182, 104, 14, pats[i].col, 256);
        gfx_rrect_outline(bx, by, 182, 104, 14, 2, C_BDR);
        gfx_text_c(&font_body, bx + 91, by + 58, pats[i].name, pats[i].fg);
    }
    draw_btn(630, 278, 182, 104, "Lancer Cycle Auto", C_RED, RGB(255, 255, 255));
}

static void render_lcd_fullscreen(void) {
    if (lcd_mode == 0) gfx_fill(0, 0, GFX_W, GFX_H, RGB(255, 0, 0));
    else if (lcd_mode == 1) gfx_fill(0, 0, GFX_W, GFX_H, RGB(0, 255, 0));
    else if (lcd_mode == 2) gfx_fill(0, 0, GFX_W, GFX_H, RGB(0, 0, 255));
    else if (lcd_mode == 3) gfx_fill(0, 0, GFX_W, GFX_H, RGB(255, 255, 255));
    else if (lcd_mode == 4) gfx_fill(0, 0, GFX_W, GFX_H, RGB(0, 0, 0));
    else if (lcd_mode == 5) {
        gfx_fill(0, 0, GFX_W, GFX_H, RGB(12, 16, 24));
        for (int x = 0; x < GFX_W; x += 32) gfx_fill(x, 0, 1, GFX_H, RGB(90, 110, 140));
        for (int y = 0; y < GFX_H; y += 32) gfx_fill(0, y, GFX_W, 1, RGB(90, 110, 140));
        gfx_rrect_outline(0, 0, GFX_W, GFX_H, 0, 3, RGB(255, 255, 255));
        d2_ring(GFX_W / 2, GFX_H / 2, 160, 2, C_CYAN, 256);
        d2_ring(GFX_W / 2, GFX_H / 2, 80, 2, C_GREEN, 256);
    } else {
        for (int x = 0; x < GFX_W; x++) {
            int v = (x * 255) / (GFX_W - 1);
            gfx_fill(x, 0,   1, 160, RGB(v, 0, 0));
            gfx_fill(x, 160, 1, 160, RGB(0, v, 0));
            gfx_fill(x, 320, 1, 160, RGB(0, 0, v));
        }
    }
    gfx_rrect(GFX_W / 2 - 170, GFX_H - 42, 340, 30, 8, RGB(0, 0, 0), 160);
    gfx_text_c(&font_small, GFX_W / 2, GFX_H - 22, "Toucher / A : Suivant   |   B : Retour", RGB(255, 255, 255));
}

static void render_tab_sensors(int tx, int ty, int down) {
    wup_motion_t m; wup_motion(&m);
    unsigned b = wup_buttons();
    int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
    int rx = wup_stick(1, 0), ry = wup_stick(1, 1);

    /* Left card: Sticks & Buttons & Touch */
    gfx_rrect(16, 66, 404, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, 404, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 32, 96, "Sticks, Boutons & Tactile", C_CYAN);

    /* Two stick radar circles */
    int scx[2] = { 126, 308 }, sx[2] = { lx, rx }, sy[2] = { ly, ry };
    const char *sl[2] = { "Stick Gauche", "Stick Droit" };
    for (int k = 0; k < 2; k++) {
        d2_disc(scx[k], 178, 56, C_BG, 256);
        d2_ring(scx[k], 178, 56, 2, C_BDR, 256);
        gfx_fill(scx[k] - 52, 178, 104, 1, RGB(40, 52, 74));
        gfx_fill(scx[k], 126, 1, 104, RGB(40, 52, 74));
        int dx = (sx[k] * 46) / WUP_STICK_MAX;
        int dy = -(sy[k] * 46) / WUP_STICK_MAX;
        if (dx > 46) dx = 46; if (dx < -46) dx = -46;
        if (dy > 46) dy = 46; if (dy < -46) dy = -46;
        d2_disc(scx[k] + dx, 178 + dy, 9, k == 0 ? C_CYAN : C_PURPLE, 256);
        gfx_text_c(&font_small, scx[k], 252, sl[k], C_SUB);
        char sv[32]; snprintf(sv, sizeof sv, "%d, %d", sx[k], sy[k]);
        gfx_text_c(&font_small, scx[k], 272, sv, C_TXT);
    }

    char bt[64], tt[64];
    snprintf(bt, sizeof bt, "Masque Boutons : 0x%05X", b);
    snprintf(tt, sizeof tt, "Tactile        : %s (%d, %d)", down ? "ACTIF" : "Repos", tx, ty);
    gfx_text(&font_body, 32, 330, bt, C_AMBER);
    gfx_text(&font_body, 32, 366, tt, down ? C_GREEN : C_SUB);
    gfx_text(&font_small, 32, 412, "Deplacez les sticks ou inclinez le GamePad", C_SUB);
    gfx_text(&font_small, 32, 434, "pour verifier les capteurs en temps reel.", C_SUB);

    /* Right card: IMU 9-axis raw values */
    gfx_rrect(434, 66, 404, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(434, 66, 404, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 450, 96, "Centrale Inertielle (9 axes)", C_GREEN);

    const char *gn[3] = { "Accelerometre (16-bit)", "Gyroscope (24-bit)", "Magnetometre (16-bit)" };
    int32_t vals[3][3] = {
        { m.accel[0], m.accel[1], m.accel[2] },
        { m.gyro[0],  m.gyro[1],  m.gyro[2]  },
        { m.mag[0],   m.mag[1],   m.mag[2]   },
    };
    int32_t divs[3] = { 16384, 250000, 2000 };
    px_t axc[3] = { C_RED, C_GREEN, C_BLUE };
    const char *axl[3] = { "X", "Y", "Z" };
    for (int g = 0; g < 3; g++) {
        int gy = 114 + g * 116;
        gfx_text(&font_small, 450, gy + 14, gn[g], C_TXT);
        for (int a = 0; a < 3; a++) {
            int ry = gy + 24 + a * 26;
            gfx_text(&font_small, 450, ry + 14, axl[a], axc[a]);
            gfx_rrect(474, ry + 4, 240, 12, 4, C_BG, 256);
            int mid = 474 + 120;
            int w = (int)((int64_t)vals[g][a] * 115 / divs[g]);
            if (w > 115) w = 115; if (w < -115) w = -115;
            if (w >= 0) gfx_fill(mid, ry + 5, w, 10, axc[a]);
            else gfx_fill(mid + w, ry + 5, -w, 10, axc[a]);
            char nb[24]; snprintf(nb, sizeof nb, "%d", (int)vals[g][a]);
            gfx_text(&font_small, 724, ry + 14, nb, C_SUB);
        }
    }
}

int main(void) {
    wup_screen();
    sfx_init();
    batt_cfg_load();
    bl_pct = wup_backlight_level();
    if (bl_pct < 20) bl_pct = 80;

    int chg0 = 0;
    bench_start_bat = wup_battery(&chg0);
    if (bench_start_bat < 0) bench_start_bat = 0;

    uint32_t fwv = 0;
    if (!fs_flash_read(0x100070, &fwv, 4)) snprintf(fw_str, sizeof fw_str, "%08X (7677)", (unsigned)fwv);

    uint32_t start_us = wup_us(), last_hist_ms = 0, last_draw_ms = 0;
    int was_touch = 0, dirty = 1;

    for (;;) {
        unsigned p = wup_pressed();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;

        if (lcd_mode >= 0) {
            if (p & WUP_B) { lcd_mode = -1; dirty = 1; snd_tap(); }
            else if (clicked || (p & (WUP_A | WUP_RIGHT))) { lcd_mode = (lcd_mode + 1) % 7; dirty = 1; snd_tap(); }
            else if (p & WUP_LEFT) { lcd_mode = (lcd_mode + 6) % 7; dirty = 1; snd_tap(); }
            if (dirty) { render_lcd_fullscreen(); gfx_present_all(); dirty = 0; }
            wup_sleep(16);
            continue;
        }

        if (p || clicked) dirty = 1;

        if (p & WUP_L) { tab = (tab + 3) % 4; snd_tap(); }
        if (p & WUP_R) { tab = (tab + 1) % 4; snd_tap(); }
        if (tab == 0) {
            if (p & WUP_LEFT)  { batt_prof = (batt_prof + 2) % 3; batt_cfg_save(); snd_tap(); }
            if (p & WUP_RIGHT) { batt_prof = (batt_prof + 1) % 3; batt_cfg_save(); snd_tap(); }
        }
        if (tab == 1) {
            if ((p & WUP_UP) && top_scroll > 0) top_scroll--;
            if ((p & WUP_DOWN) && top_scroll + 7 < top_n) top_scroll++;
        }

        if (clicked) {
            for (int i = 0; i < 4; i++)
                if (in_r(tx, ty, 236 + i * 130, 9, 122, 36)) { tab = i; snd_tap(); }

            if (tab == 0) {
                if (in_r(tx, ty, 24, 72, 30, 26)) { batt_prof = (batt_prof + 2) % 3; batt_cfg_save(); snd_tap(); }
                else if (in_r(tx, ty, 260, 72, 30, 26) || in_r(tx, ty, 24, 102, 264, 172)) {
                    batt_prof = (batt_prof + 1) % 3; batt_cfg_save(); snd_tap();
                } else if (in_r(tx, ty, 26, 278, 84, 26)) { batt_prof = 0; batt_cfg_save(); snd_tap(); }
                else if (in_r(tx, ty, 116, 278, 84, 26)) { batt_prof = 1; batt_cfg_save(); snd_tap(); }
                else if (in_r(tx, ty, 206, 278, 84, 26)) { batt_prof = 2; batt_cfg_save(); snd_tap(); }
                else if (in_r(tx, ty, 518, 72, 74, 24)) {
                    int ctmp = 0;
                    bench_start_bat = wup_battery(&ctmp);
                    if (bench_start_bat < 0) bench_start_bat = 0;
                    bench_start_s = (wup_us() - start_us) / 1000000u;
                    bat_n = 0;
                    snd_tap();
                } else if (in_r(tx, ty, 32, 396, 82, 46)) { bl_pct = bl_pct > 20 ? bl_pct - 10 : 10; wup_backlight(bl_pct); snd_tap(); }
                else if (in_r(tx, ty, 122, 396, 82, 46)) { bl_pct = bl_pct < 100 ? bl_pct + 10 : 100; wup_backlight(bl_pct); snd_tap(); }
                else if (in_r(tx, ty, 236, 396, 174, 46)) {
                    led_pct = led_pct == 0 ? 25 : led_pct == 25 ? 50 : led_pct == 50 ? 100 : 0;
                    wup_home_led(led_pct); snd_tap();
                } else if (in_r(tx, ty, 442, 396, 174, 46)) {
                    rumble_on = !rumble_on; wup_rumble(rumble_on); snd_tap();
                } else if (in_r(tx, ty, 646, 396, 174, 46)) {
                    sbar_on = !sbar_on; hw_sensorbar(sbar_on); snd_tap();
                }
            } else if (tab == 1) {
                if (in_r(tx, ty, GFX_W - 140, 76, 108, 32)) { scan_flash(); snd_tap(); }
                if (in_r(tx, ty, 734, 178, 42, 28) && top_scroll > 0) { top_scroll--; snd_tap(); }
                if (in_r(tx, ty, 782, 178, 42, 28) && top_scroll + 7 < top_n) { top_scroll++; snd_tap(); }
            } else if (tab == 2) {
                for (int i = 0; i < 7; i++) {
                    int bx = 36 + (i % 4) * 198, by = 154 + (i / 4) * 124;
                    if (in_r(tx, ty, bx, by, 182, 104)) { lcd_mode = i; snd_tap(); }
                }
                if (in_r(tx, ty, 630, 278, 182, 104)) { lcd_mode = 0; snd_tap(); }
            }
        }

        uint32_t up_ms = (wup_us() - start_us) / 1000u;
        if (bat_n == 0 || up_ms - last_hist_ms >= 2000u) {
            last_hist_ms = up_ms;
            int chg = 0, bv = wup_battery(&chg);
            if (bv < 0) bv = 0; if (bv > 100) bv = 100;
            if (bat_n < HIST_N) bat_hist[bat_n++] = (uint8_t)bv;
            else { memmove(bat_hist, bat_hist + 1, HIST_N - 1); bat_hist[HIST_N - 1] = (uint8_t)bv; }
        }

        if (dirty || tab == 3 || up_ms - last_draw_ms >= 250u) {
            last_draw_ms = up_ms;
            dirty = 0;
            gfx_fill(0, 0, GFX_W, GFX_H, C_BG);
            draw_header();
            if (tab == 0) render_tab_battery(up_ms / 1000u, up_ms);
            else if (tab == 1) render_tab_flash();
            else if (tab == 2) render_tab_lcd();
            else render_tab_sensors(tx, ty, down);
            gfx_present_all();
        }
        wup_sleep(16);
    }

    wup_rumble(0);
    wup_home_led(0);
    hw_sensorbar(0);
    sfx_close();
    return 0;
}
