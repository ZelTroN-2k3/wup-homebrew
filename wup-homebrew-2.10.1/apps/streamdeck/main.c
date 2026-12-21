/* WUP Stream Deck Pro v1.0.0 — Macro Pad PC sans fil (grille tactile 5x3 x 4 pages = 60 macros)
 * pour Wii U GamePad (wup-homebrew / libwup).
 *
 * Synchronisation temps reel UDP port 28825 avec WUP Stream Deck Pro.exe (Windows) :
 *  - Decouverte auto LAN + IP manuelle configurable au clavier tactile
 *  - 4 pages de 15 touches couleur personnalisables (OBS, Media/Audio, Dev/Laragon, Windows/Apps)
 *  - 20 icones vectorielles nettes, retour visuel instantane + ACK PC + SFX 48 kHz + haptique + LED HOME
 *  - Controles tactiles ET physiques (L/R pages, ZL/ZR volume PC, D-Pad + A, X config, Y theme)
 *  - 3 themes (Sombre Pro / Clair / OLED) et Mode Apercu hors ligne */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "fs.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("WUP Stream Deck Pro");

#define WUPD_PORT   28825
#define WUPD_MAGIC  0x44505557u /* "WUPD" */
#define DECK_PAGES  4
#define DECK_BTNS   15
#define CFG_PATH    "/save/streamdeck/cfg.txt"

/* ===================== Wire Protocol (Packed, Little-Endian) ===================== */
typedef struct __attribute__((packed)) {
    char    label[18];
    char    sub[18];
    uint8_t r, g, b;
    uint8_t icon;
    uint8_t state;
} wupd_btn_t;

typedef struct __attribute__((packed)) {
    uint32_t   magic;
    uint8_t    type;       /* 1 = PAGE_SYNC */
    uint8_t    page_idx;
    uint8_t    page_count;
    uint8_t    vol_pct;
    uint8_t    muted;
    uint8_t    flags;
    uint16_t   seq;
    char       host_name[24];
    char       page_name[20];
    wupd_btn_t btns[DECK_BTNS];
} wupd_sync_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  type;         /* 1 = PRESS, 2 = PAGE_REQ, 3 = VOL_STEP */
    uint8_t  page;
    uint8_t  btn_idx;
    int8_t   param;
    uint16_t seq;
} wupd_press_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  type;         /* 2 = ACK */
    uint8_t  page;
    uint8_t  btn_idx;
    uint8_t  ok;
    char     status[40];
} wupd_ack_t;

/* ===================== Icon IDs (20 Vector Icons) ===================== */
enum {
    IC_PLAY = 0, IC_NEXT, IC_PREV, IC_VOL_UP, IC_VOL_DN,
    IC_MUTE, IC_MIC, IC_REC, IC_OBS, IC_WEB,
    IC_TERM, IC_FOLDER, IC_GEAR, IC_BOLT, IC_LOCK,
    IC_POWER, IC_SCREEN, IC_CUT, IC_SERVER, IC_STAR
};

/* ===================== Themes ===================== */
typedef struct {
    const char *name;
    px_t bg, panel, card, card2, bdr, txt, sub, accent, ok, warn, err;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre",
      RGB(10, 13, 21), RGB(18, 24, 38), RGB(24, 32, 50), RGB(34, 44, 66),
      RGB(50, 64, 92), RGB(242, 246, 252), RGB(148, 163, 184),
      RGB(14, 165, 233), RGB(16, 185, 129), RGB(245, 158, 11), RGB(239, 68, 68) },
    { "Clair",
      RGB(236, 241, 248), RGB(255, 255, 255), RGB(244, 247, 252), RGB(226, 234, 246),
      RGB(194, 206, 224), RGB(18, 24, 38), RGB(86, 100, 122),
      RGB(2, 132, 199), RGB(5, 150, 105), RGB(217, 119, 6), RGB(220, 38, 38) },
    { "OLED",
      RGB(0, 0, 0), RGB(10, 12, 18), RGB(16, 20, 30), RGB(26, 33, 48),
      RGB(42, 54, 78), RGB(244, 248, 255), RGB(138, 154, 178),
      RGB(6, 182, 212), RGB(16, 185, 129), RGB(245, 158, 11), RGB(248, 113, 113) },
};
static int theme_idx = 0;
#define TH (THEMES[theme_idx])

/* ===================== Local Deck Data & Defaults ===================== */
typedef struct {
    char       name[20];
    wupd_btn_t btns[DECK_BTNS];
} deck_page_t;

static deck_page_t pages[DECK_PAGES];
static int cur_page = 0;
static int sel_btn = 0;
static int show_cursor = 0;

/* Network & Live PC State */
static int udp_fd = -1;
static int net_ok = 0;
static int pc_live = 0;
static struct sockaddr_in pc_addr;
static char pad_ip_str[24] = "Hors ligne";
static char pc_host[24] = "PC Windows";
static char pc_ip_str[24] = "";
static char manual_ip[24] = "";
static uint8_t pc_vol = 65;
static uint8_t pc_muted = 0;
static uint16_t tx_seq = 1;
static uint32_t last_rx_ms = 0;
static uint32_t last_hello_ms = 0;

/* Feedback & Settings */
static int haptic_on = 1;
static int sfx_on = 1;
static int bl_pct = 80;
static int cfg_open = 0;
static char ip_edit[24] = "";

static int flash_btn = -1;
static uint32_t flash_until_ms = 0;
static px_t flash_col;
static uint32_t led_until_ms = 0;
static uint32_t rumble_until_ms = 0;

static char status_msg[80] = "Pret - touchez une touche ou lancez WUP Stream Deck Pro.exe";
static px_t status_col;
static uint32_t status_until_ms = 0;

static void set_btn(int p, int i, const char *lbl, const char *sub, uint8_t r, uint8_t g, uint8_t b, uint8_t ic) {
    wupd_btn_t *bt = &pages[p].btns[i];
    memset(bt, 0, sizeof *bt);
    snprintf(bt->label, sizeof bt->label, "%s", lbl);
    snprintf(bt->sub, sizeof bt->sub, "%s", sub);
    bt->r = r; bt->g = g; bt->b = b; bt->icon = ic;
}

static void init_default_pages(void) {
    /* Page 0: Media & Audio */
    snprintf(pages[0].name, sizeof pages[0].name, "Media & Audio");
    set_btn(0, 0,  "Play / Pause",  "Media",       16, 185, 129, IC_PLAY);
    set_btn(0, 1,  "Piste Prec.",   "Precedent",   14, 165, 233, IC_PREV);
    set_btn(0, 2,  "Piste Suiv.",   "Suivant",     14, 165, 233, IC_NEXT);
    set_btn(0, 3,  "Volume -",      "Audio -",    245, 158,  11, IC_VOL_DN);
    set_btn(0, 4,  "Volume +",      "Audio +",    245, 158,  11, IC_VOL_UP);
    set_btn(0, 5,  "Muet Audio",    "Mute PC",    239,  68,  68, IC_MUTE);
    set_btn(0, 6,  "Spotify",       "Musique",     34, 197,  94, IC_STAR);
    set_btn(0, 7,  "Capture Ecran", "Win+Maj+S",  139,  92, 246, IC_SCREEN);
    set_btn(0, 8,  "Calculatrice",  "calc.exe",    59, 130, 246, IC_GEAR);
    set_btn(0, 9,  "Explorateur",   "Win+E",      245, 158,  11, IC_FOLDER);
    set_btn(0, 10, "Couper",        "Ctrl+X",     236,  72, 153, IC_CUT);
    set_btn(0, 11, "Copier",        "Ctrl+C",      20, 184, 166, IC_BOLT);
    set_btn(0, 12, "Coller",        "Ctrl+V",      20, 184, 166, IC_BOLT);
    set_btn(0, 13, "Annuler",       "Ctrl+Z",     148, 163, 184, IC_PREV);
    set_btn(0, 14, "Refaire",       "Ctrl+Y",     148, 163, 184, IC_NEXT);

    /* Page 1: OBS & Montage */
    snprintf(pages[1].name, sizeof pages[1].name, "OBS & Montage");
    set_btn(1, 0,  "Live Stream",   "Ctrl+Alt+F1", 239,  68,  68, IC_OBS);
    set_btn(1, 1,  "Enregistrer",   "Ctrl+Alt+F2", 244,  63,  94, IC_REC);
    set_btn(1, 2,  "Pause Rec",     "Ctrl+Alt+F3", 245, 158,  11, IC_PLAY);
    set_btn(1, 3,  "Muet Micro",    "Ctrl+Alt+M",  239,  68,  68, IC_MIC);
    set_btn(1, 4,  "Replay Buf.",   "Ctrl+Alt+R",  168,  85, 247, IC_STAR);
    set_btn(1, 5,  "Scene 1",       "Webcam",       14, 165, 233, IC_SCREEN);
    set_btn(1, 6,  "Scene 2",       "Ecran PC",     59, 130, 246, IC_SCREEN);
    set_btn(1, 7,  "Scene 3",       "Jeu / Capture",16, 185, 129, IC_OBS);
    set_btn(1, 8,  "Scene 4",       "Pause BRB",   245, 158,  11, IC_SCREEN);
    set_btn(1, 9,  "Transition",    "Ctrl+Alt+T",  139,  92, 246, IC_BOLT);
    set_btn(1, 10, "Couper Clip",   "Ctrl+K",      236,  72, 153, IC_CUT);
    set_btn(1, 11, "Marqueur",      "Touche M",     20, 184, 166, IC_STAR);
    set_btn(1, 12, "Exporter",      "Ctrl+M",       16, 185, 129, IC_BOLT);
    set_btn(1, 13, "Zoom Timeline", "Ctrl++",       59, 130, 246, IC_VOL_UP);
    set_btn(1, 14, "Dezoom",        "Ctrl+-",       59, 130, 246, IC_VOL_DN);

    /* Page 2: Dev & Laragon */
    snprintf(pages[2].name, sizeof pages[2].name, "Dev & Laragon");
    set_btn(2, 0,  "Laragon",       "Serveur Web",  14, 165, 233, IC_SERVER);
    set_btn(2, 1,  "Localhost",     "http://local", 16, 185, 129, IC_WEB);
    set_btn(2, 2,  "phpMyAdmin",    "Base MySQL",  245, 158,  11, IC_SERVER);
    set_btn(2, 3,  "Terminal",      "PowerShell",  139,  92, 246, IC_TERM);
    set_btn(2, 4,  "VS Code",       "Editeur",      59, 130, 246, IC_TERM);
    set_btn(2, 5,  "GitHub Repo",   "wup-homebrew", 99, 102, 241, IC_WEB);
    set_btn(2, 6,  "Site WUP",      "freelance",    20, 184, 166, IC_WEB);
    set_btn(2, 7,  "Gestion Tache", "Ctrl+Maj+Esc",239,  68,  68, IC_GEAR);
    set_btn(2, 8,  "Bloc-notes",    "notepad.exe", 148, 163, 184, IC_FOLDER);
    set_btn(2, 9,  "Dossier WUP",   "D:\\www",     245, 158,  11, IC_FOLDER);
    set_btn(2, 10, "Enregistrer",   "Ctrl+S",       16, 185, 129, IC_BOLT);
    set_btn(2, 11, "Tout Sauv.",    "Ctrl+Maj+S",   16, 185, 129, IC_BOLT);
    set_btn(2, 12, "Commenter",     "Ctrl+/",      168,  85, 247, IC_TERM);
    set_btn(2, 13, "Formater",      "Alt+Maj+F",    14, 165, 233, IC_STAR);
    set_btn(2, 14, "Build Projet",  "Ctrl+Maj+B",  236,  72, 153, IC_BOLT);

    /* Page 3: Windows & Apps */
    snprintf(pages[3].name, sizeof pages[3].name, "Windows & Apps");
    set_btn(3, 0,  "Navigateur",    "Web",          14, 165, 233, IC_WEB);
    set_btn(3, 1,  "Bureau",        "Win+D",        59, 130, 246, IC_SCREEN);
    set_btn(3, 2,  "Fenetre Suiv.", "Alt+Tab",     139,  92, 246, IC_NEXT);
    set_btn(3, 3,  "Fermer App",    "Alt+F4",      239,  68,  68, IC_POWER);
    set_btn(3, 4,  "Plein Ecran",   "F11",          16, 185, 129, IC_SCREEN);
    set_btn(3, 5,  "Emojis",        "Win+.",       245, 158,  11, IC_STAR);
    set_btn(3, 6,  "Presse-Papier", "Win+V",        20, 184, 166, IC_FOLDER);
    set_btn(3, 7,  "Parametres",    "Win+I",        99, 102, 241, IC_GEAR);
    set_btn(3, 8,  "Recherche",     "Win+S",        14, 165, 233, IC_BOLT);
    set_btn(3, 9,  "Verrouiller",   "Win+L",       239,  68,  68, IC_LOCK);
    set_btn(3, 10, "Ecran Gauche",  "Win+Gauche",   59, 130, 246, IC_PREV);
    set_btn(3, 11, "Ecran Droite",  "Win+Droite",   59, 130, 246, IC_NEXT);
    set_btn(3, 12, "Maximiser",     "Win+Haut",     16, 185, 129, IC_VOL_UP);
    set_btn(3, 13, "Minimiser",     "Win+Bas",     245, 158,  11, IC_VOL_DN);
    set_btn(3, 14, "Console Web",   "WUP Menu",    168,  85, 247, IC_SERVER);
}

/* ===================== Persistent Config ===================== */
static void cfg_load(void) {
    if (!wup_fs_ok()) return;
    char buf[96];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int t = 0, hap = 1, sx = 1;
    char ip[24] = "";
    int r = sscanf(buf, "%d %d %d %23s", &t, &hap, &sx, ip);
    if (r >= 1 && t >= 0 && t < 3) theme_idx = t;
    if (r >= 2) haptic_on = hap ? 1 : 0;
    if (r >= 3) sfx_on = sx ? 1 : 0;
    if (r >= 4 && strcmp(ip, "-") != 0) snprintf(manual_ip, sizeof manual_ip, "%s", ip);
}

static void cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/streamdeck");
    char buf[96];
    int n = snprintf(buf, sizeof buf, "%d %d %d %s\n",
                     theme_idx, haptic_on, sfx_on, manual_ip[0] ? manual_ip : "-");
    if (n > 0) fs_write(CFG_PATH, buf, (uint32_t)n);
}

/* ===================== Sound & Helpers ===================== */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void play_click(void) { if (sfx_on) sfx_tone(820, 1080, 14, 95, 0); }
static void play_ack(int ok) {
    if (!sfx_on) return;
    if (ok) { const int f[2] = { 740, 1110 }; sfx_arp(f, 2, 26, 110, 0); }
    else sfx_tone(300, 200, 60, 115, 1);
}

static void draw_btn_ui(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int act) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, act ? 2 : 1, act ? TH.accent : gfx_mix(bg, TH.txt, 46));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_trunc_c(const font_t *f, int cx, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text_c(f, cx, y, s, c); return; }
    char buf[48];
    int n = (int)strlen(s);
    if (n > 44) n = 44;
    memcpy(buf, s, (size_t)n); buf[n] = 0;
    while (n > 3) {
        buf[n] = 0; buf[n - 1] = '.'; buf[n - 2] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text_c(f, cx, y, buf, c);
}

/* ===================== Networking (UDP 28825) ===================== */
static void net_setup(void) {
    if (wup_net_init() != 0) return;
    net_ok = 1;
    uint32_t ip = wup_net_ip();
    if (ip) {
        snprintf(pad_ip_str, sizeof pad_ip_str, "%u.%u.%u.%u",
                 (unsigned)(ip & 255), (unsigned)((ip >> 8) & 255),
                 (unsigned)((ip >> 16) & 255), (unsigned)((ip >> 24) & 255));
    }
    udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_fd >= 0) {
        int yes = 1;
        setsockopt(udp_fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
        setsockopt(udp_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_port = htons(WUPD_PORT);
        sa.sin_addr.s_addr = INADDR_ANY;
        bind(udp_fd, (struct sockaddr *)&sa, sizeof sa);
    }
}

static void net_send_raw(const void *data, int len) {
    if (udp_fd < 0 || !net_ok) return;
    if (pc_live) {
        sendto(udp_fd, data, (size_t)len, 0, (struct sockaddr *)&pc_addr, sizeof pc_addr);
        return;
    }
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(WUPD_PORT);
    if (manual_ip[0] && inet_aton(manual_ip, &dst.sin_addr)) {
        sendto(udp_fd, data, (size_t)len, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    uint32_t ip = wup_net_ip();
    if (ip) {
        dst.sin_addr.s_addr = (ip & 0x00FFFFFFu) | 0xFF000000u;
        sendto(udp_fd, data, (size_t)len, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    dst.sin_addr.s_addr = 0xFFFFFFFFu;
    sendto(udp_fd, data, (size_t)len, 0, (struct sockaddr *)&dst, sizeof dst);
}

static void net_send_hello(void) {
    static const char hello[] = "WUPD_HELLO";
    if (udp_fd < 0 || !net_ok) return;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(WUPD_PORT);
    if (pc_live) {
        sendto(udp_fd, hello, sizeof(hello) - 1, 0, (struct sockaddr *)&pc_addr, sizeof pc_addr);
    }
    if (manual_ip[0] && inet_aton(manual_ip, &dst.sin_addr)) {
        sendto(udp_fd, hello, sizeof(hello) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    uint32_t ip = wup_net_ip();
    if (ip) {
        dst.sin_addr.s_addr = (ip & 0x00FFFFFFu) | 0xFF000000u;
        sendto(udp_fd, hello, sizeof(hello) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    dst.sin_addr.s_addr = 0xFFFFFFFFu;
    sendto(udp_fd, hello, sizeof(hello) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
}

static void send_press(int page, int btn, uint32_t now_ms) {
    wupd_press_t p;
    p.magic = WUPD_MAGIC;
    p.type = 1;
    p.page = (uint8_t)page;
    p.btn_idx = (uint8_t)btn;
    p.param = 0;
    p.seq = tx_seq++;
    net_send_raw(&p, (int)sizeof p);

    flash_btn = btn;
    flash_until_ms = now_ms + 220u;
    wupd_btn_t *b = &pages[page].btns[btn];
    flash_col = RGB(b->r, b->g, b->b);

    play_click();
    if (haptic_on) { wup_rumble(1); rumble_until_ms = now_ms + 32u; }
    if (!pc_live) {
        snprintf(status_msg, sizeof status_msg, "[Apercu] %s (%s) — lancez WUP Stream Deck Pro.exe",
                 b->label, b->sub);
        status_col = TH.warn;
        status_until_ms = now_ms + 3000u;
    } else {
        snprintf(status_msg, sizeof status_msg, "Envoi -> %s...", b->label);
        status_col = TH.accent;
        status_until_ms = now_ms + 2000u;
    }
}

static void send_vol_step(int delta, uint32_t now_ms) {
    wupd_press_t p;
    p.magic = WUPD_MAGIC;
    p.type = 3;
    p.page = (uint8_t)cur_page;
    p.btn_idx = 0;
    p.param = (int8_t)delta;
    p.seq = tx_seq++;
    net_send_raw(&p, (int)sizeof p);
    play_click();
    if (!pc_live) {
        int v = (int)pc_vol + delta * 5;
        if (v < 0) v = 0; if (v > 100) v = 100;
        pc_vol = (uint8_t)v;
    }
    snprintf(status_msg, sizeof status_msg, "Volume PC %s", delta > 0 ? "+" : "-");
    status_col = TH.accent;
    status_until_ms = now_ms + 1600u;
}

static int net_poll_rx(uint32_t now_ms) {
    if (udp_fd < 0) return 0;
    int got = 0;
    uint8_t buf[1024];
    for (int k = 0; k < 8; k++) {
        struct pollfd pfd = { .fd = udp_fd, .events = POLLIN, .revents = 0 };
        if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & POLLIN)) break;
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        int n = recvfrom(udp_fd, buf, sizeof buf, 0, (struct sockaddr *)&from, &flen);
        if (n < 8) continue;
        uint32_t magic;
        memcpy(&magic, buf, 4);
        if (magic != WUPD_MAGIC) continue;

        uint8_t type = buf[4];
        if (type == 1 && n >= (int)sizeof(wupd_sync_t)) {
            wupd_sync_t sync;
            memcpy(&sync, buf, sizeof sync);
            if (sync.page_idx < DECK_PAGES) {
                sync.host_name[23] = 0;
                sync.page_name[19] = 0;
                snprintf(pc_host, sizeof pc_host, "%s", sync.host_name);
                snprintf(pages[sync.page_idx].name, sizeof pages[0].name, "%s", sync.page_name);
                for (int i = 0; i < DECK_BTNS; i++) {
                    sync.btns[i].label[17] = 0;
                    sync.btns[i].sub[17] = 0;
                    pages[sync.page_idx].btns[i] = sync.btns[i];
                }
                pc_vol = sync.vol_pct <= 100 ? sync.vol_pct : 100;
                pc_muted = sync.muted ? 1 : 0;
                pc_addr = from;
                pc_addr.sin_port = htons(WUPD_PORT);
                uint32_t fip = from.sin_addr.s_addr;
                snprintf(pc_ip_str, sizeof pc_ip_str, "%u.%u.%u.%u",
                         (unsigned)(fip & 255), (unsigned)((fip >> 8) & 255),
                         (unsigned)((fip >> 16) & 255), (unsigned)((fip >> 24) & 255));
                pc_live = 1;
                last_rx_ms = now_ms;
                got = 1;
            }
        } else if (type == 2 && n >= (int)sizeof(wupd_ack_t)) {
            wupd_ack_t ack;
            memcpy(&ack, buf, sizeof ack);
            ack.status[39] = 0;
            snprintf(status_msg, sizeof status_msg, "%s", ack.status[0] ? ack.status : (ack.ok ? "OK" : "Erreur"));
            status_col = ack.ok ? TH.ok : TH.err;
            status_until_ms = now_ms + 2600u;
            if (ack.btn_idx < DECK_BTNS) {
                flash_btn = ack.btn_idx;
                flash_col = ack.ok ? TH.ok : TH.err;
                flash_until_ms = now_ms + 260u;
            }
            wup_home_led(ack.ok ? 75 : 100);
            led_until_ms = now_ms + 240u;
            play_ack(ack.ok);
            last_rx_ms = now_ms;
            got = 1;
        }
    }
    if (pc_live && now_ms - last_rx_ms > 8000u) {
        pc_live = 0;
        got = 1;
    }
    return got;
}

/* ===================== Vector Icon Renderer (20 Crisp Icons) ===================== */
static void draw_deck_icon(int cx, int cy, uint8_t icon, px_t c) {
    switch (icon) {
    case IC_PLAY: {
        int pts[6] = { (cx - 9) * 16, (cy - 12) * 16, (cx - 9) * 16, (cy + 12) * 16, (cx + 12) * 16, cy * 16 };
        gfx_poly(0, 0, pts, 3, c);
        break;
    }
    case IC_NEXT: {
        int pts[6] = { (cx - 12) * 16, (cy - 10) * 16, (cx - 12) * 16, (cy + 10) * 16, (cx + 4) * 16, cy * 16 };
        gfx_poly(0, 0, pts, 3, c);
        gfx_rrect(cx + 6, cy - 10, 5, 20, 2, c, 256);
        break;
    }
    case IC_PREV: {
        int pts[6] = { (cx + 12) * 16, (cy - 10) * 16, (cx + 12) * 16, (cy + 10) * 16, (cx - 4) * 16, cy * 16 };
        gfx_poly(0, 0, pts, 3, c);
        gfx_rrect(cx - 11, cy - 10, 5, 20, 2, c, 256);
        break;
    }
    case IC_VOL_UP:
    case IC_VOL_DN:
    case IC_MUTE: {
        gfx_rrect(cx - 14, cy - 5, 7, 10, 2, c, 256);
        int pts[8] = { (cx - 7) * 16, (cy - 5) * 16, (cx + 1) * 16, (cy - 12) * 16,
                       (cx + 1) * 16, (cy + 12) * 16, (cx - 7) * 16, (cy + 5) * 16 };
        gfx_poly(0, 0, pts, 4, c);
        if (icon == IC_VOL_UP) {
            gfx_fill(cx + 6, cy - 1, 10, 3, c);
            gfx_fill(cx + 10, cy - 5, 3, 11, c);
        } else if (icon == IC_VOL_DN) {
            gfx_fill(cx + 6, cy - 1, 10, 3, c);
        } else {
            d2_line(cx + 5, cy - 6, cx + 14, cy + 6, 1, c, 256);
            d2_line(cx + 14, cy - 6, cx + 5, cy + 6, 1, c, 256);
        }
        break;
    }
    case IC_MIC:
        gfx_rrect(cx - 5, cy - 14, 10, 15, 5, c, 256);
        gfx_fill(cx - 9, cy - 2, 2, 6, c);
        gfx_fill(cx + 7, cy - 2, 2, 6, c);
        gfx_rrect(cx - 9, cy + 3, 18, 3, 2, c, 256);
        gfx_fill(cx - 1, cy + 6, 3, 7, c);
        gfx_fill(cx - 7, cy + 12, 15, 2, c);
        break;
    case IC_REC:
        d2_ring(cx, cy, 13, 2, c, 256);
        d2_disc(cx, cy, 8, c, 256);
        break;
    case IC_OBS:
        d2_ring(cx, cy, 13, 2, c, 256);
        d2_disc(cx, cy - 6, 4, c, 256);
        d2_disc(cx - 5, cy + 4, 4, c, 256);
        d2_disc(cx + 5, cy + 4, 4, c, 256);
        break;
    case IC_WEB:
        d2_ring(cx, cy, 13, 2, c, 256);
        gfx_fill(cx - 12, cy - 1, 25, 2, c);
        gfx_fill(cx - 1, cy - 12, 2, 25, c);
        d2_ring(cx, cy, 7, 1, c, 210);
        break;
    case IC_TERM:
        gfx_rrect_outline(cx - 14, cy - 11, 28, 22, 4, 2, c);
        d2_line(cx - 9, cy - 4, cx - 3, cy + 1, 1, c, 256);
        d2_line(cx - 3, cy + 1, cx - 9, cy + 6, 1, c, 256);
        gfx_fill(cx + 1, cy + 4, 8, 2, c);
        break;
    case IC_FOLDER:
        gfx_rrect(cx - 14, cy - 11, 12, 5, 2, c, 256);
        gfx_rrect_outline(cx - 14, cy - 7, 28, 19, 4, 2, c);
        break;
    case IC_GEAR:
        d2_ring(cx, cy, 10, 3, c, 256);
        d2_disc(cx, cy, 4, c, 256);
        gfx_fill(cx - 2, cy - 14, 4, 5, c); gfx_fill(cx - 2, cy + 9, 4, 5, c);
        gfx_fill(cx - 14, cy - 2, 5, 4, c); gfx_fill(cx + 9, cy - 2, 5, 4, c);
        break;
    case IC_BOLT: {
        int pts[12] = { (cx + 2)*16, (cy - 14)*16, (cx - 10)*16, (cy + 1)*16, (cx - 1)*16, (cy + 1)*16,
                        (cx - 3)*16, (cy + 14)*16, (cx + 10)*16, (cy - 1)*16, (cx + 1)*16, (cy - 1)*16 };
        gfx_poly(0, 0, pts, 6, c);
        break;
    }
    case IC_LOCK:
        d2_ring(cx, cy - 5, 7, 2, c, 256);
        gfx_rrect(cx - 10, cy - 2, 20, 15, 4, c, 256);
        d2_disc(cx, cy + 5, 2, TH.bg, 256);
        break;
    case IC_POWER:
        d2_ring(cx, cy + 1, 11, 2, c, 256);
        gfx_fill(cx - 2, cy - 13, 4, 13, c);
        break;
    case IC_SCREEN:
        gfx_rrect_outline(cx - 15, cy - 11, 30, 19, 4, 2, c);
        gfx_fill(cx - 2, cy + 8, 4, 4, c);
        gfx_fill(cx - 8, cy + 12, 16, 2, c);
        break;
    case IC_CUT:
        d2_ring(cx - 7, cy + 6, 5, 2, c, 256);
        d2_ring(cx + 7, cy + 6, 5, 2, c, 256);
        d2_line(cx - 5, cy + 2, cx + 8, cy - 12, 1, c, 256);
        d2_line(cx + 5, cy + 2, cx - 8, cy - 12, 1, c, 256);
        break;
    case IC_SERVER:
        gfx_rrect_outline(cx - 14, cy - 12, 28, 10, 3, 2, c);
        gfx_rrect_outline(cx - 14, cy + 2, 28, 10, 3, 2, c);
        d2_disc(cx + 8, cy - 7, 2, c, 256);
        d2_disc(cx + 8, cy + 7, 2, c, 256);
        break;
    default: /* IC_STAR */
        d2_line(cx, cy - 12, cx, cy + 12, 1, c, 256);
        d2_line(cx - 11, cy, cx + 11, cy, 1, c, 256);
        d2_line(cx - 8, cy - 8, cx + 8, cy + 8, 1, c, 256);
        d2_line(cx + 8, cy - 8, cx - 8, cy + 8, 1, c, 256);
        d2_disc(cx, cy, 4, c, 256);
        break;
    }
}

/* ===================== Drawing: Header, 5x3 Deck Grid, Footer ===================== */
static void draw_header(void) {
    gfx_fill(0, 0, GFX_W, 52, TH.panel);
    gfx_fill(0, 51, GFX_W, 1, TH.bdr);

    /* Left mini 3x3 Stream Deck emblem */
    gfx_rrect(12, 8, 36, 36, 9, TH.card2, 256);
    gfx_rrect_outline(12, 8, 36, 36, 9, 1, TH.accent);
    static const px_t mini_c[4] = { RGB(14,165,233), RGB(168,85,247), RGB(16,185,129), RGB(245,158,11) };
    for (int i = 0; i < 4; i++)
        gfx_rrect(18 + (i & 1) * 13, 14 + (i >> 1) * 13, 10, 10, 2, mini_c[i], 256);

    gfx_text(&font_body, 56, 32, "Stream Deck", TH.txt);

    /* 4 Page selector pills */
    for (int i = 0; i < DECK_PAGES; i++) {
        int bx = 186 + i * 124;
        int act = (cur_page == i);
        char plbl[24];
        snprintf(plbl, sizeof plbl, "%d %s", i + 1, pages[i].name);
        gfx_rrect(bx, 8, 118, 36, 8, act ? TH.accent : TH.card, 256);
        gfx_rrect_outline(bx, 8, 118, 36, 8, act ? 2 : 1, act ? RGB(255, 255, 255) : TH.bdr);
        draw_trunc_c(&font_small, bx + 59, 31, 108, plbl, act ? RGB(255, 255, 255) : TH.sub);
    }

    /* Live Volume pill */
    char vstr[16];
    snprintf(vstr, sizeof vstr, pc_muted ? "MUET" : "Vol %u%%", (unsigned)pc_vol);
    px_t vc = pc_muted ? TH.err : TH.warn;
    gfx_rrect(688, 11, 66, 30, 7, TH.card, 256);
    gfx_rrect_outline(688, 11, 66, 30, 7, 1, vc);
    gfx_text_c(&font_small, 721, 30, vstr, vc);

    /* PC Link pill */
    px_t lc = pc_live ? TH.ok : TH.warn;
    gfx_rrect(760, 11, 46, 30, 7, gfx_mix(TH.bg, lc, 48), 256);
    gfx_rrect_outline(760, 11, 46, 30, 7, 1, lc);
    gfx_text_c(&font_small, 783, 30, pc_live ? "PC" : "DEMO", lc);

    /* Config button */
    draw_btn_ui(812, 11, 32, 30, "*", TH.card2, TH.txt, cfg_open);
}

static void draw_deck_grid(uint32_t now_ms) {
    for (int i = 0; i < DECK_BTNS; i++) {
        int col = i % 5;
        int row = i / 5;
        int x = 17 + col * 166;
        int y = 62 + row * 126;
        int w = 156, h = 118;

        const wupd_btn_t *b = &pages[cur_page].btns[i];
        px_t kc = RGB(b->r, b->g, b->b);
        int is_flashing = (flash_btn == i && now_ms < flash_until_ms);
        int is_sel = (show_cursor && sel_btn == i);

        px_t fill_c = is_flashing ? gfx_mix(TH.card, flash_col, 145)
                                  : gfx_mix(TH.card, kc, theme_idx == 1 ? 24 : 38);
        int oy = is_flashing ? 2 : 0;

        /* Subtle drop shadow */
        if (!is_flashing) gfx_rrect(x + 2, y + 4, w, h, 14, RGB(0, 0, 0), theme_idx == 1 ? 26 : 80);

        /* Key body */
        gfx_rrect(x, y + oy, w, h, 14, fill_c, 256);
        /* Top subtle sheen bar */
        gfx_rrect(x + 6, y + oy + 4, w - 12, 16, 8, RGB(255, 255, 255), theme_idx == 1 ? 60 : 18);
        /* Colored top accent pill */
        gfx_rrect(x + 48, y + oy + 6, 60, 4, 2, kc, 256);
        /* Crisp border */
        gfx_rrect_outline(x, y + oy, w, h, 14, (is_flashing || is_sel || (b->state & 1)) ? 2 : 1,
                          is_flashing ? RGB(255, 255, 255) : (is_sel ? TH.txt : kc));

        /* Icon circle badge */
        int icx = x + w / 2, icy = y + oy + 42;
        d2_disc(icx, icy, 22, gfx_mix(TH.bg, kc, 45), 256);
        draw_deck_icon(icx, icy, b->icon, is_flashing ? RGB(255, 255, 255) : kc);

        /* Label & Sub-label */
        draw_trunc_c(&font_small, x + w / 2, y + oy + 84, w - 16, b->label, TH.txt);
        draw_trunc_c(&font_small, x + w / 2, y + oy + 104, w - 16, b->sub, TH.sub);
    }
}

static void draw_footer(uint32_t now_ms) {
    gfx_fill(0, GFX_H - 30, GFX_W, 30, TH.panel);
    gfx_fill(0, GFX_H - 30, GFX_W, 1, TH.bdr);

    if (now_ms < status_until_ms && status_msg[0]) {
        gfx_text(&font_small, 14, GFX_H - 10, status_msg, status_col);
    } else if (pc_live) {
        char info[80];
        snprintf(info, sizeof info, "Connecte : %s (%s)  |  Page %d/4 : %s",
                 pc_host, pc_ip_str, cur_page + 1, pages[cur_page].name);
        gfx_text(&font_small, 14, GFX_H - 10, info, TH.ok);
    } else {
        char info[96];
        snprintf(info, sizeof info, "GamePad %s  |  Lancez WUP Stream Deck Pro.exe (UDP 28825)", pad_ip_str);
        gfx_text(&font_small, 14, GFX_H - 10, info, TH.sub);
    }

    const char *hints = "L/R Page | ZL/ZR Vol | X Cfg | Y Thm";
    int hw = gfx_text_w(&font_small, hints);
    gfx_text(&font_small, GFX_W - hw - 14, GFX_H - 10, hints, TH.sub);
}

/* ===================== Config & Manual IP Modal ===================== */
static void draw_cfg_modal(void) {
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 175);
    int mx = 97, my = 56, mw = 660, mh = 368;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, TH.accent);

    gfx_text(&font_body, mx + 24, my + 34, "Configuration WUP Stream Deck Pro", TH.accent);
    draw_btn_ui(mx + mw - 122, my + 12, 102, 34, "Fermer (B)", TH.card2, TH.txt, 0);

    /* Left side: Settings */
    gfx_text(&font_small, mx + 24, my + 74, "Theme d'affichage :", TH.sub);
    for (int i = 0; i < 3; i++) {
        draw_btn_ui(mx + 24 + i * 96, my + 84, 88, 36, THEMES[i].name,
                    theme_idx == i ? TH.accent : TH.card,
                    theme_idx == i ? RGB(255, 255, 255) : TH.sub, theme_idx == i);
    }

    gfx_text(&font_small, mx + 24, my + 146, "Retours materiels :", TH.sub);
    draw_btn_ui(mx + 24,  my + 156, 136, 38, haptic_on ? "Haptique: ON" : "Haptique: OFF",
                haptic_on ? TH.ok : TH.card, haptic_on ? RGB(255,255,255) : TH.sub, haptic_on);
    draw_btn_ui(mx + 170, my + 156, 136, 38, sfx_on ? "Sons SFX: ON" : "Sons SFX: OFF",
                sfx_on ? TH.ok : TH.card, sfx_on ? RGB(255,255,255) : TH.sub, sfx_on);

    gfx_text(&font_small, mx + 24, my + 220, "Luminosite ecran GamePad :", TH.sub);
    char bls[24]; snprintf(bls, sizeof bls, "%d%%", bl_pct);
    draw_btn_ui(mx + 24,  my + 230, 80, 38, "-10%", TH.card2, TH.txt, 0);
    gfx_rrect(mx + 112, my + 230, 100, 38, 8, TH.bg, 256);
    gfx_text_c(&font_body, mx + 162, my + 255, bls, TH.txt);
    draw_btn_ui(mx + 220, my + 230, 80, 38, "+10%", TH.card2, TH.txt, 0);

    /* Network info box */
    gfx_rrect(mx + 24, my + 284, 286, 66, 10, TH.card, 256);
    char n1[48], n2[48];
    snprintf(n1, sizeof n1, "IP GamePad : %s", pad_ip_str);
    snprintf(n2, sizeof n2, "PC : %s (UDP %d)", pc_live ? pc_ip_str : "Auto-Decouverte", WUPD_PORT);
    gfx_text(&font_small, mx + 36, my + 310, n1, TH.txt);
    gfx_text(&font_small, mx + 36, my + 334, n2, pc_live ? TH.ok : TH.sub);

    /* Right side: Manual PC IP Keypad */
    int rx = mx + 340;
    gfx_text(&font_small, rx, my + 74, "IP PC manuelle (optionnel si broadcast bloque) :", TH.sub);
    gfx_rrect(rx, my + 84, 296, 36, 8, TH.bg, 256);
    gfx_rrect_outline(rx, my + 84, 296, 36, 8, 1, TH.accent);
    char ipd[32]; snprintf(ipd, sizeof ipd, "%s_", ip_edit);
    gfx_text(&font_body, rx + 12, my + 109, ipd, TH.txt);

    const char *keys[12] = { "1","2","3", "4","5","6", "7","8","9", ".","0","<-" };
    for (int i = 0; i < 12; i++) {
        int kx = rx + (i % 3) * 100;
        int ky = my + 130 + (i / 3) * 44;
        draw_btn_ui(kx, ky, 92, 38, keys[i], TH.card, TH.txt, 0);
    }
    draw_btn_ui(rx,       my + 310, 140, 40, "Auto (Vider)", TH.card2, TH.warn, 0);
    draw_btn_ui(rx + 150, my + 310, 146, 40, "Appliquer IP", TH.ok, RGB(255, 255, 255), 1);
}

static void handle_cfg_input(unsigned p, int clicked, int tx, int ty, uint32_t now_ms) {
    int mx = 97, my = 56, mw = 660;
    if (p & (WUP_B | WUP_X)) { cfg_open = 0; play_click(); return; }
    if (!clicked) return;

    if (in_r(tx, ty, mx + mw - 122, my + 12, 102, 34)) { cfg_open = 0; play_click(); return; }
    for (int i = 0; i < 3; i++) {
        if (in_r(tx, ty, mx + 24 + i * 96, my + 84, 88, 36)) { theme_idx = i; cfg_save(); play_click(); return; }
    }
    if (in_r(tx, ty, mx + 24, my + 156, 136, 38)) { haptic_on = !haptic_on; cfg_save(); play_click(); return; }
    if (in_r(tx, ty, mx + 170, my + 156, 136, 38)) { sfx_on = !sfx_on; cfg_save(); play_click(); return; }
    if (in_r(tx, ty, mx + 24, my + 230, 80, 38)) {
        bl_pct = bl_pct > 20 ? bl_pct - 10 : 10; wup_backlight(bl_pct); play_click(); return;
    }
    if (in_r(tx, ty, mx + 220, my + 230, 80, 38)) {
        bl_pct = bl_pct < 100 ? bl_pct + 10 : 100; wup_backlight(bl_pct); play_click(); return;
    }

    int rx = mx + 340;
    const char *keys[12] = { "1","2","3", "4","5","6", "7","8","9", ".","0","<-" };
    for (int i = 0; i < 12; i++) {
        int kx = rx + (i % 3) * 100;
        int ky = my + 130 + (i / 3) * 44;
        if (in_r(tx, ty, kx, ky, 92, 38)) {
            int len = (int)strlen(ip_edit);
            if (i == 11) { if (len > 0) ip_edit[len - 1] = 0; }
            else if (len < 15) { ip_edit[len] = keys[i][0]; ip_edit[len + 1] = 0; }
            play_click(); return;
        }
    }
    if (in_r(tx, ty, rx, my + 310, 140, 40)) {
        ip_edit[0] = 0; manual_ip[0] = 0; pc_live = 0; cfg_save(); net_send_hello();
        snprintf(status_msg, sizeof status_msg, "Mode decouverte auto active");
        status_col = TH.accent; status_until_ms = now_ms + 2200u; play_click();
    } else if (in_r(tx, ty, rx + 150, my + 310, 146, 40)) {
        snprintf(manual_ip, sizeof manual_ip, "%s", ip_edit);
        pc_live = 0; cfg_save(); net_send_hello();
        snprintf(status_msg, sizeof status_msg, "Connexion vers %s...", manual_ip[0] ? manual_ip : "Auto");
        status_col = TH.ok; status_until_ms = now_ms + 2400u; play_click();
        cfg_open = 0;
    }
}

/* ===================== Main Loop ===================== */
int main(void) {
    wup_screen();
    sfx_init();
    init_default_pages();

    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET)) {
        theme_idx = (ho->ui & WUP_UI_DARK) ? 0 : 1;
    }
    cfg_load();
    bl_pct = wup_backlight_level();
    if (bl_pct < 20) bl_pct = 80;

    net_setup();
    net_send_hello();

    uint32_t start_us = wup_us();
    uint32_t last_draw_ms = 0;
    int was_touch = 0, dirty = 1;
    status_col = TH.sub;

    for (;;) {
        uint32_t up_ms = (wup_us() - start_us) / 1000u;

        if (led_until_ms && up_ms >= led_until_ms) { wup_home_led(0); led_until_ms = 0; }
        if (rumble_until_ms && up_ms >= rumble_until_ms) { wup_rumble(0); rumble_until_ms = 0; }
        if (flash_btn >= 0 && up_ms >= flash_until_ms) { flash_btn = -1; dirty = 1; }
        if (status_until_ms && up_ms >= status_until_ms) { status_until_ms = 0; dirty = 1; }

        if (net_poll_rx(up_ms)) dirty = 1;
        if (net_ok && (up_ms - last_hello_ms >= (pc_live ? 2500u : 1200u))) {
            last_hello_ms = up_ms;
            net_send_hello();
        }

        unsigned p = wup_repeat();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;

        if (cfg_open) {
            if (p || clicked) { handle_cfg_input(p, clicked, tx, ty, up_ms); dirty = 1; }
        } else {
            if (p || clicked) dirty = 1;

            if (p & WUP_L) { cur_page = (cur_page + DECK_PAGES - 1) % DECK_PAGES; play_click(); }
            if (p & WUP_R) { cur_page = (cur_page + 1) % DECK_PAGES; play_click(); }
            if (p & WUP_ZL) send_vol_step(-1, up_ms);
            if (p & WUP_ZR) send_vol_step(1, up_ms);
            if (p & WUP_Y) { theme_idx = (theme_idx + 1) % 3; cfg_save(); play_click(); }
            if (p & WUP_X) { cfg_open = 1; snprintf(ip_edit, sizeof ip_edit, "%s", manual_ip); play_click(); }

            if (p & (WUP_LEFT | WUP_RIGHT | WUP_UP | WUP_DOWN)) {
                show_cursor = 1;
                int c = sel_btn % 5, r = sel_btn / 5;
                if (p & WUP_LEFT)  c = (c + 4) % 5;
                if (p & WUP_RIGHT) c = (c + 1) % 5;
                if (p & WUP_UP)    r = (r + 2) % 3;
                if (p & WUP_DOWN)  r = (r + 1) % 3;
                sel_btn = r * 5 + c;
                play_click();
            }
            if (p & WUP_A) { show_cursor = 1; send_press(cur_page, sel_btn, up_ms); }

            if (clicked) {
                show_cursor = 0;
                /* Header page pills */
                for (int i = 0; i < DECK_PAGES; i++) {
                    if (in_r(tx, ty, 186 + i * 124, 8, 118, 36)) { cur_page = i; play_click(); }
                }
                if (in_r(tx, ty, 812, 11, 32, 30)) {
                    cfg_open = 1; snprintf(ip_edit, sizeof ip_edit, "%s", manual_ip); play_click();
                }
                /* 5x3 Macro Keys */
                for (int i = 0; i < DECK_BTNS; i++) {
                    int x = 17 + (i % 5) * 166;
                    int y = 62 + (i / 5) * 126;
                    if (in_r(tx, ty, x, y, 156, 118)) {
                        sel_btn = i;
                        send_press(cur_page, i, up_ms);
                        break;
                    }
                }
            }
        }

        if (dirty || up_ms - last_draw_ms >= 250u) {
            last_draw_ms = up_ms;
            dirty = 0;
            gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
            draw_header();
            draw_deck_grid(up_ms);
            draw_footer(up_ms);
            if (cfg_open) draw_cfg_modal();
            gfx_present_all();
        }
        wup_sleep(16);
    }

    if (udp_fd >= 0) close(udp_fd);
    wup_rumble(0);
    wup_home_led(0);
    sfx_close();
    return 0;
}
