/* HelioTrack S3 v3.0 PRO — Pupitre SCADA / HMI industriel pour Solar Tracker ESP32-S3-R8.
 * 100 % compatible avec programme/web_mobile.h (0 modification firmware ESP32-S3) :
 *   - 3 Themes HMI         : Industriel Bleu Nuit, Cockpit Ambre SCADA, Exterieur Jour (haute lisibilite)
 *   - Onglet 1 (Tableau)   : ST7920 128x64 matriciel sans bordure (3x -> clic 6x plein ecran), 6 cartes + jauges,
 *                            Boussole Solaire & Horizon MPU-6050 temps reel
 *   - Onglet 2 (Pilote)    : Pad tactile geant + stick/croix (homme-mort 400 ms), grand Horizon, INA226 0..4.5A, 5 LEDs
 *   - Onglet 3 (Courbes)   : Grapheur SCADA temps reel (120 pts, 10 min) Vent/Puissance/Batterie/Courant + Export CSV
 *   - Onglet 4 (Reglages)  : Parametres NVS (V1/V2/V3/tx), 3 profils, GPS Astro (Lat/Lon), options I2C, carrousel, langue, reboot
 *   - Onglet 5 (Journal)   : 20 evenements controleur (/api/logs), statut SMS Free Mobile (/api/sms) & SMS Test
 *   - Station Pro          : Barres Wi-Fi, Batterie GamePad, Verrouillage Pupitre (Lock / L+R), Mode Kiosque 3 m,
 *                            Bandeau d'alarme dynamique, Retour tactile boutons, Mode Nuit 15% (ZR), Sons 48 kHz (ZL). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "wup_hw.h"
#include "../common/sfx.h"

WUP_APP("HelioTrack S3");

/* ---- Industrial HMI Theme Palette ---- */
typedef struct {
    const char *name;
    const char *short_name;
    int is_light;
    uint32_t bg_top, bg_bot;
    px_t bar_bg, bar_ln;
    px_t card_bg, card_in, card_bd;
    px_t btn_bg, btn_bd, btn_fg;
    px_t accent, accent_bg, accent_bd;
    px_t brand, txt, sub, grid;
    px_t ok_txt, warn_txt, err_txt, info_txt;
} theme_t;

static const theme_t THEMES[3] = {
    { /* 0: Industriel Bleu Nuit */
        "Bleu Nuit", "Bleu", 0,
        C24(10, 16, 30), C24(16, 24, 44),
        RGB(14, 22, 40), RGB(42, 62, 102),
        RGB(16, 24, 44), RGB(22, 32, 56), RGB(42, 60, 96),
        RGB(24, 36, 62), RGB(56, 78, 118), RGB(236, 246, 255),
        RGB(0, 198, 255), RGB(0, 134, 206), RGB(92, 212, 255),
        RGB(255, 196, 54), RGB(226, 238, 255), RGB(138, 166, 208), RGB(34, 52, 86),
        RGB(76, 232, 152), RGB(255, 206, 68), RGB(255, 88, 92), RGB(84, 210, 255)
    },
    { /* 1: Cockpit Ambre SCADA */
        "Cockpit Ambre", "Ambre", 0,
        C24(16, 13, 10), C24(26, 20, 14),
        RGB(22, 17, 12), RGB(114, 78, 30),
        RGB(26, 20, 14), RGB(36, 28, 19), RGB(104, 72, 30),
        RGB(40, 30, 18), RGB(136, 94, 36), RGB(255, 242, 212),
        RGB(255, 184, 44), RGB(194, 112, 16), RGB(255, 212, 96),
        RGB(255, 200, 62), RGB(255, 238, 204), RGB(196, 158, 104), RGB(76, 54, 28),
        RGB(122, 232, 126), RGB(255, 194, 54), RGB(255, 92, 76), RGB(255, 186, 66)
    },
    { /* 2: Exterieur Jour (Haute Lisibilite Soleil) */
        "Exterieur Jour", "Jour", 1,
        C24(234, 240, 248), C24(218, 228, 242),
        RGB(248, 251, 255), RGB(164, 184, 212),
        RGB(250, 252, 255), RGB(232, 239, 248), RGB(164, 182, 210),
        RGB(224, 234, 246), RGB(126, 150, 186), RGB(14, 26, 46),
        RGB(0, 110, 202), RGB(0, 116, 204), RGB(0, 82, 160),
        RGB(186, 94, 0), RGB(14, 24, 42), RGB(72, 92, 124), RGB(192, 206, 224),
        RGB(12, 146, 76), RGB(188, 104, 0), RGB(204, 34, 46), RGB(0, 112, 204)
    }
};

/* ---- Shared tracker telemetry ---- */
typedef struct {
    int online;
    int st, lang;
    char label[28];
    float vE, vW, vN, vS;
    float v1, v2, v3, kf;
    int tx, ty;
    float windKmh, limKmh, vSys;
    int lim, rlE, rlW, rlN, rlS;
    int page, autoC, cMask, blPerm;
    int mFl, hAs, buz;
    int mpu, rtc, ina, astOk, astOn;
    float roll, pitch, mpuT, rtcT, cpuT;
    float currA, powW, wh;
    float astAz, astEl;
    float lat, lon;
    int rssi;
} tracker_t;

typedef struct { uint32_t ms; char msg[72]; } evlog_t;
typedef struct {
    int loaded, staOk, en;
    int aw, ab, al, ar, cd, code;
    char staIp[24], ssid[36], user[24], last[72];
} sms_info_t;

static tracker_t T;
static uint8_t lcd_buf[1024];
static volatile int lcd_valid = 0;
static volatile uint32_t net_rx_count = 0;

/* ---- SCADA History Ring Buffer (120 samples x 5 s = 10 min) ---- */
#define HIST_MAX 120
typedef struct {
    uint32_t ts_s;
    float wind, pow, batt, curr;
} hist_pt_t;

static hist_pt_t hist_ring[HIST_MAX];
static int hist_head = 0;
static int hist_count = 0;
static uint32_t last_hist_ms = 0;

#define MAX_LOGS 20
static evlog_t ev_logs[MAX_LOGS];
static volatile int ev_count = 0;
static sms_info_t sms_inf;

/* Editable NVS config mirror */
static int cfg_synced = 0;
static float ed_v2_kmh = 31.0f;
static float ed_v1     = 0.05f;
static float ed_v3     = 1.80f;
static int   ed_tx     = 120;

static char host_ip[24] = "192.168.1.9";
static volatile int cur_tab = 0;       /* 0 Tableau, 1 Pilote, 2 Courbes, 3 Reglages, 4 Journal */
static volatile int net_ready = 0;
static volatile int stop_flag = 0;
static volatile int ip_changed = 0;
static volatile int last_http_err = 0;
static volatile int want_scan = 0;
static volatile int scan_pct  = 0;
static volatile int scan_found = 0;
static volatile int want_logs_sms = 0;
static char scan_msg[56] = "";

/* One-shot command queue */
static char pending_cmd[180];
static volatile int has_cmd = 0;

/* Active jog: 0=NONE, 1=N, 2=S, 3=E, 4=W */
static volatile int want_jog = 0;
static volatile int force_stop_jog = 0;

/* UI & Pro Station state */
static int theme_idx = 0;
static int lock_mode = 0;
static int kiosk_mode = 0;
static volatile int lcd_zoom = 0;
static int modal_ip = 0;
static int modal_gps = 0;
static int modal_reboot = 0;
static int night_mode = 0;
static int mute_alerts = 0;
static int log_scroll = 0;

static char ip_edit[24] = "";
static char gps_lat_ed[20] = "49.513289";
static char gps_lon_ed[20] = "5.373166";
static int  gps_field = 0; /* 0 = Lat, 1 = Lon */

static char toast_txt[72] = "";
static uint32_t toast_until = 0;
static int g_touch_now = 0, g_tx = 0, g_ty = 0;
static int gp_batt = -1, gp_chg = 0;

static const theme_t *TH(void) { return &THEMES[theme_idx % 3]; }

static const char *PAGE_NAMES[8] = {
    "1.Rad", "2.Vent", "3.Enr", "4.Ver", "5.WiFi", "6.Prd", "7.Acc", "8.Tem"
};
static const char *STATE_NAMES[10] = {
    "SUIVI AUTO", "RET. SOLEIL", "NUAGES", "REPOS NUIT", "VEILLE NUIT",
    "ALERTE VENT", "BLOC. VENT", "MANUEL MT", "REGLAGES", "NEIGE / NET."
};
static const char *LANG_CODES[5] = { "FR", "EN", "IT", "CN", "RU" };

static void show_toast(const char *s) {
    snprintf(toast_txt, sizeof toast_txt, "%s", s);
    toast_until = wup_us() / 1000u + 2400u;
}

/* ---- Persistent IP & Prefs ---- */
static void save_dir_init(void) {
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/heliotrack");
}
static void ip_load(void) {
    if (!wup_fs_ok()) return;
    char buf[32];
    int n = fs_read("/save/heliotrack/ip.txt", 0, buf, sizeof buf - 1);
    if (n > 6) {
        buf[n] = 0;
        while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) buf[--n] = 0;
        struct in_addr a;
        if (inet_pton(AF_INET, buf, &a) == 1) snprintf(host_ip, sizeof host_ip, "%s", buf);
    }
    n = fs_read("/save/heliotrack/prefs.txt", 0, buf, sizeof buf - 1);
    if (n > 0) {
        buf[n] = 0;
        int ti = 0, lk = 0;
        if (sscanf(buf, "%d %d", &ti, &lk) >= 1) {
            if (ti >= 0 && ti < 3) theme_idx = ti;
            lock_mode = lk ? 1 : 0;
        }
    }
}
static void ip_save(void) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    fs_write("/save/heliotrack/ip.txt", host_ip, (uint32_t)strlen(host_ip));
}
static void prefs_save(void) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    char b[24];
    int n = snprintf(b, sizeof b, "%d %d\n", theme_idx, lock_mode);
    fs_write("/save/heliotrack/prefs.txt", b, (uint32_t)n);
}

/* Export SCADA history ring buffer to /save/heliotrack/scada.csv (accessible via http://GamePad_IP/) */
static int hist_export_csv(void) {
    if (!wup_fs_ok() || hist_count == 0) return -1;
    save_dir_init();
    static char csv[6144];
    int o = snprintf(csv, sizeof csv, "temps_s;vent_kmh;puissance_W;batterie_V;courant_A\n");
    int start = (hist_count < HIST_MAX) ? 0 : hist_head;
    for (int i = 0; i < hist_count && o < (int)sizeof csv - 64; i++) {
        const hist_pt_t *p = &hist_ring[(start + i) % HIST_MAX];
        o += snprintf(csv + o, sizeof csv - (size_t)o, "%u;%.1f;%.1f;%.2f;%.2f\n",
                      (unsigned)p->ts_s, p->wind, p->pow, p->batt, p->curr);
    }
    return fs_write("/save/heliotrack/scada.csv", csv, (uint32_t)o);
}

/* ---- HTTP/1.1 client (lwIP FIONBIO + poll before recv) ---- */
static int tcp_connect_tmo(const char *ip, int port, int tmo_ms) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -10;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip, &sa.sin_addr) != 1) { close(fd); return -11; }

    int nb = 1;
    ioctl(fd, FIONBIO, &nb);
    int r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    if (r < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) { close(fd); return -12; }
    if (r < 0) {
        struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
        int pr = poll(&pfd, 1, tmo_ms);
        if (pr <= 0) { close(fd); return -13; }
        int err = 0; socklen_t el = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) < 0 || err != 0) { close(fd); return -14; }
    }
    nb = 0;
    ioctl(fd, FIONBIO, &nb);
    return fd;
}

static int http_req(const char *ip, const char *method, const char *path,
                    uint8_t *out, int out_max, int tmo_ms) {
    int fd = tcp_connect_tmo(ip, 80, tmo_ms);
    if (fd < 0) return fd;

    char req[320];
    int is_post = (method[0] == 'P');
    int rn = snprintf(req, sizeof req,
        "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: HelioTrack-WUP/3.0\r\n%sConnection: close\r\n\r\n",
        method, path, ip, is_post ? "Content-Length: 0\r\n" : "");
    if (send(fd, req, (size_t)rn, 0) != rn) { close(fd); return -20; }

    static uint8_t rx[3072];
    int total = 0, hdr_end = -1;
    while (total < (int)sizeof rx && !stop_flag) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
        int pr = poll(&pfd, 1, tmo_ms);
        if (pr <= 0) break;
        int n = (int)recv(fd, rx + total, (size_t)((int)sizeof rx - total), 0);
        if (n <= 0) break;
        total += n;
        if (hdr_end < 0 && total >= 4) {
            for (int i = 0; i <= total - 4; i++) {
                if (rx[i] == '\r' && rx[i + 1] == '\n' && rx[i + 2] == '\r' && rx[i + 3] == '\n') {
                    hdr_end = i + 4;
                    break;
                }
            }
        }
        if (hdr_end >= 0 && out && total - hdr_end >= out_max) break;
    }
    close(fd);
    if (hdr_end < 0) return -21;
    if (total < 12 || memcmp(rx + 9, "200", 3) != 0) return -22;

    int body_n = total - hdr_end;
    if (out && out_max > 0) {
        if (body_n > out_max) body_n = out_max;
        if (body_n > 0) memcpy(out, rx + hdr_end, (size_t)body_n);
    }
    return body_n;
}

/* ---- JSON helpers ---- */
static int j_str(const char *js, const char *k, char *out, int cap) {
    char pat[32]; snprintf(pat, sizeof pat, "\"%s\":", k);
    const char *p = strstr(js, pat); if (!p) return 0;
    p += strlen(pat); while (*p == ' ') p++;
    if (*p != '"') return 0;
    p++; int o = 0;
    while (*p && *p != '"' && o + 1 < cap) {
        unsigned char c = (unsigned char)*p++;
        out[o++] = (c >= 32 && c <= 126) ? (char)c : ' ';
    }
    out[o] = 0; return 1;
}
static float j_flt(const char *js, const char *k, float def) {
    char pat[32]; snprintf(pat, sizeof pat, "\"%s\":", k);
    const char *p = strstr(js, pat); if (!p) return def;
    return (float)strtod(p + strlen(pat), NULL);
}
static int j_int(const char *js, const char *k, int def) {
    char pat[32]; snprintf(pat, sizeof pat, "\"%s\":", k);
    const char *p = strstr(js, pat); if (!p) return def;
    return (int)strtol(p + strlen(pat), NULL, 10);
}
static int j_bool(const char *js, const char *k) {
    char pat[32]; snprintf(pat, sizeof pat, "\"%s\":", k);
    const char *p = strstr(js, pat); if (!p) return 0;
    p += strlen(pat); while (*p == ' ') p++;
    return (p[0] == 't' || p[0] == '1');
}

static void sync_ed_from_T(void) {
    ed_v2_kmh = (T.limKmh >= 15.0f && T.limKmh <= 65.0f) ? (float)((int)(T.limKmh + 0.5f)) : 31.0f;
    ed_v1     = (T.v1 >= 0.01f && T.v1 <= 0.40f) ? T.v1 : 0.05f;
    ed_v3     = (T.v3 >= 0.50f && T.v3 <= 3.50f) ? T.v3 : 1.80f;
    ed_tx     = (T.tx >= 10 && T.tx <= 300) ? T.tx : 120;
    if (T.lat != 0.0f || T.lon != 0.0f) {
        snprintf(gps_lat_ed, sizeof gps_lat_ed, "%.6f", T.lat);
        snprintf(gps_lon_ed, sizeof gps_lon_ed, "%.6f", T.lon);
    }
    cfg_synced = 1;
}

static void hist_push(const tracker_t *t) {
    uint32_t now = wup_us() / 1000u;
    if (hist_count > 0 && now - last_hist_ms < 5000u) return;
    last_hist_ms = now;
    hist_ring[hist_head].ts_s = now / 1000u;
    hist_ring[hist_head].wind = t->windKmh;
    hist_ring[hist_head].pow  = t->powW;
    hist_ring[hist_head].batt = t->vSys;
    hist_ring[hist_head].curr = t->currA;
    hist_head = (hist_head + 1) % HIST_MAX;
    if (hist_count < HIST_MAX) hist_count++;
}

static void parse_status(const char *js) {
    tracker_t n;
    memset(&n, 0, sizeof n);
    n.online = 1;
    n.st   = j_int(js, "st", 0);
    n.lang = j_int(js, "lang", 0);
    if (!j_str(js, "label", n.label, sizeof n.label) || !n.label[0])
        snprintf(n.label, sizeof n.label, "%s", (n.st >= 0 && n.st < 10) ? STATE_NAMES[n.st] : "ACTIF");
    n.vE = j_flt(js, "vE", 0); n.vW = j_flt(js, "vW", 0);
    n.vN = j_flt(js, "vN", 0); n.vS = j_flt(js, "vS", 0);
    n.v1 = j_flt(js, "v1", 0.05f); n.v2 = j_flt(js, "v2", 0.62f); n.v3 = j_flt(js, "v3", 1.80f);
    n.kf = j_flt(js, "kf", 14.1f); if (n.kf < 1.0f) n.kf = 14.1f;
    n.tx = j_int(js, "tx", 120); n.ty = j_int(js, "ty", 120);
    n.windKmh = j_flt(js, "windKmh", 0);
    n.limKmh  = j_flt(js, "limKmh", 31.0f);
    n.vSys    = j_flt(js, "vSys", 0);
    n.lim     = j_bool(js, "lim");
    n.rlE     = j_bool(js, "rlE"); n.rlW = j_bool(js, "rlW");
    n.rlN     = j_bool(js, "rlN"); n.rlS = j_bool(js, "rlS");
    n.page    = j_int(js, "page", 0);
    n.autoC   = j_bool(js, "autoC");
    n.cMask   = j_int(js, "cMask", 255);
    n.blPerm  = j_bool(js, "blPerm");
    n.mFl     = j_bool(js, "mFl");
    n.hAs     = j_bool(js, "hAs");
    n.buz     = j_bool(js, "buz");
    n.rssi    = j_int(js, "rssi", 0);
    n.mpu     = j_bool(js, "mpu");
    n.roll    = j_flt(js, "roll", 0);
    n.pitch   = j_flt(js, "pitch", 0);
    n.mpuT    = j_flt(js, "mpuT", 0);
    n.rtc     = j_bool(js, "rtc");
    n.rtcT    = j_flt(js, "rtcT", 0);
    n.cpuT    = j_flt(js, "cpuT", 0);
    n.ina     = j_bool(js, "ina");
    n.currA   = j_flt(js, "currA", 0);
    n.powW    = j_flt(js, "powW", 0);
    n.wh      = j_flt(js, "wh", 0);
    n.astOk   = j_bool(js, "astOk");
    n.astAz   = j_flt(js, "astAz", 0);
    n.astEl   = j_flt(js, "astEl", 0);
    n.astOn   = j_bool(js, "astOn");
    n.lat     = j_flt(js, "lat", 49.513289f);
    n.lon     = j_flt(js, "lon", 5.373166f);
    T = n;
    net_rx_count++;
    hist_push(&n);
    if (!cfg_synced) sync_ed_from_T();
}

static void parse_logs(const char *js) {
    int cnt = 0;
    const char *p = js;
    while (cnt < MAX_LOGS && (p = strstr(p, "{\"ms\":")) != NULL) {
        p += 6;
        uint32_t ms = (uint32_t)strtoul(p, NULL, 10);
        const char *m = strstr(p, "\"msg\":\"");
        if (!m) break;
        m += 7;
        int o = 0;
        while (*m && *m != '"' && o + 1 < (int)sizeof ev_logs[0].msg) {
            unsigned char c = (unsigned char)*m++;
            ev_logs[cnt].msg[o++] = (c >= 32 && c <= 126) ? (char)c : ' ';
        }
        ev_logs[cnt].msg[o] = 0;
        ev_logs[cnt].ms = ms;
        cnt++;
        p = m;
    }
    ev_count = cnt;
}

static void parse_sms(const char *js) {
    sms_info_t s;
    memset(&s, 0, sizeof s);
    s.loaded = 1;
    s.staOk = j_bool(js, "staOk");
    s.en    = j_bool(js, "en");
    s.aw    = j_bool(js, "aw");
    s.ab    = j_bool(js, "ab");
    s.al    = j_bool(js, "al");
    s.ar    = j_bool(js, "ar");
    s.cd    = j_int(js, "cd", 15);
    s.code  = j_int(js, "code", 0);
    j_str(js, "staIp", s.staIp, sizeof s.staIp);
    j_str(js, "ssid",  s.ssid,  sizeof s.ssid);
    j_str(js, "user",  s.user,  sizeof s.user);
    j_str(js, "last",  s.last,  sizeof s.last);
    sms_inf = s;
}

static int probe_heliotrack(const char *ip) {
    uint8_t buf[256];
    int n = http_req(ip, "GET", "/api/status", buf, sizeof buf - 1, 400);
    if (n > 20) {
        buf[n] = 0;
        if (strstr((char *)buf, "\"vSys\"") && strstr((char *)buf, "\"windKmh\"")) return 1;
    }
    return 0;
}

static void do_lan_scan(void) {
    uint32_t my = wup_net_ip();
    if (!my) { snprintf(scan_msg, sizeof scan_msg, "Wi-Fi GamePad non connecte !"); want_scan = 0; return; }
    unsigned a = my & 0xFFu, b = (my >> 8) & 0xFFu, c = (my >> 16) & 0xFFu, self = (my >> 24) & 0xFFu;
    snprintf(scan_msg, sizeof scan_msg, "Scan %u.%u.%u.1-254...", a, b, c);
    scan_pct = 0; scan_found = 0;

    if (probe_heliotrack("192.168.4.1")) {
        snprintf(host_ip, sizeof host_ip, "192.168.4.1"); ip_save();
        snprintf(scan_msg, sizeof scan_msg, "Trouve (AP) : 192.168.4.1");
        scan_found = 1; scan_pct = 100; want_scan = 0; return;
    }

    const int B = 6;
    for (int base = 1; base <= 254 && want_scan && !stop_flag; base += B) {
        struct pollfd pfds[6]; char ips[6][24]; int cnt = 0;
        for (int k = 0; k < B && base + k <= 254; k++) {
            int h = base + k;
            if ((unsigned)h == self) continue;
            int fd = socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0) continue;
            int nb = 1; ioctl(fd, FIONBIO, &nb);
            snprintf(ips[cnt], sizeof ips[0], "%u.%u.%u.%d", a, b, c, h);
            struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
            sa.sin_family = AF_INET; sa.sin_port = htons(80);
            inet_pton(AF_INET, ips[cnt], &sa.sin_addr);
            connect(fd, (struct sockaddr *)&sa, sizeof sa);
            pfds[cnt].fd = fd; pfds[cnt].events = POLLOUT; pfds[cnt].revents = 0;
            cnt++;
        }
        int open_idx[6], nopen = 0;
        if (cnt > 0 && poll(pfds, (nfds_t)cnt, 110) > 0) {
            for (int k = 0; k < cnt; k++) {
                if (pfds[k].revents & POLLOUT) {
                    int err = 0; socklen_t el = sizeof err;
                    if (getsockopt(pfds[k].fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0)
                        open_idx[nopen++] = k;
                }
            }
        }
        for (int k = 0; k < cnt; k++) close(pfds[k].fd);
        for (int k = 0; k < nopen && want_scan && !stop_flag; k++) {
            if (probe_heliotrack(ips[open_idx[k]])) {
                snprintf(host_ip, sizeof host_ip, "%s", ips[open_idx[k]]);
                ip_save();
                snprintf(scan_msg, sizeof scan_msg, "Trouve : %s", host_ip);
                scan_found = 1; scan_pct = 100; want_scan = 0; return;
            }
        }
        scan_pct = (base * 100) / 254;
    }
    if (want_scan) snprintf(scan_msg, sizeof scan_msg, "Aucun HelioTrack trouve");
    scan_pct = 100; want_scan = 0;
}

/* ---- Background network thread ---- */
static void net_thread(void *arg) {
    (void)arg;
    if (wup_net_init() < 0) { net_ready = -1; return; }
    net_ready = 1;

    uint32_t last_status_ms = 0, last_lcd_ms = 0, last_jog_ms = 0, last_logs_ms = 0;
    int prev_jog = 0, fail_streak = 0;

    while (!stop_flag) {
        if (want_scan) {
            do_lan_scan();
            last_status_ms = 0; last_lcd_ms = 0; fail_streak = 0;
            continue;
        }
        if (ip_changed) {
            ip_changed = 0; fail_streak = 0; last_http_err = 0; cfg_synced = 0;
            last_status_ms = 0; last_lcd_ms = 0; last_logs_ms = 0;
        }

        uint32_t now = wup_us() / 1000u;

        /* 1. Jog keep-alive / immediate STOP (400 ms dead-man watchdog) */
        int j = want_jog;
        if (force_stop_jog) {
            force_stop_jog = 0; j = 0; prev_jog = 0;
            http_req(host_ip, "POST", "/api/jog?d=STOP", NULL, 0, 350);
            last_jog_ms = wup_us() / 1000u;
        } else if (j != prev_jog || (j != 0 && now - last_jog_ms >= 170u)) {
            static const char *JPATH[5] = {
                "/api/jog?d=STOP", "/api/jog?d=N", "/api/jog?d=S", "/api/jog?d=E", "/api/jog?d=W"
            };
            http_req(host_ip, "POST", JPATH[j], NULL, 0, 350);
            prev_jog = j;
            last_jog_ms = wup_us() / 1000u;
        }

        /* 2. Priority one-shot command */
        if (has_cmd) {
            char cmd[180]; snprintf(cmd, sizeof cmd, "%s", pending_cmd);
            has_cmd = 0;
            int r = http_req(host_ip, "POST", cmd, NULL, 0, 800);
            if (r >= 0) { last_status_ms = 0; last_lcd_ms = 0; last_logs_ms = 0; }
        }

        /* 3. Telemetry poll */
        now = wup_us() / 1000u;
        uint32_t st_int = T.online ? (cur_tab == 1 ? 350u : 550u) : 1200u;
        if (now - last_status_ms >= st_int) {
            static uint8_t js[1536];
            int n = http_req(host_ip, "GET", "/api/status", js, sizeof js - 1, 900);
            if (n > 20) {
                js[n] = 0;
                if (strstr((char *)js, "\"vSys\"")) {
                    parse_status((char *)js);
                    fail_streak = 0; last_http_err = 0;
                } else last_http_err = -30;
            } else {
                last_http_err = n;
                if (++fail_streak >= 2) { T.online = 0; lcd_valid = 0; }
            }
            last_status_ms = wup_us() / 1000u;
        }

        /* 4. Live ST7920 128x64 mirror (Tab 0 or Fullscreen Zoom) */
        now = wup_us() / 1000u;
        uint32_t lcd_int = lcd_zoom ? 250u : 450u;
        if (T.online && (cur_tab == 0 || lcd_zoom) && !kiosk_mode && want_jog == 0 && now - last_lcd_ms >= lcd_int) {
            static uint8_t tmp[1024];
            int n = http_req(host_ip, "GET", "/api/lcd", tmp, 1024, 650);
            if (n == 1024) { memcpy(lcd_buf, tmp, 1024); lcd_valid = 1; }
            last_lcd_ms = wup_us() / 1000u;
        }

        /* 5. Logs & SMS poll (Tab 4 or manual refresh) */
        now = wup_us() / 1000u;
        if (T.online && (want_logs_sms || (cur_tab == 4 && now - last_logs_ms >= 2500u))) {
            want_logs_sms = 0;
            static uint8_t lbuf[2600];
            int nl = http_req(host_ip, "GET", "/api/logs", lbuf, sizeof lbuf - 1, 900);
            if (nl > 1) { lbuf[nl] = 0; parse_logs((char *)lbuf); }
            int ns = http_req(host_ip, "GET", "/api/sms", lbuf, sizeof lbuf - 1, 700);
            if (ns > 10) { lbuf[ns] = 0; parse_sms((char *)lbuf); }
            last_logs_ms = wup_us() / 1000u;
        }

        wup_thread_sleep(25);
    }

    if (prev_jog != 0) http_req(host_ip, "POST", "/api/jog?d=STOP", NULL, 0, 300);
}

/* ---- Sound effects palette (48 kHz stereo PCM) ---- */
static void snd_click(void)      { if (!mute_alerts) sfx_tone(620, 740, 18, 5600, 0); }
static void snd_page(void)       { if (!mute_alerts) sfx_tone(820, 940, 14, 5200, 0); }
static void snd_tab(int idx)     { if (!mute_alerts) sfx_tone(450 + idx * 75, 550 + idx * 75, 22, 6400, 0); }
static void snd_zoom(int in)     { if (!mute_alerts) sfx_tone(in ? 480 : 860, in ? 880 : 460, 38, 6800, 0); }
static void snd_step(int up)     { if (!mute_alerts) sfx_tone(up ? 660 : 580, up ? 780 : 460, 16, 5500, 0); }
static void snd_jog_start(void)  { if (!mute_alerts) sfx_tone(320, 440, 28, 7000, 0); }
static void snd_stop(void)       { if (!mute_alerts) sfx_tone(280, 140, 44, 8800, 1); }
static void snd_err(void)        { if (!mute_alerts) sfx_tone(240, 175, 55, 8200, 1); }
static void snd_ok(void) {
    if (mute_alerts) return;
    static const int f[3] = { 587, 740, 880 };
    sfx_arp(f, 3, 38, 7800, 0);
}
static void snd_connect(void) {
    if (mute_alerts) return;
    static const int f[3] = { 523, 659, 784 };
    sfx_arp(f, 3, 46, 8200, 0);
}
static void snd_disconnect(void) {
    if (mute_alerts) return;
    static const int f[2] = { 440, 311 };
    sfx_arp(f, 2, 55, 7600, 0);
}
static void snd_alert(void) {
    if (mute_alerts) return;
    static const int f[2] = { 988, 740 };
    sfx_arp(f, 2, 68, 10500, 1);
}

static int check_unlocked(void) {
    if (!lock_mode) return 1;
    snd_err();
    show_toast("Pupitre verrouille ! Touchez [VERR.] ou L+R");
    return 0;
}

static void queue_cmd(const char *path) {
    snprintf(pending_cmd, sizeof pending_cmd, "%s", path);
    has_cmd = 1;
    if (strstr(path, "/api/config") || strstr(path, "/api/profile") ||
        strstr(path, "/api/mpu/zero") || strstr(path, "/api/sms/test") || strstr(path, "lat="))
        snd_ok();
    else if (strstr(path, "/api/page") || strstr(path, "/api/key"))
        snd_page();
    else if (strstr(path, "/api/reboot"))
        snd_stop();
    else
        snd_click();
}

/* ---- Drawing primitives & HMI Widgets ---- */
static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

/* Tactile-reactive button: brightens & shifts +1 px when currently pressed */
static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t border, px_t fg) {
    int pressed = g_touch_now && in_rect(g_tx, g_ty, x, y, w, h);
    if (pressed) {
        bg = gfx_mix(bg, TH()->is_light ? RGB(0, 0, 0) : RGB(255, 255, 255), 52);
        border = TH()->accent;
    }
    int dy = pressed ? 1 : 0;
    gfx_rrect(x, y + dy, w, h, 8, bg, 256);
    if (border != bg) gfx_rrect_outline(x, y + dy, w, h, 8, pressed ? 2 : 1, border);
    gfx_text_c(&font_small, x + w / 2, y + dy + h / 2 + 5, lbl, fg);
}

static void draw_line_seg(int x0, int y0, int x1, int y1, int thick, px_t col) {
    int dx = x1 - x0, dy = y1 - y0;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++) {
        int px = x0 + (dx * i) / steps;
        int py = y0 + (dy * i) / steps;
        gfx_fill(px - thick / 2, py - thick / 2, thick, thick, col);
    }
}

/* Estimate 12V or 24V battery percentage (0..100) */
static int batt_pct(float v) {
    if (v < 5.0f) return 0;
    float lo = (v > 18.0f) ? 22.8f : 11.4f;
    float hi = (v > 18.0f) ? 26.8f : 13.4f;
    int p = (int)((v - lo) * 100.0f / (hi - lo));
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    return p;
}

static void draw_stat_card(int x, int y, int w, int h, const char *lbl, const char *val, const char *sub, px_t vcol) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);
    gfx_text(&font_small, x + 9, y + 16, lbl, th->sub);
    gfx_text(&font_body,  x + 9, y + 38, val, vcol);
    if (sub && sub[0]) gfx_text(&font_small, x + 9, y + 54, sub, th->sub);
}

/* Graphical 4-bar Wi-Fi signal strength meter */
static void draw_wifi_bars(int x, int y, int online, int rssi, uint32_t rx_blink) {
    const theme_t *th = TH();
    int bars = 0;
    if (online) {
        if (rssi == 0) bars = 4;       /* AP direct mode */
        else if (rssi >= -60) bars = 4;
        else if (rssi >= -72) bars = 3;
        else if (rssi >= -82) bars = 2;
        else bars = 1;
    }
    for (int i = 0; i < 4; i++) {
        int bh = 5 + i * 4;
        px_t c = (i < bars) ? (bars >= 3 ? th->ok_txt : (bars == 2 ? th->warn_txt : th->err_txt)) : th->grid;
        gfx_fill(x + i * 5, y + 17 - bh, 3, bh, c);
    }
    /* Tiny RX activity pulse dot */
    gfx_circle(x + 24, y + 13, 3, online ? ((rx_blink & 1) ? th->accent : th->ok_txt) : th->err_txt, 256);
}

/* Graphical GamePad Battery Icon + % */
static void draw_gp_batt(int x, int y) {
    const theme_t *th = TH();
    int pct = gp_batt;
    if (pct < 0) return;
    px_t col = gp_chg ? th->ok_txt : (pct <= 20 ? th->err_txt : (pct <= 45 ? th->warn_txt : th->txt));
    gfx_rrect_outline(x, y + 4, 24, 13, 3, 1, col);
    gfx_fill(x + 24, y + 7, 2, 7, col);
    int fw = (18 * pct) / 100;
    if (fw < 2 && pct > 0) fw = 2;
    if (fw > 0) gfx_fill(x + 3, y + 7, fw, 7, col);
    char b[12];
    snprintf(b, sizeof b, "%d%%%s", pct, gp_chg ? "+" : "");
    gfx_text(&font_small, x + 29, y + 15, b, th->sub);
}

/* Authentic borderless ST7920 cobalt-blue/white dot-matrix LCD renderer (scale=3 normal, 6 fullscreen) */
static void draw_st7920_scaled(int ox, int oy, int scale) {
    int lw = 128 * scale, lh = 64 * scale;
    px_t col_gap = RGB(14, 18, 86);
    px_t col_off = T.blPerm ? RGB(42, 56, 196) : RGB(34, 46, 174);
    px_t col_on  = RGB(248, 251, 255);

    gfx_fill(ox - 1, oy - 1, lw + 2, lh + 2, col_gap);

    px_t *fb = gfx_fb();
    static px_t row_px[128 * 6];
    int dot = scale - 1;
    size_t row_bytes = (size_t)lw * sizeof(px_t);

    if (!lcd_valid) {
        for (int x = 0; x < 128; x++) {
            px_t *p = row_px + x * scale;
            for (int dx = 0; dx < dot; dx++) p[dx] = col_off;
            p[dot] = col_gap;
        }
        for (int y = 0; y < 64; y++) {
            int py = oy + y * scale;
            for (int dy = 0; dy < dot; dy++)
                memcpy(fb + (py + dy) * GFX_W + ox, row_px, row_bytes);
            gfx_fill(ox, py + dot, lw, 1, col_gap);
        }
        int cx = ox + lw / 2, cy = oy + lh / 2;
        gfx_text_c(&font_body, cx, cy - 30, "ST7920 128x64 LIVE", RGB(242, 248, 255));
        char s[64];
        if (net_ready < 0) snprintf(s, sizeof s, "Wi-Fi non connecte sur le GamePad");
        else if (T.online) snprintf(s, sizeof s, "Connecte ! Chargement LCD...");
        else if (last_http_err != 0) snprintf(s, sizeof s, "%s : err %d (Pad: %s)", host_ip, (int)last_http_err, wup_net_ip_str());
        else snprintf(s, sizeof s, "Connexion a %s ...", host_ip);
        gfx_text_c(&font_small, cx, cy + 4, s, RGB(185, 220, 255));
        gfx_text_c(&font_small, cx, cy + 32,
                   scale >= 6 ? "Touchez l'ecran pour reduire" : "Touchez l'ecran pour agrandir (6x)",
                   RGB(145, 198, 255));
        return;
    }

    for (int y = 0; y < 64; y++) {
        const uint8_t *src = lcd_buf + y * 16;
        px_t *dst = row_px;
        for (int b = 0; b < 16; b++) {
            uint8_t bits = src[b];
            for (int k = 0; k < 8; k++) {
                px_t c = (bits & (0x80u >> k)) ? col_on : col_off;
                for (int dx = 0; dx < dot; dx++) dst[dx] = c;
                dst[dot] = col_gap;
                dst += scale;
            }
        }
        int py = oy + y * scale;
        for (int dy = 0; dy < dot; dy++)
            memcpy(fb + (py + dy) * GFX_W + ox, row_px, row_bytes);
        gfx_fill(ox, py + dot, lw, 1, col_gap);
    }
}

/* Graphical Solar Compass Widget */
static void draw_solar_compass(int x, int y, int w, int h) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);
    gfx_text_c(&font_small, x + w / 2, y + 17, "BOUSSOLE SOLAIRE", th->brand);

    int cx = x + w / 2, cy = y + h / 2 + 10;
    int R = (h < 165) ? 44 : 50;
    gfx_circle(cx, cy, R, th->card_in, 256);
    gfx_circle(cx, cy, R - 2, th->card_bd, 256);
    gfx_circle(cx, cy, R - 4, th->card_in, 256);
    gfx_fill(cx - R + 6, cy, (R - 6) * 2, 1, th->grid);
    gfx_fill(cx, cy - R + 6, 1, (R - 6) * 2, th->grid);

    gfx_text_c(&font_small, cx, cy - R - 3,      "N", T.rlN ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx, cy + R + 13,     "S", T.rlS ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx - R - 11, cy + 5, "W", T.rlW ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx + R + 11, cy + 5, "E", T.rlE ? th->warn_txt : th->sub);

    if (T.online) {
        float dx = (T.vE - T.vW) * 26.0f;
        float dy = -(T.vN - T.vS) * 26.0f;
        float lim = (float)(R - 14);
        if (dx > lim) dx = lim;
        if (dx < -lim) dx = -lim;
        if (dy > lim) dy = lim;
        if (dy < -lim) dy = -lim;
        int sx = cx + (int)dx, sy = cy + (int)dy;
        gfx_circle(sx, sy, 10, RGB(255, 186, 36), 120);
        gfx_circle(sx, sy, 6,  RGB(255, 224, 72), 256);
    } else {
        gfx_circle(cx, cy, 4, th->sub, 256);
    }
}

/* Graphical MPU-6050 Panel Tilt Horizon Widget */
static void draw_horizon(int x, int y, int w, int h, int big_mode) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);
    if (big_mode) gfx_text(&font_small, x + 14, y + 20, "HORIZON MPU-6050", th->accent);
    else gfx_text_c(&font_small, x + w / 2, y + 17, "HORIZON MPU-6050", th->accent);

    int cx = x + w / 2, cy = y + h / 2 + 4;
    int half = big_mode ? 86 : 54;

    gfx_fill(cx - half - 10, cy, (half + 10) * 2, 1, th->grid);
    gfx_fill(cx, cy - 34, 1, 68, th->grid);

    float roll = T.online ? T.roll : 0.0f;
    float pitch = T.online ? T.pitch : 0.0f;
    if (roll > 60.0f) roll = 60.0f;
    if (roll < -60.0f) roll = -60.0f;
    if (pitch > 60.0f) pitch = 60.0f;
    if (pitch < -60.0f) pitch = -60.0f;

    float rad = roll * 0.01745329f;
    int dx = (int)(cosf(rad) * (float)half);
    int dy = (int)(sinf(rad) * (float)half);
    int py_off = -(int)(pitch * (big_mode ? 0.65f : 0.42f));

    gfx_fill(cx - 3, cy + 2, 6, big_mode ? 40 : 28, th->sub);
    gfx_rrect(cx - 18, cy + (big_mode ? 38 : 26), 36, 6, 3, th->card_bd, 256);

    px_t pcol = (T.st == 5 || T.st == 6) ? th->err_txt : th->accent;
    draw_line_seg(cx - dx, cy + py_off - dy, cx + dx, cy + py_off + dy, big_mode ? 5 : 4, pcol);
    gfx_circle(cx, cy + py_off, big_mode ? 6 : 5, RGB(255, 214, 72), 256);

    char lbl[48];
    if (T.online && T.mpu) {
        if (big_mode) snprintf(lbl, sizeof lbl, "Roll: %+.1f deg   Pitch: %+.1f deg", T.roll, T.pitch);
        else snprintf(lbl, sizeof lbl, "R: %+.1f   P: %+.1f", T.roll, T.pitch);
    } else {
        snprintf(lbl, sizeof lbl, big_mode ? "Roll: --   Pitch: --" : "R: --   P: --");
    }
    gfx_text_c(&font_small, x + w / 2, y + h - 10, lbl, th->txt);
}

/* ---- SCADA Chart Widget (Line + Shaded Fill + Threshold + Min/Avg/Max) ---- */
static void draw_scada_chart(int x, int y, int w, int h, const char *title, const char *unit,
                             int field_id, float y_min, float y_max, float ref_val,
                             px_t line_col, px_t ref_col) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);

    /* Compute Min / Avg / Max / Cur from ring buffer */
    float vmin = 99999.0f, vmax = -99999.0f, vsum = 0.0f, vcur = 0.0f;
    int start = (hist_count < HIST_MAX) ? 0 : hist_head;
    for (int i = 0; i < hist_count; i++) {
        const hist_pt_t *p = &hist_ring[(start + i) % HIST_MAX];
        float v = (field_id == 0) ? p->wind : (field_id == 1 ? p->pow : (field_id == 2 ? p->batt : p->curr));
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
        vsum += v;
        vcur = v;
    }
    float vavg = hist_count > 0 ? (vsum / (float)hist_count) : 0.0f;
    if (hist_count > 0 && vmax > y_max * 0.92f) y_max = vmax * 1.15f;
    if (y_max <= y_min + 0.1f) y_max = y_min + 1.0f;

    gfx_text(&font_small, x + 10, y + 18, title, line_col);
    char hdr[64];
    if (hist_count > 0) {
        if (field_id >= 2) snprintf(hdr, sizeof hdr, "%.2f%s  (m:%.2f M:%.2f)", vcur, unit, vmin, vmax);
        else snprintf(hdr, sizeof hdr, "%.1f%s  (moy:%.1f M:%.1f)", vcur, unit, vavg, vmax);
    } else {
        snprintf(hdr, sizeof hdr, "En attente de donnees...");
    }
    int hw = gfx_text_w(&font_small, hdr);
    gfx_text(&font_small, x + w - hw - 10, y + 18, hdr, th->txt);

    int gx = x + 10, gy = y + 26, gw = w - 20, gh = h - 36;
    gfx_rrect(gx, gy, gw, gh, 6, th->card_in, 256);

    /* Horizontal grid lines (25%, 50%, 75%) */
    for (int r = 1; r <= 3; r++)
        gfx_fill(gx + 2, gy + (gh * r) / 4, gw - 4, 1, th->grid);

    /* Reference threshold dashed line */
    if (ref_val > y_min && ref_val < y_max) {
        int ry = gy + gh - 2 - (int)((ref_val - y_min) * (float)(gh - 4) / (y_max - y_min));
        for (int dx = 4; dx < gw - 4; dx += 10)
            gfx_fill(gx + dx, ry, 5, 1, ref_col);
    }

    if (hist_count < 2) return;

    int prev_x = -1, prev_y = -1;
    int denom = (hist_count > 1) ? (hist_count - 1) : 1;
    for (int i = 0; i < hist_count; i++) {
        const hist_pt_t *p = &hist_ring[(start + i) % HIST_MAX];
        float v = (field_id == 0) ? p->wind : (field_id == 1 ? p->pow : (field_id == 2 ? p->batt : p->curr));
        if (v < y_min) v = y_min;
        if (v > y_max) v = y_max;
        int px = gx + 3 + (i * (gw - 6)) / denom;
        int py = gy + gh - 3 - (int)((v - y_min) * (float)(gh - 6) / (y_max - y_min));
        if (prev_x >= 0) draw_line_seg(prev_x, prev_y, px, py, 2, line_col);
        prev_x = px; prev_y = py;
    }
    if (prev_x >= 0) gfx_circle(prev_x, prev_y, 3, line_col, 256);
}

/* ---- Fullscreen 6x ST7920 view ---- */
static void render_lcd_zoom(void) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(6, 10, 24), C24(12, 18, 40));
    draw_st7920_scaled(43, 18, 6);

    gfx_fill(0, 418, GFX_W, 62, th->bar_bg);
    gfx_fill(0, 418, GFX_W, 1, th->bar_ln);

    draw_btn(14,  428, 72, 38, "< Page", th->btn_bg, th->btn_bd, th->btn_fg);
    char pg[20];
    snprintf(pg, sizeof pg, "%s%s", PAGE_NAMES[T.page & 7], (T.online && T.autoC) ? " *" : "");
    draw_btn(92,  428, 92, 38, pg,
             (T.online && T.autoC) ? RGB(24, 144, 88) : th->accent_bg,
             (T.online && T.autoC) ? RGB(74, 224, 152) : th->accent_bd, RGB(255, 255, 255));
    draw_btn(190, 428, 72, 38, "Page >", th->btn_bg, th->btn_bd, th->btn_fg);

    draw_btn(274, 428, 70, 38, "MENU", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(350, 428, 60, 38, "SET",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(416, 428, 64, 38, "QUIT", th->btn_bg, th->btn_bd, th->btn_fg);

    draw_btn(490, 428, 56, 38, "N ^",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(552, 428, 56, 38, "S v",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(614, 428, 56, 38, "< W",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(676, 428, 56, 38, "E >",  th->btn_bg, th->btn_bd, th->btn_fg);

    draw_btn(744, 428, 96, 38, "Reduire", th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    if (toast_txt[0] && wup_us() / 1000u < toast_until) {
        gfx_rrect(GFX_W / 2 - 195, 22, 390, 30, 10, RGB(18, 124, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 42, toast_txt, RGB(255, 255, 255));
    }
}

/* ---- Wall Station / Kiosk Mode (Readable from 3 meters!) ---- */
static void render_kiosk(uint32_t tick) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* Header */
    gfx_fill(0, 0, GFX_W, 48, th->bar_bg);
    gfx_fill(0, 47, GFX_W, 1, th->bar_ln);
    gfx_text(&font_body, 18, 31, "HELIOTRACK S3  |  STATION DE SUPERVISION", th->brand);
    draw_wifi_bars(468, 14, T.online, T.rssi, net_rx_count);
    px_t sbg = !T.online ? RGB(86, 96, 118) : ((T.st == 5 || T.st == 6) ? (((tick >> 3) & 1) ? RGB(214, 42, 54) : RGB(148, 24, 34)) : RGB(24, 132, 82));
    gfx_rrect(510, 9, 152, 30, 15, sbg, 256);
    gfx_text_c(&font_small, 586, 29, T.online ? T.label : "HORS LIGNE", RGB(255, 255, 255));
    draw_gp_batt(674, 14);
    draw_btn(756, 8, 86, 32, "Pupitre", th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    /* 2x2 Giant KPI Panels */
    char v[48], sub[64];

    /* Top-left: WIND */
    gfx_rrect(18, 62, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(18, 62, 402, 176, 14, 2, (T.online && T.windKmh >= T.limKmh) ? th->err_txt : th->card_bd);
    gfx_text(&font_body, 36, 94, "VENT ACTUEL (ANEMOMETRE)", th->sub);
    if (T.online) snprintf(v, sizeof v, "%.1f km/h", T.windKmh);
    else snprintf(v, sizeof v, "--.- km/h");
    int whi = T.online && T.limKmh > 1.0f && T.windKmh >= T.limKmh;
    gfx_text(&font_big, 36, 162, v, whi ? th->err_txt : th->info_txt);
    gfx_rrect(36, 184, 366, 18, 8, th->card_in, 256);
    if (T.online && T.limKmh > 1.0f) {
        int wp = (int)(T.windKmh * 100.0f / T.limKmh); if (wp > 100) wp = 100;
        px_t wc = wp >= 90 ? th->err_txt : (wp >= 65 ? th->warn_txt : th->info_txt);
        if (wp > 2) gfx_rrect(36, 184, (366 * wp) / 100, 18, 8, wc, 256);
    }
    snprintf(sub, sizeof sub, "Seuil mise a plat (V2) : %.0f km/h", T.online ? T.limKmh : ed_v2_kmh);
    gfx_text(&font_small, 36, 224, sub, th->sub);

    /* Top-right: POWER & SOLAR */
    gfx_rrect(434, 62, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(434, 62, 402, 176, 14, 2, th->card_bd);
    gfx_text(&font_body, 452, 94, "PUISSANCE SOLAIRE & ASTRO", th->sub);
    if (T.online) snprintf(v, sizeof v, T.ina ? "%.0f W" : "CPU %.0f C", T.ina ? T.powW : T.cpuT);
    else snprintf(v, sizeof v, "--- W");
    gfx_text(&font_big, 452, 162, v, th->brand);
    if (T.online) snprintf(sub, sizeof sub, "Courant: %.2f A   |   Energie: %.0f Wh", T.currA, T.wh);
    else snprintf(sub, sizeof sub, "Capteur INA226 hors ligne");
    gfx_text(&font_body, 452, 198, sub, th->txt);
    if (T.online && T.astOk) snprintf(sub, sizeof sub, "Soleil Az %.0f deg  |  El %.0f deg  (%s)", T.astAz, T.astEl, T.astOn ? "Astro ACTIF" : "Solaire");
    else snprintf(sub, sizeof sub, "Calcul astronomique en attente");
    gfx_text(&font_small, 452, 224, sub, th->sub);

    /* Bottom-left: BATTERY & TEMPS */
    gfx_rrect(18, 252, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(18, 252, 402, 176, 14, 2, (T.online && T.vSys > 5.0f && T.vSys < 11.4f) ? th->err_txt : th->card_bd);
    gfx_text(&font_body, 36, 284, "BATTERIE (+DC) & TEMPERATURES", th->sub);
    int bp = T.online ? batt_pct(T.vSys) : 0;
    if (T.online) snprintf(v, sizeof v, "%.2f V  (%d%%)", T.vSys, bp);
    else snprintf(v, sizeof v, "--.-- V");
    px_t bcol = (T.online && T.vSys > 5.0f && T.vSys < 11.4f) ? th->err_txt : th->ok_txt;
    gfx_text(&font_big, 36, 348, v, bcol);
    gfx_rrect(36, 366, 366, 16, 7, th->card_in, 256);
    if (bp > 2) gfx_rrect(36, 366, (366 * bp) / 100, 16, 7, bcol, 256);
    if (T.online) snprintf(sub, sizeof sub, "ESP32: %.0fC   |   DS3231: %.0fC   |   MPU: %.0fC", T.cpuT, T.rtcT, T.mpuT);
    else snprintf(sub, sizeof sub, "Temperatures modules indisponibles");
    gfx_text(&font_small, 36, 408, sub, th->sub);

    /* Bottom-right: Live Compass + MPU Horizon side-by-side */
    draw_solar_compass(434, 252, 196, 176);
    draw_horizon(640, 252, 196, 176, 0);

    /* Footer hint */
    gfx_fill(0, 442, GFX_W, 38, th->bar_bg);
    gfx_fill(0, 442, GFX_W, 1, th->bar_ln);
    gfx_text_c(&font_small, GFX_W / 2, 466,
               "Touchez l'ecran pour revenir au pupitre   |   L / R : Ecran ST7920 6x   |   ZR : Nuit 15%",
               th->sub);
}

/* ---- TAB 0: Tableau & ST7920 ---- */
static void render_tab_dash(void) {
    const theme_t *th = TH();
    draw_st7920_scaled(22, 54, 3);

    for (int i = 0; i < 4; i++) {
        int act = T.online && (T.page == i);
        draw_btn(16 + i * 80, 254, 76, 24, PAGE_NAMES[i],
                 act ? th->accent_bg : th->btn_bg, act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }
    draw_btn(336, 254, 78, 24, "AUTO",
             (T.online && T.autoC) ? RGB(24, 148, 88) : th->btn_bg,
             (T.online && T.autoC) ? RGB(74, 224, 152) : th->btn_bd,
             (T.online && T.autoC) ? RGB(255, 255, 255) : th->btn_fg);

    for (int i = 4; i < 8; i++) {
        int act = T.online && (T.page == i);
        draw_btn(16 + (i - 4) * 80, 282, 76, 24, PAGE_NAMES[i],
                 act ? th->accent_bg : th->btn_bg, act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }
    draw_btn(336, 282, 78, 24, "MENU", th->btn_bg, th->accent_bd, th->btn_fg);

    static const char *RKEYS[6] = { "SET", "QUIT", "N ^", "S v", "< W", "E >" };
    for (int i = 0; i < 6; i++)
        draw_btn(16 + i * 67, 310, 63, 24, RKEYS[i], th->btn_bg, th->btn_bd, th->btn_fg);

    /* Quick Modes (2x3) */
    draw_btn(16,  342, 128, 38, "Mode Auto",     (T.online && T.st == 0) ? RGB(20, 152, 86) : RGB(24, 72, 54), RGB(56, 206, 132), RGB(240, 255, 246));
    draw_btn(150, 342, 128, 38, "Mise a plat 0", (T.online && (T.st == 5 || T.st == 6)) ? RGB(204, 42, 54) : RGB(114, 32, 42), RGB(238, 88, 98), RGB(255, 238, 240));
    draw_btn(284, 342, 130, 38, "Mode Manuel",   (T.online && T.st == 7) ? RGB(196, 114, 18) : RGB(94, 62, 24), RGB(242, 168, 48), RGB(255, 246, 224));
    draw_btn(16,  386, 128, 38, "Neige / Net.",  (T.online && T.st == 9) ? RGB(0, 146, 206) : RGB(24, 62, 98), RGB(74, 190, 246), RGB(234, 248, 255));
    draw_btn(150, 386, 128, 38, T.blPerm ? "BL: FIXE" : "Ecran BL",
             T.blPerm ? th->accent_bg : th->btn_bg, T.blPerm ? th->accent_bd : th->btn_bd,
             T.blPerm ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(284, 386, 130, 38, "Zero MPU 0",    th->btn_bg, th->accent_bd, th->btn_fg);

    /* Right side: 6 telemetry cards with live gauges */
    char v1[36], s1[44];
    int bp = T.online ? batt_pct(T.vSys) : 0;
    if (T.online) { snprintf(v1, sizeof v1, "%.2f V", T.vSys); snprintf(s1, sizeof s1, T.lim ? "BUTEE LIM!" : "Charge ~%d%%", bp); }
    else { snprintf(v1, sizeof v1, "--.-- V"); snprintf(s1, sizeof s1, "Hors ligne"); }
    px_t bcol = (T.online && T.vSys > 5.0f && T.vSys < 11.4f) ? th->err_txt : th->ok_txt;
    draw_stat_card(428, 52, 200, 60, "BATTERIE (+DC)", v1, s1, bcol);
    if (T.online) {
        gfx_rrect(544, 60, 74, 7, 3, th->card_in, 256);
        if (bp > 2) gfx_rrect(544, 60, (74 * bp) / 100, 7, 3, bcol, 256);
    }

    if (T.online) { snprintf(v1, sizeof v1, "%.1f km/h", T.windKmh); snprintf(s1, sizeof s1, "Seuil : %.0f km/h", T.limKmh); }
    else { snprintf(v1, sizeof v1, "--.- km/h"); snprintf(s1, sizeof s1, "Seuil : --"); }
    int whi = T.online && T.limKmh > 1.0f && T.windKmh >= T.limKmh;
    draw_stat_card(638, 52, 202, 60, "VENT (ANEMO)", v1, s1, whi ? th->err_txt : th->info_txt);
    if (T.online && T.limKmh > 1.0f) {
        int pct = (int)(T.windKmh * 100.0f / T.limKmh); if (pct > 100) pct = 100;
        px_t wc = pct >= 90 ? th->err_txt : (pct >= 65 ? th->warn_txt : th->info_txt);
        gfx_rrect(752, 60, 78, 7, 3, th->card_in, 256);
        if (pct > 2) gfx_rrect(752, 60, (78 * pct) / 100, 7, 3, wc, 256);
    }

    if (T.online) { snprintf(v1, sizeof v1, "%.2f / %.2f V", T.vE, T.vW); snprintf(s1, sizeof s1, "Relais: %s", T.rlE ? "EST >>" : (T.rlW ? "<< OUEST" : "Arret")); }
    else { snprintf(v1, sizeof v1, "-- / -- V"); snprintf(s1, sizeof s1, "Relais: --"); }
    draw_stat_card(428, 118, 200, 60, "SOLAIRE E / W", v1, s1, (T.rlE || T.rlW) ? th->warn_txt : th->txt);

    if (T.online) { snprintf(v1, sizeof v1, "%.2f / %.2f V", T.vN, T.vS); snprintf(s1, sizeof s1, "Relais: %s", T.rlN ? "NORD ^" : (T.rlS ? "SUD v" : "Arret")); }
    else { snprintf(v1, sizeof v1, "-- / -- V"); snprintf(s1, sizeof s1, "Relais: --"); }
    draw_stat_card(638, 118, 202, 60, "SOLAIRE N / S", v1, s1, (T.rlN || T.rlS) ? th->warn_txt : th->txt);

    if (T.online) {
        snprintf(v1, sizeof v1, T.ina ? "%.1f W (%.2f A)" : "CPU %.0f C", T.ina ? T.powW : T.cpuT, T.currA);
        snprintf(s1, sizeof s1, "Box:%.0fC CPU:%.0fC %.0fWh", T.rtcT, T.cpuT, T.wh);
    } else { snprintf(v1, sizeof v1, "-- W"); snprintf(s1, sizeof s1, "INA226 / DS3231 / CPU"); }
    draw_stat_card(428, 184, 200, 60, "PUISSANCE & TEMP", v1, s1, th->brand);

    if (T.online && T.astOk) { snprintf(v1, sizeof v1, "Az:%.0f  El:%.0f", T.astAz, T.astEl); snprintf(s1, sizeof s1, T.astOn ? "Suivi Astro ACTIF" : "Position soleil OK"); }
    else { snprintf(v1, sizeof v1, "Az:--  El:--"); snprintf(s1, sizeof s1, "Calcul Astronomique"); }
    draw_stat_card(638, 184, 202, 60, "ASTRO SOLEIL", v1, s1, th->info_txt);

    draw_solar_compass(428, 252, 200, 172);
    draw_horizon(638, 252, 202, 172, 0);
}

/* ---- TAB 1: Pilote Verins ---- */
static void render_tab_pilot(void) {
    const theme_t *th = TH();
    gfx_rrect(16, 52, 426, 372, 14, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 426, 372, 14, 1, (want_jog != 0) ? th->warn_txt : th->card_bd);
    gfx_text_c(&font_body, 229, 80, "PILOTAGE MANUEL VERINS", th->brand);
    gfx_text_c(&font_small, 229, 100,
               lock_mode ? "VERROUILLE : Touchez [VERR.] pour piloter" : "Stick gauche / Croix / Tactile (arret 400ms)",
               lock_mode ? th->err_txt : th->sub);

    int jx = 164, jy = 114, bw = 130, bh = 74;
    px_t jbg = lock_mode ? th->card_in : RGB(72, 40, 16);
    px_t jbd = lock_mode ? th->card_bd : RGB(245, 168, 38);
    px_t jfg = lock_mode ? th->sub : RGB(255, 248, 224);
    draw_btn(jx,       jy,      bw, bh, "NORD ^",  (want_jog == 1 || T.rlN) ? RGB(224, 138, 16) : jbg, jbd, jfg);
    draw_btn(jx - 138, jy + 82, bw, bh, "< OUEST", (want_jog == 4 || T.rlW) ? RGB(224, 138, 16) : jbg, jbd, jfg);
    draw_btn(jx,       jy + 82, bw, bh, "STOP",    RGB(186, 32, 46), RGB(248, 86, 98), RGB(255, 255, 255));
    draw_btn(jx + 138, jy + 82, bw, bh, "EST >",   (want_jog == 3 || T.rlE) ? RGB(224, 138, 16) : jbg, jbd, jfg);
    draw_btn(jx,       jy + 164,bw, bh, "SUD v",   (want_jog == 2 || T.rlS) ? RGB(224, 138, 16) : jbg, jbd, jfg);

    draw_btn(28,  372, 128, 40, "Mode Manuel",   (T.online && T.st == 7) ? RGB(196, 114, 18) : RGB(84, 56, 24), RGB(242, 168, 48), RGB(255, 246, 224));
    draw_btn(164, 372, 128, 40, "Mode Auto",     (T.online && T.st == 0) ? RGB(20, 152, 86) : RGB(24, 72, 54), RGB(56, 206, 132), RGB(240, 255, 246));
    draw_btn(300, 372, 128, 40, "Mise a plat 0", RGB(118, 32, 42), RGB(238, 88, 98), RGB(255, 236, 238));

    draw_horizon(456, 52, 384, 180, 1);
    draw_btn(710, 62, 120, 28, "Zero MPU 0", th->btn_bg, th->accent_bd, th->btn_fg);

    /* INA226 Motor Current Gauge (0..4.5 A) */
    gfx_rrect(456, 242, 384, 108, 12, th->card_bg, 256);
    gfx_rrect_outline(456, 242, 384, 108, 12, 1, th->card_bd);
    gfx_text(&font_small, 470, 264, "COURANT VERINS (INA226 - Limite 4.5 A)", th->sub);
    char cb[64];
    if (T.online) snprintf(cb, sizeof cb, "%.2f A  |  %.1f W  |  %.2f V", T.currA, T.powW, T.vSys);
    else snprintf(cb, sizeof cb, "--.-- A  |  --.- W  |  --.-- V");
    px_t ccol = (T.currA >= 3.8f) ? th->err_txt : (T.currA >= 2.5f ? th->warn_txt : th->ok_txt);
    gfx_text(&font_body, 470, 294, cb, ccol);
    gfx_rrect(470, 310, 356, 22, 8, th->card_in, 256);
    if (T.online && T.currA > 0.02f) {
        int cp = (int)(T.currA * 100.0f / 4.5f); if (cp > 100) cp = 100;
        int cw = (356 * cp) / 100; if (cw < 6) cw = 6;
        gfx_rrect(470, 310, cw, 22, 8, ccol, 256);
    }

    /* 5 Relay & Limit LEDs */
    gfx_rrect(456, 360, 384, 64, 12, th->card_bg, 256);
    gfx_rrect_outline(456, 360, 384, 64, 12, 1, th->card_bd);
    const char *RL[5] = { "EST", "OUEST", "NORD", "SUD", "BUTEE" };
    int RS[5] = { T.rlE, T.rlW, T.rlN, T.rlS, T.lim };
    for (int i = 0; i < 5; i++) {
        px_t bg = RS[i] ? (i == 4 ? RGB(204, 42, 54) : RGB(214, 134, 18)) : th->btn_bg;
        px_t bd = RS[i] ? (i == 4 ? RGB(255, 106, 118) : RGB(255, 206, 68)) : th->btn_bd;
        px_t fg = RS[i] ? RGB(255, 255, 255) : th->btn_fg;
        draw_btn(466 + i * 74, 372, 68, 40, RL[i], bg, bd, fg);
    }
}

/* ---- TAB 2: Courbes SCADA Temps Reel & Export CSV ---- */
static void render_tab_charts(void) {
    const theme_t *th = TH();
    float wmax = T.limKmh > 10.0f ? T.limKmh * 1.25f : 45.0f;
    draw_scada_chart(16,  52, 406, 158, "VENT (km/h - Seuil V2 rouge)", " km/h", 0, 0.0f, wmax, T.limKmh, th->info_txt, th->err_txt);
    draw_scada_chart(432, 52, 408, 158, "PUISSANCE SOLAIRE (W)",        " W",    1, 0.0f, 100.0f, -1.0f, th->brand, th->grid);
    float bmin = (T.vSys > 18.0f) ? 21.0f : 10.5f;
    float bmax = (T.vSys > 18.0f) ? 29.0f : 15.0f;
    float bref = (T.vSys > 18.0f) ? 22.8f : 11.4f;
    draw_scada_chart(16,  218, 406, 158, "BATTERIE (+DC V)",             " V",    2, bmin, bmax, bref, th->ok_txt, th->err_txt);
    draw_scada_chart(432, 218, 408, 158, "COURANT VERINS (INA226 A)",    " A",    3, 0.0f, 4.5f, 4.0f, th->warn_txt, th->err_txt);

    /* Bottom toolbar */
    gfx_rrect(16, 384, 824, 42, 10, th->card_bg, 256);
    gfx_rrect_outline(16, 384, 824, 42, 10, 1, th->card_bd);
    char info[80];
    snprintf(info, sizeof info, "Echantillons : %d / %d (pas 5 s, ~%d min)  |  CSV : /save/heliotrack/scada.csv",
             hist_count, HIST_MAX, (hist_count * 5 + 59) / 60);
    gfx_text(&font_small, 28, 410, info, th->sub);
    draw_btn(568, 390, 146, 30, "Exporter CSV", RGB(22, 144, 86), RGB(68, 214, 142), RGB(255, 255, 255));
    draw_btn(722, 390, 110, 30, "RAZ Courbes", th->btn_bg, th->btn_bd, th->btn_fg);
}

/* ---- TAB 3: Reglages NVS, Profils & GPS Astro ---- */
static void draw_stepper(int x, int y, int w, const char *lbl, const char *val) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, 46, 10, th->card_in, 256);
    gfx_rrect_outline(x, y, w, 46, 10, 1, th->card_bd);
    gfx_text(&font_small, x + 12, y + 20, lbl, th->sub);
    gfx_text(&font_body,  x + 12, y + 40, val, th->accent);
    draw_btn(x + w - 114, y + 6, 50, 34, "-", th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(x + w - 58,  y + 6, 50, 34, "+", th->btn_bg, th->btn_bd, th->btn_fg);
}

static void render_tab_cfg(void) {
    const theme_t *th = TH();
    gfx_rrect(16, 52, 412, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 412, 372, 12, 1, th->card_bd);
    gfx_text(&font_body, 28, 78, "PARAMETRES FLASH NVS", th->accent);

    char b[32];
    snprintf(b, sizeof b, "%.0f km/h", ed_v2_kmh);
    draw_stepper(26, 88,  392, "Seuil Vent Fort (V2)", b);
    snprintf(b, sizeof b, "%.2f V", ed_v1);
    draw_stepper(26, 140, 392, "Precision suivi (V1)", b);
    snprintf(b, sizeof b, "%.2f V", ed_v3);
    draw_stepper(26, 192, 392, "Seuil Soleil min (V3)", b);
    snprintf(b, sizeof b, "%d s", ed_tx);
    draw_stepper(26, 244, 392, "Pause axes E/W & N/S (tx/ty)", b);

    draw_btn(26,  298, 266, 40, "Enregistrer en Flash NVS", RGB(22, 148, 86), RGB(68, 218, 142), RGB(255, 255, 255));
    draw_btn(300, 298, 118, 40, "Recharger", th->btn_bg, th->btn_bd, th->btn_fg);

    gfx_text(&font_small, 28, 360, "Profils usine (appliques en NVS) :", th->sub);
    draw_btn(26,  370, 126, 42, "Standard ECO", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(158, 370, 128, 42, "Verins Longs", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(292, 370, 126, 42, "Demo Rapide",  th->btn_bg, th->accent_bd, th->btn_fg);

    /* Right panel: Options I2C, GPS Astro, Carousel, Lang, Reboot */
    gfx_rrect(442, 52, 398, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(442, 52, 398, 372, 12, 1, th->card_bd);
    gfx_text(&font_body, 456, 78, "OPTIONS I2C, GPS & SYSTEME", th->accent);

    draw_btn(454, 88,  184, 36, T.mFl ? "MPU Plat Vent: ON" : "MPU Plat Vent: OFF",
             T.mFl ? RGB(22, 138, 84) : th->btn_bg, T.mFl ? RGB(68, 206, 140) : th->btn_bd, T.mFl ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(646, 88,  184, 36, T.hAs ? "Astro Nuages: ON" : "Astro Nuages: OFF",
             T.hAs ? RGB(22, 138, 84) : th->btn_bg, T.hAs ? RGB(68, 206, 140) : th->btn_bd, T.hAs ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(454, 130, 184, 36, T.buz ? "Buzzer ESP32: ON" : "Buzzer ESP32: OFF",
             T.buz ? th->accent_bg : th->btn_bg, T.buz ? th->accent_bd : th->btn_bd, T.buz ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(646, 130, 184, 36, "RAZ Compteur Wh", RGB(88, 60, 26), RGB(214, 152, 48), RGB(255, 244, 218));

    /* GPS Astro button (opens numeric keypad modal) */
    char gps_lbl[48];
    snprintf(gps_lbl, sizeof gps_lbl, "GPS Astro : %.3fN / %.3fE", T.online ? T.lat : 49.513f, T.online ? T.lon : 5.373f);
    draw_btn(454, 172, 376, 34, gps_lbl, th->btn_bg, th->accent_bd, th->btn_fg);

    gfx_text(&font_small, 456, 224, "Carrousel ST7920 (8 pages) :", th->sub);
    for (int i = 0; i < 8; i++) {
        int r = i / 4, c = i % 4;
        int on = (T.cMask & (1 << i)) != 0;
        draw_btn(454 + c * 95, 232 + r * 32, 89, 27, PAGE_NAMES[i],
                 on ? th->accent_bg : th->btn_bg, on ? th->accent_bd : th->btn_bd,
                 on ? RGB(255, 255, 255) : th->btn_fg);
    }

    gfx_text(&font_small, 456, 312, "Langue ESP32-S3 :", th->sub);
    for (int i = 0; i < 5; i++) {
        int act = T.online && T.lang == i;
        draw_btn(454 + i * 76, 320, 70, 32, LANG_CODES[i],
                 act ? th->accent_bg : th->btn_bg, act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }

    draw_btn(454, 366, 376, 44, "Redemarrer ESP32-S3 (Reboot)", RGB(158, 34, 46), RGB(238, 82, 94), RGB(255, 238, 240));
}

/* ---- TAB 4: Journal (20 logs) & SMS Free ---- */
static void render_tab_logs(void) {
    const theme_t *th = TH();
    gfx_rrect(16, 52, 520, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 520, 372, 12, 1, th->card_bd);
    char hdr[48];
    snprintf(hdr, sizeof hdr, "JOURNAL CONTROLEUR (%d / 20)", (int)ev_count);
    gfx_text(&font_body, 28, 78, hdr, th->accent);
    draw_btn(342, 60, 56, 28, "Haut", th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(404, 60, 56, 28, "Bas",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(466, 60, 60, 28, "Maj",  th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    if (ev_count == 0) {
        gfx_text_c(&font_small, 276, 220, T.online ? "Chargement du journal..." : "HelioTrack S3 hors ligne", th->sub);
    } else {
        int max_vis = 11;
        if (log_scroll > ev_count - max_vis) log_scroll = ev_count - max_vis;
        if (log_scroll < 0) log_scroll = 0;
        for (int i = 0; i < max_vis && (log_scroll + i) < ev_count; i++) {
            int idx = log_scroll + i;
            int ry = 98 + i * 29;
            if ((i & 1) == 0) gfx_rrect(24, ry - 15, 504, 26, 5, th->card_in, 210);
            uint32_t s = ev_logs[idx].ms / 1000u;
            char line[96];
            snprintf(line, sizeof line, "[%02u:%02u:%02u] %.52s",
                     (unsigned)((s / 3600) % 100), (unsigned)((s / 60) % 60), (unsigned)(s % 60), ev_logs[idx].msg);
            gfx_text(&font_small, 32, ry + 3, line, th->txt);
        }
    }

    gfx_rrect(548, 52, 292, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(548, 52, 292, 372, 12, 1, th->card_bd);
    gfx_text(&font_body, 562, 78, "SMS FREE MOBILE", th->brand);

    char sb[64];
    gfx_rrect(560, 92, 268, 58, 9, th->card_in, 256);
    gfx_text(&font_small, 570, 112, "Wi-Fi Box (STA) :", th->sub);
    snprintf(sb, sizeof sb, sms_inf.staOk ? "%s (%s)" : "Non connecte", sms_inf.ssid[0] ? sms_inf.ssid : "Box", sms_inf.staIp);
    gfx_text(&font_small, 570, 136, sb, sms_inf.staOk ? th->ok_txt : th->err_txt);

    gfx_rrect(560, 158, 268, 120, 9, th->card_in, 256);
    snprintf(sb, sizeof sb, "Alertes SMS : %s", sms_inf.en ? "ACTIVEES" : "Desactivees");
    gfx_text(&font_small, 570, 180, sb, sms_inf.en ? th->ok_txt : th->sub);
    snprintf(sb, sizeof sb, "ID Free : %s", sms_inf.user[0] ? sms_inf.user : "(non defini)");
    gfx_text(&font_small, 570, 204, sb, th->txt);
    snprintf(sb, sizeof sb, "Vent:%s  Batt:%s  Lim:%s",
             sms_inf.aw ? "ON" : "-", sms_inf.ab ? "ON" : "-", sms_inf.al ? "ON" : "-");
    gfx_text(&font_small, 570, 228, sb, th->info_txt);
    snprintf(sb, sizeof sb, "Boot:%s  Anti-spam:%d min", sms_inf.ar ? "ON" : "-", sms_inf.cd);
    gfx_text(&font_small, 570, 252, sb, th->info_txt);

    gfx_rrect(560, 286, 268, 66, 9, th->card_in, 256);
    snprintf(sb, sizeof sb, "Dernier SMS (HTTP %d) :", sms_inf.code);
    gfx_text(&font_small, 570, 306, sb, th->sub);
    gfx_text(&font_small, 570, 330, sms_inf.last[0] ? sms_inf.last : "Aucun envoi", th->txt);

    draw_btn(560, 366, 268, 44, "Envoyer un SMS de Test", th->accent_bg, th->accent_bd, RGB(255, 255, 255));
}

/* ---- Modals: IP/Scan, GPS Astro NVS, Reboot ---- */
static void render_ip_modal(void) {
    const theme_t *th = TH();
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(4, 8, 18), 195);
    int mx = 177, my = 46, mw = 500, mh = 388;
    gfx_rrect(mx, my, mw, mh, 16, th->card_bg, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, th->accent);

    gfx_text(&font_body, mx + 20, my + 34, "IP HelioTrack S3 (Wi-Fi local)", th->accent);
    draw_btn(mx + mw - 96, my + 12, 80, 32, "Fermer", RGB(108, 42, 54), RGB(180, 74, 90), RGB(255, 232, 234));

    gfx_rrect(mx + 20, my + 50, mw - 40, 42, 10, th->card_in, 256);
    gfx_rrect_outline(mx + 20, my + 50, mw - 40, 42, 10, 1, th->accent_bd);
    gfx_text_c(&font_body, mx + mw / 2, my + 78, ip_edit[0] ? ip_edit : "_", th->txt);

    static const char *KEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","<-" };
    for (int i = 0; i < 12; i++) {
        int r = i / 4, c = i % 4;
        draw_btn(mx + 20 + c * 117, my + 104 + r * 52, 109, 44, KEYS[i], th->btn_bg, th->btn_bd, th->btn_fg);
    }
    draw_btn(mx + 20,  my + 270, 146, 44, "Effacer", RGB(108, 42, 54), RGB(170, 72, 90), RGB(255, 232, 234));
    draw_btn(mx + 176, my + 270, 148, 44, want_scan ? "Stop Scan" : "Scanner LAN",
             want_scan ? RGB(178, 112, 20) : th->accent_bg, th->accent_bd, RGB(255, 255, 255));
    draw_btn(mx + 334, my + 270, 146, 44, "Connecter", RGB(24, 150, 88), RGB(66, 218, 142), RGB(255, 255, 255));

    if (want_scan) {
        gfx_rrect(mx + 20, my + 328, mw - 40, 14, 7, th->card_in, 256);
        int bw = (mw - 40) * scan_pct / 100;
        if (bw > 4) gfx_rrect(mx + 20, my + 328, bw, 14, 7, th->accent, 256);
    }
    gfx_text_c(&font_small, mx + mw / 2, my + 366,
               scan_msg[0] ? scan_msg : "Astuce : configurez Wi-Fi box dans HelioTrack S3", th->sub);
}

static void render_gps_modal(void) {
    const theme_t *th = TH();
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(4, 8, 18), 195);
    int mx = 167, my = 40, mw = 520, mh = 400;
    gfx_rrect(mx, my, mw, mh, 16, th->card_bg, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, th->accent);

    gfx_text(&font_body, mx + 20, my + 34, "POSITION GPS ASTRO (FLASH NVS)", th->accent);
    draw_btn(mx + mw - 96, my + 12, 80, 32, "Fermer", RGB(108, 42, 54), RGB(180, 74, 90), RGB(255, 232, 234));

    /* Latitude & Longitude fields (tap to select active field) */
    gfx_rrect(mx + 20, my + 52, 232, 48, 10, th->card_in, 256);
    gfx_rrect_outline(mx + 20, my + 52, 232, 48, 10, gps_field == 0 ? 2 : 1, gps_field == 0 ? th->accent : th->card_bd);
    gfx_text(&font_small, mx + 30, my + 70, "Latitude (deg N)", th->sub);
    gfx_text(&font_body,  mx + 30, my + 92, gps_lat_ed[0] ? gps_lat_ed : "_", th->txt);

    gfx_rrect(mx + 268, my + 52, 232, 48, 10, th->card_in, 256);
    gfx_rrect_outline(mx + 268, my + 52, 232, 48, 10, gps_field == 1 ? 2 : 1, gps_field == 1 ? th->accent : th->card_bd);
    gfx_text(&font_small, mx + 278, my + 70, "Longitude (deg E)", th->sub);
    gfx_text(&font_body,  mx + 278, my + 92, gps_lon_ed[0] ? gps_lon_ed : "_", th->txt);

    static const char *GKEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","-" };
    for (int i = 0; i < 12; i++) {
        int r = i / 4, c = i % 4;
        draw_btn(mx + 20 + c * 122, my + 114 + r * 52, 114, 44, GKEYS[i], th->btn_bg, th->btn_bd, th->btn_fg);
    }
    draw_btn(mx + 20,  my + 276, 152, 44, "Effacer (<-)", RGB(108, 42, 54), RGB(170, 72, 90), RGB(255, 232, 234));
    draw_btn(mx + 184, my + 276, 152, 44, "Vider champ",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(mx + 348, my + 276, 152, 44, "Sauver NVS",   RGB(24, 150, 88), RGB(66, 218, 142), RGB(255, 255, 255));

    gfx_text_c(&font_small, mx + mw / 2, my + 362,
               "Touchez Latitude ou Longitude pour selectionner le champ actif", th->sub);
}

static void render_reboot_modal(void) {
    const theme_t *th = TH();
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(4, 8, 18), 195);
    int mx = 227, my = 150, mw = 400, mh = 180;
    gfx_rrect(mx, my, mw, mh, 16, th->card_bg, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, RGB(240, 76, 86));
    gfx_text_c(&font_body, mx + mw / 2, my + 46, "Redemarrer l'ESP32-S3 ?", RGB(245, 86, 92));
    gfx_text_c(&font_small, mx + mw / 2, my + 82, "Les verins seront arretes et le tracker", th->txt);
    gfx_text_c(&font_small, mx + mw / 2, my + 102, "redemarrera (~3 secondes).", th->txt);
    draw_btn(mx + 26,  my + 122, 164, 42, "Annuler",    th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(mx + 210, my + 122, 164, 42, "Redemarrer", RGB(188, 36, 48), RGB(248, 92, 102), RGB(255, 255, 255));
}

/* ---- Smart Dynamic Alarm Cause String ---- */
static int build_alarm_text(char *out, size_t cap) {
    if (!T.online) return 0;
    if (T.st == 5 || T.st == 6 || (T.limKmh > 1.0f && T.windKmh >= T.limKmh)) {
        snprintf(out, cap, "ALARME VENT FORT : %.1f km/h (Seuil %.0f km/h)", T.windKmh, T.limKmh);
        return 1;
    }
    if (T.lim) {
        snprintf(out, cap, "ALARME BUTEE FIN DE COURSE (LIM!) - VERINS BLOQUES");
        return 1;
    }
    if (T.currA >= 4.0f) {
        snprintf(out, cap, "ALARME SURINTENSITE MOTEUR : %.2f A (Max 4.5 A)", T.currA);
        return 1;
    }
    if (T.vSys > 5.0f && T.vSys < 11.4f) {
        snprintf(out, cap, "ALARME BATTERIE FAIBLE : %.2f V (< 11.4 V)", T.vSys);
        return 1;
    }
    return 0;
}

static void render(uint32_t tick) {
    if (lcd_zoom && !modal_ip && !modal_gps && !modal_reboot) {
        render_lcd_zoom();
        return;
    }
    if (kiosk_mode && !modal_ip && !modal_gps && !modal_reboot) {
        render_kiosk(tick);
        return;
    }

    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* ---- Pro Top Bar (0..44) ---- */
    gfx_fill(0, 0, GFX_W, 44, th->bar_bg);
    gfx_fill(0, 43, GFX_W, 1, th->bar_ln);
    gfx_text(&font_body, 10, 29, "HELIOTRACK", th->brand);

    /* 4-bar Wi-Fi signal meter + RX blink */
    draw_wifi_bars(140, 13, T.online, T.rssi, net_rx_count);

    /* Live State Pill */
    px_t sbg = RGB(24, 128, 78);
    if (!T.online) sbg = RGB(84, 94, 114);
    else if (T.st == 5 || T.st == 6) sbg = ((tick >> 3) & 1) ? RGB(214, 42, 54) : RGB(148, 24, 34);
    else if (T.st == 7) sbg = RGB(196, 114, 18);
    else if (T.st == 3 || T.st == 4) sbg = RGB(84, 58, 152);
    else if (T.st == 9) sbg = RGB(0, 134, 186);
    gfx_rrect(172, 8, 122, 28, 14, sbg, 256);
    const char *st_lbl = T.online ? (T.label[0] ? T.label : STATE_NAMES[T.st < 10 ? T.st : 0]) : "HORS LIGNE";
    gfx_text_c(&font_small, 233, 27, st_lbl, RGB(255, 255, 255));

    /* GamePad Battery */
    draw_gp_batt(300, 12);

    /* 7 Pro Station Utility Pills (376..844) */
    draw_btn(376, 7, 62, 30, lock_mode ? "VERR." : "Libre",
             lock_mode ? RGB(196, 98, 20) : th->btn_bg,
             lock_mode ? RGB(255, 196, 68) : th->btn_bd,
             lock_mode ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(442, 7, 62, 30, "Kiosq", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(508, 7, 64, 30, th->short_name, th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(576, 7, 56, 30, night_mode ? "15%*" : "Lum.",
             night_mode ? RGB(112, 64, 178) : th->btn_bg, th->btn_bd,
             night_mode ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(636, 7, 54, 30, mute_alerts ? "Muet" : "Son",
             mute_alerts ? RGB(144, 46, 56) : th->btn_bg, th->btn_bd,
             mute_alerts ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(694, 7, 68, 30, "IP/Scan", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(766, 7, 76, 30, "Quitter", RGB(158, 40, 50), RGB(218, 76, 86), RGB(255, 238, 240));

    /* ---- Active Tab Content ---- */
    if (cur_tab == 0) render_tab_dash();
    else if (cur_tab == 1) render_tab_pilot();
    else if (cur_tab == 2) render_tab_charts();
    else if (cur_tab == 3) render_tab_cfg();
    else render_tab_logs();

    /* ---- 5-Tab Bottom Bar (434..480) ---- */
    gfx_fill(0, 434, GFX_W, 46, th->bar_bg);
    gfx_fill(0, 434, GFX_W, 1, th->bar_ln);
    static const char *TABS[5] = {
        "1. Tableau", "2. Pilote", "3. Courbes", "4. Reglages", "5. Journal"
    };
    for (int i = 0; i < 5; i++) {
        int act = (cur_tab == i);
        draw_btn(12 + i * 167, 440, 161, 34, TABS[i],
                 act ? th->accent_bg : th->btn_bg,
                 act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }

    /* ---- Smart Dynamic Alarm Banner ---- */
    char alm[80];
    if (build_alarm_text(alm, sizeof alm)) {
        px_t abg = ((tick >> 3) & 1) ? RGB(204, 34, 46) : RGB(148, 22, 34);
        gfx_rrect(GFX_W / 2 - 270, 48, 540, 28, 10, abg, 245);
        gfx_rrect_outline(GFX_W / 2 - 270, 48, 540, 28, 10, 1, RGB(255, 168, 172));
        gfx_text_c(&font_small, GFX_W / 2, 67, alm, RGB(255, 255, 255));
    } else if (toast_txt[0] && wup_us() / 1000u < toast_until) {
        gfx_rrect(GFX_W / 2 - 210, 48, 420, 30, 10, RGB(18, 128, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 68, toast_txt, RGB(255, 255, 255));
    }

    if (modal_ip) render_ip_modal();
    if (modal_gps) render_gps_modal();
    if (modal_reboot) render_reboot_modal();
}

int main(void) {
    wup_screen();
    sfx_init();
    ip_load();
    snprintf(ip_edit, sizeof ip_edit, "%s", host_ip);

    const wup_handoff_t *ho = wup_handoff();
    int orig_light = (ho && ho->light > 0) ? (int)(ho->light - 1) : 70;
    if (orig_light < 10) orig_light = 70;

    int tid = wup_thread_start(net_thread, NULL, 12288, 0);

    int prev_t = 0, prev_alert = 0, prev_online = 0, prev_want_jog = 0;
    int lr_hold = 0;
    uint32_t tick = 0, rumble_until = 0, next_alert_ms = 0, last_batt_ms = 0;

    for (;;) {
        unsigned btns = wup_buttons();
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;
        g_touch_now = t_now; g_tx = tx; g_ty = ty;

        uint32_t now_ms = wup_us() / 1000u;
        if (last_batt_ms == 0 || now_ms - last_batt_ms >= 3000u) {
            gp_batt = wup_battery(&gp_chg);
            last_batt_ms = now_ms;
        }

        if (trig & WUP_HOME) break;

        /* Hold L + R (~0.8 s) toggles Pupitre Safety Lock */
        if ((btns & (WUP_L | WUP_R)) == (WUP_L | WUP_R)) {
            if (++lr_hold == 36) {
                lock_mode ^= 1;
                prefs_save();
                if (lock_mode) snd_stop(); else snd_ok();
                show_toast(lock_mode ? "Pupitre VERROUILLE (lecture seule)" : "Pupitre DEVERROUILLE");
            }
        } else {
            lr_hold = 0;
        }

        if (modal_reboot) {
            want_jog = 0;
            if (trig & WUP_B) { modal_reboot = 0; snd_click(); }
            if (t_down) {
                if (in_rect(tx, ty, 253, 272, 164, 42)) { modal_reboot = 0; snd_click(); }
                else if (in_rect(tx, ty, 437, 272, 164, 42)) {
                    modal_reboot = 0;
                    queue_cmd("/api/reboot");
                    show_toast("Redemarrage ESP32-S3...");
                }
            }
        } else if (modal_gps) {
            want_jog = 0;
            if (trig & WUP_B) { modal_gps = 0; snd_click(); }
            if (t_down) {
                int mx = 167, my = 40, mw = 520;
                char *fld = (gps_field == 0) ? gps_lat_ed : gps_lon_ed;
                if (in_rect(tx, ty, mx + mw - 96, my + 12, 80, 32)) { modal_gps = 0; snd_click(); }
                else if (in_rect(tx, ty, mx + 20,  my + 52, 232, 48)) { gps_field = 0; snd_click(); }
                else if (in_rect(tx, ty, mx + 268, my + 52, 232, 48)) { gps_field = 1; snd_click(); }
                static const char *GKEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","-" };
                for (int i = 0; i < 12; i++) {
                    int r = i / 4, c = i % 4;
                    if (in_rect(tx, ty, mx + 20 + c * 122, my + 114 + r * 52, 114, 44)) {
                        size_t l = strlen(fld);
                        if (l + 1 < 16) { fld[l] = GKEYS[i][0]; fld[l + 1] = 0; }
                        snd_click();
                    }
                }
                if (in_rect(tx, ty, mx + 20, my + 276, 152, 44)) {
                    size_t l = strlen(fld);
                    if (l > 0) fld[l - 1] = 0;
                    snd_step(0);
                } else if (in_rect(tx, ty, mx + 184, my + 276, 152, 44)) {
                    fld[0] = 0; snd_step(0);
                } else if (in_rect(tx, ty, mx + 348, my + 276, 152, 44)) {
                    double la = strtod(gps_lat_ed, NULL), lo = strtod(gps_lon_ed, NULL);
                    if (la >= -90.0 && la <= 90.0 && lo >= -180.0 && lo <= 180.0) {
                        char p[96];
                        snprintf(p, sizeof p, "/api/options?lat=%.6f&lon=%.6f", la, lo);
                        queue_cmd(p);
                        modal_gps = 0;
                        show_toast("Position GPS enregistree en NVS !");
                    } else {
                        snd_err();
                        show_toast("GPS invalide (Lat -90..90, Lon -180..180)");
                    }
                }
            }
        } else if (modal_ip) {
            want_jog = 0;
            if (trig & WUP_B) { modal_ip = 0; want_scan = 0; snd_click(); }
            if (t_down) {
                int mx = 177, my = 46, mw = 500;
                if (in_rect(tx, ty, mx + mw - 96, my + 12, 80, 32)) { modal_ip = 0; want_scan = 0; snd_click(); }
                static const char *KEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","<-" };
                for (int i = 0; i < 12; i++) {
                    int r = i / 4, c = i % 4;
                    if (in_rect(tx, ty, mx + 20 + c * 117, my + 104 + r * 52, 109, 44)) {
                        size_t l = strlen(ip_edit);
                        if (i == 11) { if (l > 0) ip_edit[l - 1] = 0; snd_step(0); }
                        else {
                            if (l + 1 < 16) { ip_edit[l] = KEYS[i][0]; ip_edit[l + 1] = 0; }
                            snd_click();
                        }
                    }
                }
                if (in_rect(tx, ty, mx + 20, my + 270, 146, 44)) { ip_edit[0] = 0; snd_step(0); }
                else if (in_rect(tx, ty, mx + 176, my + 270, 148, 44)) { want_scan = !want_scan; scan_msg[0] = 0; snd_click(); }
                else if (in_rect(tx, ty, mx + 334, my + 270, 146, 44)) {
                    struct in_addr a;
                    if (inet_pton(AF_INET, ip_edit, &a) == 1) {
                        snprintf(host_ip, sizeof host_ip, "%s", ip_edit);
                        ip_save();
                        T.online = 0; lcd_valid = 0; ip_changed = 1;
                        modal_ip = 0; want_scan = 0;
                        snd_ok();
                        show_toast("IP enregistree !");
                    } else {
                        snd_err();
                        snprintf(scan_msg, sizeof scan_msg, "Format IP invalide (ex. 192.168.1.9)");
                    }
                }
            }
            if (scan_found) {
                snprintf(ip_edit, sizeof ip_edit, "%s", host_ip);
                scan_found = 0; snd_ok(); show_toast("HelioTrack S3 trouve !");
            }
        } else if (lcd_zoom) {
            want_jog = 0;
            if (trig & WUP_ZR) {
                night_mode ^= 1; hw_backlight(night_mode ? 15 : orig_light); snd_click();
                show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale");
            }
            if (trig & WUP_ZL) {
                mute_alerts ^= 1; if (!mute_alerts) snd_click();
                show_toast(mute_alerts ? "Alertes : MUET" : "Alertes : ACTIF");
            }
            if (trig & (WUP_Y | WUP_PLUS | WUP_MINUS)) { lcd_zoom = 0; snd_zoom(0); }
            if (trig & WUP_L)     { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
            if (trig & WUP_R)     { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
            if (trig & WUP_X)     queue_cmd("/api/key?k=menu");
            if (trig & WUP_A)     queue_cmd("/api/key?k=set");
            if (trig & WUP_B)     queue_cmd("/api/key?k=quit");
            if (trig & WUP_UP)    queue_cmd("/api/key?k=up");
            if (trig & WUP_DOWN)  queue_cmd("/api/key?k=down");
            if (trig & WUP_LEFT)  queue_cmd("/api/key?k=left");
            if (trig & WUP_RIGHT) queue_cmd("/api/key?k=right");

            if (t_down) {
                if (in_rect(tx, ty, 31, 6, 792, 408) || in_rect(tx, ty, 744, 428, 96, 38)) {
                    lcd_zoom = 0; snd_zoom(0);
                } else if (in_rect(tx, ty, 14,  428, 72, 38)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
                else if (in_rect(tx, ty, 92,  428, 92, 38)) queue_cmd("/api/page?auto=toggle");
                else if (in_rect(tx, ty, 190, 428, 72, 38)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
                else if (in_rect(tx, ty, 274, 428, 70, 38)) queue_cmd("/api/key?k=menu");
                else if (in_rect(tx, ty, 350, 428, 60, 38)) queue_cmd("/api/key?k=set");
                else if (in_rect(tx, ty, 416, 428, 64, 38)) queue_cmd("/api/key?k=quit");
                else if (in_rect(tx, ty, 490, 428, 56, 38)) queue_cmd("/api/key?k=up");
                else if (in_rect(tx, ty, 552, 428, 56, 38)) queue_cmd("/api/key?k=down");
                else if (in_rect(tx, ty, 614, 428, 56, 38)) queue_cmd("/api/key?k=left");
                else if (in_rect(tx, ty, 676, 428, 56, 38)) queue_cmd("/api/key?k=right");
            }
        } else if (kiosk_mode) {
            want_jog = 0;
            if (trig & WUP_ZR) {
                night_mode ^= 1; hw_backlight(night_mode ? 15 : orig_light); snd_click();
            }
            if (trig & (WUP_L | WUP_R)) { kiosk_mode = 0; lcd_zoom = 1; snd_zoom(1); }
            else if (t_down || (trig & (WUP_A | WUP_B | WUP_Y | WUP_PLUS | WUP_MINUS))) {
                kiosk_mode = 0; snd_zoom(0);
            }
        } else {
            /* Global buttons */
            if (trig & WUP_ZR) {
                night_mode ^= 1; hw_backlight(night_mode ? 15 : orig_light); snd_click();
                show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale");
            }
            if (trig & WUP_ZL) {
                mute_alerts ^= 1; if (!mute_alerts) snd_click();
                show_toast(mute_alerts ? "Alertes son/vibreur : MUET" : "Alertes son/vibreur : ACTIF");
            }
            if (trig & WUP_PLUS)  { cur_tab = (cur_tab + 1) % 5; if (cur_tab == 4) want_logs_sms = 1; snd_tab(cur_tab); }
            if (trig & WUP_MINUS) { cur_tab = (cur_tab + 4) % 5; if (cur_tab == 4) want_logs_sms = 1; snd_tab(cur_tab); }
            if (trig & WUP_Y)     { snprintf(ip_edit, sizeof ip_edit, "%s", host_ip); modal_ip = 1; snd_click(); }

            if (cur_tab == 0) {
                if ((trig & WUP_L) && !(btns & WUP_R)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
                if ((trig & WUP_R) && !(btns & WUP_L)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
                if (trig & WUP_X) queue_cmd("/api/key?k=menu");
                if (trig & WUP_A) queue_cmd("/api/key?k=set");
                if (trig & WUP_B) queue_cmd("/api/key?k=quit");
            } else if (cur_tab == 1) {
                if (trig & WUP_B) { want_jog = 0; force_stop_jog = 1; snd_stop(); show_toast("STOP verins !"); }
            } else if (cur_tab == 4) {
                if (trig & WUP_UP)   { if (log_scroll > 0) { log_scroll--; snd_step(1); } }
                if (trig & WUP_DOWN) { log_scroll++; snd_step(0); }
                if (trig & WUP_X)    { want_logs_sms = 1; snd_click(); show_toast("Actualisation..."); }
            }

            /* Touch handling */
            if (t_down) {
                /* Top Bar */
                if (in_rect(tx, ty, 766, 7, 76, 30)) break;
                else if (in_rect(tx, ty, 694, 7, 68, 30)) { snprintf(ip_edit, sizeof ip_edit, "%s", host_ip); scan_msg[0] = 0; modal_ip = 1; snd_click(); }
                else if (in_rect(tx, ty, 636, 7, 54, 30)) { mute_alerts ^= 1; if (!mute_alerts) snd_click(); show_toast(mute_alerts ? "Alertes : MUET" : "Alertes : ACTIF"); }
                else if (in_rect(tx, ty, 576, 7, 56, 30)) { night_mode ^= 1; hw_backlight(night_mode ? 15 : orig_light); snd_click(); show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale"); }
                else if (in_rect(tx, ty, 508, 7, 64, 30)) {
                    theme_idx = (theme_idx + 1) % 3; prefs_save(); snd_click();
                    char tm[48]; snprintf(tm, sizeof tm, "Theme HMI : %s", TH()->name); show_toast(tm);
                }
                else if (in_rect(tx, ty, 442, 7, 62, 30)) { kiosk_mode = 1; want_jog = 0; snd_zoom(1); }
                else if (in_rect(tx, ty, 376, 7, 62, 30)) {
                    lock_mode ^= 1; prefs_save();
                    if (lock_mode) snd_stop(); else snd_ok();
                    show_toast(lock_mode ? "Pupitre VERROUILLE (lecture seule)" : "Pupitre DEVERROUILLE");
                }
                /* 5-Tab Bottom Bar */
                else if (ty >= 434) {
                    for (int i = 0; i < 5; i++) {
                        if (in_rect(tx, ty, 12 + i * 167, 440, 161, 34)) {
                            cur_tab = i; want_jog = 0;
                            if (cur_tab == 4) want_logs_sms = 1;
                            snd_tab(i);
                        }
                    }
                }
                /* Tab 0 touches */
                else if (cur_tab == 0) {
                    if (in_rect(tx, ty, 16, 48, 396, 204)) { lcd_zoom = 1; want_jog = 0; snd_zoom(1); }
                    for (int i = 0; i < 4; i++)
                        if (in_rect(tx, ty, 16 + i * 80, 254, 76, 24)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", i); queue_cmd(p); }
                    if (in_rect(tx, ty, 336, 254, 78, 24)) queue_cmd("/api/page?auto=toggle");
                    for (int i = 4; i < 8; i++)
                        if (in_rect(tx, ty, 16 + (i - 4) * 80, 282, 76, 24)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", i); queue_cmd(p); }
                    if (in_rect(tx, ty, 336, 282, 78, 24)) queue_cmd("/api/key?k=menu");
                    static const char *RKAPI[6] = { "set","quit","up","down","left","right" };
                    for (int i = 0; i < 6; i++)
                        if (in_rect(tx, ty, 16 + i * 67, 310, 63, 24)) { char p[32]; snprintf(p, sizeof p, "/api/key?k=%s", RKAPI[i]); queue_cmd(p); }
                    if (in_rect(tx, ty, 16,  342, 128, 38) && check_unlocked()) { queue_cmd("/api/mode?m=auto");   show_toast("Mode Auto"); }
                    if (in_rect(tx, ty, 150, 342, 128, 38) && check_unlocked()) { queue_cmd("/api/mode?m=stow");   show_toast("Mise a plat 0 deg"); }
                    if (in_rect(tx, ty, 284, 342, 130, 38) && check_unlocked()) { queue_cmd("/api/mode?m=manual"); show_toast("Mode Manuel"); }
                    if (in_rect(tx, ty, 16,  386, 128, 38) && check_unlocked()) { queue_cmd("/api/mode?m=snow");   show_toast("Mode Neige / Nettoyage"); }
                    if (in_rect(tx, ty, 150, 386, 128, 38)) { queue_cmd("/api/mode?m=bl"); show_toast("Retro-eclairage LCD"); }
                    if (in_rect(tx, ty, 284, 386, 130, 38) && check_unlocked()) { queue_cmd("/api/mpu/zero"); show_toast("Calibration Plat 0 deg OK"); }
                }
                /* Tab 1 touches */
                else if (cur_tab == 1) {
                    if (in_rect(tx, ty, 164, 196, 130, 74)) { want_jog = 0; force_stop_jog = 1; snd_stop(); show_toast("STOP verins !"); }
                    if (in_rect(tx, ty, 28,  372, 128, 40) && check_unlocked()) { queue_cmd("/api/mode?m=manual"); show_toast("Mode Manuel"); }
                    if (in_rect(tx, ty, 164, 372, 128, 40) && check_unlocked()) { queue_cmd("/api/mode?m=auto");   show_toast("Mode Auto"); }
                    if (in_rect(tx, ty, 300, 372, 128, 40) && check_unlocked()) { queue_cmd("/api/mode?m=stow");   show_toast("Mise a plat 0 deg"); }
                    if (in_rect(tx, ty, 710, 62,  120, 28) && check_unlocked()) { queue_cmd("/api/mpu/zero");      show_toast("Calibration Plat 0 deg OK"); }
                }
                /* Tab 2 touches (SCADA Charts & CSV Export) */
                else if (cur_tab == 2) {
                    if (in_rect(tx, ty, 568, 390, 146, 30)) {
                        if (hist_export_csv() >= 0) { snd_ok(); show_toast("CSV exporte : /save/heliotrack/scada.csv"); }
                        else { snd_err(); show_toast("Aucune donnee a exporter !"); }
                    }
                    if (in_rect(tx, ty, 722, 390, 110, 30)) {
                        hist_count = 0; hist_head = 0; last_hist_ms = 0; snd_step(0);
                        show_toast("Historique SCADA efface");
                    }
                }
                /* Tab 3 touches (Config NVS + Options + GPS + Carousel + Lang + Reboot) */
                else if (cur_tab == 3) {
                    if (in_rect(tx, ty, 304, 94,  50, 34)) { if (ed_v2_kmh > 15.0f) ed_v2_kmh -= 1.0f; snd_step(0); }
                    if (in_rect(tx, ty, 360, 94,  50, 34)) { if (ed_v2_kmh < 65.0f) ed_v2_kmh += 1.0f; snd_step(1); }
                    if (in_rect(tx, ty, 304, 146, 50, 34)) { ed_v1 -= 0.01f; if (ed_v1 < 0.01f) ed_v1 = 0.01f; snd_step(0); }
                    if (in_rect(tx, ty, 360, 146, 50, 34)) { ed_v1 += 0.01f; if (ed_v1 > 0.40f) ed_v1 = 0.40f; snd_step(1); }
                    if (in_rect(tx, ty, 304, 198, 50, 34)) { ed_v3 -= 0.05f; if (ed_v3 < 0.50f) ed_v3 = 0.50f; snd_step(0); }
                    if (in_rect(tx, ty, 360, 198, 50, 34)) { ed_v3 += 0.05f; if (ed_v3 > 3.50f) ed_v3 = 3.50f; snd_step(1); }
                    if (in_rect(tx, ty, 304, 250, 50, 34)) { ed_tx -= 10; if (ed_tx < 10) ed_tx = 10; snd_step(0); }
                    if (in_rect(tx, ty, 360, 250, 50, 34)) { ed_tx += 10; if (ed_tx > 300) ed_tx = 300; snd_step(1); }

                    if (in_rect(tx, ty, 26, 298, 266, 40) && check_unlocked()) {
                        float kf = T.kf > 1.0f ? T.kf : 14.1f;
                        float v2v = ed_v2_kmh / 3.6f / kf;
                        char p[140];
                        snprintf(p, sizeof p, "/api/config?v1=%.2f&v2=%.2f&v3=%.2f&tx=%d&ty=%d", ed_v1, v2v, ed_v3, ed_tx, ed_tx);
                        queue_cmd(p);
                        show_toast("Parametres enregistres en NVS !");
                    }
                    if (in_rect(tx, ty, 300, 298, 118, 40)) { sync_ed_from_T(); snd_click(); show_toast("Parametres recharges"); }

                    if (in_rect(tx, ty, 26,  370, 126, 42) && check_unlocked()) { queue_cmd("/api/profile?id=0"); cfg_synced = 0; show_toast("Profil Standard ECO"); }
                    if (in_rect(tx, ty, 158, 370, 128, 42) && check_unlocked()) { queue_cmd("/api/profile?id=1"); cfg_synced = 0; show_toast("Profil Verins Longs"); }
                    if (in_rect(tx, ty, 292, 370, 126, 42) && check_unlocked()) { queue_cmd("/api/profile?id=2"); cfg_synced = 0; show_toast("Profil Demo Rapide"); }

                    if (in_rect(tx, ty, 454, 88,  184, 36) && check_unlocked()) { queue_cmd(T.mFl ? "/api/options?mFl=0" : "/api/options?mFl=1"); show_toast("MPU Plat Vent modifie"); }
                    if (in_rect(tx, ty, 646, 88,  184, 36) && check_unlocked()) { queue_cmd(T.hAs ? "/api/options?hAs=0" : "/api/options?hAs=1"); show_toast("Suivi Astro modifie"); }
                    if (in_rect(tx, ty, 454, 130, 184, 36) && check_unlocked()) { queue_cmd(T.buz ? "/api/options?buz=0" : "/api/options?buz=1"); show_toast("Buzzer ESP32 modifie"); }
                    if (in_rect(tx, ty, 646, 130, 184, 36) && check_unlocked()) { queue_cmd("/api/options?resetWh=1"); show_toast("Compteur Wh remis a 0 !"); }
                    if (in_rect(tx, ty, 454, 172, 376, 34) && check_unlocked()) {
                        if (T.online) { snprintf(gps_lat_ed, sizeof gps_lat_ed, "%.6f", T.lat); snprintf(gps_lon_ed, sizeof gps_lon_ed, "%.6f", T.lon); }
                        gps_field = 0; modal_gps = 1; snd_click();
                    }
                    for (int i = 0; i < 8; i++) {
                        int r = i / 4, c = i % 4;
                        if (in_rect(tx, ty, 454 + c * 95, 232 + r * 32, 89, 27)) {
                            char p[32]; snprintf(p, sizeof p, "/api/page?toggle=%d", i);
                            queue_cmd(p);
                        }
                    }
                    for (int i = 0; i < 5; i++) {
                        if (in_rect(tx, ty, 454 + i * 76, 320, 70, 32) && check_unlocked()) {
                            char p[32]; snprintf(p, sizeof p, "/api/lang?l=%d", i);
                            queue_cmd(p); show_toast("Langue ESP32 modifiee");
                        }
                    }
                    if (in_rect(tx, ty, 454, 366, 376, 44) && check_unlocked()) { modal_reboot = 1; snd_click(); }
                }
                /* Tab 4 touches (Logs & SMS) */
                else if (cur_tab == 4) {
                    if (in_rect(tx, ty, 342, 60, 56, 28) && log_scroll > 0) { log_scroll--; snd_step(1); }
                    if (in_rect(tx, ty, 404, 60, 56, 28)) { log_scroll++; snd_step(0); }
                    if (in_rect(tx, ty, 466, 60, 60, 28)) { want_logs_sms = 1; snd_click(); show_toast("Actualisation..."); }
                    if (in_rect(tx, ty, 560, 366, 268, 44) && check_unlocked()) { queue_cmd("/api/sms/test"); want_logs_sms = 1; show_toast("SMS de test envoye !"); }
                }
            }

            /* Continuous Jog input (blocked when lock_mode is ON!) */
            int j = 0;
            if (!lock_mode) {
                if (cur_tab == 1 && t_now) {
                    if (in_rect(tx, ty, 164, 114, 130, 74)) j = 1;
                    else if (in_rect(tx, ty, 164, 278, 130, 74)) j = 2;
                    else if (in_rect(tx, ty, 302, 196, 130, 74)) j = 3;
                    else if (in_rect(tx, ty, 26,  196, 130, 74)) j = 4;
                }
                if (j == 0 && (cur_tab == 0 || cur_tab == 1)) {
                    if (btns & WUP_UP) j = 1;
                    else if (btns & WUP_DOWN) j = 2;
                    else if (btns & WUP_RIGHT) j = 3;
                    else if (btns & WUP_LEFT) j = 4;
                    else {
                        int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
                        if (ly > 450) j = 1;
                        else if (ly < -450) j = 2;
                        else if (lx > 450) j = 3;
                        else if (lx < -450) j = 4;
                    }
                }
            } else if (cur_tab == 1 && t_down &&
                       (in_rect(tx, ty, 164, 114, 130, 74) || in_rect(tx, ty, 164, 278, 130, 74) ||
                        in_rect(tx, ty, 302, 196, 130, 74) || in_rect(tx, ty, 26, 196, 130, 74))) {
                check_unlocked();
            }
            want_jog = j;
        }

        /* Connection / Disconnection & Jog start audio cues */
        int cur_online = T.online;
        if (cur_online && !prev_online) snd_connect();
        else if (!cur_online && prev_online) snd_disconnect();
        prev_online = cur_online;

        if (want_jog != 0 && prev_want_jog == 0) snd_jog_start();
        prev_want_jog = want_jog;

        /* Hardware Wind / Limit / Overcurrent / Low-Battery alert */
        char alm_chk[8];
        int alert = build_alarm_text(alm_chk, sizeof alm_chk);
        if (alert) {
            wup_home_led(((tick >> 4) & 1) ? 80 : 15);
            if ((!prev_alert || now_ms >= next_alert_ms) && !mute_alerts) {
                wup_rumble(1);
                rumble_until = now_ms + 180u;
                snd_alert();
                next_alert_ms = now_ms + 4000u;
            }
        } else {
            wup_home_led(0);
            next_alert_ms = 0;
        }
        prev_alert = alert;
        if (rumble_until && now_ms >= rumble_until) { wup_rumble(0); rumble_until = 0; }

        render(tick);
        gfx_present_all();
        wup_sleep(20);
        tick++;
    }

    want_jog = 0;
    force_stop_jog = 1;
    stop_flag = 1;
    hw_backlight(orig_light);
    wup_rumble(0);
    wup_home_led(0);
    if (tid >= 0) wup_thread_join(tid, 1500);
    sfx_close();
    return 0;
}
