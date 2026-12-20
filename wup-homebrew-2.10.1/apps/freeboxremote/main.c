/* TV Remote Free v2.0.0 — Telecommande Wi-Fi native Freebox Delta / Devialet & Revolution
 * pour Wii U GamePad (wup-homebrew).
 *
 * Modes supportes :
 *   1. Mode Natif HID (defaut — Delta / Devialet & Revolution) :
 *      - Decouverte automatique mDNS (_hid._udp.local) de l'IP & port UDP du Freebox Player
 *      - Protocole officiel Freebox RUDP + FOILS HID (zero code, zero appairage, zero HTTP 403, < 2 ms !)
 *      - Keep-alive PING automatique & reconnexion transparente
 *   2. Mode HTTP (V5 / HD / Revolution) :
 *      - http://hd1.freebox.fr/pub/remote_control?code=XXXXXXXX&key=<touche>
 *
 * Plus : boutons physiques GamePad, Appui Long, 16 Chaines Favorites TNT editables, Combo TV Infrarouge, 3 themes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <arpa/inet.h>
#include <netdb.h>
#include "wup.h"
#include "wup_hw.h"
#include "fs.h"
#include "littlefs/lfs.h"
#include "tv_ir.h"
#include "fbx_hid.h"

WUP_APP("TV Remote Free");

typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t  u8;

/* ============================================================================
 * Horloge 32 bits (ms) + Retour audio 48 kHz + Vibration non bloquante
 * ============================================================================ */
#define CLOCK (*(volatile u32 *)0xf0000408u) /* ~997.3 kHz */

static u32 last_clk, clk_ms_acc, clk_rem;
static u32 clock_ms(void) {
    unsigned irq = wup_irq_off();
    u32 now = CLOCK, d = now - last_clk;
    last_clk = now;
    clk_rem += d;
    clk_ms_acc += clk_rem / 997u;
    clk_rem %= 997u;
    u32 r = clk_ms_acc;
    wup_irq_restore(irq);
    return r;
}

static u32 haptic_until = 0;
static int haptic_on = 0;
static void play_click(int hi) {
    static int16_t buf[384];
    int step = hi ? 6400 : 4800;
    for (int i = 0; i < 192; i++) {
        int env = (192 - i) * 14;
        int16_t s = (int16_t)(((i * step) & 32768) ? env : -env);
        buf[i * 2] = s;
        buf[i * 2 + 1] = s;
    }
    if (wup_audio_room() >= 192) wup_audio_queue(buf, 192);
}

static void feedback(u32 now, int ms, int hi) {
    play_click(hi);
    wup_rumble(1);
    haptic_on = 1;
    haptic_until = now + (u32)ms;
}

/* ============================================================================
 * Themes (Sombre Free / Clair / Nuit OLED)
 * ============================================================================ */
typedef struct {
    const char *name;
    rgb24_t bg_top, bg_bot;
    px_t hdr_bg, card_bg, card_bdr;
    px_t btn_bg, btn_bdr, btn_hi;
    px_t txt, txt_dim, accent, ok, warn, err;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre", C24(14, 14, 20), C24(24, 16, 22),
      RGB(20, 18, 26), RGB(26, 26, 36), RGB(58, 52, 68),
      RGB(34, 34, 48), RGB(74, 68, 86), RGB(205, 30, 37),
      RGB(244, 246, 252), RGB(160, 166, 184), RGB(238, 46, 56),
      RGB(30, 198, 128), RGB(242, 164, 24), RGB(235, 58, 66) },
    { "Clair", C24(244, 245, 249), C24(230, 232, 239),
      RGB(255, 255, 255), RGB(255, 255, 255), RGB(204, 208, 220),
      RGB(240, 242, 248), RGB(182, 188, 204), RGB(205, 30, 37),
      RGB(24, 28, 38), RGB(98, 106, 124), RGB(205, 30, 37),
      RGB(18, 152, 92), RGB(204, 126, 10), RGB(210, 38, 46) },
    { "OLED", C24(0, 0, 0), C24(4, 2, 4),
      RGB(6, 6, 8), RGB(12, 12, 16), RGB(44, 34, 40),
      RGB(16, 16, 22), RGB(56, 44, 52), RGB(188, 24, 32),
      RGB(224, 226, 234), RGB(122, 128, 144), RGB(224, 42, 52),
      RGB(24, 168, 108), RGB(210, 140, 16), RGB(214, 48, 56) },
};
#define THEME_COUNT 3

/* ============================================================================
 * Configuration & Favoris (persistance Flash /save/freebox/)
 * ============================================================================ */
#define CFG_PATH  "/save/freebox/config2.txt"
#define FAVS_PATH "/save/freebox/favs.txt"
#define NFAVS     16

enum { MODE_HID = 0, MODE_HTTP_HD1 = 1, MODE_HTTP_IP = 2 };

typedef struct {
    int  mode;         /* 0: Natif HID (Delta/Rev, sans code), 1: HTTP hd1, 2: HTTP IP */
    char ip[24];       /* IP du Freebox Player (auto-detectee par mDNS ou manuelle) */
    int  hid_port;     /* Port UDP RUDP HID (24322 par defaut) */
    char code[16];     /* Code 8 chiffres (uniquement pour mode HTTP V5/V6) */
    int  theme;        /* 0..2 */
    int  night_dim;    /* 0..1 */
    int  tv_brand;     /* 0..N_TV_IR-1 */
    int  vol_tv_ir;    /* 1: L/R & VOL envoient IR vers la TV */
} fb_cfg_t;

typedef struct {
    int  num;
    char name[16];
} fav_ch_t;

static fb_cfg_t cfg = { MODE_HID, "", 24322, "", 0, 0, 0, 0 };

static fav_ch_t favs[NFAVS] = {
    {  1, "TF1"      }, {  2, "France 2" }, {  3, "France 3" }, {  4, "Canal+"   },
    {  5, "France 5" }, {  6, "M6"       }, {  7, "Arte"     }, {  8, "LCP"      },
    {  9, "W9"       }, { 10, "TMC"      }, { 11, "TFX"      }, { 14, "France 4" },
    { 15, "BFM TV"   }, { 16, "CNews"    }, { 17, "CStar"    }, { 21, "L'Equipe" },
};

static void cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/freebox");
    char buf[256];
    int n = snprintf(buf, sizeof buf,
        "mode=%d\nip=%s\nhid_port=%d\ncode=%s\ntheme=%d\nnight=%d\ntv_brand=%d\nvol_tv_ir=%d\n",
        cfg.mode, cfg.ip, cfg.hid_port, cfg.code, cfg.theme, cfg.night_dim, cfg.tv_brand, cfg.vol_tv_ir);
    if (n > 0) fs_write(CFG_PATH, buf, (u32)n);
}

static void cfg_load(void) {
    if (!wup_fs_ok()) return;
    char buf[300];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) {
        /* Recupere marque TV / theme de v1 si present */
        n = fs_read("/save/freebox/config.txt", 0, buf, sizeof buf - 1);
        if (n <= 0) return;
        buf[n] = 0;
        for (char *l = strtok(buf, "\r\n"); l; l = strtok(NULL, "\r\n")) {
            if (!strncmp(l, "code=", 5))      snprintf(cfg.code, sizeof cfg.code, "%.12s", l + 5);
            else if (!strncmp(l, "theme=", 6)) { int v = atoi(l + 6); if (v >= 0 && v < THEME_COUNT) cfg.theme = v; }
            else if (!strncmp(l, "night=", 6)) cfg.night_dim = atoi(l + 6) ? 1 : 0;
            else if (!strncmp(l, "tv_brand=", 9)) { int v = atoi(l + 9); if (v >= 0 && v < N_TV_IR) cfg.tv_brand = v; }
            else if (!strncmp(l, "vol_tv_ir=", 10)) cfg.vol_tv_ir = atoi(l + 10) ? 1 : 0;
        }
        return;
    }
    buf[n] = 0;
    for (char *l = strtok(buf, "\r\n"); l; l = strtok(NULL, "\r\n")) {
        if (!strncmp(l, "mode=", 5))      { int v = atoi(l + 5); if (v >= 0 && v <= 2) cfg.mode = v; }
        else if (!strncmp(l, "ip=", 3))   snprintf(cfg.ip, sizeof cfg.ip, "%.20s", l + 3);
        else if (!strncmp(l, "hid_port=", 9)) { int v = atoi(l + 9); if (v > 0 && v < 65536) cfg.hid_port = v; }
        else if (!strncmp(l, "code=", 5)) snprintf(cfg.code, sizeof cfg.code, "%.12s", l + 5);
        else if (!strncmp(l, "theme=", 6)) { int v = atoi(l + 6); if (v >= 0 && v < THEME_COUNT) cfg.theme = v; }
        else if (!strncmp(l, "night=", 6)) cfg.night_dim = atoi(l + 6) ? 1 : 0;
        else if (!strncmp(l, "tv_brand=", 9)) { int v = atoi(l + 9); if (v >= 0 && v < N_TV_IR) cfg.tv_brand = v; }
        else if (!strncmp(l, "vol_tv_ir=", 10)) cfg.vol_tv_ir = atoi(l + 10) ? 1 : 0;
    }
}

static void favs_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/freebox");
    char buf[640];
    int off = 0;
    for (int i = 0; i < NFAVS && off + 36 < (int)sizeof buf; i++)
        off += snprintf(buf + off, sizeof buf - off, "%d|%s\n", favs[i].num, favs[i].name);
    if (off > 0) fs_write(FAVS_PATH, buf, (u32)off);
}

static void favs_load(void) {
    if (!wup_fs_ok()) return;
    char buf[700];
    int n = fs_read(FAVS_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int i = 0;
    for (char *l = strtok(buf, "\r\n"); l && i < NFAVS; l = strtok(NULL, "\r\n"), i++) {
        char *bar = strchr(l, '|');
        if (!bar) continue;
        *bar = 0;
        int num = atoi(l);
        if (num >= 0 && num <= 999) favs[i].num = num;
        if (bar[1]) snprintf(favs[i].name, sizeof favs[i].name, "%.14s", bar + 1);
    }
}

static void apply_backlight(void) {
    wup_backlight(cfg.night_dim ? 15 : wup_backlight_level());
}

/* ============================================================================
 * Thread reseau Wi-Fi asynchrone (Natif RUDP HID + mDNS auto + fallback HTTP)
 * ============================================================================ */
#define Q_MAX 32
typedef struct {
    char key[16];     /* nom de touche, ou "__SCAN__" pour forcer decouverte mDNS */
    int  long_press;
    int  delay_ms;
} fb_cmd_t;

static fb_cmd_t cmd_q[Q_MAX];
static int q_head = 0, q_tail = 0;
static int q_lock = -1, q_sem = -1;
static volatile int net_quit = 0;
static volatile int net_online = 0;      /* 0: init, 1: Wi-Fi OK, -1: pas de Wi-Fi */
static volatile int conn_state = 0;      /* 0: en attente, 1: connecte OK, -1: erreur */
static volatile int tx_dirty = 0;
static char last_status[64] = "Recherche Freebox Player...";
static u32 tx_flash_until = 0;
static fbx_hid_t hid_ctx;

static void enqueue_cmd(const char *key, int long_press, int delay_ms, u32 now) {
    if (!key || !key[0]) return;
    if (key[0] != '_') tx_flash_until = now + 200;
    if (q_lock >= 0) wup_sem_wait(q_lock, -1);
    int nxt = (q_tail + 1) % Q_MAX;
    if (nxt != q_head) {
        snprintf(cmd_q[q_tail].key, sizeof cmd_q[q_tail].key, "%.15s", key);
        cmd_q[q_tail].long_press = long_press;
        cmd_q[q_tail].delay_ms = delay_ms;
        q_tail = nxt;
        if (q_sem >= 0) wup_sem_signal(q_sem);
    }
    if (q_lock >= 0) wup_sem_signal(q_lock);
}

static void enqueue_channel(int ch, u32 now) {
    char ds[8];
    snprintf(ds, sizeof ds, "%d", ch);
    for (int i = 0; ds[i]; i++) {
        char k[2] = { ds[i], 0 };
        enqueue_cmd(k, 0, i > 0 ? 140 : 0, now);
    }
}

/* Fallback HTTP pour anciennes Freebox V5 / HD */
static int freebox_http_send(const char *host, const char *code, const char *key, int long_press) {
    struct in_addr addr;
    if (!inet_aton(host, &addr)) {
        struct addrinfo hints, *res = NULL;
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host, "80", &hints, &res) != 0 || !res) return -2;
        addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
        freeaddrinfo(res);
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -3;
    int nb = 1;
    ioctl(fd, FIONBIO, &nb);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(80);
    sa.sin_addr = addr;
    int rc = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    if (rc < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) { close(fd); return -4; }
    struct pollfd pf = { .fd = fd, .events = POLLOUT };
    if (poll(&pf, 1, 1500) <= 0 || (pf.revents & (POLLERR | POLLHUP))) { close(fd); return -5; }
    int so_err = 0; socklen_t slen = sizeof so_err;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen);
    if (so_err != 0) { close(fd); return -6; }

    char req[256];
    int rlen = snprintf(req, sizeof req,
        "GET /pub/remote_control?code=%s&key=%s%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
        code, key, long_press ? "&long=true" : "", host);
    send(fd, req, (size_t)rlen, 0);
    char resp[96];
    int got = 0;
    pf.events = POLLIN;
    if (poll(&pf, 1, 1200) > 0) {
        got = (int)recv(fd, resp, sizeof resp - 1, 0);
        if (got > 0) resp[got] = 0;
    }
    close(fd);
    if (got <= 0) return 200;
    int hc = 200;
    sscanf(resp, "HTTP/%*d.%*d %d", &hc);
    return hc;
}

/* Connexion HID avec auto-decouverte mDNS si necessaire */
static int ensure_hid_connected(int force_scan) {
    u32 now = clock_ms();
    if (!force_scan && hid_ctx.connected) return 0;

    if (!force_scan && cfg.ip[0]) {
        snprintf(last_status, sizeof last_status, "Connexion %s...", cfg.ip);
        tx_dirty = 1;
        if (fbx_hid_connect(&hid_ctx, cfg.ip, cfg.hid_port, now) == 0) {
            conn_state = 1;
            snprintf(last_status, sizeof last_status, "Connecte HID %s:%d", cfg.ip, cfg.hid_port);
            tx_dirty = 1;
            return 0;
        }
    }

    /* Auto-decouverte mDNS (_hid._udp.local) */
    snprintf(last_status, sizeof last_status, "Recherche Freebox (mDNS)...");
    tx_dirty = 1;
    char dip[24] = "";
    int dport = 24322;
    if (fbx_mdns_discover(dip, sizeof dip, &dport) == 0) {
        snprintf(cfg.ip, sizeof cfg.ip, "%s", dip);
        cfg.hid_port = dport;
        cfg_save();
        if (fbx_hid_connect(&hid_ctx, cfg.ip, cfg.hid_port, clock_ms()) == 0) {
            conn_state = 1;
            snprintf(last_status, sizeof last_status, "Player trouve : %s", cfg.ip);
            tx_dirty = 1;
            return 0;
        }
    }

    conn_state = -1;
    snprintf(last_status, sizeof last_status, "Player introuvable (allume ?)");
    tx_dirty = 1;
    return -1;
}

static void net_worker(void *unused) {
    (void)unused;
    fbx_hid_init(&hid_ctx);
    if (wup_net_init() < 0) {
        net_online = -1;
        conn_state = -1;
        snprintf(last_status, sizeof last_status, "Wi-Fi hors ligne (Menu)");
        tx_dirty = 1;
        return;
    }
    net_online = 1;
    if (cfg.mode == MODE_HID) ensure_hid_connected(0);
    else {
        snprintf(last_status, sizeof last_status, "Mode HTTP pret");
        tx_dirty = 1;
    }

    while (!net_quit) {
        int wr = wup_sem_wait(q_sem, 250);
        if (net_quit) break;

        if (cfg.mode == MODE_HID && hid_ctx.connected) {
            fbx_hid_keepalive(&hid_ctx, clock_ms());
            if (!hid_ctx.connected) { conn_state = -1; tx_dirty = 1; }
        }
        if (wr < 0) continue;

        fb_cmd_t cmd;
        int has = 0;
        wup_sem_wait(q_lock, -1);
        if (q_head != q_tail) {
            cmd = cmd_q[q_head];
            q_head = (q_head + 1) % Q_MAX;
            has = 1;
        }
        wup_sem_signal(q_lock);
        if (!has) continue;

        if (cmd.delay_ms > 0) wup_sleep((unsigned)cmd.delay_ms);

        if (strcmp(cmd.key, "__SCAN__") == 0) {
            fbx_hid_close(&hid_ctx);
            ensure_hid_connected(1);
            continue;
        }
        if (strcmp(cmd.key, "__RECONN__") == 0) {
            fbx_hid_close(&hid_ctx);
            if (cfg.mode == MODE_HID) ensure_hid_connected(0);
            continue;
        }

        if (cfg.mode == MODE_HID) {
            if (!hid_ctx.connected && ensure_hid_connected(0) < 0) continue;
            int rc = fbx_hid_press(&hid_ctx, cmd.key, cmd.long_press, clock_ms());
            if (rc == -3) {
                /* Session expiree : reconnexion auto + nouvel envoi immediat */
                if (ensure_hid_connected(0) == 0)
                    rc = fbx_hid_press(&hid_ctx, cmd.key, cmd.long_press, clock_ms());
            }
            if (rc == 0) {
                conn_state = 1;
                snprintf(last_status, sizeof last_status, "HID OK [%s%s] (ACK)", cmd.key, cmd.long_press ? "+" : "");
            } else {
                conn_state = -1;
                snprintf(last_status, sizeof last_status, "HID err %d [%s]", rc, cmd.key);
            }
            tx_dirty = 1;
        } else {
            const char *host = (cfg.mode == MODE_HTTP_HD1) ? "hd1.freebox.fr" : (cfg.ip[0] ? cfg.ip : "192.168.1.15");
            if (strlen(cfg.code) < 4) {
                conn_state = -1;
                snprintf(last_status, sizeof last_status, "Code 8 ch. requis (HTTP)");
                tx_dirty = 1;
                continue;
            }
            int hc = freebox_http_send(host, cfg.code, cmd.key, cmd.long_press);
            if (hc == 200) {
                conn_state = 1;
                snprintf(last_status, sizeof last_status, "HTTP OK [%s]", cmd.key);
            } else if (hc == 403) {
                conn_state = -1;
                snprintf(last_status, sizeof last_status, "HTTP 403 (utilisez Mode HID)");
            } else {
                conn_state = -1;
                snprintf(last_status, sizeof last_status, "HTTP err %d", hc);
            }
            tx_dirty = 1;
        }
    }
    fbx_hid_close(&hid_ctx);
}

/* ============================================================================
 * Primitives UI + Hit-testing
 * ============================================================================ */
typedef struct { int x, y, w, h; } rect_t;

enum {
    ACT_NONE = 0,
    ACT_FB_KEY,
    ACT_FB_LONG_TOGGLE,
    ACT_VOL_UP,
    ACT_VOL_DOWN,
    ACT_MUTE,
    ACT_TV_IR_KEY,
    ACT_TAB,
    ACT_THEME,
    ACT_NIGHT,
    ACT_QUIT,
    ACT_FAV_GO,
    ACT_FAV_EDIT_TOGGLE,
    ACT_FAV_PICK_SLOT,
    ACT_FAV_DIGIT,
    ACT_FAV_BACKSP,
    ACT_FAV_SAVE,
    ACT_CFG_MODE,
    ACT_CFG_FIELD,
    ACT_CFG_CHAR,
    ACT_CFG_BACKSP,
    ACT_CFG_CLEAR,
    ACT_CFG_SCAN,
    ACT_CFG_TEST,
    ACT_TV_BRAND_PREV,
    ACT_TV_BRAND_NEXT,
    ACT_VOL_TV_TOGGLE,
};

typedef struct {
    rect_t r;
    int act;
    int arg;
    const char *sarg;
} hit_t;

static hit_t hits[88];
static int nhits = 0;

static void add_hit(rect_t r, int act, int arg, const char *sarg) {
    if (nhits < (int)(sizeof hits / sizeof hits[0])) {
        hits[nhits++] = (hit_t){ r, act, arg, sarg };
    }
}
static int in_r(int x, int y, rect_t r) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static const theme_t *cur_theme(void) { return &THEMES[cfg.theme % THEME_COUNT]; }

static void draw_btn(rect_t r, const char *lbl, const char *sub, px_t bg, px_t bdr, px_t fg, int rad, int enabled) {
    const theme_t *th = cur_theme();
    px_t f_bg = enabled ? bg : th->card_bg;
    px_t f_bd = enabled ? bdr : th->card_bdr;
    px_t f_tx = enabled ? fg : th->txt_dim;
    gfx_rrect(r.x, r.y, r.w, r.h, rad, f_bg, 256);
    gfx_rrect_outline(r.x, r.y, r.w, r.h, rad, 1, f_bd);
    int cx = r.x + r.w / 2;
    if (sub && sub[0]) {
        gfx_text_c(&font_body,  cx, r.y + r.h / 2 - 2,  lbl, f_tx);
        gfx_text_c(&font_small, cx, r.y + r.h / 2 + 16, sub, enabled ? f_tx : th->txt_dim);
    } else {
        gfx_text_c(&font_body, cx, r.y + r.h / 2 + 7, lbl, f_tx);
    }
}

/* ============================================================================
 * Etats UI
 * ============================================================================ */
enum { TAB_MAIN = 0, TAB_MEDIA, TAB_FAVS, TAB_CONFIG, TAB_COUNT };
static int cur_tab = TAB_MAIN;
static int long_mode = 0;
static int fav_edit = 0;
static int fav_slot = 0;
static char fav_buf[8] = "";
static int cfg_field = 0;       /* 0: saisie IP Player, 1: saisie Code 8 chiffres (HTTP) */

/* ============================================================================
 * Barre superieure & Barre d'onglets
 * ============================================================================ */
static void draw_header(u32 now, const theme_t *th) {
    gfx_fill(0, 0, GFX_W, 52, th->hdr_bg);
    gfx_fill(0, 51, GFX_W, 1, th->card_bdr);

    gfx_rrect(12, 9, 54, 34, 10, th->btn_hi, 256);
    gfx_text_c(&font_body, 39, 32, "free", RGB(255, 255, 255));
    gfx_text(&font_body, 74, 33, "TV Remote Free", th->txt);

    rect_t r_st = { 246, 10, 234, 32 };
    px_t st_bd = (conn_state > 0) ? th->ok : (conn_state < 0 || net_online < 0) ? th->err : th->card_bdr;
    gfx_rrect(r_st.x, r_st.y, r_st.w, r_st.h, 16, th->card_bg, 256);
    gfx_rrect_outline(r_st.x, r_st.y, r_st.w, r_st.h, 16, 1, st_bd);
    char pill[36];
    if (net_online < 0) snprintf(pill, sizeof pill, "Wi-Fi hors ligne");
    else if (cfg.mode == MODE_HID && conn_state > 0) snprintf(pill, sizeof pill, "HID %s", cfg.ip);
    else if (cfg.mode == MODE_HID && cfg.ip[0]) snprintf(pill, sizeof pill, "HID %s ...", cfg.ip);
    else if (cfg.mode == MODE_HID) snprintf(pill, sizeof pill, "Scan Freebox...");
    else snprintf(pill, sizeof pill, "HTTP %s", cfg.mode == MODE_HTTP_HD1 ? "hd1" : cfg.ip);
    gfx_text_c(&font_small, r_st.x + r_st.w / 2, r_st.y + 22, pill,
               conn_state > 0 ? th->ok : (conn_state < 0 || net_online < 0) ? th->err : th->txt);
    add_hit(r_st, ACT_TAB, TAB_CONFIG, NULL);

    int tx_on = (int)(tx_flash_until - now) > 0;
    gfx_circle(494, 26, 6, tx_on ? th->accent : th->card_bdr, 256);
    if (tx_on) gfx_text(&font_small, 505, 32, "TX", th->accent);

    rect_t r_th = { 540, 10, 78, 32 };
    draw_btn(r_th, th->name, NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
    add_hit(r_th, ACT_THEME, 0, NULL);

    rect_t r_ng = { 626, 10, 70, 32 };
    draw_btn(r_ng, cfg.night_dim ? "15%" : "Nuit", NULL,
             cfg.night_dim ? th->btn_hi : th->btn_bg,
             cfg.night_dim ? th->accent : th->btn_bdr,
             cfg.night_dim ? RGB(255, 255, 255) : th->txt, 10, 1);
    add_hit(r_ng, ACT_NIGHT, 0, NULL);

    int chg = 0, batt = wup_battery(&chg);
    char bs[12];
    snprintf(bs, sizeof bs, "%d%%", batt >= 0 ? batt : 0);
    gfx_text(&font_small, 708, 32, bs, th->txt_dim);

    rect_t r_q = { 766, 10, 76, 32 };
    draw_btn(r_q, "Quitter", NULL, th->btn_bg, th->err, th->err, 10, 1);
    add_hit(r_q, ACT_QUIT, 0, NULL);
}

static void draw_tabs(const theme_t *th) {
    gfx_fill(0, 424, GFX_W, 56, th->hdr_bg);
    gfx_fill(0, 424, GFX_W, 1, th->card_bdr);
    static const char *const TABS[TAB_COUNT] = {
        "1. Freebox", "2. 123 & Media", "3. Chaines Fav", "4. Config & TV"
    };
    int w = 202, gap = 8, x0 = 14;
    for (int i = 0; i < TAB_COUNT; i++) {
        rect_t r = { x0 + i * (w + gap), 432, w, 40 };
        int on = (cur_tab == i);
        draw_btn(r, TABS[i], NULL, on ? th->btn_hi : th->btn_bg,
                 on ? th->accent : th->btn_bdr,
                 on ? RGB(255, 255, 255) : th->txt, 12, 1);
        add_hit(r, ACT_TAB, i, NULL);
    }
}

/* ============================================================================
 * ONGLET 1 : Telecommande Freebox Delta / Devialet & Revolution
 * ============================================================================ */
static void draw_tab_main(const theme_t *th) {
    rect_t r_pwr  = { 18,  62, 114, 58 };
    rect_t r_free = { 142, 62, 114, 58 };
    draw_btn(r_pwr,  "POWER", NULL,   th->err,    th->err,    RGB(255, 255, 255), 14, 1);
    draw_btn(r_free, "free",  "Home", th->btn_hi, th->accent, RGB(255, 255, 255), 14, 1);
    add_hit(r_pwr,  ACT_FB_KEY, 0, "power");
    add_hit(r_free, ACT_FB_KEY, 0, "home");

    rect_t r_ret  = { 18,  130, 114, 56 };
    rect_t r_rech = { 142, 130, 114, 56 };
    draw_btn(r_ret,  "<- Retour", "B (Rouge)", th->btn_bg, RGB(224, 48, 56),  th->txt, 12, 1);
    draw_btn(r_rech, "Rech.",     "Bleu",      th->btn_bg, RGB(34, 114, 240), th->txt, 12, 1);
    add_hit(r_ret,  ACT_FB_KEY, 0, "red");
    add_hit(r_rech, ACT_FB_KEY, 0, "blue");

    rect_t r_menu = { 18,  196, 114, 56 };
    rect_t r_info = { 142, 196, 114, 56 };
    draw_btn(r_menu, "Menu",     "Vert",      th->btn_bg, RGB(24, 178, 86),  th->txt, 12, 1);
    draw_btn(r_info, "Info (i)", "Y (Jaune)", th->btn_bg, RGB(230, 160, 18), th->txt, 12, 1);
    add_hit(r_menu, ACT_FB_KEY, 0, "green");
    add_hit(r_info, ACT_FB_KEY, 0, "yellow");

    rect_t r_lng  = { 18,  262, 114, 56 };
    rect_t r_epg  = { 142, 262, 114, 56 };
    draw_btn(r_lng, "Appui Long", long_mode ? "ACTIF" : "Normal",
             long_mode ? th->warn : th->btn_bg,
             long_mode ? th->warn : th->btn_bdr,
             long_mode ? RGB(20, 16, 10) : th->txt, 12, 1);
    draw_btn(r_epg, "Guide", "Infos", th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    add_hit(r_lng, ACT_FB_LONG_TOGGLE, 0, NULL);
    add_hit(r_epg, ACT_FB_KEY, 0, "epg");

    gfx_rrect(18, 328, 238, 84, 12, th->card_bg, 256);
    gfx_rrect_outline(18, 328, 238, 84, 12, 1, th->card_bdr);
    gfx_text(&font_small, 28, 350, "Boutons GamePad actifs :", th->accent);
    gfx_text(&font_small, 28, 372, "Croix=Nav  A=OK  B=Ret", th->txt_dim);
    gfx_text(&font_small, 28, 394, "L/R=Vol  ZL/ZR=P  X/Y", th->txt_dim);

    /* Centre : D-Pad circulaire Free */
    int cx = 426, cy = 172;
    gfx_circle(cx, cy, 106, th->card_bg, 256);
    gfx_rrect_outline(cx - 106, cy - 106, 212, 212, 106, 2, th->card_bdr);

    rect_t r_up = { cx - 32, cy - 96, 64, 50 };
    rect_t r_dn = { cx - 32, cy + 46, 64, 50 };
    rect_t r_lt = { cx - 96, cy - 25, 52, 50 };
    rect_t r_rt = { cx + 44, cy - 25, 52, 50 };
    rect_t r_ok = { cx - 38, cy - 38, 76, 76 };

    draw_btn(r_up, "^", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    draw_btn(r_dn, "v", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    draw_btn(r_lt, "<", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    draw_btn(r_rt, ">", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    gfx_circle(cx, cy, 38, th->btn_hi, 256);
    gfx_rrect_outline(cx - 38, cy - 38, 76, 76, 38, 2, th->accent);
    gfx_text_c(&font_label, cx, cy + 3,  "OK", RGB(255, 255, 255));
    gfx_text_c(&font_small, cx, cy + 21, "A",  RGB(255, 224, 224));

    add_hit(r_up, ACT_FB_KEY, 0, "up");
    add_hit(r_dn, ACT_FB_KEY, 0, "down");
    add_hit(r_lt, ACT_FB_KEY, 0, "left");
    add_hit(r_rt, ACT_FB_KEY, 0, "right");
    add_hit(r_ok, ACT_FB_KEY, 0, "ok");

    rect_t r_rec  = { 280, 290, 68, 52 };
    rect_t r_bwd  = { 355, 290, 68, 52 };
    rect_t r_play = { 430, 290, 74, 52 };
    rect_t r_fwd  = { 511, 290, 68, 52 };
    draw_btn(r_rec,  "REC",  NULL, th->btn_bg, th->err,    th->err, 12, 1);
    draw_btn(r_bwd,  "<<",   NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    draw_btn(r_play, "PLAY", NULL, th->ok,     th->ok,     RGB(255, 255, 255), 12, 1);
    draw_btn(r_fwd,  ">>",   NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    add_hit(r_rec,  ACT_FB_KEY, 0, "rec");
    add_hit(r_bwd,  ACT_FB_KEY, 0, "bwd");
    add_hit(r_play, ACT_FB_KEY, 0, "play");
    add_hit(r_fwd,  ACT_FB_KEY, 0, "fwd");

    rect_t r_nflx = { 280, 354, 108, 54 };
    rect_t r_opt  = { 396, 354, 88,  54 };
    rect_t r_tv   = { 492, 354, 87,  54 };
    draw_btn(r_nflx, "NETFLIX", NULL, RGB(24, 12, 14), RGB(229, 9, 20), RGB(229, 9, 20), 12, 1);
    draw_btn(r_opt,  "Options", NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
    add_hit(r_nflx, ACT_FB_KEY, 0, "netflix");
    add_hit(r_opt,  ACT_FB_KEY, 0, "options");
    if (cfg.tv_brand > 0) {
        draw_btn(r_tv, "TV IR", "Power", th->btn_bg, RGB(0, 178, 224), RGB(0, 198, 240), 12, 1);
        add_hit(r_tv, ACT_TV_IR_KEY, TIR_POWER, NULL);
    } else {
        draw_btn(r_tv, "TV", NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
        add_hit(r_tv, ACT_FB_KEY, 0, "tv");
    }

    /* Colonne Droite : V +/- & P +/- */
    int vol_ir = (cfg.tv_brand > 0 && cfg.vol_tv_ir);
    gfx_rrect(598, 62, 112, 280, 22, th->card_bg, 256);
    gfx_rrect_outline(598, 62, 112, 280, 22, 1, vol_ir ? RGB(0, 178, 224) : th->card_bdr);
    rect_t r_vu = { 608,  72, 92, 82 };
    rect_t r_mu = { 608, 166, 92, 72 };
    rect_t r_vd = { 608, 250, 92, 82 };
    draw_btn(r_vu, "V +", vol_ir ? "R (TV)" : "R", th->btn_bg, vol_ir ? RGB(0, 178, 224) : th->btn_bdr, th->txt, 16, 1);
    draw_btn(r_mu, "Muet", "X", th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    draw_btn(r_vd, "V -", vol_ir ? "L (TV)" : "L", th->btn_bg, vol_ir ? RGB(0, 178, 224) : th->btn_bdr, th->txt, 16, 1);
    add_hit(r_vu, ACT_VOL_UP,   0, NULL);
    add_hit(r_mu, ACT_MUTE,     0, NULL);
    add_hit(r_vd, ACT_VOL_DOWN, 0, NULL);

    gfx_rrect(724, 62, 112, 280, 22, th->card_bg, 256);
    gfx_rrect_outline(724, 62, 112, 280, 22, 1, th->card_bdr);
    rect_t r_pu = { 734,  72, 92, 82 };
    rect_t r_sw = { 734, 166, 92, 72 };
    rect_t r_pd = { 734, 250, 92, 82 };
    draw_btn(r_pu, "P +",  "ZR", th->btn_bg, th->btn_bdr, th->txt, 16, 1);
    draw_btn(r_sw, "Eff.", NULL, th->btn_bg, th->btn_bdr, th->txt, 14, 1);
    draw_btn(r_pd, "P -",  "ZL", th->btn_bg, th->btn_bdr, th->txt, 16, 1);
    add_hit(r_pu, ACT_FB_KEY, 0, "prgm_inc");
    add_hit(r_sw, ACT_FB_KEY, 0, "swap");
    add_hit(r_pd, ACT_FB_KEY, 0, "prgm_dec");

    rect_t r_123 = { 598, 354, 112, 54 };
    rect_t r_fav = { 724, 354, 112, 54 };
    draw_btn(r_123, "123",       NULL, th->btn_bg, th->accent, th->accent, 14, 1);
    draw_btn(r_fav, "Favoris >", NULL, th->btn_bg, th->accent, th->accent, 14, 1);
    add_hit(r_123, ACT_TAB, TAB_MEDIA, NULL);
    add_hit(r_fav, ACT_TAB, TAB_FAVS,  NULL);
}

/* ============================================================================
 * ONGLET 2 : Pave Numerique 123 + Media + Pistes Audio / Sous-titres
 * ============================================================================ */
static void draw_tab_media(const theme_t *th) {
    gfx_rrect(18, 64, 396, 348, 18, th->card_bg, 256);
    gfx_rrect_outline(18, 64, 396, 348, 18, 1, th->card_bdr);
    gfx_text(&font_body, 34, 92, "PAVE NUMERIQUE FREEBOX", th->accent);

    static const char *const DIGS[12] = { "1","2","3","4","5","6","7","8","9","Back","0","OK" };
    static const char *const DKEYS[12]= { "1","2","3","4","5","6","7","8","9","swap","0","ok" };
    for (int i = 0; i < 12; i++) {
        int col = i % 3, row = i / 3;
        rect_t r = { 34 + col * 124, 108 + row * 72, 114, 62 };
        int is_ok = (i == 11);
        draw_btn(r, DIGS[i], NULL,
                 is_ok ? th->btn_hi : th->btn_bg,
                 is_ok ? th->accent : th->btn_bdr,
                 is_ok ? RGB(255, 255, 255) : th->txt, 14, 1);
        add_hit(r, ACT_FB_KEY, 0, DKEYS[i]);
    }

    gfx_rrect(430, 64, 406, 348, 18, th->card_bg, 256);
    gfx_rrect_outline(430, 64, 406, 348, 18, 1, th->card_bdr);
    gfx_text(&font_body, 446, 92, "LECTURE, COULEURS & PISTES", th->accent);

    static const char *const TR_L[4] = { "|<", "<<", ">>", ">|" };
    static const char *const TR_K[4] = { "prev", "bwd", "fwd", "next" };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 446 + i * 95, 108, 87, 50 };
        draw_btn(r, TR_L[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 12, 1);
        add_hit(r, ACT_FB_KEY, 0, TR_K[i]);
    }

    rect_t r_pl  = { 446, 168, 174, 56 };
    rect_t r_st  = { 628, 168, 92,  56 };
    rect_t r_rc  = { 728, 168, 90,  56 };
    draw_btn(r_pl, "PLAY / PAUSE", NULL, th->ok,     th->ok,     RGB(255, 255, 255), 14, 1);
    draw_btn(r_st, "STOP",         NULL, th->warn,   th->warn,   RGB(20, 16, 10),    14, 1);
    draw_btn(r_rc, "REC",          NULL, th->err,    th->err,    RGB(255, 255, 255), 14, 1);
    add_hit(r_pl, ACT_FB_KEY, 0, "play");
    add_hit(r_st, ACT_FB_KEY, 0, "stop");
    add_hit(r_rc, ACT_FB_KEY, 0, "rec");

    struct { const char *l; const char *k; px_t bg; } cols[4] = {
        { "Rouge", "red",    RGB(214, 38, 44)  },
        { "Vert",  "green",  RGB(20, 162, 72)  },
        { "Jaune", "yellow", RGB(214, 136, 12) },
        { "Bleu",  "blue",   RGB(30, 104, 232) },
    };
    for (int i = 0; i < 4; i++) {
        rect_t r = { 446 + i * 95, 234, 87, 50 };
        draw_btn(r, cols[i].l, NULL, cols[i].bg, cols[i].bg, RGB(255, 255, 255), 12, 1);
        add_hit(r, ACT_FB_KEY, 0, cols[i].k);
    }

    static const char *const EX_L[8] = { "Audio", "Sous-t.", "Replay", "YouTube", "Media", "TV", "PiP", "Debug" };
    static const char *const EX_K[8] = { "audio", "sub", "replay", "youtube", "media", "tv", "pip", "help" };
    for (int i = 0; i < 8; i++) {
        int col = i % 4, row = i / 4;
        rect_t r = { 446 + col * 95, 294 + row * 56, 87, 48 };
        draw_btn(r, EX_L[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
        add_hit(r, ACT_FB_KEY, 0, EX_K[i]);
    }
}

/* ============================================================================
 * ONGLET 3 : 16 Chaines Favorites TNT (1 clic) + Editeur de numeros
 * ============================================================================ */
static void draw_tab_favs(const theme_t *th) {
    gfx_text(&font_body, 22, 86, fav_edit ? "EDITER LES NUMEROS DE CHAINES" : "16 CHAINES FAVORITES (ZAP 1 CLIC)", th->accent);

    rect_t r_ed = { 664, 60, 172, 36 };
    draw_btn(r_ed, fav_edit ? "Terminer Edition" : "Editer numeros", NULL,
             fav_edit ? th->ok : th->btn_bg,
             fav_edit ? th->ok : th->accent,
             fav_edit ? RGB(255, 255, 255) : th->accent, 10, 1);
    add_hit(r_ed, ACT_FAV_EDIT_TOGGLE, 0, NULL);

    if (!fav_edit) {
        for (int i = 0; i < NFAVS; i++) {
            int col = i % 4, row = i / 4;
            rect_t r = { 18 + col * 208, 106 + row * 77, 198, 67 };
            gfx_rrect(r.x, r.y, r.w, r.h, 14, th->card_bg, 256);
            gfx_rrect_outline(r.x, r.y, r.w, r.h, 14, 1, th->card_bdr);

            gfx_rrect(r.x + 10, r.y + 14, 52, 38, 10, th->btn_hi, 256);
            char ns[8];
            snprintf(ns, sizeof ns, "%d", favs[i].num);
            gfx_text_c(&font_body, r.x + 36, r.y + 40, ns, RGB(255, 255, 255));
            gfx_text(&font_body, r.x + 72, r.y + 41, favs[i].name, th->txt);
            add_hit(r, ACT_FAV_GO, i, NULL);
        }
        return;
    }

    gfx_rrect(18, 106, 488, 306, 16, th->card_bg, 256);
    gfx_rrect_outline(18, 106, 488, 306, 16, 1, th->card_bdr);
    for (int i = 0; i < NFAVS; i++) {
        int col = i % 4, row = i / 4;
        rect_t r = { 28 + col * 118, 118 + row * 72, 112, 62 };
        int sel = (fav_slot == i);
        char sub[12];
        snprintf(sub, sizeof sub, "Ch. %d", favs[i].num);
        draw_btn(r, favs[i].name, sub,
                 sel ? th->btn_hi : th->btn_bg,
                 sel ? th->accent : th->btn_bdr,
                 sel ? RGB(255, 255, 255) : th->txt, 10, 1);
        add_hit(r, ACT_FAV_PICK_SLOT, i, NULL);
    }

    gfx_rrect(520, 106, 316, 306, 16, th->card_bg, 256);
    gfx_rrect_outline(520, 106, 316, 306, 16, 1, th->accent);
    char hdr[40];
    snprintf(hdr, sizeof hdr, "SLOT #%d : %s", fav_slot + 1, favs[fav_slot].name);
    gfx_text_c(&font_body, 678, 132, hdr, th->accent);

    gfx_rrect(540, 144, 276, 44, 10, th->btn_bg, 256);
    gfx_rrect_outline(540, 144, 276, 44, 10, 1, th->accent);
    gfx_text_c(&font_label, 678, 174, fav_buf[0] ? fav_buf : "---", th->txt);

    static const char *const KD[12] = { "1","2","3","4","5","6","7","8","9","<","0","OK" };
    for (int i = 0; i < 12; i++) {
        int col = i % 3, row = i / 3;
        rect_t r = { 540 + col * 94, 198 + row * 52, 88, 44 };
        if (i == 9) {
            draw_btn(r, "Eff", NULL, th->btn_bg, th->err, th->err, 10, 1);
            add_hit(r, ACT_FAV_BACKSP, 0, NULL);
        } else if (i == 11) {
            draw_btn(r, "Sauver", NULL, th->ok, th->ok, RGB(255, 255, 255), 10, 1);
            add_hit(r, ACT_FAV_SAVE, 0, NULL);
        } else {
            draw_btn(r, KD[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
            add_hit(r, ACT_FAV_DIGIT, KD[i][0], NULL);
        }
    }
}

/* ============================================================================
 * ONGLET 4 : Connexion Freebox (Auto HID mDNS / IP / HTTP) & Combo TV IR
 * ============================================================================ */
static void draw_tab_config(const theme_t *th) {
    gfx_rrect(18, 64, 444, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(18, 64, 444, 348, 16, 1, th->card_bdr);
    gfx_text(&font_body, 34, 90, "FREEBOX PLAYER (DELTA / REV.)", th->accent);

    static const char *const MODE_L[3] = { "HID (Delta)", "HTTP hd1", "HTTP IP" };
    for (int i = 0; i < 3; i++) {
        rect_t r = { 32 + i * 140, 102, 134, 36 };
        int on = (cfg.mode == i);
        draw_btn(r, MODE_L[i], NULL, on ? th->btn_hi : th->btn_bg,
                 on ? th->accent : th->btn_bdr,
                 on ? RGB(255, 255, 255) : th->txt, 10, 1);
        add_hit(r, ACT_CFG_MODE, i, NULL);
    }

    rect_t r_f0 = { 32,  148, 202, 46 };
    rect_t r_f1 = { 244, 148, 202, 46 };
    draw_btn(r_f0, cfg.ip[0] ? cfg.ip : "Auto (mDNS)", "IP Player (Delta)",
             th->btn_bg, cfg_field == 0 ? th->accent : th->btn_bdr, th->txt, 10, 1);
    draw_btn(r_f1, cfg.code[0] ? cfg.code : "(Non requis)", "Code (HTTP seul.)",
             th->btn_bg, cfg_field == 1 ? th->accent : th->btn_bdr, th->txt, 10, 1);
    add_hit(r_f0, ACT_CFG_FIELD, 0, NULL);
    add_hit(r_f1, ACT_CFG_FIELD, 1, NULL);

    static const char *const KP[12] = { "1","2","3","4","5","6","7","8","9",".","0","<" };
    for (int i = 0; i < 12; i++) {
        int col = i % 4, row = i / 4;
        rect_t r = { 32 + col * 105, 204 + row * 44, 98, 38 };
        if (i == 11) {
            draw_btn(r, "Effacer", NULL, th->btn_bg, th->err, th->err, 10, 1);
            add_hit(r, ACT_CFG_BACKSP, 0, NULL);
        } else if (i == 9 && cfg_field == 1) {
            draw_btn(r, "RAZ", NULL, th->btn_bg, th->warn, th->warn, 10, 1);
            add_hit(r, ACT_CFG_CLEAR, 0, NULL);
        } else {
            draw_btn(r, KP[i], NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
            add_hit(r, ACT_CFG_CHAR, KP[i][0], NULL);
        }
    }

    rect_t r_scn = { 32,  340, 202, 38 };
    rect_t r_tst = { 244, 340, 202, 38 };
    draw_btn(r_scn, "Auto-Detecter", NULL, th->btn_hi, th->accent, RGB(255, 255, 255), 10, 1);
    draw_btn(r_tst, "Tester (Vol +)", NULL, th->ok,     th->ok,     RGB(255, 255, 255), 10, 1);
    add_hit(r_scn, ACT_CFG_SCAN, 0, NULL);
    add_hit(r_tst, ACT_CFG_TEST, 0, NULL);

    char st_trim[42];
    snprintf(st_trim, sizeof st_trim, "%.41s", last_status);
    gfx_text(&font_small, 34, 400, st_trim,
             conn_state > 0 ? th->ok : (conn_state < 0 || net_online < 0) ? th->err : th->txt_dim);

    /* Carte Droite : Combo TV Infrarouge */
    gfx_rrect(476, 64, 360, 348, 16, th->card_bg, 256);
    gfx_rrect_outline(476, 64, 360, 348, 16, 1, th->card_bdr);
    gfx_text(&font_body, 492, 90, "COMBO TV INFRAROUGE (IR)", RGB(0, 198, 240));
    gfx_text(&font_small, 492, 112, "Allumer / regler le volume TV en IR", th->txt_dim);

    rect_t r_bp = { 492, 128, 48, 46 };
    rect_t r_bn = { 772, 128, 48, 46 };
    draw_btn(r_bp, "<", NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
    draw_btn(r_bn, ">", NULL, th->btn_bg, th->btn_bdr, th->txt, 10, 1);
    add_hit(r_bp, ACT_TV_BRAND_PREV, 0, NULL);
    add_hit(r_bn, ACT_TV_BRAND_NEXT, 0, NULL);

    gfx_rrect(548, 128, 216, 46, 10, th->btn_bg, 256);
    gfx_rrect_outline(548, 128, 216, 46, 10, 1, cfg.tv_brand > 0 ? RGB(0, 178, 224) : th->btn_bdr);
    gfx_text_c(&font_body, 656, 158, TV_IR_BRANDS[cfg.tv_brand].name,
               cfg.tv_brand > 0 ? RGB(0, 198, 240) : th->txt_dim);

    rect_t r_vtv = { 492, 186, 328, 46 };
    draw_btn(r_vtv, cfg.vol_tv_ir ? "Volume L/R -> TV IR : ACTIVE" : "Volume L/R -> Freebox (Wi-Fi)", NULL,
             cfg.vol_tv_ir ? RGB(0, 134, 180) : th->btn_bg,
             cfg.vol_tv_ir ? RGB(0, 198, 240) : th->btn_bdr,
             cfg.vol_tv_ir ? RGB(255, 255, 255) : th->txt, 12, cfg.tv_brand > 0);
    add_hit(r_vtv, ACT_VOL_TV_TOGGLE, 0, NULL);

    int has_tv = (cfg.tv_brand > 0);
    rect_t r_tp = { 492, 246, 158, 52 };
    rect_t r_ts = { 662, 246, 158, 52 };
    rect_t r_tvu= { 492, 308, 104, 48 };
    rect_t r_tvd= { 604, 308, 104, 48 };
    rect_t r_tm = { 716, 308, 104, 48 };
    draw_btn(r_tp,  "Power TV",  NULL, th->err,    th->err,    RGB(255, 255, 255), 12, has_tv);
    draw_btn(r_ts,  "Source TV", NULL, th->btn_bg, th->btn_bdr, th->txt, 12, has_tv);
    draw_btn(r_tvu, "Vol +",     NULL, th->btn_bg, th->btn_bdr, th->txt, 10, has_tv);
    draw_btn(r_tvd, "Vol -",     NULL, th->btn_bg, th->btn_bdr, th->txt, 10, has_tv);
    draw_btn(r_tm,  "Muet TV",   NULL, th->btn_bg, th->btn_bdr, th->txt, 10, has_tv);
    add_hit(r_tp,  ACT_TV_IR_KEY, TIR_POWER, NULL);
    add_hit(r_ts,  ACT_TV_IR_KEY, TIR_INPUT, NULL);
    add_hit(r_tvu, ACT_TV_IR_KEY, TIR_VOLU,  NULL);
    add_hit(r_tvd, ACT_TV_IR_KEY, TIR_VOLD,  NULL);
    add_hit(r_tm,  ACT_TV_IR_KEY, TIR_MUTE,  NULL);

    char ip_info[48];
    snprintf(ip_info, sizeof ip_info, "IP GamePad : %s", net_online > 0 ? wup_net_ip_str() : "Hors ligne");
    gfx_text_c(&font_small, 656, 394, ip_info, th->txt_dim);
}

/* ============================================================================
 * Rendu complet & Volume/Muet
 * ============================================================================ */
static void draw_screen(u32 now) {
    const theme_t *th = cur_theme();
    nhits = 0;
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);
    draw_header(now, th);
    if (cur_tab == TAB_MAIN) draw_tab_main(th);
    else if (cur_tab == TAB_MEDIA) draw_tab_media(th);
    else if (cur_tab == TAB_FAVS) draw_tab_favs(th);
    else draw_tab_config(th);
    draw_tabs(th);
    gfx_present_all();
}

static void send_volume(int dir, u32 now) {
    if (cfg.tv_brand > 0 && cfg.vol_tv_ir) {
        tx_flash_until = now + 180;
        tv_ir_send(cfg.tv_brand, dir > 0 ? TIR_VOLU : TIR_VOLD);
    } else {
        enqueue_cmd(dir > 0 ? "vol_inc" : "vol_dec", 0, 0, now);
    }
}

static void send_mute(u32 now) {
    if (cfg.tv_brand > 0 && cfg.vol_tv_ir) {
        tx_flash_until = now + 180;
        tv_ir_send(cfg.tv_brand, TIR_MUTE);
    } else {
        enqueue_cmd("mute", 0, 0, now);
    }
}

/* ============================================================================
 * Boucle principale
 * ============================================================================ */
int main(void) {
    last_clk = CLOCK;
    wup_screen();
    wup_audio_open();

    cfg_load();
    favs_load();
    apply_backlight();

    q_lock = wup_sem_new(1, 1);
    q_sem  = wup_sem_new(0, Q_MAX);
    int net_tid = wup_thread_start(net_worker, NULL, 16384, -1);

    u32 now = clock_ms();
    draw_screen(now);

    unsigned held = wup_buttons();
    int touch_prev = 0;
    u32 rep_ms = 0, stick_ms = 0, last_flash = 0;
    int dirty = 0;

    for (;;) {
        wup_sleep(16);
        now = clock_ms();

        if (haptic_on && (int)(now - haptic_until) >= 0) {
            wup_rumble(0);
            haptic_on = 0;
        }

        u32 flash = ((int)(tx_flash_until - now) > 0) ? 1u : 0u;
        if (flash != last_flash) { last_flash = flash; dirty = 1; }
        if (tx_dirty) { tx_dirty = 0; dirty = 1; }

        unsigned b = wup_buttons();
        unsigned pressed = b & ~held;
        held = b;

        if (pressed & WUP_HOME) break;
        if (pressed & WUP_TV) {
            if (cfg.tv_brand > 0) { tv_ir_send(cfg.tv_brand, TIR_POWER); tx_flash_until = now + 180; }
            else enqueue_cmd("home", 0, 0, now);
            feedback(now, 25, 1); dirty = 1;
        }
        if (pressed & WUP_PLUS)  { cur_tab = (cur_tab + 1) % TAB_COUNT; fav_edit = 0; feedback(now, 15, 0); dirty = 1; }
        if (pressed & WUP_MINUS) { cur_tab = (cur_tab + TAB_COUNT - 1) % TAB_COUNT; fav_edit = 0; feedback(now, 15, 0); dirty = 1; }

        if (cur_tab == TAB_MAIN || cur_tab == TAB_MEDIA) {
            const char *fk = NULL;
            if (pressed & WUP_UP)         fk = "up";
            else if (pressed & WUP_DOWN)  fk = "down";
            else if (pressed & WUP_LEFT)  fk = "left";
            else if (pressed & WUP_RIGHT) fk = "right";
            else if (pressed & WUP_A)     fk = "ok";
            else if (pressed & WUP_B)     fk = "red";
            else if (pressed & WUP_Y)     fk = "yellow";
            else if (pressed & WUP_ZR)    fk = "prgm_inc";
            else if (pressed & WUP_ZL)    fk = "prgm_dec";
            else if (pressed & WUP_X) {
                send_mute(now); feedback(now, 25, 1); rep_ms = now + 400; dirty = 1;
            } else if (pressed & WUP_R) {
                send_volume(+1, now); feedback(now, 20, 1); rep_ms = now + 380; dirty = 1;
            } else if (pressed & WUP_L) {
                send_volume(-1, now); feedback(now, 20, 0); rep_ms = now + 380; dirty = 1;
            }

            if (fk) {
                enqueue_cmd(fk, long_mode, 0, now);
                long_mode = 0;
                feedback(now, 25, 1);
                rep_ms = now + 400;
                dirty = 1;
            } else if ((b & (WUP_L | WUP_R | WUP_ZL | WUP_ZR | WUP_UP | WUP_DOWN | WUP_LEFT | WUP_RIGHT)) && (int)(now - rep_ms) >= 0) {
                if (b & WUP_R)      send_volume(+1, now);
                else if (b & WUP_L) send_volume(-1, now);
                else if (b & WUP_ZR) enqueue_cmd("prgm_inc", 0, 0, now);
                else if (b & WUP_ZL) enqueue_cmd("prgm_dec", 0, 0, now);
                else if (b & WUP_UP) enqueue_cmd("up", 0, 0, now);
                else if (b & WUP_DOWN) enqueue_cmd("down", 0, 0, now);
                else if (b & WUP_LEFT) enqueue_cmd("left", 0, 0, now);
                else if (b & WUP_RIGHT) enqueue_cmd("right", 0, 0, now);
                rep_ms = now + 220;
                dirty = 1;
            }

            if ((int)(now - stick_ms) >= 0) {
                int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
                const char *sk = sy > 520 ? "up" : sy < -520 ? "down" : sx < -520 ? "left" : sx > 520 ? "right" : NULL;
                if (sk) {
                    enqueue_cmd(sk, 0, 0, now);
                    feedback(now, 15, 0);
                    stick_ms = now + 260;
                    dirty = 1;
                }
            }
        }

        int tx = 0, ty = 0;
        int touched = wup_touch(&tx, &ty);
        if (touched && !touch_prev) {
            for (int i = 0; i < nhits; i++) {
                if (!in_r(tx, ty, hits[i].r)) continue;
                int act = hits[i].act, arg = hits[i].arg;
                if (act == ACT_QUIT) goto quit_app;
                if (act == ACT_FB_KEY && hits[i].sarg) {
                    enqueue_cmd(hits[i].sarg, long_mode, 0, now);
                    long_mode = 0;
                    feedback(now, 25, 1); dirty = 1;
                } else if (act == ACT_FB_LONG_TOGGLE) {
                    long_mode = !long_mode;
                    feedback(now, 20, long_mode); dirty = 1;
                } else if (act == ACT_VOL_UP) {
                    send_volume(+1, now); feedback(now, 20, 1); dirty = 1;
                } else if (act == ACT_VOL_DOWN) {
                    send_volume(-1, now); feedback(now, 20, 0); dirty = 1;
                } else if (act == ACT_MUTE) {
                    send_mute(now); feedback(now, 25, 1); dirty = 1;
                } else if (act == ACT_TV_IR_KEY) {
                    if (cfg.tv_brand > 0) {
                        tx_flash_until = now + 180;
                        tv_ir_send(cfg.tv_brand, arg);
                        feedback(now, 25, 1); dirty = 1;
                    }
                } else if (act == ACT_TAB) {
                    cur_tab = arg; fav_edit = 0;
                    feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_THEME) {
                    cfg.theme = (cfg.theme + 1) % THEME_COUNT;
                    cfg_save(); feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_NIGHT) {
                    cfg.night_dim = !cfg.night_dim;
                    apply_backlight(); cfg_save(); feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_FAV_GO) {
                    enqueue_channel(favs[arg].num, now);
                    feedback(now, 30, 1); dirty = 1;
                } else if (act == ACT_FAV_EDIT_TOGGLE) {
                    fav_edit = !fav_edit;
                    snprintf(fav_buf, sizeof fav_buf, "%d", favs[fav_slot].num);
                    feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_FAV_PICK_SLOT) {
                    fav_slot = arg;
                    snprintf(fav_buf, sizeof fav_buf, "%d", favs[fav_slot].num);
                    feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_FAV_DIGIT) {
                    size_t l = strlen(fav_buf);
                    if (l < 3) { fav_buf[l] = (char)arg; fav_buf[l + 1] = 0; }
                    feedback(now, 12, 0); dirty = 1;
                } else if (act == ACT_FAV_BACKSP) {
                    size_t l = strlen(fav_buf);
                    if (l > 0) fav_buf[l - 1] = 0;
                    feedback(now, 12, 0); dirty = 1;
                } else if (act == ACT_FAV_SAVE) {
                    int v = atoi(fav_buf);
                    if (v >= 1 && v <= 999) { favs[fav_slot].num = v; favs_save(); }
                    feedback(now, 30, 1); dirty = 1;
                } else if (act == ACT_CFG_MODE) {
                    cfg.mode = arg;
                    cfg_field = (arg == MODE_HID) ? 0 : 1;
                    cfg_save();
                    enqueue_cmd("__RECONN__", 0, 0, now);
                    feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_CFG_FIELD) {
                    cfg_field = arg;
                    feedback(now, 12, 0); dirty = 1;
                } else if (act == ACT_CFG_CHAR) {
                    char *dst = (cfg_field == 0) ? cfg.ip : cfg.code;
                    size_t maxl = (cfg_field == 0) ? 15u : 8u;
                    size_t l = strlen(dst);
                    if (l < maxl && (cfg_field == 0 || arg != '.')) {
                        dst[l] = (char)arg; dst[l + 1] = 0;
                        cfg_save();
                    }
                    feedback(now, 12, 0); dirty = 1;
                } else if (act == ACT_CFG_BACKSP) {
                    char *dst = (cfg_field == 0) ? cfg.ip : cfg.code;
                    size_t l = strlen(dst);
                    if (l > 0) { dst[l - 1] = 0; cfg_save(); }
                    feedback(now, 12, 0); dirty = 1;
                } else if (act == ACT_CFG_CLEAR) {
                    cfg.code[0] = 0;
                    cfg_save(); feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_CFG_SCAN) {
                    cfg.mode = MODE_HID;
                    cfg_save();
                    enqueue_cmd("__SCAN__", 0, 0, now);
                    feedback(now, 25, 1); dirty = 1;
                } else if (act == ACT_CFG_TEST) {
                    cfg_save();
                    if (cfg.mode == MODE_HID && !hid_ctx.connected) enqueue_cmd("__RECONN__", 0, 0, now);
                    enqueue_cmd("vol_inc", 0, 0, now);
                    feedback(now, 30, 1); dirty = 1;
                } else if (act == ACT_TV_BRAND_PREV) {
                    cfg.tv_brand = (cfg.tv_brand + N_TV_IR - 1) % N_TV_IR;
                    if (cfg.tv_brand == 0) cfg.vol_tv_ir = 0;
                    cfg_save(); feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_TV_BRAND_NEXT) {
                    cfg.tv_brand = (cfg.tv_brand + 1) % N_TV_IR;
                    if (cfg.tv_brand == 0) cfg.vol_tv_ir = 0;
                    cfg_save(); feedback(now, 15, 0); dirty = 1;
                } else if (act == ACT_VOL_TV_TOGGLE) {
                    if (cfg.tv_brand > 0) {
                        cfg.vol_tv_ir = !cfg.vol_tv_ir;
                        cfg_save(); feedback(now, 20, cfg.vol_tv_ir); dirty = 1;
                    }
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
    net_quit = 1;
    if (q_sem >= 0) wup_sem_signal(q_sem);
    if (net_tid >= 0) wup_thread_join(net_tid, 600);
    wup_rumble(0);
    wup_backlight(wup_backlight_level());
    return 0;
}
