/* WUP Multi-Emu Pro — All-in-One Multi-Console Emulator for Wii U GamePad
 *  - Single .wup file containing 4 compressed libretro cores (GB/GBC, NES, SMS/GG, PC Engine)
 *    that auto-extract on first boot into /apps/multiemu/cores/ — zero manual setup!
 *  - Modern Wii U Touch & Controller UI, 5 languages (FR / EN / IT / ES / DE),
 *    6 console tabs, native .zip support, 3 Save State slots, Auto-SRAM, 3 Display Modes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "wup.h"
#include "i18n.h"
#include "libretro_host.h"

WUP_APP("WUP Multi-Emu Pro");

#define MAX_ROMS 256
#define CFG_PATH "/save/multiemu/config.cfg"

/* ---------------- Theme Colors ---------------- */
#define COL_BG_TOP    C24(14, 20, 36)
#define COL_BG_BOT    C24(9, 13, 24)
#define COL_CARD      RGB(22, 30, 50)
#define COL_CARD_SEL  RGB(32, 48, 82)
#define COL_HEADER    RGB(16, 23, 42)
#define COL_ACCENT    RGB(56, 189, 248)
#define COL_TEXT      RGB(241, 245, 249)
#define COL_MUTED     RGB(148, 163, 184)
#define COL_BORDER    RGB(45, 60, 92)
#define COL_GREEN     RGB(34, 197, 94)
#define COL_RED       RGB(239, 68, 68)
#define COL_BLUE      RGB(59, 130, 246)
#define COL_AMBER     RGB(245, 158, 11)
#define COL_PURPLE    RGB(168, 85, 247)

/* ---------------- Tabs ---------------- */
enum {
    TAB_ALL = 0,
    TAB_GB  = 1,
    TAB_NES = 2,
    TAB_SMS = 3,
    TAB_GG  = 4,
    TAB_PCE = 5,
    TAB_COUNT = 6
};

static const char *TAB_SHORT[TAB_COUNT] = { "ALL", "GB/GBC", "NES", "Master Sys", "Game Gear", "PC Engine" };
static const px_t TAB_COLORS[TAB_COUNT] = {
    RGB(56, 189, 248), RGB(34, 197, 94), RGB(239, 68, 68),
    RGB(59, 130, 246), RGB(245, 158, 11), RGB(168, 85, 247)
};

static px_t sys_color(console_id_t s) {
    switch (s) {
        case SYS_GB:  return RGB(34, 197, 94);
        case SYS_GBC: return RGB(16, 185, 129);
        case SYS_NES: return RGB(239, 68, 68);
        case SYS_SMS: return RGB(59, 130, 246);
        case SYS_GG:  return RGB(245, 158, 11);
        case SYS_PCE: return RGB(168, 85, 247);
        default:      return COL_ACCENT;
    }
}

static const char *sys_badge(console_id_t s) {
    switch (s) {
        case SYS_GB:  return "GB";
        case SYS_GBC: return "GBC";
        case SYS_NES: return "NES";
        case SYS_SMS: return "SMS";
        case SYS_GG:  return "GG";
        case SYS_PCE: return "PCE";
        default:      return "ROM";
    }
}

/* ---------------- App State ---------------- */
static rom_entry_t g_roms[MAX_ROMS];
static int g_rom_count = 0;
static int g_filt[MAX_ROMS];
static int g_filt_count = 0;
static int g_tab_counts[TAB_COUNT];
static int g_tab = TAB_ALL;
static int g_sel = 0;
static int g_scroll = 0;
static int g_lang = LANG_FR;
static int g_audio_muted = 0;
static int g_save_slot = 0;

/* ---------------- Config Load / Save ---------------- */
static void cfg_load(void) {
    FILE *f = fopen(CFG_PATH, "r");
    if (!f) return;
    int ver = 0, lang = 0, aspect = 0, fps = 0;
    if (fscanf(f, "v%d %d %d %d", &ver, &lang, &aspect, &fps) >= 2 && ver == 2) {
        if (lang >= 0 && lang < LANG_COUNT) g_lang = lang;
        if (aspect >= 0 && aspect < ASPECT_COUNT) host_set_aspect(aspect);
        host_set_show_fps(fps ? 1 : 0);
    }
    fclose(f);
}

static void cfg_save(void) {
    FILE *f = fopen(CFG_PATH, "w");
    if (!f) return;
    fprintf(f, "v2 %d %d %d\n", g_lang, host_get_aspect(), host_get_show_fps());
    fclose(f);
}

/* ---------------- ROM Scanner ---------------- */
static void make_display_title(const char *filename, char *out, size_t cap) {
    snprintf(out, cap, "%s", filename);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
    /* Replace underscores with spaces for clean display */
    for (char *p = out; *p; p++) if (*p == '_') *p = ' ';
}

static bool rom_already_listed(const char *path) {
    for (int i = 0; i < g_rom_count; i++)
        if (strcmp(g_roms[i].path, path) == 0) return true;
    return false;
}

static void scan_dir_roms(const char *dir, int depth) {
    lfs_dir_t d;
    if (lfs_dir_open(&fs_lfs, &d, dir) < 0) return;
    struct lfs_info info;
    while (lfs_dir_read(&fs_lfs, &d, &info) > 0 && g_rom_count < MAX_ROMS) {
        if (info.name[0] == '.') continue;
        char full[192];
        snprintf(full, sizeof(full), "%s/%s", dir, info.name);
        if (info.type == LFS_TYPE_DIR) {
            if (depth > 0) scan_dir_roms(full, depth - 1);
            continue;
        }
        if (info.type != LFS_TYPE_REG || info.size == 0) continue;
        if (strncmp(info.name, "tmp_rom.", 8) == 0) continue;
        if (rom_already_listed(full)) continue;

        char ext[8] = "";
        uint8_t is_zip = 0;
        console_id_t sys = host_detect_rom(full, ext, sizeof(ext), &is_zip);
        if (sys == SYS_NONE) continue;

        rom_entry_t *r = &g_roms[g_rom_count++];
        snprintf(r->path, sizeof(r->path), "%s", full);
        make_display_title(info.name, r->title, sizeof(r->title));
        snprintf(r->ext, sizeof(r->ext), "%s", ext);
        r->sys = sys;
        r->core = host_core_for_sys(sys);
        r->size = (uint32_t)info.size;
        r->is_zip = is_zip;
    }
    lfs_dir_close(&fs_lfs, &d);
}

static int cmp_rom_entry(const void *a, const void *b) {
    const rom_entry_t *ra = (const rom_entry_t *)a;
    const rom_entry_t *rb = (const rom_entry_t *)b;
    return strcasecmp(ra->title, rb->title);
}

static bool rom_matches_tab(console_id_t s, int tab) {
    if (tab == TAB_ALL) return true;
    if (tab == TAB_GB)  return s == SYS_GB || s == SYS_GBC;
    if (tab == TAB_NES) return s == SYS_NES;
    if (tab == TAB_SMS) return s == SYS_SMS;
    if (tab == TAB_GG)  return s == SYS_GG;
    if (tab == TAB_PCE) return s == SYS_PCE;
    return false;
}

static void rebuild_filter(void) {
    g_filt_count = 0;
    for (int t = 0; t < TAB_COUNT; t++) g_tab_counts[t] = 0;
    for (int i = 0; i < g_rom_count; i++) {
        for (int t = 0; t < TAB_COUNT; t++)
            if (rom_matches_tab(g_roms[i].sys, t)) g_tab_counts[t]++;
        if (rom_matches_tab(g_roms[i].sys, g_tab))
            g_filt[g_filt_count++] = i;
    }
    if (g_sel >= g_filt_count) g_sel = g_filt_count > 0 ? g_filt_count - 1 : 0;
    if (g_sel < 0) g_sel = 0;
    if (g_scroll > g_sel) g_scroll = g_sel;
}

static void scan_all_roms(void) {
    g_rom_count = 0;
    scan_dir_roms("/roms", 1);
    scan_dir_roms("/apps/multiemu/roms", 1);
    scan_dir_roms("/apps/retroarch/roms", 1);
    if (g_rom_count > 1) qsort(g_roms, (size_t)g_rom_count, sizeof(rom_entry_t), cmp_rom_entry);
    rebuild_filter();
}

/* ---------------- Core Install Progress Screen ---------------- */
static void draw_install_progress(int idx, int total, const char *name) {
    const lang_strings_t *L = &I18N[g_lang];
    gfx_vgrad24(0, 0, GFX_W, GFX_H, COL_BG_TOP, COL_BG_BOT);
    gfx_rrect(150, 140, GFX_W - 300, 200, 20, COL_CARD, 256);
    gfx_rrect_outline(150, 140, GFX_W - 300, 200, 20, 2, COL_ACCENT);
    gfx_text_c(&font_title, GFX_W / 2, 195, "WUP Multi-Emu Pro", COL_TEXT);
    gfx_text_c(&font_body, GFX_W / 2, 238, L->installing_cores, COL_ACCENT);
    gfx_text_c(&font_small, GFX_W / 2, 268, name ? name : "", COL_MUTED);
    int bw = 420, bx = (GFX_W - bw) / 2, by = 290;
    gfx_rrect(bx, by, bw, 16, 8, RGB(12, 18, 32), 256);
    int fill_w = ((idx + 1) * bw) / (total > 0 ? total : 1);
    if (fill_w > 16) gfx_rrect(bx, by, fill_w, 16, 8, COL_ACCENT, 256);
    gfx_present_all();
}

/* ---------------- Toast / Message Dialog ---------------- */
static void show_message_box(const char *title, const char *line1, const char *line2, px_t border_col) {
    gfx_rrect(140, 155, GFX_W - 280, 170, 18, RGB(18, 26, 46), 256);
    gfx_rrect_outline(140, 155, GFX_W - 280, 170, 18, 2, border_col);
    gfx_text_c(&font_label, GFX_W / 2, 202, title, border_col);
    if (line1) gfx_text_c(&font_body, GFX_W / 2, 244, line1, COL_TEXT);
    if (line2) gfx_text_c(&font_small, GFX_W / 2, 280, line2, COL_MUTED);
    gfx_present_all();
    while (wup_buttons()) wup_sleep(16);
    for (int t = 0; t < 200; t++) {
        if (wup_pressed() & (WUP_A | WUP_B | WUP_HOME)) break;
        int tx, ty;
        if (wup_touch(&tx, &ty)) break;
        wup_sleep(16);
    }
    while (wup_buttons()) wup_sleep(16);
}

/* ---------------- Browser UI Drawing ---------------- */
#define ROWS_VISIBLE 5
#define LIST_Y0      118
#define ROW_H        62

static void draw_browser(void) {
    const lang_strings_t *L = &I18N[g_lang];
    gfx_vgrad24(0, 0, GFX_W, GFX_H, COL_BG_TOP, COL_BG_BOT);

    /* Top header bar */
    gfx_fill(0, 0, GFX_W, 58, COL_HEADER);
    gfx_fill(0, 58, GFX_W, 2, RGB(35, 50, 82));

    /* Mini logo badge + title */
    gfx_rrect(16, 11, 36, 36, 10, RGB(26, 38, 70), 256);
    gfx_rrect_outline(16, 11, 36, 36, 10, 2, COL_ACCENT);
    gfx_fill(22, 19, 5, 18, COL_GREEN);
    gfx_fill(29, 19, 5, 18, COL_RED);
    gfx_fill(36, 19, 5, 18, COL_BLUE);
    gfx_fill(43, 19, 5, 18, COL_AMBER);
    gfx_text(&font_label, 62, 37, "WUP Multi-Emu Pro", COL_TEXT);

    /* ROM count badge */
    char cnt_str[40];
    snprintf(cnt_str, sizeof(cnt_str), "%d %s", g_filt_count, L->roms_found);
    gfx_rrect(320, 15, 104, 28, 14, RGB(24, 36, 62), 256);
    gfx_text_c(&font_small, 372, 34, cnt_str, COL_ACCENT);

    /* Language pill button (x=640..726, y=12..46) */
    gfx_rrect(640, 12, 86, 34, 12, RGB(26, 40, 72), 256);
    gfx_rrect_outline(640, 12, 86, 34, 12, 1, COL_ACCENT);
    char lbuf[16];
    snprintf(lbuf, sizeof(lbuf), "%s [X]", L->code);
    gfx_text_c(&font_small, 683, 34, lbuf, COL_TEXT);

    /* Settings pill button (x=736..838, y=12..46) */
    gfx_rrect(736, 12, 102, 34, 12, RGB(26, 40, 72), 256);
    gfx_rrect_outline(736, 12, 102, 34, 12, 1, COL_BORDER);
    gfx_text_c(&font_small, 787, 34, "+ Menu", COL_TEXT);

    /* 6 Console Filter Tabs (y=68..106) */
    int tx0 = 16, tw = 132, gap = 6;
    for (int t = 0; t < TAB_COUNT; t++) {
        int x = tx0 + t * (tw + gap);
        bool active = (t == g_tab);
        px_t col = TAB_COLORS[t];
        gfx_rrect(x, 68, tw, 36, 11, active ? col : RGB(20, 28, 48), 256);
        if (!active) gfx_rrect_outline(x, 68, tw, 36, 11, 1, RGB(40, 54, 84));
        char tlabel[28];
        const char *tname = (t == TAB_ALL) ? L->tab_all : TAB_SHORT[t];
        snprintf(tlabel, sizeof(tlabel), "%s (%d)", tname, g_tab_counts[t]);
        gfx_text_c(&font_small, x + tw / 2, 91, tlabel, active ? RGB(8, 12, 22) : COL_TEXT);
    }

    /* ROM List or Empty State */
    if (g_filt_count == 0) {
        gfx_rrect(90, 165, GFX_W - 180, 190, 18, COL_CARD, 256);
        gfx_rrect_outline(90, 165, GFX_W - 180, 190, 18, 2, COL_BORDER);
        gfx_text_c(&font_label, GFX_W / 2, 225, L->no_roms_title, COL_ACCENT);
        gfx_text_c(&font_body, GFX_W / 2, 268, L->no_roms_line1, COL_TEXT);
        gfx_text_c(&font_small, GFX_W / 2, 304, L->no_roms_line2, COL_MUTED);
    } else {
        if (g_sel < g_scroll) g_scroll = g_sel;
        if (g_sel >= g_scroll + ROWS_VISIBLE) g_scroll = g_sel - ROWS_VISIBLE + 1;

        for (int row = 0; row < ROWS_VISIBLE; row++) {
            int idx = g_scroll + row;
            if (idx >= g_filt_count) break;
            const rom_entry_t *r = &g_roms[g_filt[idx]];
            bool sel = (idx == g_sel);
            int y = LIST_Y0 + row * ROW_H;
            int card_w = GFX_W - 44;

            gfx_rrect(16, y, card_w, ROW_H - 8, 13, sel ? COL_CARD_SEL : COL_CARD, 256);
            if (sel) gfx_rrect_outline(16, y, card_w, ROW_H - 8, 13, 2, COL_ACCENT);
            else     gfx_rrect_outline(16, y, card_w, ROW_H - 8, 13, 1, RGB(34, 46, 74));

            /* Console color pill */
            px_t bcol = sys_color(r->sys);
            gfx_rrect(28, y + 11, 64, 32, 9, bcol, 256);
            gfx_text_c(&font_small, 60, y + 32, sys_badge(r->sys), RGB(8, 12, 20));

            /* Game title (truncate gracefully if long) */
            char tshort[52];
            snprintf(tshort, sizeof(tshort), "%.48s%s", r->title, strlen(r->title) > 48 ? "..." : "");
            gfx_text(&font_body, 106, y + 34, tshort, sel ? RGB(255, 255, 255) : COL_TEXT);

            /* ZIP badge + size */
            int rx = 16 + card_w - 14;
            if (sel) {
                gfx_rrect(rx - 86, y + 10, 86, 34, 10, COL_ACCENT, 256);
                gfx_text_c(&font_small, rx - 43, y + 32, L->play_btn, RGB(8, 12, 22));
                rx -= 96;
            }
            char sz_s[24];
            if (r->size >= 1024) snprintf(sz_s, sizeof(sz_s), "%u KB", (unsigned)(r->size >> 10));
            else snprintf(sz_s, sizeof(sz_s), "%u B", (unsigned)r->size);
            int sw = gfx_text_w(&font_small, sz_s);
            gfx_text(&font_small, rx - sw, y + 33, sz_s, COL_MUTED);
            rx -= sw + 10;
            if (r->is_zip) {
                gfx_rrect(rx - 38, y + 16, 38, 22, 6, RGB(38, 52, 82), 256);
                gfx_text_c(&font_small, rx - 19, y + 32, "ZIP", COL_ACCENT);
            }
        }

        /* Scrollbar */
        if (g_filt_count > ROWS_VISIBLE) {
            int sb_x = GFX_W - 18, sb_y = LIST_Y0, sb_h = ROWS_VISIBLE * ROW_H - 8;
            gfx_rrect(sb_x, sb_y, 8, sb_h, 4, RGB(24, 34, 56), 256);
            int thumb_h = (ROWS_VISIBLE * sb_h) / g_filt_count;
            if (thumb_h < 28) thumb_h = 28;
            int thumb_y = sb_y + (g_scroll * (sb_h - thumb_h)) / (g_filt_count - ROWS_VISIBLE);
            gfx_rrect(sb_x, thumb_y, 8, thumb_h, 4, COL_ACCENT, 256);
        }
    }

    /* Bottom Footer Bar */
    gfx_fill(0, GFX_H - 38, GFX_W, 38, COL_HEADER);
    gfx_fill(0, GFX_H - 39, GFX_W, 1, RGB(35, 50, 82));
    gfx_text_c(&font_small, GFX_W / 2, GFX_H - 14, L->footer_hint, COL_MUTED);

    gfx_present_all();
}

/* ---------------- Settings Modal ---------------- */
static void run_settings_modal(void) {
    int cur = 0;
    bool prev_touch = false;
    for (;;) {
        const lang_strings_t *L = &I18N[g_lang];
        draw_browser();
        gfx_dim_half();

        int mx = 192, my = 86, mw = 470, mh = 308;
        gfx_rrect(mx, my, mw, mh, 18, RGB(18, 26, 46), 256);
        gfx_rrect_outline(mx, my, mw, mh, 18, 2, COL_ACCENT);
        gfx_text_c(&font_label, GFX_W / 2, my + 40, L->settings_title, COL_ACCENT);

        const char *asp_names[3] = { L->aspect_pixel, L->aspect_43, L->aspect_full };
        char rows[5][64];
        snprintf(rows[0], sizeof(rows[0]), "%s : < %s >", L->settings_lang, L->name);
        snprintf(rows[1], sizeof(rows[1]), "%s : < %s >", L->pause_aspect, asp_names[host_get_aspect()]);
        snprintf(rows[2], sizeof(rows[2]), "%s : < %s >", L->pause_fps, host_get_show_fps() ? L->on_str : L->off_str);
        snprintf(rows[3], sizeof(rows[3]), "%s", L->settings_rescan);
        snprintf(rows[4], sizeof(rows[4]), "%s", L->settings_close);

        for (int i = 0; i < 5; i++) {
            int ry = my + 60 + i * 46;
            bool s = (i == cur);
            gfx_rrect(mx + 22, ry, mw - 44, 38, 10, s ? COL_CARD_SEL : RGB(24, 34, 58), 256);
            if (s) gfx_rrect_outline(mx + 22, ry, mw - 44, 38, 10, 2, COL_ACCENT);
            gfx_text_c(&font_body, GFX_W / 2, ry + 26, rows[i], s ? RGB(255, 255, 255) : COL_TEXT);
        }
        gfx_present_all();

        /* Wait input */
        bool act = false;
        int dir = 0;
        for (;;) {
            unsigned p = wup_repeat();
            if (p & WUP_UP)    { cur = (cur + 4) % 5; break; }
            if (p & WUP_DOWN)  { cur = (cur + 1) % 5; break; }
            if (p & WUP_LEFT)  { dir = -1; act = true; break; }
            if (p & WUP_RIGHT) { dir =  1; act = true; break; }
            if (p & WUP_A)     { dir =  1; act = true; break; }
            if (p & (WUP_B | WUP_PLUS | WUP_HOME)) { cfg_save(); return; }

            int tx = 0, ty = 0;
            bool t = wup_touch(&tx, &ty) != 0;
            if (t && !prev_touch) {
                prev_touch = true;
                if (tx >= mx + 22 && tx <= mx + mw - 22 && ty >= my + 60 && ty < my + 60 + 5 * 46) {
                    cur = (ty - (my + 60)) / 46;
                    dir = 1; act = true; break;
                } else if (tx < mx || tx > mx + mw || ty < my || ty > my + mh) {
                    cfg_save(); return;
                }
            }
            if (!t) prev_touch = false;
            wup_sleep(16);
        }

        if (act) {
            if (cur == 0) { g_lang = (g_lang + LANG_COUNT + dir) % LANG_COUNT; cfg_save(); }
            else if (cur == 1) { host_set_aspect((host_get_aspect() + ASPECT_COUNT + dir) % ASPECT_COUNT); cfg_save(); }
            else if (cur == 2) { host_set_show_fps(!host_get_show_fps()); cfg_save(); }
            else if (cur == 3) { scan_all_roms(); cfg_save(); return; }
            else if (cur == 4) { cfg_save(); return; }
        }
    }
}

/* ---------------- In-Game Pause Menu ---------------- */
enum {
    PAUSE_RESUME  = 0,
    PAUSE_LIBRARY = 1,
    PAUSE_QUIT    = 2
};

static int run_pause_menu(const rom_entry_t *rom) {
    int cur = 0;
    char toast[64] = "";
    uint32_t toast_until = 0;
    bool prev_touch = false;

    wup_rumble(0);
    host_enter_video_ui();
    while (wup_buttons() & WUP_HOME) wup_sleep(16);

    for (;;) {
        const lang_strings_t *L = &I18N[g_lang];
        gfx_vgrad24(0, 0, GFX_W, GFX_H, COL_BG_TOP, COL_BG_BOT);

        int mx = 187, my = 28, mw = 480, mh = 424;
        gfx_rrect(mx, my, mw, mh, 18, RGB(16, 22, 40), 256);
        gfx_rrect_outline(mx, my, mw, mh, 18, 2, COL_ACCENT);

        gfx_text_c(&font_label, GFX_W / 2, my + 34, L->pause_title, COL_ACCENT);
        char sub[64];
        snprintf(sub, sizeof(sub), "[%s] %.36s", sys_badge(rom->sys), rom->title);
        gfx_text_c(&font_small, GFX_W / 2, my + 56, sub, COL_MUTED);

        const char *asp_names[3] = { L->aspect_pixel, L->aspect_43, L->aspect_full };
        bool used = host_state_exists(g_save_slot);
        char rows[7][72];
        snprintf(rows[0], sizeof(rows[0]), "%s", L->pause_resume);
        snprintf(rows[1], sizeof(rows[1]), "%s  < Slot %d : %s >", L->pause_save, g_save_slot + 1, used ? L->slot_used : L->slot_free);
        snprintf(rows[2], sizeof(rows[2]), "%s  < Slot %d : %s >", L->pause_load, g_save_slot + 1, used ? L->slot_used : L->slot_free);
        snprintf(rows[3], sizeof(rows[3]), "%s : < %s >", L->pause_aspect, asp_names[host_get_aspect()]);
        snprintf(rows[4], sizeof(rows[4]), "%s : < %s >", L->pause_fps, host_get_show_fps() ? L->on_str : L->off_str);
        snprintf(rows[5], sizeof(rows[5]), "%s", L->pause_reset);
        snprintf(rows[6], sizeof(rows[6]), "%s  |  %s", L->pause_library, L->pause_quit);

        /* Split bottom row into 2 clean side-by-side buttons (items 6 and 7) */
        for (int i = 0; i < 6; i++) {
            int ry = my + 70 + i * 44;
            bool s = (i == cur);
            gfx_rrect(mx + 22, ry, mw - 44, 38, 10, s ? COL_CARD_SEL : RGB(24, 34, 58), 256);
            if (s) gfx_rrect_outline(mx + 22, ry, mw - 44, 38, 10, 2, COL_ACCENT);
            gfx_text_c(&font_body, GFX_W / 2, ry + 26, rows[i], s ? RGB(255, 255, 255) : COL_TEXT);
        }

        int by = my + 70 + 6 * 44;
        int bw = (mw - 54) / 2;
        bool s6 = (cur == 6), s7 = (cur == 7);
        gfx_rrect(mx + 22, by, bw, 42, 10, s6 ? COL_BLUE : RGB(26, 38, 66), 256);
        if (s6) gfx_rrect_outline(mx + 22, by, bw, 42, 10, 2, RGB(255, 255, 255));
        gfx_text_c(&font_small, mx + 22 + bw / 2, by + 26, L->pause_library, RGB(255, 255, 255));

        gfx_rrect(mx + 32 + bw, by, bw, 42, 10, s7 ? COL_RED : RGB(56, 24, 34), 256);
        if (s7) gfx_rrect_outline(mx + 32 + bw, by, bw, 42, 10, 2, RGB(255, 255, 255));
        gfx_text_c(&font_small, mx + 32 + bw + bw / 2, by + 26, L->pause_quit, RGB(255, 255, 255));

        if (toast[0] && (int32_t)(wup_us() - toast_until) < 0) {
            gfx_rrect(mx + 70, my + mh - 36, mw - 140, 26, 8, COL_GREEN, 256);
            gfx_text_c(&font_small, GFX_W / 2, my + mh - 18, toast, RGB(8, 14, 22));
        }

        gfx_present_all();

        int action = -1, dir = 0;
        for (;;) {
            unsigned p = wup_repeat();
            if (p & WUP_UP)    { cur = (cur + 7) % 8; break; }
            if (p & WUP_DOWN)  { cur = (cur + 1) % 8; break; }
            if (p & WUP_LEFT)  {
                if (cur == 7) { cur = 6; break; }
                dir = -1; action = cur; break;
            }
            if (p & WUP_RIGHT) {
                if (cur == 6) { cur = 7; break; }
                dir = 1; action = cur; break;
            }
            if (p & WUP_A) { dir = 0; action = cur; break; }
            if (p & (WUP_B | WUP_HOME)) {
                while (wup_buttons() & (WUP_B | WUP_HOME)) wup_sleep(16);
                host_enter_video_game();
                return PAUSE_RESUME;
            }
            int tx = 0, ty = 0;
            bool t = wup_touch(&tx, &ty) != 0;
            if (t && !prev_touch) {
                prev_touch = true;
                if (tx >= mx + 22 && tx <= mx + mw - 22 && ty >= my + 70 && ty < my + 70 + 6 * 44) {
                    cur = (ty - (my + 70)) / 44;
                    if ((cur == 1 || cur == 2) && tx < mx + 120) { dir = -1; action = cur; break; }
                    if ((cur == 1 || cur == 2) && tx > mx + mw - 120) { dir = 1; action = cur; break; }
                    dir = 0; action = cur; break;
                } else if (ty >= by && ty <= by + 42) {
                    if (tx >= mx + 22 && tx <= mx + 22 + bw) { cur = 6; action = 6; break; }
                    if (tx >= mx + 32 + bw && tx <= mx + 32 + 2 * bw) { cur = 7; action = 7; break; }
                }
            }
            if (!t) prev_touch = false;
            wup_sleep(16);
        }

        if (action == 0) {
            while (wup_buttons()) wup_sleep(16);
            host_enter_video_game();
            return PAUSE_RESUME;
        } else if (action == 1) {
            if (dir != 0) g_save_slot = (g_save_slot + 3 + dir) % 3;
            else {
                if (host_save_state(g_save_slot)) snprintf(toast, sizeof(toast), "%s (Slot %d)", L->toast_saved, g_save_slot + 1);
                else snprintf(toast, sizeof(toast), "Erreur sauvegarde");
                toast_until = wup_us() + 1800000u;
            }
        } else if (action == 2) {
            if (dir != 0) g_save_slot = (g_save_slot + 3 + dir) % 3;
            else {
                if (host_load_state(g_save_slot)) {
                    while (wup_buttons()) wup_sleep(16);
                    host_enter_video_game();
                    return PAUSE_RESUME;
                }
                snprintf(toast, sizeof(toast), "%s", L->toast_no_state);
                toast_until = wup_us() + 1800000u;
            }
        } else if (action == 3) {
            host_set_aspect((host_get_aspect() + ASPECT_COUNT + (dir ? dir : 1)) % ASPECT_COUNT);
            cfg_save();
        } else if (action == 4) {
            host_set_show_fps(!host_get_show_fps());
            cfg_save();
        } else if (action == 5) {
            host_reset_game();
            while (wup_buttons()) wup_sleep(16);
            host_enter_video_game();
            return PAUSE_RESUME;
        } else if (action == 6) {
            return PAUSE_LIBRARY;
        } else if (action == 7) {
            return PAUSE_QUIT;
        }
    }
}

/* ---------------- Launch & Play Loop ---------------- */
static bool launch_and_play(const rom_entry_t *rom) {
    const lang_strings_t *L = &I18N[g_lang];
    gfx_vgrad24(0, 0, GFX_W, GFX_H, COL_BG_TOP, COL_BG_BOT);
    gfx_rrect(190, 175, GFX_W - 380, 130, 18, COL_CARD, 256);
    gfx_rrect_outline(190, 175, GFX_W - 380, 130, 18, 2, sys_color(rom->sys));
    gfx_text_c(&font_label, GFX_W / 2, 224, L->loading_game, COL_ACCENT);
    char tsub[48];
    snprintf(tsub, sizeof(tsub), "[%s] %.36s", sys_badge(rom->sys), rom->title);
    gfx_text_c(&font_body, GFX_W / 2, 268, tsub, COL_TEXT);
    gfx_present_all();

    char err[160] = "";
    int rc = host_load_game(rom, g_audio_muted, err, sizeof(err));
    if (rc != 0) {
        show_message_box(rc <= -4 ? L->err_rom_load : L->err_core_load, err, rom->path, COL_RED);
        return true; /* back to library */
    }

    while (wup_buttons()) wup_sleep(16);

    for (;;) {
        if (wup_buttons() & WUP_HOME) {
            int p = run_pause_menu(rom);
            if (p == PAUSE_LIBRARY) { host_unload_game(); return true; }
            if (p == PAUSE_QUIT)    { host_unload_game(); return false; }
        }
        host_run_frame();
    }
}

/* ---------------- Main Entry ---------------- */
int main(void) {
    const wup_handoff_t *ho = wup_handoff();
    g_audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    wup_screen();
    cfg_load();

    /* 1. Ensure all 4 built-in .so cores are extracted (auto on 1st boot) */
    if (host_ensure_cores(draw_install_progress) != 0) {
        show_message_box("WUP Multi-Emu Pro", "Espace Flash insuffisant pour extraire les coeurs !", "Liberez ~900 Ko sur la memoire Flash du GamePad.", COL_RED);
        return 0;
    }

    /* 2. Scan ROMs across /roms, /apps/multiemu/roms, /apps/retroarch/roms */
    scan_all_roms();

#ifdef WUP_MULTIEMU_AUTOTEST_IDX
    if (g_rom_count > WUP_MULTIEMU_AUTOTEST_IDX) {
        launch_and_play(&g_roms[WUP_MULTIEMU_AUTOTEST_IDX]);
        return 0;
    }
#endif

    /* 3. Main Interactive Library Loop */
    bool dirty = true;
    bool prev_touch = false;
    uint32_t last_tap_ms = 0;
    int last_tap_idx = -1;

    for (;;) {
        if (dirty) { draw_browser(); dirty = false; }

        unsigned p = wup_repeat();
        int ly = wup_stick(0, 1);
        static uint32_t stick_t = 0;
        uint32_t now_ms = wup_us() / 1000u;
        if ((ly > 450 || ly < -450) && (now_ms - stick_t > 160)) {
            p |= (ly > 450) ? WUP_UP : WUP_DOWN;
            stick_t = now_ms;
        }

        if (p & WUP_HOME) break;
        if (p & WUP_L) { g_tab = (g_tab + TAB_COUNT - 1) % TAB_COUNT; rebuild_filter(); dirty = true; }
        if (p & WUP_R) { g_tab = (g_tab + 1) % TAB_COUNT; rebuild_filter(); dirty = true; }
        if (p & WUP_X) { g_lang = (g_lang + 1) % LANG_COUNT; cfg_save(); dirty = true; }
        if (p & WUP_PLUS) { run_settings_modal(); dirty = true; }

        if (g_filt_count > 0) {
            if (p & WUP_UP)   { g_sel = (g_sel + g_filt_count - 1) % g_filt_count; dirty = true; }
            if (p & WUP_DOWN) { g_sel = (g_sel + 1) % g_filt_count; dirty = true; }
            if (p & WUP_A) {
                if (!launch_and_play(&g_roms[g_filt[g_sel]])) break;
                dirty = true;
            }
        }

        /* Touch handling */
        int tx = 0, ty = 0;
        bool t = wup_touch(&tx, &ty) != 0;
        if (t && !prev_touch) {
            prev_touch = true;
            if (ty >= 12 && ty <= 46 && tx >= 640 && tx <= 726) {
                g_lang = (g_lang + 1) % LANG_COUNT; cfg_save(); dirty = true;
            } else if (ty >= 12 && ty <= 46 && tx >= 736 && tx <= 838) {
                run_settings_modal(); dirty = true;
            } else if (ty >= 68 && ty <= 106) {
                int tab_i = (tx - 16) / 138;
                if (tab_i >= 0 && tab_i < TAB_COUNT) {
                    g_tab = tab_i; rebuild_filter(); dirty = true;
                }
            } else if (ty >= LIST_Y0 && ty < LIST_Y0 + ROWS_VISIBLE * ROW_H && g_filt_count > 0) {
                int row = (ty - LIST_Y0) / ROW_H;
                int idx = g_scroll + row;
                if (idx >= 0 && idx < g_filt_count) {
                    /* Tap PLAY pill on selected row OR double-tap launches immediately */
                    if (idx == g_sel && (tx >= GFX_W - 130 || (idx == last_tap_idx && now_ms - last_tap_ms < 500))) {
                        if (!launch_and_play(&g_roms[g_filt[g_sel]])) break;
                        dirty = true;
                    } else {
                        g_sel = idx;
                        last_tap_idx = idx;
                        last_tap_ms = now_ms;
                        dirty = true;
                    }
                }
            }
        }
        if (!t) prev_touch = false;

        wup_sleep(16);
    }

    host_unload_game();
    cfg_save();
    return 0;
}
