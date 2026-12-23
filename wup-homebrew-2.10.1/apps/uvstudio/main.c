/* UV Studio v1.1.0 pour Wii U GamePad (.wup) — Compagnon Quansheng UV-K1 / UV-K5 V3 (F4HWN)
 *
 *  - Double transport : Wi-Fi TCP (pont PC / ESP32 + auto-decouverte UDP 38401)
 *                       OU UART1 direct sur les pads sous la batterie (38400 / 115200 8N1)
 *                       + Mode Demo complet integre
 *  - 7 onglets :
 *      1. Live       : K5Viewer 128x64 haute reactivite (4x, 4 palettes, grille, capture BMP),
 *                      clavier tactile UV-K1 avec appui long naturel (>420 ms) + highlight + boutons GamePad
 *      2. Canaux     : Lecteur & Editeur rapide des canaux memoire UV-K1 (0x0000 / 0x4000 / 0x8000)
 *      3. Journal RF : RF Log temps reel + historique, stats RX/TX/batterie, filtre, export CSV
 *      4. Logo       : Editeur / Chargeur de Logo de demarrage 128x64 (0xC000 "F4HWNLGO"),
 *                      dessin tactile, generateur d'indicatif, presets & import BMP/RAW
 *      5. Backup     : Infos 0x0514, RSSI/ADC, Calibration .dat (0xB000, 512 o), EEPROM & Flash ext. 2 Mo
 *      6. Apps/Flash : Scanner apps F4HWN (0x0730), Installeur .app (/save/uvstudio/apps/),
 *                      Flasheur Bootloader UV-K1 (/save/uvstudio/fw/ .bin)
 *      7. Connexion  : Reglages Wi-Fi/UART1/Demo + Auto-LAN + Schema de cablage K1 <-> UART1 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include "wup.h"
#include "fs.h"
#include "draw2d.h"
#include "sfx.h"
#include "qs_transport.h"
#include "qs_proto.h"
#include "qs_catalog.h"

WUP_APP("UV Studio");

#define SAVE_DIR      "/save/uvstudio"
#define FW_DIR        "/save/uvstudio/fw"
#define APPS_DIR      "/save/uvstudio/apps"
#define LOGOS_DIR     "/save/uvstudio/logos"
#define CFG_PATH      "/save/uvstudio/cfg.txt"
#define CALIB_PATH    "/save/uvstudio/calibration.dat"
#define EEPROM_PATH   "/save/uvstudio/eeprom_k1.bin"
#define EXTFLASH_PATH "/save/uvstudio/ext_flash.bin"
#define RFLOG_CSV     "/save/uvstudio/rflog.csv"
#define SHOT_BMP      "/save/uvstudio/screen.bmp"
#define LOGO_OUT_BMP  "/save/uvstudio/logos/radio_logo.bmp"

/* ===================== UI Themes ===================== */
typedef struct {
    const char *name;
    px_t bg, panel, card, card2, bdr, txt, sub, accent, accent2, ok, warn, err, purple, amber;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre",
      RGB(10, 14, 23), RGB(18, 25, 39), RGB(26, 35, 54), RGB(34, 46, 70),
      RGB(52, 68, 98), RGB(241, 245, 249), RGB(148, 163, 184),
      RGB(14, 165, 233), RGB(56, 189, 248), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(239, 68, 68), RGB(168, 85, 247), RGB(251, 191, 36) },
    { "Clair",
      RGB(238, 243, 249), RGB(255, 255, 255), RGB(244, 247, 252), RGB(228, 236, 247),
      RGB(198, 210, 226), RGB(18, 26, 40), RGB(86, 100, 122),
      RGB(2, 132, 199), RGB(14, 165, 233), RGB(5, 150, 105),
      RGB(217, 119, 6), RGB(220, 38, 38), RGB(126, 34, 206), RGB(180, 83, 9) },
    { "OLED",
      RGB(0, 0, 0), RGB(10, 13, 20), RGB(18, 23, 34), RGB(26, 34, 48),
      RGB(44, 58, 84), RGB(244, 248, 255), RGB(142, 158, 182),
      RGB(6, 182, 212), RGB(34, 211, 238), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(248, 113, 113), RGB(192, 132, 252), RGB(251, 191, 36) },
};
static int theme_idx = 0;
#define TH (THEMES[theme_idx])

typedef struct { const char *name; px_t bg, fg; } lcd_pal_t;
static const lcd_pal_t LCD_PALS[4] = {
    { "Vert",  RGB(154, 196, 136), RGB(18, 38, 20) },
    { "Ambre", RGB(238, 168, 52),  RGB(28, 18, 8)  },
    { "Bleu",  RGB(108, 178, 238), RGB(12, 22, 42) },
    { "Blanc", RGB(228, 236, 242), RGB(18, 24, 34) },
};
static int lcd_pal_idx = 1;
static int lcd_grid = 1;
static int lcd_invert = 0;

/* ===================== Tabs & Core State ===================== */
enum { TAB_LIVE = 0, TAB_CHAN, TAB_RFLOG, TAB_LOGO, TAB_BACKUP, TAB_APPS, TAB_CONN, TAB_COUNT };
static const char *TAB_NAMES[TAB_COUNT] = {
    "Live", "Canaux", "Journal RF", "Logo", "Backup", "Apps/Flash", "Connexion"
};

#ifndef UV_START_TAB
#define UV_START_TAB TAB_LIVE
#endif
static int cur_tab = UV_START_TAB;
static qst_t trans;
static qs_state_t qs;

/* Connection config */
static int cfg_mode = QST_DEMO;
static char cfg_ip[32] = "192.168.1.50";
static int cfg_port = QST_DEFAULT_PORT;
static uint32_t cfg_baud = QST_DEFAULT_BAUD;
static char discovered_lbl[48] = "";
static char my_callsign[16] = "F4HWN";

/* Live keypad state (with press highlight + natural long-press hold > 420 ms) */
static int key_long_mode = 0;
static int kbtn_held_idx = -1;
static uint32_t kbtn_down_ms = 0;
static int kbtn_long_fired = 0;
static uint8_t kbtn_flash_code = 0xFF;
static uint32_t kbtn_flash_until_ms = 0;

/* Channels state (page of 32 channels at a time across M001..M200) */
#define CH_PAGE_SZ 32
static qs_channel_t ch_list[CH_PAGE_SZ];
static int ch_loaded = 0;
static int ch_bank = 0;       /* 0..5 -> M001..M032, M033..M064, ..., M161..M192 */
static int ch_only_used = 0;
static int ch_scroll = 0;
static int ch_sel = 0;        /* index inside ch_list[0..CH_PAGE_SZ-1] */

/* RF Log state */
static int rf_filter = 0;
static int rf_scroll = 0;

/* Boot Logo state */
static uint8_t logo_buf[1024];
static int logo_initialized = 0;
static int logo_magic_ok = 0;
static int logo_draw_tool = 1; /* 1=pen, 0=eraser */
static int logo_threshold = 128;
static char logo_files[32][48];
static int logo_file_count = 0;
static int logo_file_sel = 0;
static int logo_file_scroll = 0;

/* Apps & Flash state */
static qs_app_slot_t app_slots[32];
static int app_slot_count = 0;
static int app_sel = 0;
static int apps_right_mode = 1; /* 0 = Apps .app, 1 = Firmwares (default so FW list shows immediately!) */
static int cat_source_online = 1; /* 1 = Catalogue GitHub en ligne, 0 = Fichiers locaux */

static qs_cat_entry_t cat_fw[QS_CAT_MAX_FW];
static int cat_fw_count = 0, cat_fw_sel = 0, cat_fw_scroll = 0, cat_fw_live = 0;
static qs_cat_entry_t cat_apps[QS_CAT_MAX_APPS];
static int cat_apps_count = 0, cat_apps_sel = 0, cat_apps_scroll = 0, cat_apps_live = 0;

static char app_files[16][48];
static uint32_t app_file_sizes[16];
static int app_file_count = 0;
static int app_file_sel = 0;

static char fw_files[16][48];
static uint32_t fw_sizes[16];
static int fw_count = 0;
static int fw_sel = 0;

/* Overlays: toast, progress, confirm, keyboards */
static char toast_msg[112] = "";
static px_t toast_col = 0;
static uint32_t toast_until_ms = 0;

static int prog_active = 0;
static int prog_done = 0, prog_total = 100;
static char prog_msg[80] = "";

static int confirm_active = 0;
static int confirm_action = 0;
/* 1=restore calib, 2=restore eeprom, 3=erase app, 4=flash local fw, 5=reboot,
   6=write logo, 7=install local .app, 8=delete channel, 9=dl+flash online fw, 10=dl+install online app */
static char confirm_title[64] = "";
static char confirm_body[128] = "";

/* Modal text / numeric keyboard */
enum {
    EDIT_NONE = 0,
    EDIT_IP,
    EDIT_PORT,
    EDIT_CH_FREQ,
    EDIT_CH_NAME,
    EDIT_CALLSIGN
};
static int edit_kind = EDIT_NONE;
static char edit_title[48] = "";
static char edit_buf[32] = "";
static int edit_max_len = 15;

/* Demo simulator state */
static uint32_t demo_vfo_a = 14550000u;
static uint32_t demo_vfo_b = 43350000u;
static int demo_vfo_sel = 0;
static int demo_menu_open = 0;
static int demo_menu_idx = 0;
static int demo_f_key = 0;
static char demo_digits[8] = "";
static int demo_digit_n = 0;
static uint32_t demo_last_tick_ms = 0;

/* ===================== Helpers & Sound ===================== */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void snd_tap(void)  { sfx_tone(780, 940, 10, 70, 0); }
static void snd_long(void) { const int f[2] = { 540, 880 }; sfx_arp(f, 2, 24, 90, 0); }
static void snd_ok(void)   { const int f[2] = { 660, 990 }; sfx_arp(f, 2, 36, 105, 0); }
static void snd_err(void)  { sfx_tone(300, 190, 60, 105, 1); }
static uint32_t now_ms(void) { return wup_us() / 1000u; }

static void set_toast(const char *msg, px_t col, int dur_ms) {
    strncpy(toast_msg, msg, sizeof(toast_msg) - 1);
    toast_msg[sizeof(toast_msg) - 1] = 0;
    toast_col = col;
    toast_until_ms = now_ms() + (uint32_t)dur_ms;
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int active) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, active ? 2 : 1,
                      active ? TH.accent2 : gfx_mix(bg, TH.txt, 46));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_card(int x, int y, int w, int h) {
    gfx_rrect(x, y, w, h, 10, TH.panel, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, TH.bdr);
}

static void draw_trunc(const font_t *f, int x, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text(f, x, y, s, c); return; }
    char buf[128];
    int n = (int)strlen(s);
    if (n > 120) n = 120;
    memcpy(buf, s, (size_t)n);
    buf[n] = 0;
    while (n > 3) {
        buf[n] = 0;
        buf[n - 1] = '.'; buf[n - 2] = '.'; buf[n - 3] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text(f, x, y, buf, c);
}

/* ===================== Config & Directory Scans ===================== */
static void ensure_dirs(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, SAVE_DIR);
    lfs_mkdir(&fs_lfs, FW_DIR);
    lfs_mkdir(&fs_lfs, APPS_DIR);
    lfs_mkdir(&fs_lfs, LOGOS_DIR);
}

static void load_config(void) {
    if (!wup_fs_ok()) return;
    char buf[320];
    int n = fs_read(CFG_PATH, 0, buf, sizeof(buf) - 1);
    if (n <= 0) return;
    buf[n] = 0;
    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        if (strncmp(line, "mode=", 5) == 0) cfg_mode = atoi(line + 5);
        else if (strncmp(line, "ip=", 3) == 0) {
            strncpy(cfg_ip, line + 3, sizeof(cfg_ip) - 1); cfg_ip[sizeof(cfg_ip) - 1] = 0;
        } else if (strncmp(line, "port=", 5) == 0) cfg_port = atoi(line + 5);
        else if (strncmp(line, "baud=", 5) == 0) cfg_baud = (uint32_t)atoi(line + 5);
        else if (strncmp(line, "theme=", 6) == 0) theme_idx = atoi(line + 6) % 3;
        else if (strncmp(line, "pal=", 4) == 0) lcd_pal_idx = atoi(line + 4) % 4;
        else if (strncmp(line, "grid=", 5) == 0) lcd_grid = atoi(line + 5) ? 1 : 0;
        else if (strncmp(line, "call=", 5) == 0 && line[5]) {
            strncpy(my_callsign, line + 5, sizeof(my_callsign) - 1); my_callsign[sizeof(my_callsign) - 1] = 0;
        }
        line = nl ? nl + 1 : NULL;
    }
    if (cfg_mode < 0 || cfg_mode > 2) cfg_mode = QST_DEMO;
    if (cfg_port <= 0 || cfg_port > 65535) cfg_port = QST_DEFAULT_PORT;
    if (cfg_baud != 38400 && cfg_baud != 115200) cfg_baud = 38400;
}

static void save_config(void) {
    if (!wup_fs_ok()) return;
    ensure_dirs();
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "mode=%d\nip=%s\nport=%d\nbaud=%u\ntheme=%d\npal=%d\ngrid=%d\ncall=%s\n",
                     cfg_mode, cfg_ip, cfg_port, (unsigned)cfg_baud, theme_idx, lcd_pal_idx, lcd_grid, my_callsign);
    if (n > 0) fs_write(CFG_PATH, buf, (uint32_t)n);
}

static int has_ext_ci(const char *name, const char *ext) {
    size_t nl = strlen(name), el = strlen(ext);
    if (nl <= el) return 0;
    const char *p = name + nl - el;
    for (size_t i = 0; i < el; i++) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)ext[i])) return 0;
    }
    return 1;
}

static void scan_local_files(void) {
    fw_count = 0;
    app_file_count = 0;
    logo_file_count = 0;
    if (!wup_fs_ok()) return;
    ensure_dirs();
    lfs_dir_t d;
    struct lfs_info inf;

    if (lfs_dir_open(&fs_lfs, &d, FW_DIR) == 0) {
        while (fw_count < 16 && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
            if (inf.type == LFS_TYPE_REG && has_ext_ci(inf.name, ".bin")) {
                strncpy(fw_files[fw_count], inf.name, sizeof(fw_files[0]) - 1);
                fw_files[fw_count][sizeof(fw_files[0]) - 1] = 0;
                fw_sizes[fw_count] = inf.size;
                fw_count++;
            }
        }
        lfs_dir_close(&fs_lfs, &d);
    }
    if (lfs_dir_open(&fs_lfs, &d, APPS_DIR) == 0) {
        while (app_file_count < 16 && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
            if (inf.type == LFS_TYPE_REG && has_ext_ci(inf.name, ".app")) {
                strncpy(app_files[app_file_count], inf.name, sizeof(app_files[0]) - 1);
                app_files[app_file_count][sizeof(app_files[0]) - 1] = 0;
                app_file_sizes[app_file_count] = inf.size;
                app_file_count++;
            }
        }
        lfs_dir_close(&fs_lfs, &d);
    }
    if (lfs_dir_open(&fs_lfs, &d, LOGOS_DIR) == 0) {
        while (logo_file_count < 32 && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
            if (inf.type == LFS_TYPE_REG && (has_ext_ci(inf.name, ".bmp") || has_ext_ci(inf.name, ".raw"))) {
                strncpy(logo_files[logo_file_count], inf.name, sizeof(logo_files[0]) - 1);
                logo_files[logo_file_count][sizeof(logo_files[0]) - 1] = 0;
                logo_file_count++;
            }
        }
        lfs_dir_close(&fs_lfs, &d);
        /* Sort logos alphabetically so v1..v6 / wup_v1..wup_v6 appear in clean order */
        for (int i = 0; i < logo_file_count - 1; i++) {
            for (int j = i + 1; j < logo_file_count; j++) {
                if (strcmp(logo_files[i], logo_files[j]) > 0) {
                    char tmp[48];
                    memcpy(tmp, logo_files[i], sizeof(tmp));
                    memcpy(logo_files[i], logo_files[j], sizeof(tmp));
                    memcpy(logo_files[j], tmp, sizeof(tmp));
                }
            }
        }
    }
    if (fw_sel >= fw_count) fw_sel = 0;
    if (app_file_sel >= app_file_count) app_file_sel = 0;
    if (logo_file_sel >= logo_file_count) logo_file_sel = 0;
    if (logo_file_scroll > logo_file_count - 3) logo_file_scroll = logo_file_count > 3 ? logo_file_count - 3 : 0;
    if (logo_file_scroll < 0) logo_file_scroll = 0;
}

/* ===================== 5x7 Bitmap Font (Demo LCD + Logo Generator) ===================== */
static const uint8_t FONT5X7[][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40}
};

static void logo_rect(int x, int y, int w, int h, int on) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            qs_logo_set_px(logo_buf, x + i, y + j, on);
}

static void logo_text(int x, int y, const char *s, int scale, int inv) {
    while (*s) {
        int ch = toupper((unsigned char)*s++);
        if (ch < 32 || ch > 95) ch = 32;
        const uint8_t *g = FONT5X7[ch - 32];
        for (int c = 0; c < 5; c++)
            for (int r = 0; r < 7; r++) {
                int bit = (g[c] >> r) & 1;
                if (inv) bit = !bit;
                logo_rect(x + c * scale, y + r * scale, scale, scale, bit);
            }
        x += 6 * scale;
    }
}

static void logo_gen_preset(int preset) {
    memset(logo_buf, 0, sizeof(logo_buf));
    logo_initialized = 1;
    logo_magic_ok = 1;
    if (preset == 0) {
        /* Custom Callsign Banner */
        logo_rect(2, 2, 124, 60, 1);
        logo_rect(4, 4, 120, 56, 0);
        logo_rect(4, 4, 120, 13, 1);
        logo_text(14, 7, "QUANSHENG UV-K1", 1, 1);
        int len = (int)strlen(my_callsign);
        int sc = len <= 6 ? 3 : (len <= 9 ? 2 : 1);
        int tw = len * 6 * sc - sc;
        int tx = (128 - tw) / 2;
        if (tx < 6) tx = 6;
        int ty = sc == 3 ? 23 : (sc == 2 ? 26 : 30);
        logo_text(tx, ty, my_callsign, sc, 0);
        logo_text(22, 50, "F4HWN  FUSION", 1, 0);
    } else if (preset == 1) {
        /* F4HWN Fusion Classic */
        logo_rect(0, 0, 128, 16, 1);
        logo_text(16, 4, "UV STUDIO WUP", 1, 1);
        logo_text(18, 22, "F4HWN", 3, 0);
        logo_rect(8, 48, 112, 2, 1);
        logo_text(16, 53, "UV-K1 / UV-K5 V3", 1, 0);
    } else if (preset == 2) {
        /* RF Spectrum Waves */
        logo_rect(2, 2, 124, 60, 1);
        logo_rect(3, 3, 122, 58, 0);
        logo_text(28, 7, "73 DE", 1, 0);
        logo_text(64, 7, my_callsign, 1, 0);
        for (int i = 0; i < 28; i++) {
            int h = 6 + ((i * 7 + (i % 3) * 11) % 30);
            if (i > 10 && i < 18) h = 34 - abs(14 - i) * 5;
            logo_rect(8 + i * 4, 54 - h, 3, h, 1);
        }
    } else {
        /* Wii U GamePad x UV-K1 */
        logo_rect(1, 1, 126, 62, 1);
        logo_rect(3, 3, 122, 58, 0);
        logo_text(16, 10, "WII U GAMEPAD", 1, 0);
        logo_rect(12, 21, 104, 1, 1);
        logo_text(10, 28, "UV-K1", 3, 0);
        logo_text(20, 52, "WUP-HOMEBREW", 1, 0);
    }
}

/* ===================== Demo 128x64 LCD Renderer ===================== */
static void demo_px(int x, int y, int on) {
    if ((unsigned)x >= 128 || (unsigned)y >= 64) return;
    int idx = y * 128 + x;
    if (on) qs.fb[idx >> 3] |= (uint8_t)(1u << (idx & 7));
    else    qs.fb[idx >> 3] &= (uint8_t)~(1u << (idx & 7));
}
static void demo_rect(int x, int y, int w, int h, int on) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            demo_px(x + i, y + j, on);
}
static void demo_text(int x, int y, const char *s, int scale, int inv) {
    while (*s) {
        int ch = toupper((unsigned char)*s++);
        if (ch < 32 || ch > 95) ch = 32;
        const uint8_t *g = FONT5X7[ch - 32];
        for (int c = 0; c < 5; c++)
            for (int r = 0; r < 7; r++) {
                int bit = (g[c] >> r) & 1;
                if (inv) bit = !bit;
                if (scale == 1) demo_px(x + c, y + r, bit);
                else demo_rect(x + c * scale, y + r * scale, scale, scale, bit);
            }
        x += 6 * scale;
    }
}

static void demo_seed_rflog(void) {
    static const struct { uint32_t f, seq; uint16_t dur, ch; uint8_t fl, met, bat; const char *name; } SEED[9] = {
        { 14550000u, 108, 24, 0,      0x00, 9,  212, "VHF APPEL" },
        { 14575000u, 107, 12, 1,      0x01, 6,  211, "R6 RELAIS" },
        { 43350000u, 106, 41, 3,      0x00, 11, 212, "UHF APPEL" },
        { 14480000u, 105,  3, 2,      0x00, 8,  213, "APRS EU"   },
        { 44600625u, 104, 19, 5,      0x00, 7,  213, "PMR CH01"  },
        { 14550000u, 103,  8, 0xFFFF, 0x01, 5,  214, ""          },
        { 0u,        102,  0, 0xFFFF, 0x08, 255,215, ""          },
        { 12150000u, 101, 15, 6,      0x00, 6,  216, "AIR URG"   },
        { 43920000u, 100, 32, 4,      0x00, 10, 217, "RU736"     },
    };
    qs.rf_enabled = 1;
    qs.rf_status = QS_RFLOG_ST_TRAFFIC | QS_RFLOG_ST_ACTIVE;
    qs.rf_count = 9;
    for (int i = 0; i < 9; i++) {
        memset(&qs.rf_rows[i], 0, sizeof(qs.rf_rows[i]));
        qs.rf_rows[i].frequency  = SEED[i].f;
        qs.rf_rows[i].sequence   = SEED[i].seq;
        qs.rf_rows[i].duration_s = SEED[i].dur;
        qs.rf_rows[i].channel    = SEED[i].ch;
        qs.rf_rows[i].flags      = SEED[i].fl;
        qs.rf_rows[i].meter      = SEED[i].met;
        qs.rf_rows[i].batt_volt  = SEED[i].bat;
        strcpy(qs.rf_rows[i].channel_name, SEED[i].name);
    }
    qs.rf_has_live = 1;
    qs.rf_live = qs.rf_rows[0];
    qs.rf_live.sequence = 109;
}

static void demo_render_lcd(void) {
    memset(qs.fb, 0, sizeof(qs.fb));
    uint32_t t = now_ms();
    int s_level = 5 + (int)((t / 250u) % 8u);
    int rx_active = ((t / 2000u) % 3u) != 0;
    qs.state_flags = rx_active ? QS_FLAG_LED_GREEN : 0;

    if (demo_f_key) { demo_rect(0, 0, 9, 8, 1); demo_text(2, 0, "F", 1, 1); }
    else            { demo_text(1, 0, "F4HWN", 1, 0); }
    demo_text(44, 0, "K1", 1, 0);
    demo_text(68, 0, "8.12V", 1, 0);
    demo_rect(108, 1, 17, 6, 1); demo_rect(109, 2, 15, 4, 0);
    demo_rect(110, 3, 12, 2, 1); demo_rect(125, 2, 2, 4, 1);
    demo_rect(0, 8, 128, 1, 1);

    if (demo_menu_open) {
        static const char *MENUS[5] = { "1.SQUELCH", "2.STEP", "3.TX POWER", "4.RF LOG", "5.K5VIEWER" };
        static const char *VALS[5]  = { "LEVEL 3", "12.50K", "HIGH", "ON (512)", "UART+USB" };
        demo_rect(0, 10, 128, 10, 1);
        demo_text(4, 12, "MENU F4HWN UV-K1", 1, 1);
        demo_text(4, 24, MENUS[demo_menu_idx], 1, 0);
        demo_text(12, 36, VALS[demo_menu_idx], 2, 0);
        demo_text(4, 55, "EXIT:RETOUR  < >:CHG", 1, 0);
    } else {
        char fa[20], fb[20];
        qs_format_freq(demo_vfo_a, fa, sizeof(fa));
        qs_format_freq(demo_vfo_b, fb, sizeof(fb));
        if (demo_vfo_sel == 0) { demo_rect(0, 10, 8, 9, 1); demo_text(1, 11, "A", 1, 1); }
        else                   { demo_text(1, 11, "A", 1, 0); }
        demo_text(11, 11, rx_active ? "RX FM H" : "VFO FM H", 1, 0);
        if (demo_digit_n > 0) {
            char ed[16]; snprintf(ed, sizeof(ed), "%s_", demo_digits);
            demo_text(10, 21, ed, 2, 0);
        } else {
            demo_text(6, 21, fa, 2, 0);
        }
        demo_rect(0, 38, 128, 1, 1);
        demo_text(1, 41, rx_active ? "S" : "-", 1, 0);
        int bars = rx_active ? s_level : 1;
        for (int i = 0; i < bars && i < 15; i++) demo_rect(10 + i * 7, 42, 5, 5, 1);
        if (demo_vfo_sel == 1) { demo_rect(0, 51, 8, 9, 1); demo_text(1, 52, "B", 1, 1); }
        else                   { demo_text(1, 52, "B", 1, 0); }
        demo_text(12, 52, fb, 1, 0);
        demo_text(86, 52, "FM  M02", 1, 0);
    }
    qs.frames_rx++;
    qs.fps = 15;
    qs.fb_dirty = 1;
}

static void demo_handle_key(uint8_t k, int is_long) {
    if (k == QS_KEY_MENU) demo_menu_open = !demo_menu_open;
    else if (k == QS_KEY_EXIT) {
        if (demo_digit_n > 0) { demo_digit_n = 0; demo_digits[0] = 0; }
        else if (demo_menu_open) demo_menu_open = 0;
        else demo_vfo_sel ^= 1;
    } else if (k == QS_KEY_UP) {
        if (demo_menu_open) demo_menu_idx = (demo_menu_idx + 4) % 5;
        else if (demo_vfo_sel == 0) demo_vfo_a += is_long ? 100000u : 1250u;
        else demo_vfo_b += is_long ? 100000u : 1250u;
    } else if (k == QS_KEY_DOWN) {
        if (demo_menu_open) demo_menu_idx = (demo_menu_idx + 1) % 5;
        else if (demo_vfo_sel == 0 && demo_vfo_a > 1250u) demo_vfo_a -= is_long ? 100000u : 1250u;
        else if (demo_vfo_sel == 1 && demo_vfo_b > 1250u) demo_vfo_b -= is_long ? 100000u : 1250u;
    } else if (k == QS_KEY_F) {
        demo_f_key = !demo_f_key;
    } else if (k <= QS_KEY_9) {
        if (demo_digit_n < 6) {
            demo_digits[demo_digit_n++] = (char)('0' + k);
            demo_digits[demo_digit_n] = 0;
            if (demo_digit_n == 6) {
                uint32_t f = (uint32_t)atoi(demo_digits) * 100u;
                if (f >= 1800000u && f <= 130000000u) {
                    if (demo_vfo_sel == 0) demo_vfo_a = f; else demo_vfo_b = f;
                }
                demo_digit_n = 0; demo_digits[0] = 0;
            }
        }
    }
    demo_render_lcd();
}

static int save_lcd_bmp(void) {
    if (!wup_fs_ok()) return -1;
    ensure_dirs();
    const int W = 256, H = 128, file_sz = 54 + W * H * 3;
    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = (uint8_t)file_sz; hdr[3] = (uint8_t)(file_sz >> 8);
    hdr[4] = (uint8_t)(file_sz >> 16); hdr[5] = (uint8_t)(file_sz >> 24);
    hdr[10] = 54; hdr[14] = 40;
    hdr[18] = (uint8_t)W; hdr[19] = (uint8_t)(W >> 8);
    hdr[22] = (uint8_t)H; hdr[23] = (uint8_t)(H >> 8);
    hdr[26] = 1; hdr[28] = 24;
    if (fs_stream_open(SHOT_BMP) != 0) return -1;
    if (fs_stream_write(hdr, 54) != 0) { fs_stream_close(); return -1; }
    px_t pbg = lcd_invert ? LCD_PALS[lcd_pal_idx].fg : LCD_PALS[lcd_pal_idx].bg;
    px_t pfg = lcd_invert ? LCD_PALS[lcd_pal_idx].bg : LCD_PALS[lcd_pal_idx].fg;
    uint8_t bgr_bg[3] = { (uint8_t)((pbg & 31) * 8), (uint8_t)(((pbg >> 5) & 63) * 4), (uint8_t)(((pbg >> 11) & 31) * 8) };
    uint8_t bgr_fg[3] = { (uint8_t)((pfg & 31) * 8), (uint8_t)(((pfg >> 5) & 63) * 4), (uint8_t)(((pfg >> 11) & 31) * 8) };
    uint8_t line[256 * 3];
    for (int y = H - 1; y >= 0; y--) {
        int sy = y / 2;
        for (int x = 0; x < W; x++) {
            const uint8_t *c = qs_fb_pixel(&qs, x / 2, sy) ? bgr_fg : bgr_bg;
            line[x * 3 + 0] = c[0]; line[x * 3 + 1] = c[1]; line[x * 3 + 2] = c[2];
        }
        if (fs_stream_write(line, sizeof(line)) != 0) { fs_stream_close(); return -1; }
    }
    return fs_stream_close();
}

/* ===================== Operations & Progress ===================== */
static void draw_frame_all(void);

static uint32_t prog_last_draw_ms = 0;
static char prog_last_tag[16] = "";

static void on_progress(int done, int total, const char *msg, void *ud) {
    (void)ud;
    prog_active = 1;
    prog_done = done;
    prog_total = total > 0 ? total : 1;
    strncpy(prog_msg, msg, sizeof(prog_msg) - 1);
    prog_msg[sizeof(prog_msg) - 1] = 0;

    /* Throttle full-screen redraws during fast page transfers (~100 ms) so UI never slows flashing */
    uint32_t t = now_ms();
    int tag_changed = (strncmp(prog_last_tag, prog_msg, 12) != 0);
    if (done == 0 || done >= total || tag_changed || (t - prog_last_draw_ms) >= 100u) {
        strncpy(prog_last_tag, prog_msg, 12);
        prog_last_tag[12] = 0;
        prog_last_draw_ms = t;
        draw_frame_all();
        gfx_present_all();
    }
}

static void do_connect(void) {
    qs_state_init(&qs);
    if (qst_open(&trans, cfg_mode, cfg_ip, cfg_port, cfg_baud) == 0) {
        snd_ok();
        if (cfg_mode == QST_DEMO) {
            qs_cmd_device_info(&trans, &qs);
            demo_seed_rflog();
            demo_render_lcd();
            qs_cmd_read_channels(&trans, &qs, 0, CH_PAGE_SZ, ch_list, NULL, NULL);
            ch_loaded = 1;
            app_slot_count = qs_cmd_scan_apps(&trans, &qs, app_slots, 32, NULL, NULL);
            if (app_slot_count < 0) app_slot_count = 0;
            set_toast("Mode Demo UV-K1 F4HWN actif !", TH.ok, 2200);
        } else {
            int got_info = (qs_cmd_device_info(&trans, &qs) == 0);
            char msg[96];
            if (cfg_mode == QST_WIFI) {
                if (got_info)
                    snprintf(msg, sizeof(msg), "Connecte (%s) - %s", cfg_ip, qs.info.version);
                else
                    snprintf(msg, sizeof(msg), "Connecte au pont %s:%d", cfg_ip, cfg_port);
            } else {
                if (got_info)
                    snprintf(msg, sizeof(msg), "UART1 %u - %s", (unsigned)cfg_baud, qs.info.version);
                else
                    snprintf(msg, sizeof(msg), "UART1 ouvert (%u bauds 8N1)", (unsigned)cfg_baud);
            }
            set_toast(msg, TH.ok, 2400);
            qs_send_keepalive(&trans, &qs);
        }
    } else {
        snd_err();
        set_toast(trans.last_err[0] ? trans.last_err : "Echec de connexion", TH.err, 3200);
    }
}

static void send_radio_key(uint8_t k, int is_long) {
    if (!trans.open) {
        snd_err();
        set_toast("Connectez d'abord le poste UV-K1", TH.warn, 1600);
        return;
    }
    if (is_long) snd_long(); else snd_tap();
    kbtn_flash_code = k;
    kbtn_flash_until_ms = now_ms() + 140u;
    if (trans.mode == QST_DEMO) demo_handle_key(k, is_long);
    else qs_send_key(&trans, k, is_long);
    wup_rumble(1);
    wup_sleep(is_long ? 32 : 14);
    wup_rumble(0);
}

static void op_read_channels_page(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    prog_active = 1;
    int r = qs_cmd_read_channels(&trans, &qs, ch_bank * CH_PAGE_SZ, CH_PAGE_SZ, ch_list, on_progress, NULL);
    prog_active = 0;
    if (r == 0) {
        ch_loaded = 1;
        ch_scroll = 0;
        ch_sel = 0;
        int used = 0;
        for (int i = 0; i < CH_PAGE_SZ; i++) if (ch_list[i].used) used++;
        char msg[64];
        snprintf(msg, sizeof(msg), "M%03d-M%03d lus (%d actifs)", ch_bank * CH_PAGE_SZ + 1, (ch_bank + 1) * CH_PAGE_SZ, used);
        snd_ok();
        set_toast(msg, TH.ok, 2200);
    } else {
        snd_err();
        set_toast("Erreur lecture canaux EEPROM", TH.err, 2600);
    }
}

static void op_save_selected_channel(void) {
    if (!trans.open || !ch_loaded) return;
    qs_channel_t *c = &ch_list[ch_sel];
    if (c->freq_rx < 1800000u || c->freq_rx > 130000000u) {
        snd_err(); set_toast("Frequence hors plage (18..1300 MHz)", TH.err, 2500); return;
    }
    c->used = 1;
    if (qs_cmd_write_channel(&trans, &qs, c) == 0) {
        char m[64];
        snprintf(m, sizeof(m), "Canal M%03u enregistre sur UV-K1 !", (unsigned)(c->index + 1));
        snd_ok(); set_toast(m, TH.ok, 2400);
    } else {
        snd_err(); set_toast("Erreur ecriture canal EEPROM", TH.err, 2600);
    }
}

static void op_delete_selected_channel(void) {
    if (!trans.open || !ch_loaded) return;
    qs_channel_t *c = &ch_list[ch_sel];
    if (qs_cmd_delete_channel(&trans, &qs, c->index) == 0) {
        uint16_t idx = c->index;
        memset(c, 0, sizeof(*c));
        c->index = idx; c->attr_val = 0x0007u;
        snd_ok(); set_toast("Canal efface du UV-K1 !", TH.ok, 2200);
    } else {
        snd_err(); set_toast("Erreur suppression canal", TH.err, 2400);
    }
}

static void op_read_logo(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    prog_active = 1;
    int r = qs_cmd_read_logo(&trans, &qs, logo_buf, &logo_magic_ok, on_progress, NULL);
    prog_active = 0;
    if (r == 0) {
        logo_initialized = 1;
        snd_ok();
        set_toast(logo_magic_ok ? "Logo 0xC000 lu (F4HWNLGO valide)" : "Zone 0xC000 lue (sans logo custom)", TH.ok, 2600);
    } else {
        snd_err(); set_toast("Erreur lecture Logo 0xC000", TH.err, 2600);
    }
}

static void op_write_logo(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    prog_active = 1;
    int r = qs_cmd_write_logo(&trans, &qs, logo_buf, on_progress, NULL);
    prog_active = 0;
    if (r == 0) { snd_ok(); set_toast("Logo envoye sur UV-K1 (0xC000) ! Redemarrez le poste.", TH.ok, 3200); }
    else        { snd_err(); set_toast("Erreur ecriture Logo 0xC000", TH.err, 2800); }
}

static void op_backup_calib(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    ensure_dirs();
    uint8_t buf[QS_K1_CALIB_SIZE];
    prog_active = 1;
    int r = qs_cmd_read_eeprom(&trans, &qs, QS_K1_CALIB_OFFSET, buf, QS_K1_CALIB_SIZE, on_progress, NULL);
    prog_active = 0;
    if (r == 0 && fs_write(CALIB_PATH, buf, QS_K1_CALIB_SIZE) == 0) {
        uint32_t crc = qs_crc32(buf, QS_K1_CALIB_SIZE);
        char msg[88];
        snprintf(msg, sizeof(msg), "Calibration 0xB000 sauvee (512 o, CRC %08X)", (unsigned)crc);
        snd_ok(); set_toast(msg, TH.ok, 3200);
    } else {
        snd_err(); set_toast("Erreur lecture calibration 0xB000", TH.err, 2800);
    }
}

static void op_restore_calib(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    uint8_t buf[QS_K1_CALIB_SIZE];
    if (fs_filesize(CALIB_PATH) != (int)QS_K1_CALIB_SIZE || fs_read(CALIB_PATH, 0, buf, QS_K1_CALIB_SIZE) != (int)QS_K1_CALIB_SIZE) {
        snd_err(); set_toast("calibration.dat introuvable ou != 512 o", TH.err, 2800); return;
    }
    prog_active = 1;
    int r = qs_cmd_write_eeprom(&trans, &qs, QS_K1_CALIB_OFFSET, buf, QS_K1_CALIB_SIZE, on_progress, NULL);
    prog_active = 0;
    if (r == 0) { snd_ok(); set_toast("Calibration 0xB000 restauree sur UV-K1 !", TH.ok, 3200); }
    else        { snd_err(); set_toast("Erreur ecriture calibration 0xB000", TH.err, 2800); }
}

static void op_backup_eeprom(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    ensure_dirs();
    uint8_t *buf = (uint8_t *)malloc(QS_K1_EEPROM_DUMP_SIZE);
    if (!buf) return;
    prog_active = 1;
    int r = qs_cmd_read_eeprom(&trans, &qs, 0x0000, buf, QS_K1_EEPROM_DUMP_SIZE, on_progress, NULL);
    prog_active = 0;
    if (r == 0 && fs_write(EEPROM_PATH, buf, QS_K1_EEPROM_DUMP_SIZE) == 0) {
        uint32_t crc = qs_crc32(buf, QS_K1_EEPROM_DUMP_SIZE);
        char msg[88];
        snprintf(msg, sizeof(msg), "Canaux EEPROM 8 Ko sauves (CRC %08X)", (unsigned)crc);
        snd_ok(); set_toast(msg, TH.ok, 3200);
    } else {
        snd_err(); set_toast("Erreur lecture EEPROM 8 Ko", TH.err, 2800);
    }
    free(buf);
}

static void op_restore_eeprom(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    if (fs_filesize(EEPROM_PATH) != (int)QS_K1_EEPROM_DUMP_SIZE) {
        snd_err(); set_toast("eeprom_k1.bin introuvable ou != 8192 o", TH.err, 2800); return;
    }
    uint8_t *buf = (uint8_t *)malloc(QS_K1_EEPROM_DUMP_SIZE);
    if (!buf) return;
    fs_read(EEPROM_PATH, 0, buf, QS_K1_EEPROM_DUMP_SIZE);
    prog_active = 1;
    int r = qs_cmd_write_eeprom(&trans, &qs, 0x0000, buf, QS_K1_EEPROM_DUMP_SIZE, on_progress, NULL);
    prog_active = 0;
    free(buf);
    if (r == 0) { snd_ok(); set_toast("Canaux EEPROM restaures (calib 0xB000 preservee) !", TH.ok, 3200); }
    else        { snd_err(); set_toast("Erreur restauration EEPROM", TH.err, 2800); }
}

static void op_dump_ext_flash(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    ensure_dirs();
    prog_active = 1;
    int r = qs_cmd_dump_ext_flash(&trans, &qs, EXTFLASH_PATH, QS_K1_EXTFLASH_SIZE, on_progress, NULL);
    prog_active = 0;
    if (r == 0) { snd_ok(); set_toast("Dump Flash externe 2 Mo enregistre !", TH.ok, 3200); }
    else        { snd_err(); set_toast("Echec dump Flash (F4HWN Fusion requis)", TH.err, 3200); }
}

static void op_scan_apps(void) {
    if (!trans.open) { snd_err(); set_toast("Connectez le poste d'abord", TH.warn, 1800); return; }
    prog_active = 1;
    int n = qs_cmd_scan_apps(&trans, &qs, app_slots, 32, on_progress, NULL);
    prog_active = 0;
    if (n >= 0) {
        app_slot_count = n;
        app_sel = 0;
        char msg[64];
        snprintf(msg, sizeof(msg), "%d application(s) F4HWN detectee(s)", n);
        snd_ok(); set_toast(msg, TH.ok, 2200);
    } else {
        snd_err(); set_toast("Apps overlay non supportees par ce firmware", TH.warn, 2800);
    }
}

static void op_erase_selected_app(void) {
    if (!trans.open || app_sel < 0 || app_sel >= app_slot_count) return;
    if (qs_cmd_erase_app_slot(&trans, &qs, app_slots[app_sel].slot) == 0) {
        snd_ok(); set_toast("Slot app efface !", TH.ok, 2200);
        op_scan_apps();
    } else {
        snd_err(); set_toast("Echec effacement slot app", TH.err, 2400);
    }
}

static void op_refresh_online_catalog(void) {
    char err[96] = "";
    if (apps_right_mode == 1) {
        set_toast("Chargement catalogue Firmwares GitHub...", TH.accent, 2000);
        draw_frame_all(); gfx_present_all();
        qs_cat_entry_t *tmp = (qs_cat_entry_t *)malloc(sizeof(qs_cat_entry_t) * QS_CAT_MAX_FW);
        if (!tmp) return;
        int n = qs_cat_fetch_fw(tmp, QS_CAT_MAX_FW, err, sizeof(err));
        if (n > 0) {
            memcpy(cat_fw, tmp, (size_t)n * sizeof(qs_cat_entry_t));
            cat_fw_count = n; cat_fw_sel = 0; cat_fw_scroll = 0; cat_fw_live = 1;
            char m[72]; snprintf(m, sizeof(m), "%d firmwares F4HWN charges depuis GitHub !", n);
            snd_ok(); set_toast(m, TH.ok, 2800);
        } else {
            snd_err(); set_toast(err[0] ? err : "GitHub inaccessible (liste integree active)", TH.warn, 3000);
        }
        free(tmp);
    } else {
        set_toast("Chargement catalogue Apps F4HWN GitHub...", TH.accent, 2000);
        draw_frame_all(); gfx_present_all();
        qs_cat_entry_t *tmp = (qs_cat_entry_t *)malloc(sizeof(qs_cat_entry_t) * QS_CAT_MAX_APPS);
        if (!tmp) return;
        int n = qs_cat_fetch_apps(tmp, QS_CAT_MAX_APPS, "v8.0.0", err, sizeof(err));
        if (n <= 0) n = qs_cat_fetch_apps(tmp, QS_CAT_MAX_APPS, "v7.0.0", err, sizeof(err));
        if (n > 0) {
            memcpy(cat_apps, tmp, (size_t)n * sizeof(qs_cat_entry_t));
            cat_apps_count = n; cat_apps_sel = 0; cat_apps_scroll = 0; cat_apps_live = 1;
            char m[72]; snprintf(m, sizeof(m), "%d apps .app chargees depuis GitHub !", n);
            snd_ok(); set_toast(m, TH.ok, 2800);
        } else {
            snd_err(); set_toast(err[0] ? err : "GitHub inaccessible (liste integree active)", TH.warn, 3000);
        }
        free(tmp);
    }
}

static int op_download_cat_item(const qs_cat_entry_t *e, const char *dir, char *out_path, int path_cap) {
    ensure_dirs();
    snprintf(out_path, (size_t)path_cap, "%s/%s", dir, e->filename);
    char err[96] = "";
    prog_active = 1;
    int r = qs_cat_download_file(e->url, out_path, on_progress, NULL, err, sizeof(err));
    prog_active = 0;
    if (r == 0) {
        scan_local_files();
        return 0;
    }
    snd_err();
    set_toast(err[0] ? err : "Echec telechargement HTTPS", TH.err, 3200);
    return -1;
}

static void op_install_fw_assets_path(const char *path) {
    int sz = fs_filesize(path);
    if (sz <= 0 || sz > 163840) { snd_err(); set_toast("Taille firmware invalide", TH.err, 2800); return; }
    uint8_t *fw = (uint8_t *)malloc((size_t)sz);
    if (!fw) { snd_err(); set_toast("Memoire insuffisante", TH.err, 2500); return; }
    fs_read(path, 0, fw, (uint32_t)sz);

    char err[96] = "";
    prog_active = 1;
    int r = qs_install_k1_assets(&trans, &qs, fw, (uint32_t)sz, on_progress, NULL, err, sizeof(err));
    prog_active = 0;
    free(fw);
    if (r == 0) { snd_ok(); set_toast("Assets FWA1 (polices/menus) installes !", TH.ok, 3400); }
    else        { snd_err(); set_toast(err[0] ? err : "Echec envoi assets FWA1", TH.err, 3600); }
}

static void op_flash_fw_path(const char *path) {
    int sz = fs_filesize(path);
    if (sz <= 0 || sz > 163840) { snd_err(); set_toast("Taille firmware invalide", TH.err, 2800); return; }
    uint8_t *fw = (uint8_t *)malloc((size_t)sz);
    if (!fw) { snd_err(); set_toast("Memoire insuffisante", TH.err, 2500); return; }
    fs_read(path, 0, fw, (uint32_t)sz);

    char err[96] = "";
    prog_active = 1;
    int r = qs_flash_k1_firmware(&trans, &qs, fw, (uint32_t)sz, on_progress, NULL, err, sizeof(err));
    prog_active = 0;
    free(fw);
    if (r == 0) { snd_ok(); set_toast("Flash firmware UV-K1 (+ assets) termine !", TH.ok, 3800); }
    else        { snd_err(); set_toast(err[0] ? err : "Echec flash firmware", TH.err, 3800); }
}

static void op_install_app_path(const char *path) {
    int sz = fs_filesize(path);
    if (sz < 64 || sz > 262144) { snd_err(); set_toast("Taille fichier .app invalide", TH.err, 2800); return; }
    uint8_t *blob = (uint8_t *)malloc((size_t)sz);
    if (!blob) { snd_err(); set_toast("Memoire insuffisante", TH.err, 2500); return; }
    fs_read(path, 0, blob, (uint32_t)sz);

    int slot = -1;
    char err[96] = "";
    prog_active = 1;
    int r = qs_cmd_install_app_blob(&trans, &qs, blob, (uint32_t)sz, &slot, on_progress, NULL, err, sizeof(err));
    prog_active = 0;
    free(blob);
    if (r == 0) {
        char m[72]; snprintf(m, sizeof(m), "App installee dans le slot #%d !", slot);
        snd_ok(); set_toast(m, TH.ok, 3200);
        op_scan_apps();
    } else {
        snd_err(); set_toast(err[0] ? err : "Echec installation .app", TH.err, 3600);
    }
}

static void op_install_selected_app(void) {
    if (!trans.open || app_file_sel < 0 || app_file_sel >= app_file_count) return;
    char path[128];
    snprintf(path, sizeof(path), "%s/%s", APPS_DIR, app_files[app_file_sel]);
    op_install_app_path(path);
}

static void op_flash_selected_fw(void) {
    if (!trans.open || fw_sel < 0 || fw_sel >= fw_count) return;
    char path[128];
    snprintf(path, sizeof(path), "%s/%s", FW_DIR, fw_files[fw_sel]);
    op_flash_fw_path(path);
}

static void op_dl_and_flash_online_fw(void) {
    if (cat_fw_sel < 0 || cat_fw_sel >= cat_fw_count) return;
    char path[128];
    if (op_download_cat_item(&cat_fw[cat_fw_sel], FW_DIR, path, sizeof(path)) == 0) {
        op_flash_fw_path(path);
    }
}

static void op_dl_and_install_online_app(void) {
    if (cat_apps_sel < 0 || cat_apps_sel >= cat_apps_count) return;
    char path[128];
    if (op_download_cat_item(&cat_apps[cat_apps_sel], APPS_DIR, path, sizeof(path)) == 0) {
        op_install_app_path(path);
    }
}

/* ===================== Drawing: Header & 7 Tabs ===================== */
static void draw_header(void) {
    gfx_fill(0, 0, GFX_W, 48, TH.panel);
    d2_hline(0, GFX_W - 1, 48, TH.bdr, 256);

    gfx_rrect(10, 8, 32, 32, 8, TH.accent, 256);
    gfx_text_c(&font_small, 26, 29, "UV", RGB(255, 255, 255));
    gfx_text(&font_body, 50, 24, "UV Studio", TH.txt);
    gfx_text(&font_small, 50, 41, "Quansheng UV-K1 v1.2.1", TH.sub);

    px_t dot_c = trans.open ? (trans.mode == QST_DEMO ? TH.purple : TH.ok) : TH.err;
    gfx_rrect(256, 10, 204, 28, 14, TH.card, 256);
    gfx_rrect_outline(256, 10, 204, 28, 14, 1, TH.bdr);
    d2_disc(272, 24, 5, dot_c, 256);
    char st_txt[44];
    if (!trans.open) strcpy(st_txt, "Deconnecte");
    else if (trans.mode == QST_DEMO) strcpy(st_txt, "Demo UV-K1 (Simule)");
    else if (trans.mode == QST_UART) snprintf(st_txt, sizeof(st_txt), "UART1 %u", (unsigned)trans.baud);
    else snprintf(st_txt, sizeof(st_txt), "Wi-Fi %s", trans.host);
    draw_trunc(&font_small, 284, 29, 168, st_txt, TH.txt);

    int rx_on = (qs.state_flags & QS_FLAG_LED_GREEN) != 0;
    int tx_on = (qs.state_flags & QS_FLAG_LED_RED) != 0;
    d2_disc(480, 24, 6, rx_on ? TH.ok : TH.card2, 256);
    gfx_text(&font_small, 490, 29, "RX", rx_on ? TH.ok : TH.sub);
    d2_disc(524, 24, 6, tx_on ? TH.err : TH.card2, 256);
    gfx_text(&font_small, 534, 29, "TX", tx_on ? TH.err : TH.sub);

    draw_btn(566, 8, 132, 32, trans.open ? "Deconnecter" : "Connecter",
             trans.open ? TH.err : TH.ok, RGB(255, 255, 255), 0);
    draw_btn(706, 8, 72, 32, TH.name, TH.card, TH.txt, 0);
    draw_btn(784, 8, 60, 32, "Quit", TH.card2, TH.txt, 0);

    int gap = 5;
    int tw = (GFX_W - 20 - (TAB_COUNT - 1) * gap) / TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; i++) {
        int tx = 10 + i * (tw + gap);
        int act = (cur_tab == i);
        draw_btn(tx, 54, tw, 30, TAB_NAMES[i],
                 act ? TH.accent : TH.card, act ? RGB(255, 255, 255) : TH.sub, act);
    }
}

/* ===================== Tab 0: Live Viewer + UV-K1 Keypad ===================== */
typedef struct { int x, y, w, h; const char *lbl; uint8_t code; int accent; } kbtn_t;
static const kbtn_t K1_KEYS[] = {
    { 548, 128, 68, 42, "MENU",   QS_KEY_MENU,  1 },
    { 622, 128, 68, 42, "< UP",   QS_KEY_UP,    2 },
    { 696, 128, 68, 42, "> DN",   QS_KEY_DOWN,  2 },
    { 770, 128, 68, 42, "EXIT",   QS_KEY_EXIT,  3 },
    { 548, 178, 92, 42, "1",      QS_KEY_1,     0 },
    { 646, 178, 92, 42, "2",      QS_KEY_2,     0 },
    { 744, 178, 94, 42, "3",      QS_KEY_3,     0 },
    { 548, 226, 92, 42, "4",      QS_KEY_4,     0 },
    { 646, 226, 92, 42, "5",      QS_KEY_5,     0 },
    { 744, 226, 94, 42, "6",      QS_KEY_6,     0 },
    { 548, 274, 92, 42, "7",      QS_KEY_7,     0 },
    { 646, 274, 92, 42, "8",      QS_KEY_8,     0 },
    { 744, 274, 94, 42, "9",      QS_KEY_9,     0 },
    { 548, 322, 92, 42, "* SCAN", QS_KEY_STAR,  2 },
    { 646, 322, 92, 42, "0 FM",   QS_KEY_0,     0 },
    { 744, 322, 94, 42, "F / #",  QS_KEY_F,     1 },
    { 548, 372, 142, 38, "SIDE 1 (ZL)", QS_KEY_SIDE1, 2 },
    { 696, 372, 142, 38, "SIDE 2 (ZR)", QS_KEY_SIDE2, 2 },
};
#define K1_KEY_COUNT ((int)(sizeof(K1_KEYS) / sizeof(K1_KEYS[0])))

static void draw_tab_live(void) {
    draw_card(10, 92, 526, 378);
    int lx = 18, ly = 104, sc = 4;
    px_t pbg = lcd_invert ? LCD_PALS[lcd_pal_idx].fg : LCD_PALS[lcd_pal_idx].bg;
    px_t pfg = lcd_invert ? LCD_PALS[lcd_pal_idx].bg : LCD_PALS[lcd_pal_idx].fg;
    if (qs.state_flags & QS_FLAG_DEEP_SLEEP) { pbg = RGB(24, 28, 34); pfg = RGB(76, 86, 98); }

    gfx_rrect(lx - 4, ly - 4, 128 * sc + 8, 64 * sc + 8, 8, RGB(14, 18, 24), 256);
    gfx_fill(lx, ly, 128 * sc, 64 * sc, pbg);

    if (trans.open) {
        px_t *fb = gfx_fb();
        int pw = lcd_grid ? sc - 1 : sc;
        px_t ghost = gfx_mix(pbg, pfg, 18);
        for (int y = 0; y < 64; y++) {
            int dy = ly + y * sc;
            for (int x = 0; x < 128; x++) {
                int on = qs_fb_pixel(&qs, x, y);
                if (!on && !lcd_grid) continue;
                px_t col = on ? pfg : ghost;
                int dx = lx + x * sc;
                for (int r = 0; r < pw; r++) {
                    px_t *row = &fb[(dy + r) * GFX_W + dx];
                    for (int c = 0; c < pw; c++) row[c] = col;
                }
            }
        }
    } else {
        gfx_text_c(&font_body,  lx + 256, ly + 108, "QUANSHENG UV-K1 / K5 V3", pfg);
        gfx_text_c(&font_small, lx + 256, ly + 138, "Appuyez sur [Connecter] en haut", pfg);
        gfx_text_c(&font_small, lx + 256, ly + 160, "ou configurez Wi-Fi / UART1 dans [Connexion]", pfg);
    }

    int ty = 374;
    for (int i = 0; i < 4; i++) {
        draw_btn(18 + i * 74, ty, 68, 32, LCD_PALS[i].name,
                 lcd_pal_idx == i ? TH.accent : TH.card,
                 lcd_pal_idx == i ? RGB(255, 255, 255) : TH.txt, lcd_pal_idx == i);
    }
    draw_btn(314, ty, 66, 32, "Grille", lcd_grid ? TH.card2 : TH.card, lcd_grid ? TH.accent2 : TH.txt, lcd_grid);
    draw_btn(386, ty, 58, 32, "Inv", lcd_invert ? TH.accent : TH.card, lcd_invert ? RGB(255, 255, 255) : TH.txt, lcd_invert);
    draw_btn(450, ty, 78, 32, "BMP", TH.card2, TH.ok, 0);

    char info_s[96];
    snprintf(info_s, sizeof(info_s), "FPS:%u | Trames:%u | FW:%s",
             (unsigned)qs.fps, (unsigned)qs.frames_rx,
             qs.info.valid ? qs.info.version : "non lu");
    draw_trunc(&font_small, 18, 434, 386, info_s, TH.sub);
    draw_btn(420, 416, 108, 34, "Reboot 05DD", TH.card, TH.warn, 0);
    gfx_text(&font_small, 18, 458, "D-Pad=Nav  A=MENU  B=EXIT  X=F/#  Y=*  ZL/ZR=SIDE  +=LONG", TH.sub);

    /* Right: Keypad with visual feedback + hold-for-long */
    draw_card(542, 92, 302, 378);
    gfx_text(&font_small, 552, 114, "Clavier UV-K1", TH.txt);
    draw_btn(694, 96, 144, 26, key_long_mode ? "Appui: LONG" : "Appui: Court",
             key_long_mode ? TH.warn : TH.card2,
             key_long_mode ? RGB(0, 0, 0) : TH.txt, key_long_mode);

    uint32_t t = now_ms();
    for (int i = 0; i < K1_KEY_COUNT; i++) {
        const kbtn_t *b = &K1_KEYS[i];
        int lit = (kbtn_held_idx == i) || (kbtn_flash_code == b->code && t < kbtn_flash_until_ms);
        px_t bg = TH.card, fg = TH.txt;
        if (lit) { bg = TH.ok; fg = RGB(255, 255, 255); }
        else if (b->accent == 1) { bg = TH.accent; fg = RGB(255, 255, 255); }
        else if (b->accent == 2) { bg = TH.card2; }
        else if (b->accent == 3) { bg = RGB(140, 38, 48); fg = RGB(255, 255, 255); }
        draw_btn(b->x, b->y, b->w, b->h, b->lbl, bg, fg, lit);
    }
    gfx_text_c(&font_small, 693, 432, "Maintenir >0.4s = Appui LONG auto", TH.sub);
    char io_s[48];
    snprintf(io_s, sizeof(io_s), "TX %u o  |  RX %u o", (unsigned)trans.tx_bytes, (unsigned)trans.rx_bytes);
    gfx_text_c(&font_small, 693, 454, io_s, TH.accent2);
}

/* ===================== Tab 1: Channels Reader & Quick Editor ===================== */
static const char *MOD_NAMES[3] = { "FM", "AM", "USB" };
static const char *PWR_NAMES[8] = { "USER", "LOW1", "LOW2", "LOW3", "LOW4", "LOW5", "MID", "HIGH" };
static const char *DIR_NAMES[3] = { "OFF", "+", "-" };

static void draw_tab_channels(void) {
    /* Top bank selector & read button (y=92..128) */
    draw_btn(10, 92, 134, 34, "Lire Canaux", TH.ok, RGB(255,255,255), 0);
    for (int b = 0; b < 6; b++) {
        char bl[16];
        snprintf(bl, sizeof(bl), "%d-%d", b * 32 + 1, (b + 1) * 32);
        draw_btn(152 + b * 82, 92, 76, 34, bl,
                 ch_bank == b ? TH.accent : TH.card,
                 ch_bank == b ? RGB(255,255,255) : TH.txt, ch_bank == b);
    }
    draw_btn(650, 92, 194, 34, ch_only_used ? "Filtre: Actifs seuls" : "Filtre: Tous (32)",
             ch_only_used ? TH.card2 : TH.card, TH.txt, ch_only_used);

    /* Left: Channel List (x=10..500, y=134..470) */
    draw_card(10, 134, 494, 336);
    gfx_fill(12, 136, 490, 24, TH.card2);
    gfx_text(&font_small, 20,  153, "CH", TH.sub);
    gfx_text(&font_small, 68,  153, "NOM", TH.sub);
    gfx_text(&font_small, 196, 153, "FREQ RX (MHz)", TH.sub);
    gfx_text(&font_small, 328, 153, "MOD", TH.sub);
    gfx_text(&font_small, 378, 153, "PWR", TH.sub);

    if (!ch_loaded) {
        gfx_text_c(&font_small, 257, 290, "Cliquez [Lire Canaux] pour charger M001..M032", TH.sub);
    } else {
        int vis_idx[CH_PAGE_SZ], vis_n = 0;
        for (int i = 0; i < CH_PAGE_SZ; i++) {
            if (ch_only_used && !ch_list[i].used) continue;
            vis_idx[vis_n++] = i;
        }
        if (ch_scroll > vis_n - 9) ch_scroll = vis_n > 9 ? vis_n - 9 : 0;
        if (ch_scroll < 0) ch_scroll = 0;

        for (int r = 0; r < 9 && (ch_scroll + r) < vis_n; r++) {
            int idx = vis_idx[ch_scroll + r];
            const qs_channel_t *c = &ch_list[idx];
            int ry = 166 + r * 33;
            int sel = (idx == ch_sel);
            gfx_rrect(16, ry, 424, 30, 6, sel ? TH.card2 : ((r & 1) ? TH.card : TH.panel), 256);
            if (sel) gfx_rrect_outline(16, ry, 424, 30, 6, 2, TH.accent2);

            char chs[10];
            snprintf(chs, sizeof(chs), "M%03u", (unsigned)(c->index + 1));
            gfx_text(&font_small, 22, ry + 20, chs, c->used ? TH.accent2 : TH.sub);
            if (c->used) {
                char fb[20];
                qs_format_freq(c->freq_rx, fb, sizeof(fb));
                draw_trunc(&font_small, 68, ry + 20, 122, c->name[0] ? c->name : "(sans nom)", TH.txt);
                gfx_text(&font_small, 196, ry + 20, fb, TH.txt);
                gfx_text(&font_small, 328, ry + 20, MOD_NAMES[c->modulation < 3 ? c->modulation : 0], TH.ok);
                gfx_text(&font_small, 378, ry + 20, PWR_NAMES[c->power & 7], TH.amber);
            } else {
                gfx_text(&font_small, 68, ry + 20, "-- Canal vide --", TH.sub);
            }
        }
        draw_btn(446, 168, 50, 42, "Haut", TH.card2, TH.txt, 0);
        draw_btn(446, 418, 50, 42, "Bas",  TH.card2, TH.txt, 0);
    }

    /* Right: Quick Editor for selected channel (x=512..844, y=134..470) */
    draw_card(512, 134, 332, 336);
    if (!ch_loaded) {
        gfx_text_c(&font_small, 678, 290, "Selectionnez un canal", TH.sub);
        return;
    }
    qs_channel_t *c = &ch_list[ch_sel];
    char hdr[40], fb[20];
    snprintf(hdr, sizeof(hdr), "Editeur Canal M%03u", (unsigned)(c->index + 1));
    gfx_text(&font_body, 526, 162, hdr, TH.accent2);
    d2_hline(524, 832, 170, TH.bdr, 256);

    char nm_btn[36], fr_btn[36];
    snprintf(nm_btn, sizeof(nm_btn), "Nom : %s", c->name[0] ? c->name : "(vide)");
    qs_format_freq(c->freq_rx, fb, sizeof(fb));
    snprintf(fr_btn, sizeof(fr_btn), "Freq : %s MHz", c->freq_rx ? fb : "145.50000");

    draw_btn(524, 180, 308, 36, nm_btn, TH.card2, TH.txt, 0);
    draw_btn(524, 224, 308, 36, fr_btn, TH.card2, TH.ok, 0);

    char b_mod[24], b_pwr[24], b_bw[24], b_dir[24];
    snprintf(b_mod, sizeof(b_mod), "Mod : %s",  MOD_NAMES[c->modulation < 3 ? c->modulation : 0]);
    snprintf(b_pwr, sizeof(b_pwr), "Pwr : %s",  PWR_NAMES[c->power & 7]);
    snprintf(b_bw,  sizeof(b_bw),  "BW : %s",   c->bandwidth ? "Narrow" : "Wide");
    snprintf(b_dir, sizeof(b_dir), "Shift : %s", DIR_NAMES[c->offset_dir < 3 ? c->offset_dir : 0]);

    draw_btn(524, 270, 150, 36, b_mod, TH.card, TH.txt, 0);
    draw_btn(682, 270, 150, 36, b_pwr, TH.card, TH.amber, 0);
    draw_btn(524, 314, 150, 36, b_bw,  TH.card, TH.txt, 0);
    draw_btn(682, 314, 150, 36, b_dir, TH.card, TH.txt, 0);

    draw_btn(524, 366, 308, 42, "Enregistrer sur UV-K1", TH.ok, RGB(255,255,255), 0);
    draw_btn(524, 416, 308, 38, "Supprimer ce canal", TH.err, RGB(255,255,255), 0);
}

/* ===================== Tab 2: RF Log ===================== */
static void draw_tab_rflog(void) {
    int rx_n = 0, tx_n = 0;
    uint32_t dur_tot = 0;
    int b_min = 9999, b_max = 0;
    for (int i = 0; i < qs.rf_count; i++) {
        const qs_rflog_row_t *r = &qs.rf_rows[i];
        if (r->flags & QS_RFLOG_FLAG_SESS) continue;
        if (r->flags & QS_RFLOG_FLAG_TX) tx_n++; else rx_n++;
        dur_tot += r->duration_s;
        if (r->batt_volt != QS_RFLOG_BATT_UNK) {
            int cv = 600 + (int)r->batt_volt;
            if (cv < b_min) b_min = cv;
            if (cv > b_max) b_max = cv;
        }
    }

    char v1[32], v2[32], v3[32], v4[32];
    snprintf(v1, sizeof(v1), "%d RX / %d TX", rx_n, tx_n);
    snprintf(v2, sizeof(v2), "%um %02us", (unsigned)(dur_tot / 60u), (unsigned)(dur_tot % 60u));
    if (b_max > 0) snprintf(v3, sizeof(v3), "%d.%02d-%d.%02dV", b_min / 100, b_min % 100, b_max / 100, b_max % 100);
    else strcpy(v3, "--");
    if (qs.rf_has_live) qs_format_freq(qs.rf_live.frequency, v4, sizeof(v4));
    else strcpy(v4, "En veille");

    const char *KLBL[4] = { "ACTIVITES", "TEMPS ANTENNE", "BATTERIE", "LIVE EN COURS" };
    const char *KVAL[4] = { v1, v2, v3, v4 };
    px_t KCOL[4] = { TH.accent2, TH.ok, TH.amber, qs.rf_has_live ? TH.err : TH.sub };
    for (int i = 0; i < 4; i++) {
        int x = 10 + i * 210;
        draw_card(x, 92, 204, 58);
        gfx_text(&font_small, x + 12, 112, KLBL[i], TH.sub);
        gfx_text(&font_body,  x + 12, 138, KVAL[i], KCOL[i]);
    }

    draw_btn(10,  156, 86, 32, "Tout", rf_filter == 0 ? TH.accent : TH.card, rf_filter == 0 ? RGB(255,255,255) : TH.txt, rf_filter == 0);
    draw_btn(102, 156, 86, 32, "RX seul", rf_filter == 1 ? TH.ok : TH.card, rf_filter == 1 ? RGB(255,255,255) : TH.txt, rf_filter == 1);
    draw_btn(194, 156, 86, 32, "TX seul", rf_filter == 2 ? TH.err : TH.card, rf_filter == 2 ? RGB(255,255,255) : TH.txt, rf_filter == 2);
    draw_btn(500, 156, 166, 32, "Recharger historique", TH.card2, TH.txt, 0);
    draw_btn(674, 156, 170, 32, "Exporter CSV", TH.accent, RGB(255,255,255), 0);

    draw_card(10, 194, 834, 276);
    gfx_fill(12, 196, 830, 26, TH.card2);
    gfx_text(&font_small, 22,  214, "TYPE", TH.sub);
    gfx_text(&font_small, 94,  214, "FREQUENCE (MHz)", TH.sub);
    gfx_text(&font_small, 268, 214, "CANAL", TH.sub);
    gfx_text(&font_small, 434, 214, "DUREE", TH.sub);
    gfx_text(&font_small, 540, 214, "SIGNAL / PWR", TH.sub);
    gfx_text(&font_small, 686, 214, "BATTERIE", TH.sub);

    int shown = 0, skipped = 0;
    for (int i = 0; i < qs.rf_count && shown < 8; i++) {
        const qs_rflog_row_t *r = &qs.rf_rows[i];
        int is_sess = (r->flags & QS_RFLOG_FLAG_SESS) != 0;
        int is_tx   = (r->flags & QS_RFLOG_FLAG_TX) != 0;
        if (rf_filter == 1 && (is_tx || is_sess)) continue;
        if (rf_filter == 2 && (!is_tx || is_sess)) continue;
        if (skipped < rf_scroll) { skipped++; continue; }

        int ry = 226 + shown * 29;
        if (shown & 1) gfx_fill(12, ry - 2, 830, 28, gfx_mix(TH.panel, TH.card, 128));
        if (is_sess) {
            gfx_rrect(20, ry + 1, 80, 22, 6, TH.purple, 256);
            gfx_text_c(&font_small, 60, ry + 17, "POWER ON", RGB(255,255,255));
            char ss[48];
            snprintf(ss, sizeof(ss), "--- Nouvelle session (#%u) ---", (unsigned)r->sequence);
            gfx_text(&font_small, 114, ry + 17, ss, TH.sub);
        } else {
            px_t bc = is_tx ? TH.err : TH.ok;
            gfx_rrect(20, ry + 1, 50, 22, 6, bc, 256);
            gfx_text_c(&font_small, 45, ry + 17, is_tx ? "TX" : "RX", RGB(255,255,255));
            char fbuf[20], chbuf[20], dbuf[16], mbuf[16], bbuf[16];
            qs_format_freq(r->frequency, fbuf, sizeof(fbuf));
            if (r->channel_name[0]) snprintf(chbuf, sizeof(chbuf), "%s", r->channel_name);
            else if (r->channel == QS_RFLOG_CH_NONE) strcpy(chbuf, "VFO");
            else snprintf(chbuf, sizeof(chbuf), "M%03u", (unsigned)(r->channel + 1));
            snprintf(dbuf, sizeof(dbuf), "%02u:%02u", (unsigned)(r->duration_s / 60u), (unsigned)(r->duration_s % 60u));
            qs_format_meter(r->flags, r->meter, mbuf, sizeof(mbuf));
            qs_format_batt(r->batt_volt, bbuf, sizeof(bbuf));
            gfx_text(&font_small, 94,  ry + 17, fbuf, TH.txt);
            draw_trunc(&font_small, 268, ry + 17, 158, chbuf, TH.accent2);
            gfx_text(&font_small, 434, ry + 17, dbuf, TH.txt);
            gfx_text(&font_small, 540, ry + 17, mbuf, is_tx ? TH.warn : TH.ok);
            gfx_text(&font_small, 686, ry + 17, bbuf, TH.sub);
        }
        shown++;
    }
    if (shown == 0) gfx_text_c(&font_small, 427, 340, "Aucune entree RF Log (activez RfLog dans le menu F4HWN)", TH.sub);
    draw_btn(776, 228, 58, 36, "Haut", TH.card2, TH.txt, 0);
    draw_btn(776, 424, 58, 36, "Bas",  TH.card2, TH.txt, 0);
}

/* ===================== Tab 3: Boot Logo 128x64 Editor & Uploader ===================== */
static void draw_tab_logo(void) {
    if (!logo_initialized) logo_gen_preset(0);

    /* Left: 128x64 interactive canvas scaled 3x = 384x192 at (26, 128) */
    draw_card(10, 92, 418, 378);
    gfx_text(&font_body, 24, 118, "Apercu & Dessin Logo (128x64)", TH.txt);

    int cx = 26, cy = 130, sc = 3;
    px_t bg = LCD_PALS[lcd_pal_idx].bg, fg = LCD_PALS[lcd_pal_idx].fg;
    gfx_rrect(cx - 4, cy - 4, 128 * sc + 8, 64 * sc + 8, 8, RGB(14, 18, 24), 256);
    gfx_fill(cx, cy, 128 * sc, 64 * sc, bg);
    px_t *fb = gfx_fb();
    for (int y = 0; y < 64; y++) {
        int dy = cy + y * sc;
        for (int x = 0; x < 128; x++) {
            if (!qs_logo_get_px(logo_buf, x, y)) continue;
            int dx = cx + x * sc;
            for (int r = 0; r < sc; r++) {
                px_t *row = &fb[(dy + r) * GFX_W + dx];
                for (int c = 0; c < sc; c++) row[c] = fg;
            }
        }
    }

    /* Drawing tools row */
    draw_btn(24,  334, 92, 34, "Crayon",   logo_draw_tool ? TH.accent : TH.card, logo_draw_tool ? RGB(255,255,255) : TH.txt, logo_draw_tool);
    draw_btn(122, 334, 92, 34, "Gomme",    !logo_draw_tool ? TH.accent : TH.card, !logo_draw_tool ? RGB(255,255,255) : TH.txt, !logo_draw_tool);
    draw_btn(220, 334, 92, 34, "Inverser", TH.card2, TH.txt, 0);
    draw_btn(318, 334, 94, 34, "Effacer",  TH.card2, TH.warn, 0);

    /* Read / Write to UV-K1 (0xC000) */
    draw_btn(24,  378, 190, 40, "Lire Logo (0xC000)", TH.accent, RGB(255,255,255), 0);
    draw_btn(222, 378, 190, 40, "Envoyer sur UV-K1",  TH.ok, RGB(255,255,255), 0);
    draw_btn(24,  426, 388, 34, "Sauvegarder en BMP (/save/uvstudio/logos/)", TH.card2, TH.txt, 0);

    /* Right: Presets + Callsign generator + BMP/RAW importer */
    draw_card(438, 92, 406, 378);
    gfx_text(&font_body, 452, 118, "Generateur & Fichiers BMP", TH.accent2);

    char cbtn[40];
    snprintf(cbtn, sizeof(cbtn), "Indicatif : %s (modifier)", my_callsign);
    draw_btn(452, 130, 378, 34, cbtn, TH.card2, TH.amber, 0);

    draw_btn(452, 172, 184, 34, "Preset: Indicatif", TH.card, TH.txt, 0);
    draw_btn(646, 172, 184, 34, "Preset: F4HWN",     TH.card, TH.txt, 0);
    draw_btn(452, 214, 184, 34, "Preset: Ondes RF",  TH.card, TH.txt, 0);
    draw_btn(646, 214, 184, 34, "Preset: WiiU x K1", TH.card, TH.txt, 0);

    d2_hline(450, 832, 260, TH.bdr, 256);
    char flbl[40];
    snprintf(flbl, sizeof(flbl), "Fichiers .bmp/.raw (%d) :", logo_file_count);
    gfx_text(&font_small, 452, 282, flbl, TH.sub);
    char ths[24];
    snprintf(ths, sizeof(ths), "Seuil:%d", logo_threshold);
    draw_btn(676, 266, 80, 24, ths, TH.card, TH.txt, 0);
    draw_btn(762, 266, 32, 24, "-", TH.card2, TH.txt, 0);
    draw_btn(798, 266, 32, 24, "+", TH.card2, TH.txt, 0);

    if (logo_file_count == 0) {
        gfx_rrect(452, 298, 378, 114, 8, TH.card, 256);
        gfx_text_c(&font_small, 641, 346, "Aucun fichier dans /save/uvstudio/logos/", TH.sub);
        gfx_text_c(&font_small, 641, 370, "Deposez un .bmp/.raw 128x64 via http://<IP>", TH.sub);
    } else {
        if (logo_file_scroll > logo_file_count - 3) logo_file_scroll = logo_file_count > 3 ? logo_file_count - 3 : 0;
        if (logo_file_scroll < 0) logo_file_scroll = 0;
        for (int r = 0; r < 3 && (logo_file_scroll + r) < logo_file_count; r++) {
            int idx = logo_file_scroll + r;
            int ry = 298 + r * 38;
            int sel = (idx == logo_file_sel);
            gfx_rrect(452, ry, 324, 34, 8, sel ? TH.card2 : TH.card, 256);
            if (sel) gfx_rrect_outline(452, ry, 324, 34, 8, 2, TH.accent2);
            draw_trunc(&font_small, 462, ry + 22, 304, logo_files[idx], TH.txt);
        }
        draw_btn(782, 298, 48, 52, "Haut", logo_file_scroll > 0 ? TH.card2 : TH.card,
                 logo_file_scroll > 0 ? TH.txt : TH.sub, 0);
        draw_btn(782, 358, 48, 52, "Bas", (logo_file_scroll + 3 < logo_file_count) ? TH.card2 : TH.card,
                 (logo_file_scroll + 3 < logo_file_count) ? TH.txt : TH.sub, 0);
    }
    draw_btn(452, 422, 184, 38, "Actualiser liste", TH.card2, TH.txt, 0);
    draw_btn(646, 422, 184, 38, "Charger fichier", logo_file_count ? TH.accent : TH.card, logo_file_count ? RGB(255,255,255) : TH.sub, 0);
}

/* ===================== Tab 4: Backup, Calibration & Telemetry ===================== */
static void draw_tab_backup(void) {
    draw_card(10, 92, 412, 378);
    gfx_text(&font_body, 24, 120, "Infos & Telemetrie UV-K1", TH.txt);
    d2_hline(22, 408, 128, TH.bdr, 256);

    char s_ver[48], s_rssi[48], s_adc[48];
    snprintf(s_ver,  sizeof(s_ver),  "Firmware : %s", qs.info.valid ? qs.info.version : "(cliquez Interroger)");
    snprintf(s_rssi, sizeof(s_rssi), "RSSI: %u   Bruit: %u   Glitch: %u",
             (unsigned)qs.info.rssi, (unsigned)qs.info.noise, (unsigned)qs.info.glitch);
    snprintf(s_adc,  sizeof(s_adc),  "Batterie ADC : %u.%02u V",
             (unsigned)(qs.info.adc_voltage / 100u), (unsigned)(qs.info.adc_voltage % 100u));

    gfx_text(&font_small, 24, 156, s_ver, TH.accent2);
    gfx_text(&font_small, 24, 182, s_rssi, TH.txt);
    gfx_text(&font_small, 24, 208, s_adc, TH.ok);
    gfx_text(&font_small, 24, 234, "Modele : Quansheng UV-K1 / K5 V3 (PY25Q16)", TH.sub);

    draw_btn(24, 256, 184, 42, "Interroger (0x0514)", TH.accent, RGB(255,255,255), 0);
    draw_btn(218, 256, 188, 42, "Lire RSSI / ADC", TH.card2, TH.txt, 0);

    d2_hline(22, 408, 316, TH.bdr, 256);
    gfx_text(&font_small, 24, 338, "Sauvegardes locales (/save/uvstudio/) :", TH.sub);
    int csz = wup_fs_ok() ? fs_filesize(CALIB_PATH) : -1;
    int esz = wup_fs_ok() ? fs_filesize(EEPROM_PATH) : -1;
    int fsz = wup_fs_ok() ? fs_filesize(EXTFLASH_PATH) : -1;
    char f1[64], f2[64], f3[64];
    snprintf(f1, sizeof(f1), "calibration.dat : %s", csz > 0 ? "PRESENT (512 o)" : "absent");
    snprintf(f2, sizeof(f2), "eeprom_k1.bin   : %s", esz > 0 ? "PRESENT (8 Ko)"  : "absent");
    snprintf(f3, sizeof(f3), "ext_flash.bin   : %s", fsz > 0 ? "PRESENT"         : "absent");
    gfx_text(&font_small, 24, 366, f1, csz > 0 ? TH.ok : TH.sub);
    gfx_text(&font_small, 24, 392, f2, esz > 0 ? TH.ok : TH.sub);
    gfx_text(&font_small, 24, 418, f3, fsz > 0 ? TH.ok : TH.sub);
    gfx_text(&font_small, 24, 448, "Telechargement PC via http://<IP-GamePad>", TH.sub);

    draw_card(432, 92, 412, 184);
    gfx_text(&font_body, 446, 120, "Calibration UV-K1 (.dat)", TH.amber);
    gfx_text(&font_small, 446, 144, "Zone 0xB000..0xB1FF (512 o, PY25Q16 0x010000)", TH.sub);
    gfx_text(&font_small, 446, 164, "100% compatible calibration.dat (UV Studio PC)", TH.ok);
    draw_btn(446, 186, 186, 44, "Sauver Calibration", TH.ok, RGB(255,255,255), 0);
    draw_btn(642, 186, 186, 44, "Restaurer .dat", TH.warn, RGB(0,0,0), 0);

    draw_card(432, 286, 412, 184);
    gfx_text(&font_body, 446, 314, "Canaux EEPROM & Flash Externe", TH.accent2);
    gfx_text(&font_small, 446, 338, "Canaux 0x0000..0x1FFF (8 Ko) et Flash SPI 2 Mo", TH.sub);
    draw_btn(446, 356, 186, 42, "Sauver EEPROM 8Ko", TH.accent, RGB(255,255,255), 0);
    draw_btn(642, 356, 186, 42, "Restaurer EEPROM", TH.card2, TH.warn, 0);
    draw_btn(446, 408, 382, 42, "Dump Flash Externe (2 Mo - 0x0738)", TH.purple, RGB(255,255,255), 0);
}

/* ===================== Tab 5: Apps Manager + .app Installer + FW Flasher ===================== */
static void draw_tab_apps(void) {
    /* Left: Installed Apps on UV-K1 */
    draw_card(10, 92, 416, 378);
    gfx_text(&font_body, 24, 120, "Apps sur le UV-K1", TH.txt);
    draw_btn(278, 98, 136, 32, "Scanner 0x0730", TH.accent, RGB(255,255,255), 0);
    d2_hline(22, 414, 136, TH.bdr, 256);

    if (app_slot_count == 0) {
        gfx_text_c(&font_small, 218, 250, "Cliquez [Scanner 0x0730] pour lister", TH.sub);
        gfx_text_c(&font_small, 218, 272, "les apps installees sur votre UV-K1", TH.sub);
    } else {
        for (int i = 0; i < app_slot_count && i < 7; i++) {
            int ry = 146 + i * 38;
            int sel = (i == app_sel);
            gfx_rrect(20, ry, 396, 34, 8, sel ? TH.card2 : TH.card, 256);
            if (sel) gfx_rrect_outline(20, ry, 396, 34, 8, 2, TH.accent2);
            char lbl[64], meta[36];
            snprintf(lbl, sizeof(lbl), "[#%02u] %s %s", (unsigned)app_slots[i].slot,
                     app_slots[i].name, app_slots[i].version);
            snprintf(meta, sizeof(meta), "%u o", (unsigned)app_slots[i].code_size);
            draw_trunc(&font_small, 30, ry + 22, 300, lbl, TH.txt);
            gfx_text(&font_small, 340, ry + 22, meta, TH.sub);
        }
    }
    draw_btn(20, 422, 190, 36, "Effacer slot choisi", TH.err, RGB(255,255,255), 0);
    draw_btn(220, 422, 196, 36, "Reboot Radio (05DD)", TH.card2, TH.txt, 0);

    /* Right: Online GitHub Catalog OR Local Files for Firmwares & .app */
    draw_card(436, 92, 408, 378);
    draw_btn(448, 98, 134, 30, "Firmwares", apps_right_mode == 1 ? TH.warn : TH.card,
             apps_right_mode == 1 ? RGB(0,0,0) : TH.txt, apps_right_mode == 1);
    draw_btn(588, 98, 134, 30, "Apps .app", apps_right_mode == 0 ? TH.ok : TH.card,
             apps_right_mode == 0 ? RGB(255,255,255) : TH.txt, apps_right_mode == 0);
    draw_btn(728, 98, 106, 30, "GitHub Maj", TH.accent, RGB(255,255,255), 0);

    /* Sub-bar: En ligne vs Local */
    draw_btn(448, 134, 212, 26,
             (apps_right_mode == 1 ? (cat_fw_live ? "En ligne (GitHub live)" : "En ligne (F4HWN)")
                                   : (cat_apps_live ? "En ligne (GitHub live)" : "En ligne (F4HWN)")),
             cat_source_online ? TH.card2 : TH.card,
             cat_source_online ? TH.accent2 : TH.sub, cat_source_online);
    draw_btn(666, 134, 168, 26, "Fichiers locaux",
             !cat_source_online ? TH.card2 : TH.card,
             !cat_source_online ? TH.accent2 : TH.sub, !cat_source_online);
    d2_hline(448, 832, 166, TH.bdr, 256);

    if (cat_source_online) {
        qs_cat_entry_t *arr = (apps_right_mode == 1) ? cat_fw : cat_apps;
        int cnt   = (apps_right_mode == 1) ? cat_fw_count  : cat_apps_count;
        int sel_i = (apps_right_mode == 1) ? cat_fw_sel    : cat_apps_sel;
        int scr   = (apps_right_mode == 1) ? cat_fw_scroll : cat_apps_scroll;

        for (int r = 0; r < 6 && (scr + r) < cnt; r++) {
            int idx = scr + r;
            int ry = 172 + r * 38;
            int sel = (idx == sel_i);
            gfx_rrect(448, ry, 336, 34, 8, sel ? TH.card2 : TH.card, 256);
            if (sel) gfx_rrect_outline(448, ry, 336, 34, 8, 2, apps_right_mode == 1 ? TH.warn : TH.ok);
            char szs[20];
            if (arr[idx].size >= 10240u) snprintf(szs, sizeof(szs), "%u Ko", (unsigned)((arr[idx].size + 512u) >> 10));
            else snprintf(szs, sizeof(szs), "%u o", (unsigned)arr[idx].size);
            draw_trunc(&font_small, 458, ry + 22, 256, arr[idx].label, TH.txt);
            gfx_text(&font_small, 722, ry + 22, szs, TH.sub);
        }
        draw_btn(790, 172, 44, 42, "Haut", TH.card2, TH.txt, 0);
        draw_btn(790, 356, 44, 42, "Bas",  TH.card2, TH.txt, 0);

        draw_btn(448, 416, 174, 42, "Telecharger", TH.card2, TH.txt, 0);
        draw_btn(628, 416, 206, 42,
                 apps_right_mode == 1 ? "Telech. & Flasher" : "Telech. & Installer",
                 apps_right_mode == 1 ? TH.warn : TH.ok,
                 apps_right_mode == 1 ? RGB(0,0,0) : RGB(255,255,255), 0);
    } else if (apps_right_mode == 0) {
        gfx_text(&font_small, 450, 184, "Dossier : /save/uvstudio/apps/ (*.app)", TH.sub);
        if (app_file_count == 0) {
            gfx_rrect(450, 198, 380, 190, 8, TH.card, 256);
            gfx_text_c(&font_small, 640, 276, "Aucun fichier .app local", TH.sub);
            gfx_text_c(&font_small, 640, 300, "Telechargez depuis [En ligne] ou http://<IP>", TH.accent2);
        } else {
            for (int i = 0; i < app_file_count && i < 5; i++) {
                int ry = 198 + i * 38;
                int sel = (i == app_file_sel);
                gfx_rrect(450, ry, 380, 34, 8, sel ? TH.card2 : TH.card, 256);
                if (sel) gfx_rrect_outline(450, ry, 380, 34, 8, 2, TH.ok);
                char szs[24]; snprintf(szs, sizeof(szs), "%u o", (unsigned)app_file_sizes[i]);
                draw_trunc(&font_small, 460, ry + 22, 290, app_files[i], TH.txt);
                gfx_text(&font_small, 758, ry + 22, szs, TH.sub);
            }
        }
        draw_btn(450, 416, 380, 42, "Installer .app local sur UV-K1",
                 app_file_count > 0 ? TH.ok : TH.card2,
                 app_file_count > 0 ? RGB(255,255,255) : TH.sub, 0);
    } else {
        gfx_text(&font_small, 450, 184, "Dossier : /save/uvstudio/fw/ (*.bin)", TH.sub);
        if (fw_count == 0) {
            gfx_rrect(450, 198, 380, 190, 8, TH.card, 256);
            gfx_text_c(&font_small, 640, 276, "Aucun fichier .bin local", TH.sub);
            gfx_text_c(&font_small, 640, 300, "Utilisez [En ligne (F4HWN)] juste au-dessus !", TH.amber);
        } else {
            for (int i = 0; i < fw_count && i < 5; i++) {
                int ry = 198 + i * 38;
                int sel = (i == fw_sel);
                gfx_rrect(450, ry, 380, 34, 8, sel ? TH.card2 : TH.card, 256);
                if (sel) gfx_rrect_outline(450, ry, 380, 34, 8, 2, TH.warn);
                char szs[24]; snprintf(szs, sizeof(szs), "%u Ko", (unsigned)(fw_sizes[i] >> 10));
                draw_trunc(&font_small, 460, ry + 22, 290, fw_files[i], TH.txt);
                gfx_text(&font_small, 766, ry + 22, szs, TH.sub);
            }
        }
        draw_btn(450, 416, 224, 42, "Flasher (PTT + Power)",
                 fw_count > 0 ? TH.warn : TH.card2,
                 fw_count > 0 ? RGB(0,0,0) : TH.sub, 0);
        draw_btn(680, 416, 150, 42, "Assets FWA1",
                 fw_count > 0 ? TH.accent : TH.card2,
                 fw_count > 0 ? RGB(255,255,255) : TH.sub, 0);
    }
}

/* ===================== Tab 6: Connection & Wiring Guide ===================== */
static void draw_tab_conn(void) {
    draw_card(10, 92, 418, 378);
    gfx_text(&font_body, 24, 120, "Mode de connexion", TH.txt);

    draw_btn(24,  134, 124, 38, "Wi-Fi Pont",   cfg_mode == QST_WIFI ? TH.accent : TH.card, cfg_mode == QST_WIFI ? RGB(255,255,255) : TH.txt, cfg_mode == QST_WIFI);
    draw_btn(156, 134, 128, 38, "UART1 Direct", cfg_mode == QST_UART ? TH.accent : TH.card, cfg_mode == QST_UART ? RGB(255,255,255) : TH.txt, cfg_mode == QST_UART);
    draw_btn(292, 134, 122, 38, "Mode Demo",    cfg_mode == QST_DEMO ? TH.purple : TH.card, cfg_mode == QST_DEMO ? RGB(255,255,255) : TH.txt, cfg_mode == QST_DEMO);

    d2_hline(22, 414, 186, TH.bdr, 256);
    gfx_text(&font_small, 24, 208, "Pont Wi-Fi (PC uv_bridge.py ou ESP32) :", TH.accent2);
    char ip_lbl[48], pt_lbl[32];
    snprintf(ip_lbl, sizeof(ip_lbl), "IP : %s", cfg_ip);
    snprintf(pt_lbl, sizeof(pt_lbl), "Port : %d", cfg_port);
    draw_btn(24,  218, 226, 36, ip_lbl, TH.card2, TH.txt, 0);
    draw_btn(258, 218, 156, 36, pt_lbl, TH.card2, TH.txt, 0);
    draw_btn(24,  262, 390, 36, "Auto-Detecter le pont sur le LAN (UDP 38401)", TH.ok, RGB(255,255,255), 0);
    if (discovered_lbl[0]) {
        char dinfo[64];
        snprintf(dinfo, sizeof(dinfo), "Trouve : %s", discovered_lbl);
        draw_trunc(&font_small, 24, 314, 390, dinfo, TH.ok);
    }

    d2_hline(22, 414, 326, TH.bdr, 256);
    gfx_text(&font_small, 24, 348, "Debit UART1 Direct (8N1) :", TH.amber);
    draw_btn(24,  358, 188, 36, "38400 bauds (UV-K1)", cfg_baud == 38400 ? TH.amber : TH.card, cfg_baud == 38400 ? RGB(0,0,0) : TH.txt, cfg_baud == 38400);
    draw_btn(222, 358, 192, 36, "115200 bauds",        cfg_baud == 115200 ? TH.amber : TH.card, cfg_baud == 115200 ? RGB(0,0,0) : TH.txt, cfg_baud == 115200);

    draw_btn(24,  412, 188, 42, "Sauver Reglages", TH.card2, TH.txt, 0);
    draw_btn(222, 412, 192, 42, "Connecter Maintenant", TH.ok, RGB(255,255,255), 0);

    draw_card(438, 92, 406, 378);
    gfx_text(&font_body, 452, 120, "Cablage Direct UART1 <-> K1", TH.amber);
    gfx_text(&font_small, 452, 142, "Pads sous la batterie -> Jack Kenwood K1", TH.sub);

    gfx_rrect(452, 156, 378, 174, 8, TH.card, 256);
    gfx_text(&font_small, 462, 178, "GAMEPAD (2.8V)        QUANSHENG UV-K1 (3.3V)", TH.accent2);
    d2_hline(462, 818, 186, TH.bdr, 256);

    gfx_text(&font_small, 460, 212, "Pad 3 (TXD)", TH.ok);
    d2_hline(552, 616, 207, TH.ok, 256);
    gfx_text(&font_small, 622, 212, "-> Jack 2.5 Bague (RX)", TH.txt);

    gfx_text(&font_small, 460, 248, "Pad 1 (RXD)", TH.warn);
    gfx_rrect(550, 234, 54, 20, 4, TH.warn, 256);
    gfx_text_c(&font_small, 577, 249, "1kOhm", RGB(0, 0, 0));
    d2_hline(606, 616, 244, TH.warn, 256);
    gfx_text(&font_small, 622, 248, "<- Jack 3.5 Corps (TX)", TH.txt);

    gfx_text(&font_small, 460, 284, "Pad 5 (GND)", TH.sub);
    d2_hline(552, 616, 279, TH.sub, 256);
    gfx_text(&font_small, 622, 284, "-- Jack 2.5 Corps (GND)", TH.txt);
    gfx_text(&font_small, 460, 314, "NE PAS relier Pad 4 (2.8V) au poste !", TH.err);

    gfx_text(&font_small, 452, 354, "Option Wi-Fi sans soudure :", TH.ok);
    gfx_text(&font_small, 452, 376, "1. Branchez le UV-K1 au PC (USB-C ou cable K1).", TH.txt);
    gfx_text(&font_small, 452, 396, "2. Lancez lancer_pont_uv_studio.bat sur le PC.", TH.accent2);
    gfx_text(&font_small, 452, 416, "3. Cliquez [Auto-Detecter] puis [Connecter] !", TH.txt);
    gfx_text(&font_small, 452, 444, "Ou flashez uv_bridge_esp32.ino sur un ESP32.", TH.sub);
}

/* ===================== Overlays & Built-in Keyboards ===================== */
static const char *ALPHA_ROWS[4] = {
    "1234567890",
    "AZERTYUIOP",
    "QSDFGHJKLM",
    "WXCVBN.-/ "
};

static void draw_overlays(void) {
    /* Non-intrusive toast placed cleanly right below tabs */
    if (toast_msg[0] && now_ms() < toast_until_ms) {
        gfx_rrect(170, 90, 514, 30, 8, toast_col ? toast_col : TH.accent, 236);
        gfx_text_c(&font_small, 427, 110, toast_msg, RGB(255, 255, 255));
    }

    if (prog_active) {
        gfx_rrect(170, 175, 514, 130, 14, TH.panel, 250);
        gfx_rrect_outline(170, 175, 514, 130, 14, 2, TH.accent2);
        gfx_text_c(&font_body, 427, 212, prog_msg, TH.txt);
        gfx_rrect(200, 236, 454, 26, 8, TH.card, 256);
        int fill = (prog_total > 0) ? (454 * prog_done) / prog_total : 0;
        if (fill > 454) fill = 454;
        if (fill > 0) gfx_rrect(200, 236, fill, 26, 8, TH.ok, 256);
        char pct[32];
        snprintf(pct, sizeof(pct), "%d / %d (%d%%)", prog_done, prog_total, (100 * prog_done) / (prog_total > 0 ? prog_total : 1));
        gfx_text_c(&font_small, 427, 286, pct, TH.sub);
    }

    if (confirm_active) {
        gfx_rrect(160, 145, 534, 190, 14, TH.panel, 252);
        gfx_rrect_outline(160, 145, 534, 190, 14, 2, TH.warn);
        gfx_text_c(&font_body,  427, 184, confirm_title, TH.warn);
        gfx_text_c(&font_small, 427, 224, confirm_body, TH.txt);
        draw_btn(200, 268, 200, 44, "Annuler (B)", TH.card2, TH.txt, 0);
        draw_btn(454, 268, 200, 44, "Confirmer (A)", TH.err, RGB(255,255,255), 0);
    }

    if (edit_kind != EDIT_NONE) {
        int is_alpha = (edit_kind == EDIT_CH_NAME || edit_kind == EDIT_CALLSIGN);
        if (!is_alpha) {
            gfx_rrect(220, 74, 414, 344, 14, TH.panel, 254);
            gfx_rrect_outline(220, 74, 414, 344, 14, 2, TH.accent2);
            gfx_text_c(&font_body, 427, 106, edit_title, TH.txt);
            gfx_rrect(246, 120, 362, 42, 8, TH.card, 256);
            gfx_text_c(&font_body, 427, 148, edit_buf[0] ? edit_buf : "_", TH.accent2);
            static const char *K[12] = { "1","2","3", "4","5","6", "7","8","9", ".","0","<-" };
            for (int i = 0; i < 12; i++) {
                draw_btn(246 + (i % 3) * 124, 174 + (i / 3) * 46, 114, 38, K[i], TH.card2, TH.txt, 0);
            }
            draw_btn(246, 364, 174, 40, "Annuler", TH.card, TH.sub, 0);
            draw_btn(434, 364, 174, 40, "Valider", TH.ok, RGB(255,255,255), 0);
        } else {
            gfx_rrect(72, 74, 710, 344, 14, TH.panel, 254);
            gfx_rrect_outline(72, 74, 710, 344, 14, 2, TH.accent2);
            gfx_text_c(&font_body, 427, 104, edit_title, TH.txt);
            gfx_rrect(94, 116, 560, 38, 8, TH.card, 256);
            gfx_text(&font_body, 108, 142, edit_buf[0] ? edit_buf : "_", TH.accent2);
            draw_btn(664, 116, 96, 38, "Eff <-", TH.card2, TH.warn, 0);
            for (int r = 0; r < 4; r++) {
                for (int c = 0; c < 10; c++) {
                    char ks[4] = { ALPHA_ROWS[r][c], 0 };
                    if (ks[0] == ' ') strcpy(ks, "ESP");
                    draw_btn(94 + c * 67, 166 + r * 48, 62, 42, ks, TH.card2, TH.txt, 0);
                }
            }
            draw_btn(94,  366, 220, 40, "Annuler", TH.card, TH.sub, 0);
            draw_btn(540, 366, 220, 40, "Valider", TH.ok, RGB(255,255,255), 0);
        }
    }
}

static void draw_frame_all(void) {
    gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
    draw_header();
    switch (cur_tab) {
    case TAB_LIVE:   draw_tab_live();     break;
    case TAB_CHAN:   draw_tab_channels(); break;
    case TAB_RFLOG:  draw_tab_rflog();    break;
    case TAB_LOGO:   draw_tab_logo();     break;
    case TAB_BACKUP: draw_tab_backup();   break;
    case TAB_APPS:   draw_tab_apps();     break;
    case TAB_CONN:   draw_tab_conn();     break;
    }
    draw_overlays();
}

/* ===================== Modal Actions & Touch Handling ===================== */
static void open_editor(int kind, const char *title, const char *init_val, int max_len) {
    edit_kind = kind;
    strncpy(edit_title, title, sizeof(edit_title) - 1);
    edit_title[sizeof(edit_title) - 1] = 0;
    strncpy(edit_buf, init_val ? init_val : "", sizeof(edit_buf) - 1);
    edit_buf[sizeof(edit_buf) - 1] = 0;
    edit_max_len = max_len;
}

static void commit_editor(void) {
    int k = edit_kind;
    edit_kind = EDIT_NONE;
    if (k == EDIT_IP && edit_buf[0]) {
        strncpy(cfg_ip, edit_buf, sizeof(cfg_ip) - 1); cfg_ip[sizeof(cfg_ip) - 1] = 0;
        save_config();
    } else if (k == EDIT_PORT) {
        int p = atoi(edit_buf);
        if (p > 0 && p <= 65535) { cfg_port = p; save_config(); }
    } else if (k == EDIT_CALLSIGN && edit_buf[0]) {
        strncpy(my_callsign, edit_buf, sizeof(my_callsign) - 1); my_callsign[sizeof(my_callsign) - 1] = 0;
        save_config();
        logo_gen_preset(0);
    } else if (k == EDIT_CH_NAME && ch_loaded) {
        strncpy(ch_list[ch_sel].name, edit_buf, 10);
        ch_list[ch_sel].name[10] = 0;
    } else if (k == EDIT_CH_FREQ && ch_loaded) {
        /* Parse MHz string (e.g. "145.500" or "433.50000") into 10 Hz units */
        uint32_t mhz = 0, frac = 0, scale = 100000u;
        const char *p = edit_buf;
        while (*p >= '0' && *p <= '9') { mhz = mhz * 10u + (uint32_t)(*p - '0'); p++; }
        if (*p == '.') {
            p++;
            while (*p >= '0' && *p <= '9' && scale > 1u) {
                scale /= 10u;
                frac += (uint32_t)(*p - '0') * scale;
                p++;
            }
        }
        uint32_t f = mhz * 100000u + frac;
        if (f >= 1800000u && f <= 130000000u) {
            ch_list[ch_sel].freq_rx = f;
            ch_list[ch_sel].used = 1;
        } else {
            snd_err(); set_toast("Plage valide : 18.00000 .. 1300.00000 MHz", TH.err, 2400);
        }
    }
}

static void ask_confirm(int act, const char *title, const char *body) {
    confirm_action = act;
    strncpy(confirm_title, title, sizeof(confirm_title) - 1);
    strncpy(confirm_body, body, sizeof(confirm_body) - 1);
    confirm_active = 1;
}

static void run_confirmed_action(void) {
    int act = confirm_action;
    confirm_active = 0;
    switch (act) {
    case 1: op_restore_calib(); break;
    case 2: op_restore_eeprom(); break;
    case 3: op_erase_selected_app(); break;
    case 4: op_flash_selected_fw(); break;
    case 5:
        if (qs_cmd_reboot(&trans) == 0) { snd_ok(); set_toast("Commande Reboot 0x05DD envoyee !", TH.ok, 2200); }
        else { snd_err(); set_toast("Echec envoi Reboot", TH.err, 2200); }
        break;
    case 6: op_write_logo(); break;
    case 7: op_install_selected_app(); break;
    case 8: op_delete_selected_channel(); break;
    case 9: op_dl_and_flash_online_fw(); break;
    case 10: op_dl_and_install_online_app(); break;
    }
}

static int handle_touch_down(int tx, int ty) {
    if (edit_kind != EDIT_NONE) {
        int is_alpha = (edit_kind == EDIT_CH_NAME || edit_kind == EDIT_CALLSIGN);
        if (!is_alpha) {
            static const char *K[12] = { "1","2","3", "4","5","6", "7","8","9", ".","0","<-" };
            for (int i = 0; i < 12; i++) {
                if (in_r(tx, ty, 246 + (i % 3) * 124, 174 + (i / 3) * 46, 114, 38)) {
                    snd_tap();
                    size_t l = strlen(edit_buf);
                    if (i == 11) { if (l > 0) edit_buf[l - 1] = 0; }
                    else if (i == 9 && edit_kind == EDIT_PORT) {}
                    else if ((int)l < edit_max_len) { edit_buf[l] = K[i][0]; edit_buf[l + 1] = 0; }
                    return 0;
                }
            }
            if (in_r(tx, ty, 246, 364, 174, 40)) { snd_tap(); edit_kind = EDIT_NONE; return 0; }
            if (in_r(tx, ty, 434, 364, 174, 40)) { snd_ok(); commit_editor(); return 0; }
        } else {
            if (in_r(tx, ty, 664, 116, 96, 38)) {
                snd_tap(); size_t l = strlen(edit_buf); if (l > 0) edit_buf[l - 1] = 0; return 0;
            }
            for (int r = 0; r < 4; r++) {
                for (int c = 0; c < 10; c++) {
                    if (in_r(tx, ty, 94 + c * 67, 166 + r * 48, 62, 42)) {
                        snd_tap();
                        size_t l = strlen(edit_buf);
                        if ((int)l < edit_max_len) { edit_buf[l] = ALPHA_ROWS[r][c]; edit_buf[l + 1] = 0; }
                        return 0;
                    }
                }
            }
            if (in_r(tx, ty, 94,  366, 220, 40)) { snd_tap(); edit_kind = EDIT_NONE; return 0; }
            if (in_r(tx, ty, 540, 366, 220, 40)) { snd_ok(); commit_editor(); return 0; }
        }
        return 0;
    }

    if (confirm_active) {
        if (in_r(tx, ty, 200, 268, 200, 44)) { snd_tap(); confirm_active = 0; return 0; }
        if (in_r(tx, ty, 454, 268, 200, 44)) { run_confirmed_action(); return 0; }
        return 0;
    }

    /* Header */
    if (in_r(tx, ty, 566, 8, 132, 32)) {
        if (trans.open) { qst_close(&trans); snd_tap(); set_toast("Deconnecte", TH.sub, 1500); }
        else do_connect();
        return 0;
    }
    if (in_r(tx, ty, 706, 8, 72, 32)) { theme_idx = (theme_idx + 1) % 3; snd_tap(); save_config(); return 0; }
    if (in_r(tx, ty, 784, 8, 60, 32)) { snd_tap(); return 1; }

    /* 7 Tabs */
    int gap = 5, tw = (GFX_W - 20 - (TAB_COUNT - 1) * gap) / TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; i++) {
        if (in_r(tx, ty, 10 + i * (tw + gap), 54, tw, 30)) {
            cur_tab = i; snd_tap();
            if (cur_tab == TAB_APPS || cur_tab == TAB_LOGO) scan_local_files();
            return 0;
        }
    }

    if (cur_tab == TAB_LIVE) {
        for (int i = 0; i < 4; i++) {
            if (in_r(tx, ty, 18 + i * 74, 374, 68, 32)) { lcd_pal_idx = i; snd_tap(); save_config(); return 0; }
        }
        if (in_r(tx, ty, 314, 374, 66, 32)) { lcd_grid = !lcd_grid; snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 386, 374, 58, 32)) { lcd_invert = !lcd_invert; snd_tap(); return 0; }
        if (in_r(tx, ty, 450, 374, 78, 32)) {
            if (save_lcd_bmp() == 0) { snd_ok(); set_toast("Capture BMP : /save/uvstudio/screen.bmp", TH.ok, 2400); }
            else { snd_err(); set_toast("Echec sauvegarde BMP", TH.err, 2200); }
            return 0;
        }
        if (in_r(tx, ty, 420, 416, 108, 34)) { ask_confirm(5, "Redemarrer le UV-K1 ?", "Envoie la commande 0x05DD au poste."); return 0; }
        if (in_r(tx, ty, 694, 96, 144, 26)) { key_long_mode = !key_long_mode; snd_tap(); return 0; }
        for (int i = 0; i < K1_KEY_COUNT; i++) {
            const kbtn_t *b = &K1_KEYS[i];
            if (in_r(tx, ty, b->x, b->y, b->w, b->h)) {
                /* Start hold tracking: fires long press if held >420ms, else short press on release */
                kbtn_held_idx = i;
                kbtn_down_ms = now_ms();
                kbtn_long_fired = 0;
                return 0;
            }
        }
    } else if (cur_tab == TAB_CHAN) {
        if (in_r(tx, ty, 10, 92, 134, 34)) { op_read_channels_page(); return 0; }
        for (int b = 0; b < 6; b++) {
            if (in_r(tx, ty, 152 + b * 82, 92, 76, 34)) {
                ch_bank = b; snd_tap();
                if (trans.open) op_read_channels_page();
                return 0;
            }
        }
        if (in_r(tx, ty, 650, 92, 194, 34)) { ch_only_used = !ch_only_used; ch_scroll = 0; snd_tap(); return 0; }
        if (ch_loaded) {
            int vis_idx[CH_PAGE_SZ], vis_n = 0;
            for (int i = 0; i < CH_PAGE_SZ; i++) if (!ch_only_used || ch_list[i].used) vis_idx[vis_n++] = i;
            for (int r = 0; r < 9 && (ch_scroll + r) < vis_n; r++) {
                if (in_r(tx, ty, 16, 166 + r * 33, 424, 30)) { ch_sel = vis_idx[ch_scroll + r]; snd_tap(); return 0; }
            }
            if (in_r(tx, ty, 446, 168, 50, 42)) { if (ch_scroll > 0) ch_scroll--; snd_tap(); return 0; }
            if (in_r(tx, ty, 446, 418, 50, 42)) { if (ch_scroll + 9 < vis_n) ch_scroll++; snd_tap(); return 0; }

            qs_channel_t *c = &ch_list[ch_sel];
            if (in_r(tx, ty, 524, 180, 308, 36)) { open_editor(EDIT_CH_NAME, "Nom du canal (10 car.)", c->name, 10); snd_tap(); return 0; }
            if (in_r(tx, ty, 524, 224, 308, 36)) {
                char fb[20];
                if (c->freq_rx) qs_format_freq(c->freq_rx, fb, sizeof(fb));
                else strcpy(fb, "145.50000");
                open_editor(EDIT_CH_FREQ, "Frequence RX (MHz)", fb, 10);
                snd_tap(); return 0;
            }
            if (in_r(tx, ty, 524, 270, 150, 36)) { c->modulation = (uint8_t)((c->modulation + 1) % 3); snd_tap(); return 0; }
            if (in_r(tx, ty, 682, 270, 150, 36)) { c->power      = (uint8_t)((c->power + 1) & 7);      snd_tap(); return 0; }
            if (in_r(tx, ty, 524, 314, 150, 36)) { c->bandwidth  = (uint8_t)(c->bandwidth ^ 1);        snd_tap(); return 0; }
            if (in_r(tx, ty, 682, 314, 150, 36)) { c->offset_dir = (uint8_t)((c->offset_dir + 1) % 3); snd_tap(); return 0; }
            if (in_r(tx, ty, 524, 366, 308, 42)) { op_save_selected_channel(); return 0; }
            if (in_r(tx, ty, 524, 416, 308, 38)) {
                char b[96];
                snprintf(b, sizeof(b), "Effacer definitivement le canal M%03u ?", (unsigned)(c->index + 1));
                ask_confirm(8, "Supprimer canal", b);
                return 0;
            }
        }
    } else if (cur_tab == TAB_RFLOG) {
        if (in_r(tx, ty, 10,  156, 86, 32)) { rf_filter = 0; rf_scroll = 0; snd_tap(); return 0; }
        if (in_r(tx, ty, 102, 156, 86, 32)) { rf_filter = 1; rf_scroll = 0; snd_tap(); return 0; }
        if (in_r(tx, ty, 194, 156, 86, 32)) { rf_filter = 2; rf_scroll = 0; snd_tap(); return 0; }
        if (in_r(tx, ty, 500, 156, 166, 32)) {
            qs.rf_restart_pending = 1; qs_send_keepalive(&trans, &qs);
            snd_tap(); set_toast("Rechargement historique RF demande", TH.accent2, 1800); return 0;
        }
        if (in_r(tx, ty, 674, 156, 170, 32)) {
            ensure_dirs();
            if (qs_rflog_export_csv(&qs, RFLOG_CSV) == 0) { snd_ok(); set_toast("Export CSV OK : /save/uvstudio/rflog.csv", TH.ok, 2600); }
            else { snd_err(); set_toast("Echec export CSV", TH.err, 2200); }
            return 0;
        }
        if (in_r(tx, ty, 776, 228, 58, 36)) { if (rf_scroll > 0) rf_scroll--; snd_tap(); return 0; }
        if (in_r(tx, ty, 776, 424, 58, 36)) { if (rf_scroll + 8 < qs.rf_count) rf_scroll++; snd_tap(); return 0; }
    } else if (cur_tab == TAB_LOGO) {
        if (in_r(tx, ty, 24,  334, 92, 34)) { logo_draw_tool = 1; snd_tap(); return 0; }
        if (in_r(tx, ty, 122, 334, 92, 34)) { logo_draw_tool = 0; snd_tap(); return 0; }
        if (in_r(tx, ty, 220, 334, 92, 34)) { for (int i = 0; i < 1024; i++) logo_buf[i] ^= 0xFF; snd_tap(); return 0; }
        if (in_r(tx, ty, 318, 334, 94, 34)) { memset(logo_buf, 0, sizeof(logo_buf)); snd_tap(); return 0; }
        if (in_r(tx, ty, 24,  378, 190, 40)) { op_read_logo(); return 0; }
        if (in_r(tx, ty, 222, 378, 190, 40)) {
            ask_confirm(6, "Envoyer Logo 128x64 ?", "Ecrit ce logo dans 0xC000 (F4HWNLGO) du UV-K1.");
            return 0;
        }
        if (in_r(tx, ty, 24, 426, 388, 34)) {
            ensure_dirs();
            if (qs_logo_save_bmp_file(LOGO_OUT_BMP, logo_buf) == 0) {
                scan_local_files(); snd_ok(); set_toast("Logo sauve : /save/uvstudio/logos/radio_logo.bmp", TH.ok, 2600);
            } else { snd_err(); set_toast("Echec sauvegarde BMP", TH.err, 2200); }
            return 0;
        }
        if (in_r(tx, ty, 452, 130, 378, 34)) { open_editor(EDIT_CALLSIGN, "Votre indicatif (12 car.)", my_callsign, 12); snd_tap(); return 0; }
        if (in_r(tx, ty, 452, 172, 184, 34)) { logo_gen_preset(0); snd_tap(); return 0; }
        if (in_r(tx, ty, 646, 172, 184, 34)) { logo_gen_preset(1); snd_tap(); return 0; }
        if (in_r(tx, ty, 452, 214, 184, 34)) { logo_gen_preset(2); snd_tap(); return 0; }
        if (in_r(tx, ty, 646, 214, 184, 34)) { logo_gen_preset(3); snd_tap(); return 0; }
        if (in_r(tx, ty, 762, 266, 32, 24))  { if (logo_threshold > 16) logo_threshold -= 16; snd_tap(); return 0; }
        if (in_r(tx, ty, 798, 266, 32, 24))  { if (logo_threshold < 240) logo_threshold += 16; snd_tap(); return 0; }
        for (int r = 0; r < 3 && (logo_file_scroll + r) < logo_file_count; r++) {
            if (in_r(tx, ty, 452, 298 + r * 38, 324, 34)) { logo_file_sel = logo_file_scroll + r; snd_tap(); return 0; }
        }
        if (in_r(tx, ty, 782, 298, 48, 52)) { if (logo_file_scroll > 0) logo_file_scroll--; snd_tap(); return 0; }
        if (in_r(tx, ty, 782, 358, 48, 52)) { if (logo_file_scroll + 3 < logo_file_count) logo_file_scroll++; snd_tap(); return 0; }
        if (in_r(tx, ty, 452, 422, 184, 38)) {
            scan_local_files();
            char m[64];
            snprintf(m, sizeof(m), "%d logo(s) trouve(s) dans logos/", logo_file_count);
            snd_ok(); set_toast(m, TH.accent2, 2000);
            return 0;
        }
        if (in_r(tx, ty, 646, 422, 184, 38) && logo_file_count > 0) {
            char p[96];
            snprintf(p, sizeof(p), "%s/%s", LOGOS_DIR, logo_files[logo_file_sel]);
            if (qs_logo_load_bmp_file(p, logo_buf, logo_threshold, 0) == 0) {
                logo_initialized = 1; snd_ok(); set_toast("Fichier logo charge !", TH.ok, 2200);
            } else { snd_err(); set_toast("Format BMP/RAW non reconnu", TH.err, 2400); }
            return 0;
        }
    } else if (cur_tab == TAB_BACKUP) {
        if (in_r(tx, ty, 24, 256, 184, 42)) {
            if (qs_cmd_device_info(&trans, &qs) == 0) { snd_ok(); set_toast("Infos UV-K1 lues (0x0514 OK)", TH.ok, 2000); }
            else { snd_err(); set_toast("Aucune reponse 0x0514 du poste", TH.err, 2400); }
            return 0;
        }
        if (in_r(tx, ty, 218, 256, 188, 42)) {
            if (qs_cmd_read_telemetry(&trans, &qs) == 0) { snd_ok(); set_toast("RSSI & Batterie mis a jour", TH.ok, 1800); }
            else { snd_err(); set_toast("Erreur telemetrie", TH.err, 2000); }
            return 0;
        }
        if (in_r(tx, ty, 446, 186, 186, 44)) { op_backup_calib(); return 0; }
        if (in_r(tx, ty, 642, 186, 186, 44)) { ask_confirm(1, "Restaurer Calibration ?", "Ecrit calibration.dat (512 o) dans 0xB000 du UV-K1."); return 0; }
        if (in_r(tx, ty, 446, 356, 186, 42)) { op_backup_eeprom(); return 0; }
        if (in_r(tx, ty, 642, 356, 186, 42)) { ask_confirm(2, "Restaurer EEPROM ?", "Ecrit les canaux (0x0000..0x1FFF). Calibration preservee."); return 0; }
        if (in_r(tx, ty, 446, 408, 382, 42)) { op_dump_ext_flash(); return 0; }
    } else if (cur_tab == TAB_APPS) {
        if (in_r(tx, ty, 278, 98, 136, 32)) { op_scan_apps(); return 0; }
        for (int i = 0; i < app_slot_count && i < 7; i++) {
            if (in_r(tx, ty, 20, 146 + i * 38, 396, 34)) { app_sel = i; snd_tap(); return 0; }
        }
        if (in_r(tx, ty, 20, 422, 190, 36) && app_slot_count > 0) {
            char b[128];
            snprintf(b, sizeof(b), "Effacer le slot #%u (%s) ?", (unsigned)app_slots[app_sel].slot, app_slots[app_sel].name);
            ask_confirm(3, "Effacer application ?", b); return 0;
        }
        if (in_r(tx, ty, 220, 422, 196, 36)) { ask_confirm(5, "Redemarrer le UV-K1 ?", "Envoie la commande 0x05DD au poste."); return 0; }

        if (in_r(tx, ty, 448, 98, 134, 30)) { apps_right_mode = 1; scan_local_files(); snd_tap(); return 0; }
        if (in_r(tx, ty, 588, 98, 134, 30)) { apps_right_mode = 0; scan_local_files(); snd_tap(); return 0; }
        if (in_r(tx, ty, 728, 98, 106, 30)) { cat_source_online = 1; op_refresh_online_catalog(); return 0; }

        if (in_r(tx, ty, 448, 134, 212, 26)) { cat_source_online = 1; snd_tap(); return 0; }
        if (in_r(tx, ty, 666, 134, 168, 26)) { cat_source_online = 0; scan_local_files(); snd_tap(); return 0; }

        if (cat_source_online) {
            int *psel = (apps_right_mode == 1) ? &cat_fw_sel    : &cat_apps_sel;
            int *pscr = (apps_right_mode == 1) ? &cat_fw_scroll : &cat_apps_scroll;
            int cnt   = (apps_right_mode == 1) ? cat_fw_count   : cat_apps_count;
            qs_cat_entry_t *arr = (apps_right_mode == 1) ? cat_fw : cat_apps;

            for (int r = 0; r < 6 && (*pscr + r) < cnt; r++) {
                if (in_r(tx, ty, 448, 172 + r * 38, 336, 34)) { *psel = *pscr + r; snd_tap(); return 0; }
            }
            if (in_r(tx, ty, 790, 172, 44, 42)) { if (*pscr > 0) (*pscr)--; snd_tap(); return 0; }
            if (in_r(tx, ty, 790, 356, 44, 42)) { if (*pscr + 6 < cnt) (*pscr)++; snd_tap(); return 0; }

            if (in_r(tx, ty, 448, 416, 174, 42) && cnt > 0) {
                char path[128];
                const char *dir = (apps_right_mode == 1) ? FW_DIR : APPS_DIR;
                if (op_download_cat_item(&arr[*psel], dir, path, sizeof(path)) == 0) {
                    char m[80]; snprintf(m, sizeof(m), "Telecharge : %s", arr[*psel].filename);
                    snd_ok(); set_toast(m, TH.ok, 2800);
                }
                return 0;
            }
            if (in_r(tx, ty, 628, 416, 206, 42) && cnt > 0) {
                char b[128];
                if (apps_right_mode == 1) {
                    snprintf(b, sizeof(b), "Telecharger & Flasher %s ? (PTT+Power requis)", arr[*psel].label);
                    ask_confirm(9, "Flash Firmware GitHub", b);
                } else {
                    snprintf(b, sizeof(b), "Telecharger & Installer %s sur UV-K1 ?", arr[*psel].label);
                    ask_confirm(10, "Installer App GitHub", b);
                }
                return 0;
            }
        } else if (apps_right_mode == 0) {
            for (int i = 0; i < app_file_count && i < 5; i++) {
                if (in_r(tx, ty, 450, 198 + i * 38, 380, 34)) { app_file_sel = i; snd_tap(); return 0; }
            }
            if (in_r(tx, ty, 450, 416, 380, 42) && app_file_count > 0) {
                char b[128];
                snprintf(b, sizeof(b), "Installer %s dans le pool Apps du UV-K1 ?", app_files[app_file_sel]);
                ask_confirm(7, "Installer App F4HWN", b); return 0;
            }
        } else {
            for (int i = 0; i < fw_count && i < 5; i++) {
                if (in_r(tx, ty, 450, 198 + i * 38, 380, 34)) { fw_sel = i; snd_tap(); return 0; }
            }
            if (in_r(tx, ty, 450, 416, 224, 42) && fw_count > 0) {
                char b[128];
                snprintf(b, sizeof(b), "Flasher %s ? Poste en mode PTT+Power requis !", fw_files[fw_sel]);
                ask_confirm(4, "Flash Firmware UV-K1", b); return 0;
            }
            if (in_r(tx, ty, 680, 416, 150, 42) && fw_count > 0) {
                char path[128];
                snprintf(path, sizeof(path), "%s/%s", FW_DIR, fw_files[fw_sel]);
                op_install_fw_assets_path(path);
                return 0;
            }
        }
    } else if (cur_tab == TAB_CONN) {
        if (in_r(tx, ty, 24,  134, 124, 38)) { cfg_mode = QST_WIFI; snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 156, 134, 128, 38)) { cfg_mode = QST_UART; snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 292, 134, 122, 38)) { cfg_mode = QST_DEMO; snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 24,  218, 226, 36)) { open_editor(EDIT_IP, "Modifier l'adresse IP", cfg_ip, 15); snd_tap(); return 0; }
        if (in_r(tx, ty, 258, 218, 156, 36)) {
            char ps[12]; snprintf(ps, sizeof(ps), "%d", cfg_port);
            open_editor(EDIT_PORT, "Modifier le Port TCP", ps, 5); snd_tap(); return 0;
        }
        if (in_r(tx, ty, 24, 262, 390, 36)) {
            if (!trans.net_ready && wup_net_init() == 0) trans.net_ready = 1;
            if (!trans.net_ready) { snd_err(); set_toast("Wi-Fi non connecte (reglez dans le Menu)", TH.err, 2500); }
            else {
                set_toast("Recherche pont UV Studio sur LAN...", TH.accent, 1500);
                draw_frame_all(); gfx_present_all();
                char ip[32] = ""; int port = cfg_port; char lbl[48] = "";
                if (qst_discover_bridge(ip, sizeof(ip), &port, lbl, sizeof(lbl), 1200)) {
                    strncpy(cfg_ip, ip, sizeof(cfg_ip) - 1);
                    cfg_port = port; cfg_mode = QST_WIFI;
                    strncpy(discovered_lbl, lbl, sizeof(discovered_lbl) - 1);
                    save_config(); snd_ok();
                    char m[80]; snprintf(m, sizeof(m), "Pont trouve : %s:%d (%s)", cfg_ip, cfg_port, lbl);
                    set_toast(m, TH.ok, 2800);
                } else {
                    snd_err(); set_toast("Aucun pont detecte (lancez uv_bridge.py)", TH.warn, 2600);
                }
            }
            return 0;
        }
        if (in_r(tx, ty, 24,  358, 188, 36)) { cfg_baud = 38400;  snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 222, 358, 192, 36)) { cfg_baud = 115200; snd_tap(); save_config(); return 0; }
        if (in_r(tx, ty, 24,  412, 188, 42)) { save_config(); snd_ok(); set_toast("Configuration enregistree", TH.ok, 1800); return 0; }
        if (in_r(tx, ty, 222, 412, 192, 42)) { save_config(); do_connect(); return 0; }
    }
    return 0;
}

/* ===================== Main Loop (Low-Latency Adaptive Refresh) ===================== */
int main(void) {
    wup_screen_hold();
    wup_screen();
    sfx_init();
    qst_init(&trans);
    qs_state_init(&qs);
    load_config();
    scan_local_files();
    cat_fw_count   = qs_cat_load_fallback_fw(cat_fw, QS_CAT_MAX_FW);
    cat_apps_count = qs_cat_load_fallback_apps(cat_apps, QS_CAT_MAX_APPS);
    logo_gen_preset(0);

    if (cfg_mode == QST_DEMO) do_connect();

    int prev_touch = 0;
    uint32_t last_ka_ms = 0;
    uint32_t last_draw_ms = 0;
    int dirty = 1;

    for (;;) {
        uint32_t t = now_ms();
        unsigned p = wup_repeat();
        if (p & WUP_HOME) break;

        if (p) dirty = 1;

        if (confirm_active) {
            if (p & WUP_B) { snd_tap(); confirm_active = 0; }
            else if (p & WUP_A) { run_confirmed_action(); }
        } else if (edit_kind == EDIT_NONE) {
            if (p & WUP_L) {
                cur_tab = (cur_tab + TAB_COUNT - 1) % TAB_COUNT; snd_tap();
                if (cur_tab == TAB_APPS || cur_tab == TAB_LOGO) scan_local_files();
            }
            if (p & WUP_R) {
                cur_tab = (cur_tab + 1) % TAB_COUNT; snd_tap();
                if (cur_tab == TAB_APPS || cur_tab == TAB_LOGO) scan_local_files();
            }

            if (cur_tab == TAB_LIVE) {
                if (p & WUP_PLUS)  { key_long_mode = !key_long_mode; snd_tap(); }
                if (p & WUP_A)     send_radio_key(QS_KEY_MENU, key_long_mode);
                if (p & WUP_B)     send_radio_key(QS_KEY_EXIT, key_long_mode);
                if (p & WUP_X)     send_radio_key(QS_KEY_F,    key_long_mode);
                if (p & WUP_Y)     send_radio_key(QS_KEY_STAR, key_long_mode);
                if (p & (WUP_LEFT | WUP_UP))    send_radio_key(QS_KEY_UP,    0);
                if (p & (WUP_RIGHT | WUP_DOWN)) send_radio_key(QS_KEY_DOWN,  0);
                if (p & WUP_ZL)    send_radio_key(QS_KEY_SIDE1, key_long_mode);
                if (p & WUP_ZR)    send_radio_key(QS_KEY_SIDE2, key_long_mode);
            } else if (cur_tab == TAB_CHAN && ch_loaded) {
                if ((p & WUP_UP) && ch_sel > 0) { ch_sel--; if (ch_sel < ch_scroll) ch_scroll = ch_sel; snd_tap(); }
                if ((p & WUP_DOWN) && ch_sel + 1 < CH_PAGE_SZ) { ch_sel++; if (ch_sel >= ch_scroll + 9) ch_scroll = ch_sel - 8; snd_tap(); }
            } else if (cur_tab == TAB_RFLOG) {
                if ((p & WUP_UP) && rf_scroll > 0) { rf_scroll--; snd_tap(); }
                if ((p & WUP_DOWN) && rf_scroll + 8 < qs.rf_count) { rf_scroll++; snd_tap(); }
            } else if (cur_tab == TAB_LOGO && logo_file_count > 0) {
                if ((p & WUP_UP) && logo_file_sel > 0) {
                    logo_file_sel--;
                    if (logo_file_sel < logo_file_scroll) logo_file_scroll = logo_file_sel;
                    snd_tap();
                }
                if ((p & WUP_DOWN) && logo_file_sel + 1 < logo_file_count) {
                    logo_file_sel++;
                    if (logo_file_sel >= logo_file_scroll + 3) logo_file_scroll = logo_file_sel - 2;
                    snd_tap();
                }
            } else if (cur_tab == TAB_APPS) {
                if (cat_source_online) {
                    int *psel = (apps_right_mode == 1) ? &cat_fw_sel    : &cat_apps_sel;
                    int *pscr = (apps_right_mode == 1) ? &cat_fw_scroll : &cat_apps_scroll;
                    int cnt   = (apps_right_mode == 1) ? cat_fw_count   : cat_apps_count;
                    if ((p & WUP_UP) && *psel > 0) { (*psel)--; if (*psel < *pscr) *pscr = *psel; snd_tap(); }
                    if ((p & WUP_DOWN) && *psel + 1 < cnt) { (*psel)++; if (*psel >= *pscr + 6) *pscr = *psel - 5; snd_tap(); }
                } else {
                    if ((p & WUP_UP) && app_sel > 0) { app_sel--; snd_tap(); }
                    if ((p & WUP_DOWN) && app_sel + 1 < app_slot_count) { app_sel++; snd_tap(); }
                }
            }
        }

        /* Touch handling: rising edge + continuous draw on Logo canvas + natural long-press on Live keypad */
        int tx = 0, ty = 0;
        int touching = wup_touch(&tx, &ty);
        if (touching && !prev_touch) {
            dirty = 1;
            if (handle_touch_down(tx, ty)) break;
        }
        if (touching && cur_tab == TAB_LOGO && !confirm_active && edit_kind == EDIT_NONE) {
            if (in_r(tx, ty, 26, 130, 128 * 3, 64 * 3)) {
                int lx = (tx - 26) / 3, ly = (ty - 130) / 3;
                qs_logo_set_px(logo_buf, lx, ly, logo_draw_tool);
                qs_logo_set_px(logo_buf, lx + 1, ly, logo_draw_tool);
                dirty = 1;
            }
        }
        if (kbtn_held_idx >= 0) {
            if (touching && !kbtn_long_fired && (t - kbtn_down_ms) >= 420u) {
                kbtn_long_fired = 1;
                send_radio_key(K1_KEYS[kbtn_held_idx].code, 1);
                dirty = 1;
            } else if (!touching) {
                if (!kbtn_long_fired) {
                    send_radio_key(K1_KEYS[kbtn_held_idx].code, key_long_mode);
                }
                kbtn_held_idx = -1;
                dirty = 1;
            }
        }
        prev_touch = touching;

        /* Stream polling */
        if (trans.open) {
            if (trans.mode == QST_DEMO) {
                if (t - demo_last_tick_ms >= 250u) {
                    demo_last_tick_ms = t;
                    demo_render_lcd();
                    dirty = 1;
                }
            } else {
                if ((cur_tab == TAB_LIVE || cur_tab == TAB_RFLOG) && (t - last_ka_ms >= 180u)) {
                    last_ka_ms = t;
                    if (qs_send_keepalive(&trans, &qs) != 0) {
                        set_toast(trans.last_err[0] ? trans.last_err : "Connexion perdue", TH.err, 3000);
                        dirty = 1;
                    }
                }
                int sr = qs_poll_stream(&trans, &qs);
                if (sr < 0) {
                    set_toast(trans.last_err[0] ? trans.last_err : "Connexion perdue", TH.err, 3000);
                    dirty = 1;
                } else if (sr > 0) {
                    dirty = 1;
                }
            }
        }

        /* Clear expired flash/toast or periodic refresh */
        if (t - last_draw_ms >= 120u) dirty = 1;
        if (dirty) {
            draw_frame_all();
            gfx_present_all();
            last_draw_ms = t;
            dirty = 0;
        }
        wup_sleep(6);
    }

    qst_close(&trans);
    save_config();
    return 0;
}
