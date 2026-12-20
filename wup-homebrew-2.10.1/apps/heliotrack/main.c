/* HelioTrack S3 v3.1 PRO — Pupitre SCADA / HMI industriel pour Solar Tracker ESP32-S3-R8.
 * 100 % compatible avec programme/web_mobile.h (0 modification firmware ESP32-S3) :
 *   - 3 Themes HMI         : Industriel Bleu Nuit, Cockpit Ambre SCADA, Exterieur Jour (haute lisibilite)
 *   - Onglet 1 (Tableau)   : ST7920 128x64 matriciel sans bordure (3x -> clic 6x plein ecran), 6 cartes + jauges,
 *                            Boussole Solaire (LDR + Azimut Astro + deltas) & Horizon MPU-6050 temps reel
 *   - Onglet 2 (Pilote)    : Pad tactile geant + stick/croix (homme-mort 400 ms), grand Horizon, INA226 0..4.5A, 5 LEDs
 *   - Onglet 3 (Courbes)   : Grapheur SCADA multi-echelles (10m/1h/6h), aire ombree, zoom plein ecran + curseur, CSV NTP
 *   - Onglet 4 (Reglages)  : Parametres NVS (V1/V2/V3/tx auto-repeat + etat modifie), 3 profils, GPS Astro, I2C, reboot
 *   - Onglet 5 (Journal)   : 20 evenements controleur (/api/logs), statut SMS Free Mobile (/api/sms) & SMS Test
 *   - Station Pro          : Diagnostic materiel & aide, Eco-Nuit auto 15%, Latence RTT/RSSI, Heure NTP, Kiosque 3 m,
 *                            Verrouillage Pupitre (Lock / L+R), Bandeau d'alarme dynamique, Sons 48 kHz (ZL). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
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
static tracker_t T_net;
static volatile int t_dirty = 0;
static volatile int ever_online = 0;
static volatile int net_rtt_ms = -1;
static uint64_t last_ok_ms = 0;

static uint8_t lcd_buf[1024];
static uint8_t lcd_buf_net[1024];
static volatile int lcd_valid = 0;
static volatile int lcd_valid_net = 0;
static volatile int lcd_dirty = 0;
static volatile uint32_t net_rx_count = 0;

/* ---- Multi-scale SCADA History Ring Buffers (10 min / 1 h / 6 h, 120 pts each) ---- */
#define HIST_MAX    120
#define HIST_SCALES 3
typedef struct {
    uint32_t ts_s;
    int64_t  unix_s;
    float wind, pow, batt, curr;
} hist_pt_t;

typedef struct {
    hist_pt_t pts[HIST_MAX];
    int head, count;
    uint64_t last_ms;
    float acc_w, acc_p, acc_b, acc_c;
    int acc_n;
} hist_ring_t;

static const uint64_t HIST_STEP_MS[HIST_SCALES] = { 5000ULL, 30000ULL, 180000ULL };
static const char *HIST_SCALE_LBL[HIST_SCALES]  = { "10m", "1h", "6h" };
static const char *HIST_AXIS_L[HIST_SCALES]     = { "-10m", "-1h", "-6h" };
static const char *HIST_AXIS_M[HIST_SCALES]     = { "-5m", "-30m", "-3h" };

static hist_ring_t hist_ui[HIST_SCALES];
static hist_ring_t hist_net[HIST_SCALES];
static volatile int hist_dirty = 0;
static int chart_scale = 0;       /* 0: 10m, 1: 1h, 2: 6h */
static int chart_zoom  = -1;      /* -1: grid, 0..3: zoomed metric */
static int chart_cursor = -1;     /* -1: latest, 0..count-1: inspected sample */

#define MAX_LOGS 20
static evlog_t ev_logs[MAX_LOGS];
static evlog_t ev_logs_net[MAX_LOGS];
static int ev_count = 0;
static int ev_count_net = 0;
static volatile int logs_dirty = 0;
static sms_info_t sms_inf;
static sms_info_t sms_inf_net;
static volatile int sms_dirty = 0;

/* Shared-state binary semaphore (protects UI <-> net_thread data) */
static int g_lock = -1;
static void state_lock(void)   { if (g_lock >= 0) wup_sem_wait(g_lock, -1); }
static void state_unlock(void) { if (g_lock >= 0) wup_sem_signal(g_lock); }

/* 64-bit monotonic millisecond clock (safe past the 71.5 min 32-bit wup_us() wrap) */
static uint64_t g_mono_us = 0;
static uint32_t g_mono_last_us = 0;
static int g_mono_init = 0;
static uint64_t now_ms(void) {
    unsigned irq = wup_irq_off();
    uint32_t u = wup_us();
    if (!g_mono_init) {
        g_mono_last_us = u;
        g_mono_init = 1;
    } else {
        g_mono_us += (uint32_t)(u - g_mono_last_us);
        g_mono_last_us = u;
    }
    uint64_t ms = g_mono_us / 1000ULL;
    wup_irq_restore(irq);
    return ms;
}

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
static char scan_msg_net[56] = "";

/* One-shot command FIFO queue (8 slots, synchronized via g_lock) */
#define CMD_Q_MAX 8
static char cmd_q[CMD_Q_MAX][180];
static int cmd_q_head = 0, cmd_q_tail = 0, cmd_q_cnt = 0;

/* Active jog: 0=NONE, 1=N, 2=S, 3=E, 4=W */
static volatile int want_jog = 0;
static volatile int force_stop_jog = 0;

/* UI & Pro Station state */
static int theme_idx = 0;
static int lock_mode = 0;
static int eco_night = 1;
static volatile int auto_dimmed = 0;
static int kiosk_mode = 0;
static volatile int lcd_zoom = 0;
static volatile int widget_zoom = 0; /* 0: none, 1: Boussole zoom, 2: Horizon MPU zoom */
static int modal_ip = 0;
static int modal_gps = 0;
static int modal_reboot = 0;
static int modal_diag = 0;
static int night_mode = 0;
static int mute_alerts = 0;
static int log_scroll = 0;
static int log_view = 0; /* 0: ESP32 /api/logs, 1: Local persistent alarms.log */

/* Multi-IP favorites (/save/heliotrack/hosts.txt) */
#define MAX_FAV_IPS 4
static char fav_ips[MAX_FAV_IPS][24];

/* Persistent local alarm journal (/save/heliotrack/alarms.log) */
#define MAX_LOCAL_ALARMS 40
typedef struct {
    int  lvl;     /* 0: info, 1: ok/recovery, 2: alarm/error */
    char ts[16];  /* "DD/MM HH:MM:SS" or "+HH:MM:SS" */
    char msg[56];
} local_alm_t;
static local_alm_t local_alarms[MAX_LOCAL_ALARMS];
static int local_alarm_cnt = 0;

static char ip_edit[24] = "";
static char gps_lat_ed[20] = "49.513289";
static char gps_lon_ed[20] = "5.373166";
static int  gps_field = 0; /* 0 = Lat, 1 = Lon */

static char toast_txt[72] = "";
static uint64_t toast_until = 0;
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
    toast_until = now_ms() + 2400ULL;
}

static void set_scan_msg(const char *s) {
    state_lock();
    snprintf(scan_msg_net, sizeof scan_msg_net, "%s", s);
    state_unlock();
}

static void sync_ui_snapshots(void) {
    state_lock();
    if (t_dirty) {
        T = T_net;
        t_dirty = 0;
    }
    if (lcd_dirty) {
        memcpy(lcd_buf, lcd_buf_net, 1024);
        lcd_valid = lcd_valid_net;
        lcd_dirty = 0;
    }
    if (hist_dirty) {
        memcpy(hist_ui, hist_net, sizeof hist_ui);
        hist_dirty = 0;
    }
    if (logs_dirty) {
        memcpy(ev_logs, ev_logs_net, sizeof ev_logs);
        ev_count = ev_count_net;
        logs_dirty = 0;
    }
    if (sms_dirty) {
        sms_inf = sms_inf_net;
        sms_dirty = 0;
    }
    snprintf(scan_msg, sizeof scan_msg, "%s", scan_msg_net);
    state_unlock();
}

static int format_local_hhmmss(char *out, size_t cap) {
    if (!wup_time_known()) return 0;
    time_t now_t = time(NULL);
    struct tm *tm = localtime(&now_t);
    if (!tm) return 0;
    snprintf(out, cap, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec);
    return 1;
}

static int format_unix_hhmm(int64_t ux, char *out, size_t cap) {
    if (ux <= 0) return 0;
    time_t tt = (time_t)ux;
    struct tm *tm = localtime(&tt);
    if (!tm) return 0;
    snprintf(out, cap, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec);
    return 1;
}

/* ---- Persistent IP & Prefs ---- */
static void save_dir_init(void) {
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/heliotrack");
}
static void fav_save(void) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    char b[128];
    int o = 0;
    for (int i = 0; i < MAX_FAV_IPS; i++)
        o += snprintf(b + o, sizeof b - (size_t)o, "%s\n", fav_ips[i]);
    fs_write("/save/heliotrack/hosts.txt", b, (uint32_t)o);
}

static void alarms_save(void) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    static char buf[3600];
    int o = 0;
    for (int i = 0; i < local_alarm_cnt && o < (int)sizeof buf - 84; i++) {
        o += snprintf(buf + o, sizeof buf - (size_t)o, "%d|%s|%s\n",
                      local_alarms[i].lvl, local_alarms[i].ts, local_alarms[i].msg);
    }
    fs_write("/save/heliotrack/alarms.log", buf, (uint32_t)o);
}

static void alarms_load(void) {
    local_alarm_cnt = 0;
    if (!wup_fs_ok()) return;
    static char buf[3600];
    int n = fs_read("/save/heliotrack/alarms.log", 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    char *p = buf;
    while (*p && local_alarm_cnt < MAX_LOCAL_ALARMS) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *b1 = strchr(p, '|');
        char *b2 = b1 ? strchr(b1 + 1, '|') : NULL;
        if (b1 && b2) {
            *b1 = 0; *b2 = 0;
            local_alm_t *a = &local_alarms[local_alarm_cnt++];
            a->lvl = atoi(p);
            snprintf(a->ts,  sizeof a->ts,  "%s", b1 + 1);
            snprintf(a->msg, sizeof a->msg, "%s", b2 + 1);
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static void alarm_log_add(int lvl, const char *msg) {
    if (local_alarm_cnt >= MAX_LOCAL_ALARMS) local_alarm_cnt = MAX_LOCAL_ALARMS - 1;
    if (local_alarm_cnt > 0)
        memmove(&local_alarms[1], &local_alarms[0], (size_t)local_alarm_cnt * sizeof(local_alm_t));
    local_alm_t *a = &local_alarms[0];
    a->lvl = lvl;
    if (wup_time_known()) {
        time_t tt = time(NULL);
        struct tm *tm = localtime(&tt);
        if (tm) snprintf(a->ts, sizeof a->ts, "%02d/%02d %02d:%02d:%02d",
                         tm->tm_mday, tm->tm_mon + 1, tm->tm_hour, tm->tm_min, tm->tm_sec);
        else snprintf(a->ts, sizeof a->ts, "--/-- --:--:--");
    } else {
        uint32_t s = (uint32_t)(now_ms() / 1000ULL);
        snprintf(a->ts, sizeof a->ts, "+%02u:%02u:%02u",
                 (unsigned)((s / 3600u) % 100u), (unsigned)((s / 60u) % 60u), (unsigned)(s % 60u));
    }
    snprintf(a->msg, sizeof a->msg, "%s", msg);
    local_alarm_cnt++;
    alarms_save();
}

static void alarms_clear(void) {
    local_alarm_cnt = 0;
    alarms_save();
}

static void ip_load(void) {
    memset(fav_ips, 0, sizeof fav_ips);
    if (!wup_fs_ok()) {
        snprintf(fav_ips[0], sizeof fav_ips[0], "%s", host_ip);
        snprintf(fav_ips[1], sizeof fav_ips[1], "192.168.4.1");
        return;
    }
    char buf[128];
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
        int ti = 0, lk = 0, eco = 1;
        int got = sscanf(buf, "%d %d %d", &ti, &lk, &eco);
        if (got >= 1 && ti >= 0 && ti < 3) theme_idx = ti;
        if (got >= 2) lock_mode = lk ? 1 : 0;
        if (got >= 3) eco_night = eco ? 1 : 0;
    }
    int loaded_fav = 0;
    n = fs_read("/save/heliotrack/hosts.txt", 0, buf, sizeof buf - 1);
    if (n > 0) {
        buf[n] = 0;
        char *p = buf;
        for (int i = 0; i < MAX_FAV_IPS && *p; i++) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            size_t len = strlen(p);
            while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ')) p[--len] = 0;
            struct in_addr a;
            if (len >= 7 && inet_pton(AF_INET, p, &a) == 1) {
                snprintf(fav_ips[i], sizeof fav_ips[0], "%s", p);
                loaded_fav = 1;
            }
            if (!nl) break;
            p = nl + 1;
        }
    }
    if (!loaded_fav) {
        snprintf(fav_ips[0], sizeof fav_ips[0], "%s", host_ip);
        if (strcmp(host_ip, "192.168.4.1") != 0)
            snprintf(fav_ips[1], sizeof fav_ips[1], "192.168.4.1");
    }
    alarms_load();
}
static void ip_save_str(const char *ip) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    fs_write("/save/heliotrack/ip.txt", ip, (uint32_t)strlen(ip));
}
static void prefs_save(void) {
    if (!wup_fs_ok()) return;
    save_dir_init();
    char b[24];
    int n = snprintf(b, sizeof b, "%d %d %d\n", theme_idx, lock_mode, eco_night);
    fs_write("/save/heliotrack/prefs.txt", b, (uint32_t)n);
}

/* Export selected SCADA history scale to /save/heliotrack/scada.csv (with NTP timestamp if known) */
static int hist_export_csv(int sc) {
    if (sc < 0 || sc >= HIST_SCALES) sc = 0;
    const hist_ring_t *hr = &hist_ui[sc];
    if (!wup_fs_ok() || hr->count == 0) return -1;
    save_dir_init();
    static char csv[8192];
    int o = snprintf(csv, sizeof csv, "horodatage;temps_s;vent_kmh;puissance_W;batterie_V;courant_A\n");
    int start = (hr->count < HIST_MAX) ? 0 : hr->head;
    for (int i = 0; i < hr->count && o < (int)sizeof csv - 80; i++) {
        const hist_pt_t *p = &hr->pts[(start + i) % HIST_MAX];
        char ts[24] = "";
        if (p->unix_s > 0) {
            time_t tt = (time_t)p->unix_s;
            struct tm *tm = localtime(&tt);
            if (tm) snprintf(ts, sizeof ts, "%04d-%02d-%02d %02d:%02d:%02d",
                             tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
                             tm->tm_hour, tm->tm_min, tm->tm_sec);
        }
        o += snprintf(csv + o, sizeof csv - (size_t)o, "%s;%u;%.1f;%.1f;%.2f;%.2f\n",
                      ts, (unsigned)p->ts_s, p->wind, p->pow, p->batt, p->curr);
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

    static uint8_t rx[4096];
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

/* ---- JSON helpers (UTF-8 -> ASCII transliteration & escape support) ---- */
static const char *j_find_val(const char *js, const char *k) {
    char pat[36]; snprintf(pat, sizeof pat, "\"%s\"", k);
    size_t plen = strlen(pat);
    const char *p = js;
    while ((p = strstr(p, pat)) != NULL) {
        p += plen;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ':') {
            p++;
            while (*p == ' ' || *p == '\t') p++;
            return p;
        }
    }
    return NULL;
}

static char utf8_latin1_ascii(unsigned char b2) {
    if (b2 >= 0x80 && b2 <= 0x85) return 'A';
    if (b2 == 0x87) return 'C';
    if (b2 >= 0x88 && b2 <= 0x8B) return 'E';
    if (b2 >= 0x8C && b2 <= 0x8F) return 'I';
    if (b2 == 0x91) return 'N';
    if ((b2 >= 0x92 && b2 <= 0x96) || b2 == 0x98) return 'O';
    if (b2 >= 0x99 && b2 <= 0x9C) return 'U';
    if (b2 == 0x9D) return 'Y';
    if (b2 >= 0xA0 && b2 <= 0xA5) return 'a';
    if (b2 == 0xA7) return 'c';
    if (b2 >= 0xA8 && b2 <= 0xAB) return 'e';
    if (b2 >= 0xAC && b2 <= 0xAF) return 'i';
    if (b2 == 0xB1) return 'n';
    if ((b2 >= 0xB2 && b2 <= 0xB6) || b2 == 0xB8) return 'o';
    if (b2 >= 0xB9 && b2 <= 0xBC) return 'u';
    if (b2 == 0xBD || b2 == 0xBF) return 'y';
    return 0;
}

static const char *json_copy_str(const char *p, char *out, int cap) {
    int o = 0;
    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        char ch = 0;
        if (c == '\\' && *p) {
            unsigned char e = (unsigned char)*p++;
            if (e == '"' || e == '\\' || e == '/') ch = (char)e;
            else if (e == 'n' || e == 'r' || e == 't') ch = ' ';
            else if (e == 'u' && p[0] && p[1] && p[2] && p[3]) { p += 4; ch = ' '; }
            else ch = (e >= 32 && e <= 126) ? (char)e : ' ';
        } else if (c >= 32 && c <= 126) {
            ch = (char)c;
        } else if (c == 0xC3 && *p) {
            ch = utf8_latin1_ascii((unsigned char)*p++);
        } else if (c == 0xC2 && *p) {
            unsigned char b2 = (unsigned char)*p++;
            if (b2 == 0xB0 || b2 == 0xA0) ch = ' ';
        } else if ((c & 0xE0) == 0xC0 && *p) {
            p++;
        } else if ((c & 0xF0) == 0xE0 && p[0] && p[1]) {
            p += 2;
        } else if ((c & 0xF8) == 0xF0 && p[0] && p[1] && p[2]) {
            p += 3;
        }
        if (ch && o + 1 < cap) out[o++] = ch;
    }
    out[o] = 0;
    return p;
}

static int j_str(const char *js, const char *k, char *out, int cap) {
    const char *p = j_find_val(js, k);
    if (!p || *p != '"') return 0;
    json_copy_str(p + 1, out, cap);
    return 1;
}
static float j_flt(const char *js, const char *k, float def) {
    const char *p = j_find_val(js, k);
    if (!p) return def;
    return (float)strtod(p, NULL);
}
static int j_int(const char *js, const char *k, int def) {
    const char *p = j_find_val(js, k);
    if (!p) return def;
    return (int)strtol(p, NULL, 10);
}
static int j_bool(const char *js, const char *k) {
    const char *p = j_find_val(js, k);
    if (!p) return 0;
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
    uint64_t now = now_ms();
    int64_t ux = wup_time_known() ? (int64_t)time(NULL) : 0;
    state_lock();
    for (int s = 0; s < HIST_SCALES; s++) {
        hist_ring_t *hr = &hist_net[s];
        hr->acc_w += t->windKmh;
        hr->acc_p += t->powW;
        hr->acc_b += t->vSys;
        hr->acc_c += t->currA;
        hr->acc_n++;
        if (hr->count == 0 || now - hr->last_ms >= HIST_STEP_MS[s]) {
            float inv = 1.0f / (float)hr->acc_n;
            hr->pts[hr->head].ts_s   = (uint32_t)(now / 1000ULL);
            hr->pts[hr->head].unix_s = ux;
            hr->pts[hr->head].wind   = hr->acc_w * inv;
            hr->pts[hr->head].pow    = hr->acc_p * inv;
            hr->pts[hr->head].batt   = hr->acc_b * inv;
            hr->pts[hr->head].curr   = hr->acc_c * inv;
            hr->head = (hr->head + 1) % HIST_MAX;
            if (hr->count < HIST_MAX) hr->count++;
            hr->last_ms = now;
            hr->acc_w = hr->acc_p = hr->acc_b = hr->acc_c = 0.0f;
            hr->acc_n = 0;
            hist_dirty = 1;
        }
    }
    state_unlock();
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
    state_lock();
    T_net = n;
    t_dirty = 1;
    last_ok_ms = now_ms();
    ever_online = 1;
    state_unlock();
    net_rx_count++;
    hist_push(&n);
}

static void parse_logs(const char *js) {
    evlog_t tmp[MAX_LOGS];
    int cnt = 0;
    const char *p = js;
    while (cnt < MAX_LOGS && (p = strchr(p, '{')) != NULL) {
        const char *end = strchr(p, '}');
        if (!end) break;
        const char *ms_p = j_find_val(p, "ms");
        const char *msg_p = j_find_val(p, "msg");
        if (ms_p && ms_p < end && msg_p && msg_p < end && *msg_p == '"') {
            tmp[cnt].ms = (uint32_t)strtoul(ms_p, NULL, 10);
            json_copy_str(msg_p + 1, tmp[cnt].msg, (int)sizeof tmp[0].msg);
            cnt++;
        }
        p = end + 1;
    }
    state_lock();
    if (cnt > 0) memcpy(ev_logs_net, tmp, (size_t)cnt * sizeof(evlog_t));
    ev_count_net = cnt;
    logs_dirty = 1;
    state_unlock();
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
    state_lock();
    sms_inf_net = s;
    sms_dirty = 1;
    state_unlock();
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
    if (!my) { set_scan_msg("Wi-Fi GamePad non connecte !"); want_scan = 0; return; }
    unsigned a = my & 0xFFu, b = (my >> 8) & 0xFFu, c = (my >> 16) & 0xFFu, self = (my >> 24) & 0xFFu;
    char msg[56];
    snprintf(msg, sizeof msg, "Scan %u.%u.%u.1-254...", a, b, c);
    set_scan_msg(msg);
    scan_pct = 0; scan_found = 0;

    if (a == 192 && b == 168 && c == 4 && probe_heliotrack("192.168.4.1")) {
        state_lock();
        snprintf(host_ip, sizeof host_ip, "192.168.4.1");
        state_unlock();
        ip_save_str("192.168.4.1");
        set_scan_msg("Trouve (AP) : 192.168.4.1");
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
                const char *found_ip = ips[open_idx[k]];
                state_lock();
                snprintf(host_ip, sizeof host_ip, "%s", found_ip);
                state_unlock();
                ip_save_str(found_ip);
                snprintf(msg, sizeof msg, "Trouve : %s", found_ip);
                set_scan_msg(msg);
                scan_found = 1; scan_pct = 100; want_scan = 0; return;
            }
        }
        scan_pct = (base * 100) / 254;
    }
    if (want_scan) set_scan_msg("Aucun HelioTrack trouve");
    scan_pct = 100; want_scan = 0;
}

/* ---- Background network thread ---- */
static void net_thread(void *arg) {
    (void)arg;
    if (wup_net_init() < 0) { net_ready = -1; return; }
    net_ready = 1;

    uint64_t last_status_ms = 0, last_lcd_ms = 0, last_jog_ms = 0, last_logs_ms = 0;
    int prev_jog = 0, fail_streak = 0;

    while (!stop_flag) {
        if (want_scan) {
            do_lan_scan();
            last_status_ms = 0; last_lcd_ms = 0; fail_streak = 0;
            continue;
        }
        if (ip_changed) {
            ip_changed = 0; fail_streak = 0; last_http_err = 0;
            last_status_ms = 0; last_lcd_ms = 0; last_logs_ms = 0;
        }

        char cur_ip[24];
        state_lock();
        snprintf(cur_ip, sizeof cur_ip, "%s", host_ip);
        state_unlock();

        uint64_t now = now_ms();

        /* 1. Jog keep-alive / immediate STOP (400 ms dead-man watchdog) */
        int j = want_jog;
        if (force_stop_jog) {
            force_stop_jog = 0; j = 0; prev_jog = 0;
            http_req(cur_ip, "POST", "/api/jog?d=STOP", NULL, 0, 350);
            last_jog_ms = now_ms();
        } else if (j != prev_jog || (j != 0 && now - last_jog_ms >= 170ULL)) {
            static const char *JPATH[5] = {
                "/api/jog?d=STOP", "/api/jog?d=N", "/api/jog?d=S", "/api/jog?d=E", "/api/jog?d=W"
            };
            http_req(cur_ip, "POST", JPATH[j], NULL, 0, 350);
            prev_jog = j;
            last_jog_ms = now_ms();
        }

        /* 2. Priority one-shot command FIFO (drain burst before re-polling status) */
        char cmd[180];
        int got_cmd = 0, more_cmds = 0;
        state_lock();
        if (cmd_q_cnt > 0) {
            snprintf(cmd, sizeof cmd, "%s", cmd_q[cmd_q_head]);
            cmd_q_head = (cmd_q_head + 1) % CMD_Q_MAX;
            cmd_q_cnt--;
            got_cmd = 1;
            more_cmds = (cmd_q_cnt > 0);
        }
        state_unlock();
        if (got_cmd) {
            int r = http_req(cur_ip, "POST", cmd, NULL, 0, 800);
            if (r >= 0 && !more_cmds) { last_status_ms = 0; last_lcd_ms = 0; last_logs_ms = 0; }
            if (more_cmds) continue;
        }

        /* 3. Telemetry poll (measures HTTP RTT; slows down gently in eco auto-dim) */
        now = now_ms();
        int is_online = T_net.online;
        uint64_t st_int = is_online ? (auto_dimmed ? 1500ULL : ((cur_tab == 1 || widget_zoom > 0) ? 350ULL : 550ULL)) : 1200ULL;
        if (last_status_ms == 0 || now - last_status_ms >= st_int) {
            static uint8_t js[1536];
            uint64_t t0 = now_ms();
            int n = http_req(cur_ip, "GET", "/api/status", js, sizeof js - 1, 900);
            int rtt = (int)(now_ms() - t0);
            if (n > 20) {
                js[n] = 0;
                if (strstr((char *)js, "\"vSys\"")) {
                    net_rtt_ms = rtt;
                    parse_status((char *)js);
                    fail_streak = 0; last_http_err = 0;
                } else last_http_err = -30;
            } else {
                last_http_err = n;
                if (++fail_streak >= 2) {
                    net_rtt_ms = -1;
                    state_lock();
                    T_net.online = 0; t_dirty = 1;
                    lcd_valid_net = 0; lcd_dirty = 1;
                    state_unlock();
                }
            }
            last_status_ms = now_ms();
        }

        /* 4. Live ST7920 128x64 mirror (Tab 0 or Fullscreen Zoom) */
        now = now_ms();
        is_online = T_net.online;
        uint64_t lcd_int = auto_dimmed ? 2000ULL : (lcd_zoom ? 250ULL : 450ULL);
        if (is_online && (cur_tab == 0 || lcd_zoom) && !kiosk_mode && want_jog == 0 &&
            (last_lcd_ms == 0 || now - last_lcd_ms >= lcd_int)) {
            static uint8_t tmp[1024];
            int n = http_req(cur_ip, "GET", "/api/lcd", tmp, 1024, 650);
            if (n == 1024) {
                state_lock();
                memcpy(lcd_buf_net, tmp, 1024);
                lcd_valid_net = 1;
                lcd_dirty = 1;
                state_unlock();
            }
            last_lcd_ms = now_ms();
        }

        /* 5. Logs & SMS poll (Tab 4 or manual refresh) */
        now = now_ms();
        is_online = T_net.online;
        if (is_online && (want_logs_sms || (cur_tab == 4 && (last_logs_ms == 0 || now - last_logs_ms >= 2500ULL)))) {
            want_logs_sms = 0;
            static uint8_t lbuf[3584];
            int nl = http_req(cur_ip, "GET", "/api/logs", lbuf, sizeof lbuf - 1, 900);
            if (nl > 1) { lbuf[nl] = 0; parse_logs((char *)lbuf); }
            int ns = http_req(cur_ip, "GET", "/api/sms", lbuf, sizeof lbuf - 1, 700);
            if (ns > 10) { lbuf[ns] = 0; parse_sms((char *)lbuf); }
            last_logs_ms = now_ms();
        }

        wup_thread_sleep(25);
    }

    if (prev_jog != 0) {
        char cur_ip[24];
        state_lock();
        snprintf(cur_ip, sizeof cur_ip, "%s", host_ip);
        state_unlock();
        http_req(cur_ip, "POST", "/api/jog?d=STOP", NULL, 0, 300);
    }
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
    state_lock();
    if (cmd_q_cnt == CMD_Q_MAX) {
        cmd_q_head = (cmd_q_head + 1) % CMD_Q_MAX;
        cmd_q_cnt--;
    }
    snprintf(cmd_q[cmd_q_tail], sizeof cmd_q[0], "%s", path);
    cmd_q_tail = (cmd_q_tail + 1) % CMD_Q_MAX;
    cmd_q_cnt++;
    state_unlock();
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

/* Estimate 12V or 24V battery percentage (0..100) and low-voltage threshold */
static float batt_low_threshold(float v) {
    return (v > 18.0f) ? 22.8f : 11.4f;
}
static int is_batt_low(float v) {
    return (v > 5.0f && v < batt_low_threshold(v));
}
static int batt_pct(float v) {
    if (v < 5.0f) return 0;
    float lo = batt_low_threshold(v);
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
    gfx_text(&font_small, x + 28, y + 15, b, th->sub);
}

static px_t state_pill_color(uint32_t tick) {
    if (!T.online) return RGB(84, 94, 114);
    if (T.st == 5 || T.st == 6) return ((tick >> 3) & 1) ? RGB(214, 42, 54) : RGB(148, 24, 34);
    if (T.st == 7) return RGB(196, 114, 18);
    if (T.st == 3 || T.st == 4) return RGB(84, 58, 152);
    if (T.st == 9) return RGB(0, 134, 186);
    return RGB(24, 128, 78);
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
        char cur_ip[24];
        state_lock(); snprintf(cur_ip, sizeof cur_ip, "%s", host_ip); state_unlock();
        char s[64];
        if (net_ready < 0) snprintf(s, sizeof s, "Wi-Fi non connecte sur le GamePad");
        else if (T.online) snprintf(s, sizeof s, "Connecte ! Chargement LCD...");
        else if (last_http_err != 0) snprintf(s, sizeof s, "%s : err %d (Pad: %s)", cur_ip, (int)last_http_err, wup_net_ip_str());
        else snprintf(s, sizeof s, "Connexion a %s ...", cur_ip);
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

static void draw_ring(int cx, int cy, int r, px_t col) {
    int x = r, y = 0, err = 1 - x;
    while (x >= y) {
        gfx_fill(cx + x, cy + y, 1, 1, col); gfx_fill(cx + y, cy + x, 1, 1, col);
        gfx_fill(cx - y, cy + x, 1, 1, col); gfx_fill(cx - x, cy + y, 1, 1, col);
        gfx_fill(cx - x, cy - y, 1, 1, col); gfx_fill(cx - y, cy - x, 1, 1, col);
        gfx_fill(cx + y, cy - x, 1, 1, col); gfx_fill(cx + x, cy - y, 1, 1, col);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

/* Convert ESP32 Astro azimuth (South = 0, East < 0, West > 0) to compass bearing from North (0..360) */
static float astro_az_north(float ast_az) {
    float a = 180.0f + ast_az;
    while (a < 0.0f) a += 360.0f;
    while (a >= 360.0f) a -= 360.0f;
    return a;
}

/* Graphical Solar Compass Widget (LDR barycenter + Astro Azimuth + voltage deltas) */
static void draw_solar_compass(int x, int y, int w, int h) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);
    gfx_text_c(&font_small, x + w / 2, y + 17, "BOUSSOLE SOLAIRE", th->brand);
    if (!kiosk_mode) gfx_text(&font_small, x + w - 16, y + 16, "+", th->sub);

    int cx = x + w / 2, cy = y + h / 2 + 2;
    int R = (h < 165) ? 38 : 42;
    gfx_circle(cx, cy, R, th->card_in, 256);
    draw_ring(cx, cy, R, th->card_bd);
    draw_ring(cx, cy, R - 1, th->card_bd);
    gfx_fill(cx - R + 6, cy, (R - 6) * 2, 1, th->grid);
    gfx_fill(cx, cy - R + 6, 1, (R - 6) * 2, th->grid);

    gfx_text_c(&font_small, cx, cy - R - 3,      "N", T.rlN ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx, cy + R + 12,     "S", T.rlS ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx - R - 11, cy + 5, "W", T.rlW ? th->warn_txt : th->sub);
    gfx_text_c(&font_small, cx + R + 11, cy + 5, "E", T.rlE ? th->warn_txt : th->sub);

    int has_d = T.online || ever_online;
    if (has_d) {
        /* Theoretical astronomical sun azimuth marker on compass ring (South=0 -> North bearing) */
        if (T.astOk) {
            float az = astro_az_north(T.astAz) * 0.01745329f;
            int ax = cx + (int)(sinf(az) * (float)(R - 3));
            int ay = cy - (int)(cosf(az) * (float)(R - 3));
            gfx_circle(ax, ay, 4, T.online ? th->info_txt : th->sub, 256);
        }
        float dew = T.vE - T.vW;
        float dns = T.vN - T.vS;
        float dx = dew * 24.0f;
        float dy = -dns * 24.0f;
        float lim = (float)(R - 12);
        if (dx > lim) dx = lim;
        if (dx < -lim) dx = -lim;
        if (dy > lim) dy = lim;
        if (dy < -lim) dy = -lim;
        int sx = cx + (int)dx, sy = cy + (int)dy;
        if (T.online) {
            gfx_circle(sx, sy, 9, RGB(255, 186, 36), 120);
            gfx_circle(sx, sy, 5, RGB(255, 224, 72), 256);
        } else {
            gfx_circle(sx, sy, 5, th->sub, 256);
        }
        char dl[36];
        snprintf(dl, sizeof dl, "EW:%+.2f  NS:%+.2f", dew, dns);
        int active_d = T.online && (fabsf(dew) > T.v1 || fabsf(dns) > T.v1);
        gfx_text_c(&font_small, x + w / 2, y + h - 6, dl, active_d ? th->warn_txt : th->sub);
    } else {
        gfx_circle(cx, cy, 4, th->sub, 256);
        gfx_text_c(&font_small, x + w / 2, y + h - 6, "EW:--  NS:--", th->sub);
    }
}

/* Graphical MPU-6050 Panel Tilt Horizon Widget */
static void draw_horizon(int x, int y, int w, int h, int big_mode) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);
    if (big_mode) gfx_text(&font_small, x + 14, y + 20, "HORIZON MPU-6050", th->accent);
    else {
        gfx_text_c(&font_small, x + w / 2, y + 17, "HORIZON MPU-6050", th->accent);
        if (!kiosk_mode) gfx_text(&font_small, x + w - 16, y + 16, "+", th->sub);
    }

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

static float hist_val(const hist_pt_t *p, int field_id) {
    if (field_id == 0) return p->wind;
    if (field_id == 1) return p->pow;
    if (field_id == 2) return p->batt;
    return p->curr;
}

static void chart_meta(int id, int big_mode, const char **title, const char **unit,
                       float *y_min, float *y_max, float *ref_val,
                       px_t *line_col, px_t *ref_col) {
    const theme_t *th = TH();
    if (id == 0) {
        *title = big_mode ? "VENT (km/h - Seuil V2)" : "VENT"; *unit = " km/h";
        *y_min = 0.0f; *y_max = (T.limKmh > 10.0f) ? T.limKmh * 1.25f : 45.0f;
        *ref_val = T.limKmh; *line_col = th->info_txt; *ref_col = th->err_txt;
    } else if (id == 1) {
        *title = big_mode ? "PUISSANCE SOLAIRE (W)" : "PUISSANCE"; *unit = " W";
        *y_min = 0.0f; *y_max = 100.0f;
        *ref_val = -1.0f; *line_col = th->brand; *ref_col = th->grid;
    } else if (id == 2) {
        *title = big_mode ? "BATTERIE (+DC V)" : "BATTERIE"; *unit = " V";
        *y_min = (T.vSys > 18.0f) ? 21.0f : 10.5f;
        *y_max = (T.vSys > 18.0f) ? 29.0f : 15.0f;
        *ref_val = batt_low_threshold(T.vSys); *line_col = th->ok_txt; *ref_col = th->err_txt;
    } else {
        *title = big_mode ? "COURANT VERINS (INA226 A)" : "COURANT"; *unit = " A";
        *y_min = 0.0f; *y_max = 4.5f;
        *ref_val = 4.0f; *line_col = th->warn_txt; *ref_col = th->err_txt;
    }
}

/* ---- SCADA Chart Widget (Shaded Area + Line + Dedicated Y Gutter + X Axis + Cursor) ---- */
static void draw_scada_chart(int x, int y, int w, int h, int field_id, int big_mode) {
    const theme_t *th = TH();
    const char *title = "", *unit = "";
    float y_min = 0.0f, y_max = 10.0f, ref_val = -1.0f;
    px_t line_col = th->accent, ref_col = th->err_txt;
    chart_meta(field_id, big_mode, &title, &unit, &y_min, &y_max, &ref_val, &line_col, &ref_col);

    const hist_ring_t *hr = &hist_ui[chart_scale % HIST_SCALES];
    int cnt = hr->count;
    int start = (cnt < HIST_MAX) ? 0 : hr->head;

    gfx_rrect(x, y, w, h, 10, th->card_bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, th->card_bd);

    float vmin = 99999.0f, vmax = -99999.0f, vsum = 0.0f, vcur = 0.0f;
    for (int i = 0; i < cnt; i++) {
        float v = hist_val(&hr->pts[(start + i) % HIST_MAX], field_id);
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
        vsum += v;
        vcur = v;
    }
    float vavg = cnt > 0 ? (vsum / (float)cnt) : 0.0f;
    if (cnt > 0 && vmax > y_max * 0.92f) y_max = vmax * 1.15f;
    if (cnt > 0 && vmin < y_min) y_min = vmin * 0.95f;
    if (y_max <= y_min + 0.1f) y_max = y_min + 1.0f;

    gfx_text(big_mode ? &font_body : &font_small, x + 10, y + (big_mode ? 24 : 18), title, line_col);
    char hdr[80];
    if (cnt > 0) {
        if (big_mode) {
            if (field_id >= 2) snprintf(hdr, sizeof hdr, "%.2f%s  (min:%.2f moy:%.2f max:%.2f)", vcur, unit, vmin, vavg, vmax);
            else snprintf(hdr, sizeof hdr, "%.1f%s  (min:%.1f moy:%.1f max:%.1f)", vcur, unit, vmin, vavg, vmax);
        } else {
            if (field_id >= 2) snprintf(hdr, sizeof hdr, "%.2f%s (m:%.2f M:%.2f)", vcur, unit, vmin, vmax);
            else snprintf(hdr, sizeof hdr, "%.1f%s (moy:%.1f M:%.1f)", vcur, unit, vavg, vmax);
        }
    } else {
        snprintf(hdr, sizeof hdr, "En attente (%s)...", HIST_SCALE_LBL[chart_scale]);
    }
    int hw = gfx_text_w(&font_small, hdr);
    gfx_text(&font_small, x + w - hw - 10, y + (big_mode ? 22 : 18), hdr, th->txt);

    /* Dedicated left Y-axis gutter so labels never collide with curves or thresholds */
    int gutter = big_mode ? 46 : 42;
    int gx = x + gutter, gy = y + (big_mode ? 34 : 24);
    int gw = w - gutter - 10, gh = h - (big_mode ? 54 : 41);
    gfx_rrect(gx, gy, gw, gh, 6, th->card_in, 256);

    /* Horizontal grid lines (25%, 50%, 75%) & vertical time grid */
    for (int r = 1; r <= 3; r++)
        gfx_fill(gx + 2, gy + (gh * r) / 4, gw - 4, 1, th->grid);
    if (big_mode) {
        for (int c = 1; c <= 3; c++)
            gfx_fill(gx + (gw * c) / 4, gy + 2, 1, gh - 4, th->grid);
    }

    /* Reference threshold dashed line */
    if (ref_val > y_min && ref_val < y_max) {
        int ry = gy + gh - 2 - (int)((ref_val - y_min) * (float)(gh - 4) / (y_max - y_min));
        for (int dx = 4; dx < gw - 4; dx += 10)
            gfx_fill(gx + dx, ry, 5, 1, ref_col);
    }

    /* Y-axis labels right-aligned in dedicated left gutter */
    char yl[16];
    const char *yfmt = (field_id >= 2) ? "%.1f" : "%.0f";
    snprintf(yl, sizeof yl, yfmt, y_max);
    gfx_text(&font_small, gx - gfx_text_w(&font_small, yl) - 5, gy + 11, yl, th->sub);
    if (big_mode) {
        snprintf(yl, sizeof yl, yfmt, (y_min + y_max) * 0.5f);
        gfx_text(&font_small, gx - gfx_text_w(&font_small, yl) - 5, gy + gh / 2 + 4, yl, th->sub);
    }
    snprintf(yl, sizeof yl, yfmt, y_min);
    gfx_text(&font_small, gx - gfx_text_w(&font_small, yl) - 5, gy + gh - 1, yl, th->sub);

    /* X-axis span labels cleanly below plot area */
    int axy = y + h - 4;
    gfx_text(&font_small, gx, axy, HIST_AXIS_L[chart_scale], th->sub);
    gfx_text_c(&font_small, gx + gw / 2, axy, HIST_AXIS_M[chart_scale], th->sub);
    gfx_text(&font_small, gx + gw - gfx_text_w(&font_small, "0"), axy, "0", th->sub);

    if (cnt < 2) return;

    int bottom_y = gy + gh - 2;
    int fill_alpha = th->is_light ? 40 : 48;
    int prev_x = -1, prev_y = -1;
    int denom = cnt - 1;
    for (int i = 0; i < cnt; i++) {
        float v = hist_val(&hr->pts[(start + i) % HIST_MAX], field_id);
        if (v < y_min) v = y_min;
        if (v > y_max) v = y_max;
        int px = gx + 3 + (i * (gw - 6)) / denom;
        int py = gy + gh - 3 - (int)((v - y_min) * (float)(gh - 6) / (y_max - y_min));
        if (prev_x >= 0) {
            int dx = px - prev_x;
            if (dx < 1) dx = 1;
            for (int sx = prev_x; sx < px; sx++) {
                int sy = prev_y + ((py - prev_y) * (sx - prev_x)) / dx;
                if (bottom_y > sy) gfx_fill_a(sx, sy, 1, bottom_y - sy, line_col, fill_alpha);
            }
            draw_line_seg(prev_x, prev_y, px, py, big_mode ? 3 : 2, line_col);
        }
        prev_x = px; prev_y = py;
    }
    if (prev_x >= 0) gfx_circle(prev_x, prev_y, big_mode ? 4 : 3, line_col, 256);

    /* Inspection crosshair cursor in fullscreen zoom mode */
    if (big_mode && cnt >= 2) {
        int ci = (chart_cursor >= 0 && chart_cursor < cnt) ? chart_cursor : (cnt - 1);
        const hist_pt_t *cp = &hr->pts[(start + ci) % HIST_MAX];
        const hist_pt_t *lp = &hr->pts[(start + cnt - 1) % HIST_MAX];
        float cv = hist_val(cp, field_id);
        float cv_c = cv < y_min ? y_min : (cv > y_max ? y_max : cv);
        int cxp = gx + 3 + (ci * (gw - 6)) / denom;
        int cyp = gy + gh - 3 - (int)((cv_c - y_min) * (float)(gh - 6) / (y_max - y_min));
        gfx_fill(cxp, gy + 2, 1, gh - 4, th->accent);
        gfx_circle(cxp, cyp, 6, th->accent, 256);
        gfx_circle(cxp, cyp, 3, RGB(255, 255, 255), 256);

        char tbuf[20], tip[64];
        if (!format_unix_hhmm(cp->unix_s, tbuf, sizeof tbuf)) {
            uint32_t dt = (lp->ts_s >= cp->ts_s) ? (lp->ts_s - cp->ts_s) : 0u;
            snprintf(tbuf, sizeof tbuf, "-%um%02us", (unsigned)(dt / 60u), (unsigned)(dt % 60u));
        }
        if (field_id >= 2) snprintf(tip, sizeof tip, "%s  |  %.2f%s  (#%d/%d)", tbuf, cv, unit, ci + 1, cnt);
        else snprintf(tip, sizeof tip, "%s  |  %.1f%s  (#%d/%d)", tbuf, cv, unit, ci + 1, cnt);
        int bw = gfx_text_w(&font_small, tip) + 18;
        int bx = cxp - bw / 2;
        if (bx < gx + 4) bx = gx + 4;
        if (bx + bw > gx + gw - 4) bx = gx + gw - 4 - bw;
        gfx_rrect(bx, gy + 6, bw, 24, 7, th->bar_bg, 240);
        gfx_rrect_outline(bx, gy + 6, bw, 24, 7, 1, th->accent);
        gfx_text_c(&font_small, bx + bw / 2, gy + 22, tip, th->txt);
    }
}

/* ---- Fullscreen SCADA Chart Zoom View ---- */
static void render_chart_zoom(void) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* Mini header */
    gfx_fill(0, 0, GFX_W, 44, th->bar_bg);
    gfx_fill(0, 43, GFX_W, 1, th->bar_ln);
    char hdr[64];
    snprintf(hdr, sizeof hdr, "GRAPHE SCADA PLEIN ECRAN  |  ECHELLE %s", HIST_SCALE_LBL[chart_scale]);
    gfx_text(&font_body, 16, 29, hdr, th->brand);
    gfx_text(&font_small, 470, 27, "Glissez le doigt sur la courbe pour inspecter", th->sub);

    draw_scada_chart(16, 54, 822, 356, chart_zoom & 3, 1);

    /* Bottom bar */
    gfx_fill(0, 418, GFX_W, 62, th->bar_bg);
    gfx_fill(0, 418, GFX_W, 1, th->bar_ln);
    draw_btn(14,  428, 86, 38, "< Graphe", th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(106, 428, 86, 38, "Graphe >", th->btn_bg, th->btn_bd, th->btn_fg);
    for (int s = 0; s < HIST_SCALES; s++) {
        int act = (chart_scale == s);
        draw_btn(206 + s * 60, 428, 54, 38, HIST_SCALE_LBL[s],
                 act ? th->accent_bg : th->btn_bg, act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }
    draw_btn(400, 428, 134, 38, "Exporter CSV", RGB(22, 144, 86), RGB(68, 214, 142), RGB(255, 255, 255));
    draw_btn(540, 428, 84,  38, "RAZ",          th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(630, 428, 106, 38, chart_cursor >= 0 ? "Suivi Live" : "Live OK",
             chart_cursor >= 0 ? th->accent_bg : th->btn_bg, th->accent_bd,
             chart_cursor >= 0 ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(744, 428, 96,  38, "Reduire",      th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    if (toast_txt[0] && now_ms() < toast_until) {
        gfx_rrect(GFX_W / 2 - 210, 48, 420, 30, 10, RGB(18, 124, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 68, toast_txt, RGB(255, 255, 255));
    }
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

    if (toast_txt[0] && now_ms() < toast_until) {
        gfx_rrect(GFX_W / 2 - 195, 22, 390, 30, 10, RGB(18, 124, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 42, toast_txt, RGB(255, 255, 255));
    }
}

static void format_offline_lbl(char *out, size_t cap) {
    if (ever_online && last_ok_ms > 0) {
        uint64_t dt = (now_ms() - last_ok_ms) / 1000ULL;
        if (dt < 6000ULL) { snprintf(out, cap, "OFFLINE %us", (unsigned)dt); return; }
    }
    snprintf(out, cap, "HORS LIGNE");
}

/* ---- Wall Station / Kiosk Mode (Readable from 3 meters!) ---- */
static void render_kiosk(uint32_t tick) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* Header */
    gfx_fill(0, 0, GFX_W, 48, th->bar_bg);
    gfx_fill(0, 47, GFX_W, 1, th->bar_ln);
    char khdr[56], clk[16];
    if (format_local_hhmmss(clk, sizeof clk))
        snprintf(khdr, sizeof khdr, "HELIOTRACK S3  |  %s", clk);
    else
        snprintf(khdr, sizeof khdr, "HELIOTRACK S3  |  STATION");
    gfx_text(&font_body, 14, 31, khdr, th->brand);

    draw_wifi_bars(322, 14, T.online, T.rssi, net_rx_count);
    char netinfo[32];
    if (T.online && net_rtt_ms >= 0) {
        if (T.rssi < 0) snprintf(netinfo, sizeof netinfo, "%ddBm %dms", T.rssi, (int)net_rtt_ms);
        else snprintf(netinfo, sizeof netinfo, "AP %dms", (int)net_rtt_ms);
    } else {
        snprintf(netinfo, sizeof netinfo, "Wi-Fi --");
    }
    gfx_text(&font_small, 354, 29, netinfo, th->sub);

    px_t sbg = state_pill_color(tick);
    gfx_rrect(476, 9, 146, 30, 15, sbg, 256);
    char st_txt[28];
    if (T.online) snprintf(st_txt, sizeof st_txt, "%s", T.label);
    else format_offline_lbl(st_txt, sizeof st_txt);
    gfx_text_c(&font_small, 549, 29, st_txt, RGB(255, 255, 255));

    draw_gp_batt(630, 14);
    draw_btn(704, 8, 58, 32, th->short_name, th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(766, 8, 76, 32, "Pupitre", th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    /* 2x2 Giant KPI Panels (retain dimmed last-known readings during short disconnects) */
    char v[48], sub[64];
    int has_d = T.online || ever_online;

    /* Top-left: WIND */
    gfx_rrect(18, 62, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(18, 62, 402, 176, 14, 2, (T.online && T.windKmh >= T.limKmh) ? th->err_txt : th->card_bd);
    gfx_text(&font_body, 36, 94, "VENT ACTUEL (ANEMOMETRE)", th->sub);
    if (has_d) snprintf(v, sizeof v, "%.1f km/h", T.windKmh);
    else snprintf(v, sizeof v, "--.- km/h");
    int whi = T.online && T.limKmh > 1.0f && T.windKmh >= T.limKmh;
    gfx_text(&font_big, 36, 162, v, !T.online ? th->sub : (whi ? th->err_txt : th->info_txt));
    gfx_rrect(36, 184, 366, 18, 8, th->card_in, 256);
    if (has_d && T.limKmh > 1.0f) {
        int wp = (int)(T.windKmh * 100.0f / T.limKmh); if (wp > 100) wp = 100;
        px_t wc = !T.online ? th->sub : (wp >= 90 ? th->err_txt : (wp >= 65 ? th->warn_txt : th->info_txt));
        if (wp > 2) gfx_rrect(36, 184, (366 * wp) / 100, 18, 8, wc, 256);
    }
    snprintf(sub, sizeof sub, "Seuil mise a plat (V2) : %.0f km/h%s",
             has_d ? T.limKmh : ed_v2_kmh, (!T.online && ever_online) ? "  [Dern. mesure]" : "");
    gfx_text(&font_small, 36, 224, sub, th->sub);

    /* Top-right: POWER & SOLAR */
    gfx_rrect(434, 62, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(434, 62, 402, 176, 14, 2, th->card_bd);
    gfx_text(&font_body, 452, 94, "PUISSANCE SOLAIRE & ASTRO", th->sub);
    if (has_d) snprintf(v, sizeof v, T.ina ? "%.0f W" : "CPU %.0f C", T.ina ? T.powW : T.cpuT);
    else snprintf(v, sizeof v, "--- W");
    gfx_text(&font_big, 452, 162, v, T.online ? th->brand : th->sub);
    if (has_d) snprintf(sub, sizeof sub, "Courant: %.2f A   |   Energie: %.0f Wh", T.currA, T.wh);
    else snprintf(sub, sizeof sub, "Capteur INA226 hors ligne");
    gfx_text(&font_body, 452, 198, sub, T.online ? th->txt : th->sub);
    if (has_d && T.astOk) snprintf(sub, sizeof sub, "Soleil Az %.0f deg  |  El %.0f deg  (%s)", T.astAz, T.astEl, T.astOn ? "Astro ACTIF" : "Solaire");
    else snprintf(sub, sizeof sub, "Calcul astronomique en attente");
    gfx_text(&font_small, 452, 224, sub, th->sub);

    /* Bottom-left: BATTERY & TEMPS */
    gfx_rrect(18, 252, 402, 176, 14, th->card_bg, 256);
    gfx_rrect_outline(18, 252, 402, 176, 14, 2, (T.online && is_batt_low(T.vSys)) ? th->err_txt : th->card_bd);
    gfx_text(&font_body, 36, 284, "BATTERIE (+DC) & TEMPERATURES", th->sub);
    int bp = has_d ? batt_pct(T.vSys) : 0;
    if (has_d) snprintf(v, sizeof v, "%.2f V  (%d%%)", T.vSys, bp);
    else snprintf(v, sizeof v, "--.-- V");
    px_t bcol = !T.online ? th->sub : (is_batt_low(T.vSys) ? th->err_txt : th->ok_txt);
    gfx_text(&font_big, 36, 348, v, bcol);
    gfx_rrect(36, 366, 366, 16, 7, th->card_in, 256);
    if (bp > 2) gfx_rrect(36, 366, (366 * bp) / 100, 16, 7, bcol, 256);
    if (has_d) snprintf(sub, sizeof sub, "ESP32: %.0fC   |   DS3231: %.0fC   |   MPU: %.0fC", T.cpuT, T.rtcT, T.mpuT);
    else snprintf(sub, sizeof sub, "Temperatures modules indisponibles");
    gfx_text(&font_small, 36, 408, sub, th->sub);

    /* Bottom-right: Live Compass + MPU Horizon side-by-side */
    draw_solar_compass(434, 252, 196, 176);
    draw_horizon(640, 252, 196, 176, 0);

    /* Footer hint */
    gfx_fill(0, 442, GFX_W, 38, th->bar_bg);
    gfx_fill(0, 442, GFX_W, 1, th->bar_ln);
    gfx_text_c(&font_small, GFX_W / 2, 466,
               eco_night ? "Touchez l'ecran : Pupitre  |  L/R : ST7920 6x  |  ZR : Nuit 15%  |  Eco-Nuit ACTIF"
                         : "Touchez l'ecran : Pupitre  |  L/R : ST7920 6x  |  ZR : Nuit 15%",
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

    /* Right side: 6 telemetry cards with live gauges (keep dimmed last values when briefly offline) */
    char v1[36], s1[44];
    int has_d = T.online || ever_online;
    int bp = has_d ? batt_pct(T.vSys) : 0;
    if (has_d) { snprintf(v1, sizeof v1, "%.2f V", T.vSys); snprintf(s1, sizeof s1, !T.online ? "Dern. mesure (~%d%%)" : (T.lim ? "BUTEE LIM!" : "Charge ~%d%%"), bp); }
    else { snprintf(v1, sizeof v1, "--.-- V"); snprintf(s1, sizeof s1, "Hors ligne"); }
    px_t bcol = !T.online ? th->sub : (is_batt_low(T.vSys) ? th->err_txt : th->ok_txt);
    draw_stat_card(428, 52, 200, 60, "BATTERIE +DC", v1, s1, bcol);
    if (has_d) {
        gfx_rrect(552, 60, 66, 7, 3, th->card_in, 256);
        if (bp > 2) gfx_rrect(552, 60, (66 * bp) / 100, 7, 3, bcol, 256);
    }

    if (has_d) { snprintf(v1, sizeof v1, "%.1f km/h", T.windKmh); snprintf(s1, sizeof s1, "Seuil : %.0f km/h", T.limKmh); }
    else { snprintf(v1, sizeof v1, "--.- km/h"); snprintf(s1, sizeof s1, "Seuil : --"); }
    int whi = T.online && T.limKmh > 1.0f && T.windKmh >= T.limKmh;
    draw_stat_card(638, 52, 202, 60, "VENT ANEMO", v1, s1, !T.online ? th->sub : (whi ? th->err_txt : th->info_txt));
    if (has_d && T.limKmh > 1.0f) {
        int pct = (int)(T.windKmh * 100.0f / T.limKmh); if (pct > 100) pct = 100;
        px_t wc = !T.online ? th->sub : (pct >= 90 ? th->err_txt : (pct >= 65 ? th->warn_txt : th->info_txt));
        gfx_rrect(758, 60, 72, 7, 3, th->card_in, 256);
        if (pct > 2) gfx_rrect(758, 60, (72 * pct) / 100, 7, 3, wc, 256);
    }

    if (has_d) { snprintf(v1, sizeof v1, "%.2f / %.2f V", T.vE, T.vW); snprintf(s1, sizeof s1, "Relais: %s", T.rlE ? "EST >>" : (T.rlW ? "<< OUEST" : "Arret")); }
    else { snprintf(v1, sizeof v1, "-- / -- V"); snprintf(s1, sizeof s1, "Relais: --"); }
    draw_stat_card(428, 118, 200, 60, "SOLAIRE E / W", v1, s1, !T.online ? th->sub : ((T.rlE || T.rlW) ? th->warn_txt : th->txt));

    if (has_d) { snprintf(v1, sizeof v1, "%.2f / %.2f V", T.vN, T.vS); snprintf(s1, sizeof s1, "Relais: %s", T.rlN ? "NORD ^" : (T.rlS ? "SUD v" : "Arret")); }
    else { snprintf(v1, sizeof v1, "-- / -- V"); snprintf(s1, sizeof s1, "Relais: --"); }
    draw_stat_card(638, 118, 202, 60, "SOLAIRE N / S", v1, s1, !T.online ? th->sub : ((T.rlN || T.rlS) ? th->warn_txt : th->txt));

    if (has_d) {
        snprintf(v1, sizeof v1, T.ina ? "%.1f W (%.2f A)" : "CPU %.0f C", T.ina ? T.powW : T.cpuT, T.currA);
        snprintf(s1, sizeof s1, "Box:%.0fC CPU:%.0fC %.0fWh", T.rtcT, T.cpuT, T.wh);
    } else { snprintf(v1, sizeof v1, "-- W"); snprintf(s1, sizeof s1, "INA226 / DS3231 / CPU"); }
    draw_stat_card(428, 184, 200, 60, "PUISSANCE & TEMP", v1, s1, T.online ? th->brand : th->sub);

    if (has_d && T.astOk) { snprintf(v1, sizeof v1, "Az:%.0f  El:%.0f", T.astAz, T.astEl); snprintf(s1, sizeof s1, T.astOn ? "Suivi Astro ACTIF" : "Position soleil OK"); }
    else { snprintf(v1, sizeof v1, "Az:--  El:--"); snprintf(s1, sizeof s1, "Calcul Astronomique"); }
    draw_stat_card(638, 184, 202, 60, "ASTRO SOLEIL", v1, s1, T.online ? th->info_txt : th->sub);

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

/* ---- TAB 2: Courbes SCADA Multi-echelles (10m / 1h / 6h) & Export CSV ---- */
static void render_tab_charts(void) {
    const theme_t *th = TH();
    draw_scada_chart(16,  52,  406, 158, 0, 0);
    draw_scada_chart(432, 52,  408, 158, 1, 0);
    draw_scada_chart(16,  218, 406, 158, 2, 0);
    draw_scada_chart(432, 218, 408, 158, 3, 0);

    /* Bottom toolbar with timeframe selector + Zoom hint + CSV export */
    gfx_rrect(16, 384, 824, 42, 10, th->card_bg, 256);
    gfx_rrect_outline(16, 384, 824, 42, 10, 1, th->card_bd);
    for (int s = 0; s < HIST_SCALES; s++) {
        int act = (chart_scale == s);
        draw_btn(24 + s * 48, 390, 44, 30, HIST_SCALE_LBL[s],
                 act ? th->accent_bg : th->btn_bg, act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : th->btn_fg);
    }
    const hist_ring_t *hr = &hist_ui[chart_scale % HIST_SCALES];
    char info[72];
    snprintf(info, sizeof info, "%d/%d pts (%s) | Touchez un graphe = Zoom",
             hr->count, HIST_MAX, HIST_SCALE_LBL[chart_scale]);
    gfx_text(&font_small, 176, 410, info, th->sub);
    draw_btn(568, 390, 146, 30, "Exporter CSV", RGB(22, 144, 86), RGB(68, 214, 142), RGB(255, 255, 255));
    draw_btn(722, 390, 110, 30, "RAZ Courbes", th->btn_bg, th->btn_bd, th->btn_fg);
}

/* ---- TAB 3: Reglages NVS, Profils & GPS Astro ---- */
static int is_cfg_dirty(void) {
    if (!T.online || !cfg_synced) return 0;
    if (fabsf(ed_v2_kmh - (float)((int)(T.limKmh + 0.5f))) >= 0.5f) return 1;
    if (fabsf(ed_v1 - T.v1) >= 0.005f) return 1;
    if (fabsf(ed_v3 - T.v3) >= 0.025f) return 1;
    if (abs(ed_tx - T.tx) >= 1) return 1;
    return 0;
}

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

    int dirty = is_cfg_dirty();
    draw_btn(26, 298, 266, 40,
             dirty ? "Enregistrer en Flash NVS *" : "Enregistrer en Flash NVS",
             dirty ? RGB(204, 118, 16) : RGB(22, 148, 86),
             dirty ? RGB(255, 212, 74) : RGB(68, 218, 142),
             RGB(255, 255, 255));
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

/* ---- TAB 4: Journal ESP32 (20) + Alarmes Locales Persistantes (40) & SMS Free ---- */
static void render_tab_logs(void) {
    const theme_t *th = TH();
    gfx_rrect(16, 52, 520, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 520, 372, 12, 1, th->card_bd);

    char b1[28], b2[28];
    snprintf(b1, sizeof b1, "ESP32 (%d/20)", (int)ev_count);
    snprintf(b2, sizeof b2, "Alarmes (%d)", local_alarm_cnt);
    draw_btn(26,  60, 146, 28, b1,
             log_view == 0 ? th->accent_bg : th->btn_bg,
             log_view == 0 ? th->accent_bd : th->btn_bd,
             log_view == 0 ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(178, 60, 154, 28, b2,
             log_view == 1 ? RGB(178, 42, 54) : th->btn_bg,
             log_view == 1 ? RGB(246, 98, 108) : (local_alarm_cnt > 0 ? th->warn_txt : th->btn_bd),
             log_view == 1 ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(342, 60, 56, 28, "Haut", th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(404, 60, 56, 28, "Bas",  th->btn_bg, th->btn_bd, th->btn_fg);
    if (log_view == 0)
        draw_btn(466, 60, 60, 28, "Maj",  th->accent_bg, th->accent_bd, RGB(255, 255, 255));
    else
        draw_btn(466, 60, 60, 28, "Eff.", RGB(128, 38, 48), RGB(214, 78, 88), RGB(255, 236, 238));

    int max_vis = 11;
    if (log_view == 0) {
        if (ev_count == 0) {
            gfx_text_c(&font_small, 276, 220, T.online ? "Chargement du journal..." : "HelioTrack S3 hors ligne", th->sub);
        } else {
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
    } else {
        if (local_alarm_cnt == 0) {
            gfx_text_c(&font_small, 276, 206, "Aucune alarme locale enregistree", th->sub);
            gfx_text_c(&font_small, 276, 232, "Fichier persistant : /save/heliotrack/alarms.log", th->sub);
        } else {
            if (log_scroll > local_alarm_cnt - max_vis) log_scroll = local_alarm_cnt - max_vis;
            if (log_scroll < 0) log_scroll = 0;
            for (int i = 0; i < max_vis && (log_scroll + i) < local_alarm_cnt; i++) {
                int idx = log_scroll + i;
                int ry = 98 + i * 29;
                if ((i & 1) == 0) gfx_rrect(24, ry - 15, 504, 26, 5, th->card_in, 210);
                char line[96];
                snprintf(line, sizeof line, "[%s] %.44s", local_alarms[idx].ts, local_alarms[idx].msg);
                px_t lc = local_alarms[idx].lvl == 2 ? th->err_txt : (local_alarms[idx].lvl == 1 ? th->ok_txt : th->txt);
                gfx_text(&font_small, 32, ry + 3, line, lc);
            }
        }
    }

    gfx_rrect(548, 52, 292, 372, 12, th->card_bg, 256);
    gfx_rrect_outline(548, 52, 292, 372, 12, 1, th->card_bd);
    gfx_text(&font_body, 562, 78, "SMS FREE MOBILE", th->brand);

    char sb[64];
    gfx_rrect(560, 92, 268, 58, 9, th->card_in, 256);
    if (sms_inf.staOk) {
        snprintf(sb, sizeof sb, "Wi-Fi STA : %s", sms_inf.staIp[0] ? sms_inf.staIp : "OK");
        gfx_text(&font_small, 570, 112, sb, th->sub);
        snprintf(sb, sizeof sb, "%.28s", sms_inf.ssid[0] ? sms_inf.ssid : "Box connectee");
        gfx_text(&font_small, 570, 136, sb, th->ok_txt);
    } else {
        gfx_text(&font_small, 570, 112, "Wi-Fi Box (STA) :", th->sub);
        gfx_text(&font_small, 570, 136, "Non connecte", th->err_txt);
    }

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

/* ---- Modals: IP/Scan + Multi-IP Favorites, GPS Astro NVS, Reboot ---- */
static void render_ip_modal(void) {
    const theme_t *th = TH();
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(4, 8, 18), 195);
    int mx = 97, my = 26, mw = 660, mh = 428;
    gfx_rrect(mx, my, mw, mh, 16, th->card_bg, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, th->accent);

    gfx_text(&font_body, mx + 20, my + 32, "CONNEXION & FAVORIS MULTI-IP", th->accent);
    draw_btn(mx + mw - 96, my + 10, 80, 30, "Fermer", RGB(108, 42, 54), RGB(180, 74, 90), RGB(255, 232, 234));

    /* Left side: IP input + Keypad + Scan/Connect (mx+20 .. mx+412) */
    gfx_rrect(mx + 20, my + 48, 392, 40, 10, th->card_in, 256);
    gfx_rrect_outline(mx + 20, my + 48, 392, 40, 10, 1, th->accent_bd);
    gfx_text_c(&font_body, mx + 216, my + 75, ip_edit[0] ? ip_edit : "_", th->txt);

    static const char *KEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","<-" };
    for (int i = 0; i < 12; i++) {
        int r = i / 4, c = i % 4;
        draw_btn(mx + 20 + c * 100, my + 98 + r * 50, 92, 44, KEYS[i], th->btn_bg, th->btn_bd, th->btn_fg);
    }
    draw_btn(mx + 20,  my + 258, 122, 42, "Effacer", RGB(108, 42, 54), RGB(170, 72, 90), RGB(255, 232, 234));
    draw_btn(mx + 150, my + 258, 132, 42, want_scan ? "Stop Scan" : "Scanner LAN",
             want_scan ? RGB(178, 112, 20) : th->accent_bg, th->accent_bd, RGB(255, 255, 255));
    draw_btn(mx + 290, my + 258, 122, 42, "Connecter", RGB(24, 150, 88), RGB(66, 218, 142), RGB(255, 255, 255));

    if (want_scan) {
        gfx_rrect(mx + 20, my + 314, 392, 14, 7, th->card_in, 256);
        int bw = 392 * scan_pct / 100;
        if (bw > 4) gfx_rrect(mx + 20, my + 314, bw, 14, 7, th->accent, 256);
    }
    gfx_text_c(&font_small, mx + 216, my + 354,
               scan_msg[0] ? scan_msg : "Saisissez une IP ou cliquez sur un favori", th->sub);
    gfx_text_c(&font_small, mx + 216, my + 382,
               "Sauvegarde : /save/heliotrack/hosts.txt", th->sub);

    /* Right side: 4 Multi-IP Favorites (1-click connect + [M] store) */
    int fx = mx + 426, fw = 216;
    gfx_rrect(fx, my + 48, fw, 362, 10, th->card_in, 256);
    gfx_rrect_outline(fx, my + 48, fw, 362, 10, 1, th->card_bd);
    gfx_text_c(&font_small, fx + fw / 2, my + 68, "FAVORIS (1 CLIC)", th->brand);

    char cur_ip[24];
    state_lock(); snprintf(cur_ip, sizeof cur_ip, "%s", host_ip); state_unlock();

    for (int i = 0; i < MAX_FAV_IPS; i++) {
        int ry = my + 82 + i * 54;
        int has = fav_ips[i][0] != 0;
        int act = has && strcmp(fav_ips[i], cur_ip) == 0;
        char lbl[32];
        if (has) snprintf(lbl, sizeof lbl, "%d: %s", i + 1, fav_ips[i]);
        else snprintf(lbl, sizeof lbl, "%d: (vide)", i + 1);
        draw_btn(fx + 8, ry, 158, 44, lbl,
                 act ? th->accent_bg : th->btn_bg,
                 act ? th->accent_bd : th->btn_bd,
                 act ? RGB(255, 255, 255) : (has ? th->btn_fg : th->sub));
        draw_btn(fx + 170, ry, 38, 44, "M", RGB(24, 96, 68), RGB(68, 196, 134), RGB(236, 255, 246));
    }

    int ap_act = strcmp(cur_ip, "192.168.4.1") == 0;
    draw_btn(fx + 8, my + 306, 200, 38, "Mode AP (192.168.4.1)",
             ap_act ? th->accent_bg : RGB(68, 52, 98),
             ap_act ? th->accent_bd : RGB(144, 114, 212),
             RGB(255, 255, 255));
    gfx_text_c(&font_small, fx + fw / 2, my + 368, "Clic IP = Connecter", th->sub);
    gfx_text_c(&font_small, fx + fw / 2, my + 388, "[M] = Memoriser IP saisie", th->sub);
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

/* ---- Hardware Diagnostic, Station 24/7 & GamePad Shortcuts Modal ---- */
static void draw_diag_pill(int x, int y, int w, int h, const char *name, int ok, const char *detail) {
    const theme_t *th = TH();
    gfx_rrect(x, y, w, h, 8, th->card_in, 256);
    gfx_rrect_outline(x, y, w, h, 8, 1, ok ? th->ok_txt : th->card_bd);
    gfx_text(&font_small, x + 8, y + 15, name, th->txt);
    const char *st = ok ? "OK" : "OFF";
    int sw = gfx_text_w(&font_small, st);
    gfx_text(&font_small, x + w - sw - 8, y + 15, st, ok ? th->ok_txt : th->err_txt);
    gfx_text(&font_small, x + 8, y + 32, detail, th->sub);
}

static void render_diag_modal(void) {
    const theme_t *th = TH();
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(4, 8, 18), 198);
    int mx = 37, my = 28, mw = 780, mh = 424;
    gfx_rrect(mx, my, mw, mh, 16, th->card_bg, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, th->accent);

    gfx_text(&font_body, mx + 18, my + 30, "DIAGNOSTIC MATERIEL, STATION 24/7 & AIDE", th->brand);
    draw_btn(mx + mw - 96, my + 10, 80, 30, "Fermer", RGB(108, 42, 54), RGB(180, 74, 90), RGB(255, 232, 234));

    /* Left column: I2C / Sensors health + 4 solar LDR bargraphs + temps */
    int lx = mx + 16, lw = 366;
    char d[48];
    int has_d = T.online || ever_online;

    if (has_d && T.mpu) snprintf(d, sizeof d, "R:%+.1f P:%+.1f %.0fC", T.roll, T.pitch, T.mpuT);
    else snprintf(d, sizeof d, "Inclinometre inactif");
    draw_diag_pill(lx,       my + 48, 179, 40, "MPU-6050", T.online && T.mpu, d);

    if (has_d && T.rtc) snprintf(d, sizeof d, "Boitier : %.1f C", T.rtcT);
    else snprintf(d, sizeof d, "Horloge RTC absente");
    draw_diag_pill(lx + 187, my + 48, 179, 40, "DS3231 RTC", T.online && T.rtc, d);

    if (has_d && T.ina) snprintf(d, sizeof d, "%.2fA %.1fW %.0fWh", T.currA, T.powW, T.wh);
    else snprintf(d, sizeof d, "Capteur courant OFF");
    draw_diag_pill(lx,       my + 94, 179, 40, "INA226", T.online && T.ina, d);

    if (has_d && T.astOk) snprintf(d, sizeof d, "Az:%.0f  El:%.0f", T.astAz, T.astEl);
    else snprintf(d, sizeof d, "Calcul en attente");
    draw_diag_pill(lx + 187, my + 94, 179, 40, "ASTRO", T.online && T.astOk, d);

    /* 4 LDR bargraphs (0..3.3V) */
    gfx_rrect(lx, my + 142, lw, 166, 10, th->card_in, 256);
    gfx_rrect_outline(lx, my + 142, lw, 166, 10, 1, th->card_bd);
    gfx_text(&font_small, lx + 10, my + 160, "CELLULES SOLAIRES (0..3.3 V) & EQUILIBRAGE", th->accent);
    const char *LN[4] = { "EST  (E)", "OUEST(W)", "NORD (N)", "SUD  (S)" };
    float LV[4] = { T.vE, T.vW, T.vN, T.vS };
    for (int i = 0; i < 4; i++) {
        int ry = my + 172 + i * 26;
        gfx_text(&font_small, lx + 10, ry + 13, LN[i], th->txt);
        gfx_rrect(lx + 96, ry + 2, 196, 14, 5, th->card_bg, 256);
        if (has_d && LV[i] > 0.01f) {
            int p = (int)(LV[i] * 100.0f / 3.3f); if (p > 100) p = 100;
            int bw = (196 * p) / 100; if (bw < 3) bw = 3;
            gfx_rrect(lx + 96, ry + 2, bw, 14, 5, T.online ? th->brand : th->sub, 256);
        }
        snprintf(d, sizeof d, has_d ? "%.2f V" : "-- V", LV[i]);
        gfx_text(&font_small, lx + 300, ry + 13, d, th->txt);
    }
    if (has_d) {
        float dew = T.vE - T.vW, dns = T.vN - T.vS;
        snprintf(d, sizeof d, "dEW:%+.2fV  dNS:%+.2fV  (V1:%.2fV)", dew, dns, T.v1);
        int hi = T.online && (fabsf(dew) > T.v1 || fabsf(dns) > T.v1);
        gfx_text(&font_small, lx + 10, my + 296, d, hi ? th->warn_txt : th->sub);
    } else {
        gfx_text(&font_small, lx + 10, my + 296, "En attente de mesures cellules...", th->sub);
    }

    /* Temperatures & Relays summary */
    gfx_rrect(lx, my + 316, lw, 92, 10, th->card_in, 256);
    gfx_rrect_outline(lx, my + 316, lw, 92, 10, 1, th->card_bd);
    gfx_text(&font_small, lx + 10, my + 334, "TEMPERATURES & SORTIES RELAIS", th->accent);
    if (has_d) snprintf(d, sizeof d, "CPU: %.1fC   RTC: %.1fC   MPU: %.1fC", T.cpuT, T.rtcT, T.mpuT);
    else snprintf(d, sizeof d, "CPU: --   RTC: --   MPU: --");
    gfx_text(&font_small, lx + 10, my + 358, d, th->txt);
    snprintf(d, sizeof d, "Relais: E:%d W:%d N:%d S:%d  |  Butee: %s",
             T.rlE, T.rlW, T.rlN, T.rlS, T.lim ? "ACTIVE!" : "OK");
    gfx_text(&font_small, lx + 10, my + 382, d, T.lim ? th->err_txt : th->ok_txt);
    snprintf(d, sizeof d, "GPS: %.4fN, %.4fE  |  kf=%.1f", T.lat, T.lon, T.kf);
    gfx_text(&font_small, lx + 10, my + 400, d, th->sub);

    /* Right column: Network/RTT/Clock + Eco-Night toggle + Shortcuts */
    int rx = mx + 396, rw = 368;
    gfx_rrect(rx, my + 48, rw, 106, 10, th->card_in, 256);
    gfx_rrect_outline(rx, my + 48, rw, 106, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 10, my + 66, "RESEAU WI-FI, LATENCE & HORLOGE NTP", th->accent);

    char cur_ip[24], clk[16], pb[16];
    state_lock(); snprintf(cur_ip, sizeof cur_ip, "%s", host_ip); state_unlock();
    snprintf(d, sizeof d, "ESP32: %s   |   Pad: %s", cur_ip, wup_net_ip_str());
    gfx_text(&font_small, rx + 10, my + 88, d, th->txt);

    if (T.online) snprintf(d, sizeof d, "RSSI: %d dBm  |  RTT: %d ms  |  RX: %u",
                           T.rssi, (int)net_rtt_ms, (unsigned)net_rx_count);
    else {
        char off[24]; format_offline_lbl(off, sizeof off);
        snprintf(d, sizeof d, "Etat: %s  |  Err HTTP: %d", off, (int)last_http_err);
    }
    gfx_text(&font_small, rx + 10, my + 112, d, T.online ? th->ok_txt : th->err_txt);

    if (gp_batt >= 0) snprintf(pb, sizeof pb, "%d%%%s", gp_batt, gp_chg ? "+" : "");
    else if (wup_power_ac()) snprintf(pb, sizeof pb, "AC");
    else snprintf(pb, sizeof pb, "--");
    if (format_local_hhmmss(clk, sizeof clk))
        snprintf(d, sizeof d, "Heure NTP: %s  |  Batt Pad: %s", clk, pb);
    else
        snprintf(d, sizeof d, "Heure NTP: --  |  Batt Pad: %s", pb);
    gfx_text(&font_small, rx + 10, my + 136, d, th->sub);

    /* Eco-Night Station 24/7 Box */
    gfx_rrect(rx, my + 162, rw, 74, 10, th->card_in, 256);
    gfx_rrect_outline(rx, my + 162, rw, 74, 10, 1, eco_night ? th->ok_txt : th->card_bd);
    draw_btn(rx + 10, my + 170, rw - 20, 34,
             eco_night ? "Eco-Nuit Auto 24/7 : ACTIF" : "Eco-Nuit Auto 24/7 : DESACTIVE",
             eco_night ? RGB(22, 144, 86) : th->btn_bg,
             eco_night ? RGB(68, 214, 142) : th->btn_bd,
             eco_night ? RGB(255, 255, 255) : th->btn_fg);
    gfx_text_c(&font_small, rx + rw / 2, my + 224,
               "Veille 15% nuit (30s) ou Kiosque (5m), reveil auto", th->sub);

    /* Shortcuts cheat sheet (clean 2-column table) */
    gfx_rrect(rx, my + 244, rw, 164, 10, th->card_in, 256);
    gfx_rrect_outline(rx, my + 244, rw, 164, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 10, my + 262, "RACCOURCIS GAMEPAD (v3.2 PRO)", th->brand);
    static const char *SK[6] = {
        "L+R (0.8s)", "+ / -  |  Y", "ZR  |  ZL", "Onglet 1", "Onglet 2", "Onglet 3"
    };
    static const char *SD[6] = {
        "Verrouiller / deverrouiller",
        "Onglets  |  IP / Scan LAN",
        "Mode Nuit 15%  |  Son Muet",
        "L/R Pages, Croix/A/B/X LCD",
        "Stick/Croix Verins, B STOP",
        "Toucher graphe = Zoom/Curs."
    };
    for (int i = 0; i < 6; i++) {
        int ry = my + 286 + i * 22;
        gfx_text(&font_small, rx + 10,  ry, SK[i], th->accent);
        gfx_text(&font_small, rx + 106, ry, SD[i], th->txt);
    }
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
    if (is_batt_low(T.vSys)) {
        snprintf(out, cap, "ALARME BATTERIE FAIBLE : %.2f V (< %.1f V)", T.vSys, batt_low_threshold(T.vSys));
        return 1;
    }
    return 0;
}

/* ---- Fullscreen Zoom Helper Header (shared by Compass & Horizon zoom) ---- */
static void draw_zoom_header(uint32_t tick, const char *title, px_t tcol) {
    const theme_t *th = TH();
    gfx_fill(0, 0, GFX_W, 44, th->bar_bg);
    gfx_fill(0, 43, GFX_W, 1, th->bar_ln);
    gfx_text(&font_body, 14, 29, title, tcol);

    draw_wifi_bars(448, 13, T.online, T.rssi, net_rx_count);
    char netinfo[32];
    if (T.online && net_rtt_ms >= 0) {
        if (T.rssi < 0) snprintf(netinfo, sizeof netinfo, "%ddBm %dms", T.rssi, (int)net_rtt_ms);
        else snprintf(netinfo, sizeof netinfo, "AP %dms", (int)net_rtt_ms);
    } else snprintf(netinfo, sizeof netinfo, "Wi-Fi --");
    gfx_text(&font_small, 480, 27, netinfo, th->sub);

    px_t sbg = RGB(24, 128, 78);
    if (!T.online) sbg = RGB(84, 94, 114);
    else if (T.st == 5 || T.st == 6) sbg = ((tick >> 3) & 1) ? RGB(214, 42, 54) : RGB(148, 24, 34);
    else if (T.st == 7) sbg = RGB(196, 114, 18);
    else if (T.st == 3 || T.st == 4) sbg = RGB(84, 58, 152);
    else if (T.st == 9) sbg = RGB(0, 134, 186);
    gfx_rrect(598, 8, 132, 28, 14, sbg, 256);
    char st_lbl[28];
    if (T.online) snprintf(st_lbl, sizeof st_lbl, "%s", T.label[0] ? T.label : STATE_NAMES[T.st < 10 ? T.st : 0]);
    else format_offline_lbl(st_lbl, sizeof st_lbl);
    gfx_text_c(&font_small, 664, 27, st_lbl, RGB(255, 255, 255));

    char clk[16];
    if (format_local_hhmmss(clk, sizeof clk)) gfx_text(&font_small, 748, 27, clk, th->sub);
    else draw_gp_batt(744, 12);
}

/* ---- Fullscreen Zoom 1: BOUSSOLE SOLAIRE & SUIVI ASTRO ---- */
static void render_compass_zoom(uint32_t tick) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);
    draw_zoom_header(tick, "BOUSSOLE SOLAIRE & SUIVI ASTRO", th->brand);

    int has_d = T.online || ever_online;

    /* Left Instrument Card: High-Precision Polar Solar Rose (16, 52, 408, 358) */
    gfx_rrect(16, 52, 408, 358, 12, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 408, 358, 12, 1, th->card_bd);

    int cx = 220, cy = 226, R = 122;
    gfx_circle(cx, cy, R, th->card_in, 256);
    draw_ring(cx, cy, R, th->card_bd);
    draw_ring(cx, cy, R - 1, th->card_bd);
    draw_ring(cx, cy, 82, th->grid);
    draw_ring(cx, cy, 42, th->grid);

    /* Crosshairs + 45 deg diagonals */
    gfx_fill(cx - R + 4, cy, (R - 4) * 2, 1, th->grid);
    gfx_fill(cx, cy - R + 4, 1, (R - 4) * 2, th->grid);
    int diag = (int)((float)(R - 6) * 0.7071f);
    draw_line_seg(cx - diag, cy - diag, cx + diag, cy + diag, 1, th->grid);
    draw_line_seg(cx - diag, cy + diag, cx + diag, cy - diag, 1, th->grid);

    /* Outer 30 deg degree ticks */
    for (int deg = 0; deg < 360; deg += 30) {
        float rad = (float)deg * 0.01745329f;
        int r0 = (deg % 90 == 0) ? R - 8 : R - 5;
        int x0 = cx + (int)(sinf(rad) * (float)r0);
        int y0 = cy - (int)(cosf(rad) * (float)r0);
        int x1 = cx + (int)(sinf(rad) * (float)R);
        int y1 = cy - (int)(cosf(rad) * (float)R);
        draw_line_seg(x0, y0, x1, y1, (deg % 90 == 0) ? 2 : 1, th->sub);
    }

    /* Deadband V1 target ring in center */
    if (has_d) {
        int r_db = (int)(T.v1 * 90.0f);
        if (r_db < 10) r_db = 10;
        if (r_db > 36) r_db = 36;
        draw_ring(cx, cy, r_db, th->ok_txt);
    }

    /* Cardinal & intercardinal labels */
    gfx_text_c(&font_body, cx, cy - R - 8,       "N", T.rlN ? th->warn_txt : th->txt);
    gfx_text_c(&font_body, cx, cy + R + 20,      "S", T.rlS ? th->warn_txt : th->txt);
    gfx_text_c(&font_body, cx - R - 18, cy + 6,  "W", T.rlW ? th->warn_txt : th->txt);
    gfx_text_c(&font_body, cx + R + 18, cy + 6,  "E", T.rlE ? th->warn_txt : th->txt);
    int idist = R + 13;
    int id = (int)((float)idist * 0.7071f);
    gfx_text_c(&font_small, cx + id, cy - id + 4, "NE", th->sub);
    gfx_text_c(&font_small, cx + id, cy + id + 6, "SE", th->sub);
    gfx_text_c(&font_small, cx - id, cy + id + 6, "SW", th->sub);
    gfx_text_c(&font_small, cx - id, cy - id + 4, "NW", th->sub);

    /* Plot Astro Sky-Dome Sun position + LDR Sun Barycenter */
    if (has_d) {
        if (T.astOk) {
            float az_n = astro_az_north(T.astAz);
            float rad = az_n * 0.01745329f;
            float el = T.astEl;
            if (el < 0.0f) el = 0.0f;
            if (el > 90.0f) el = 90.0f;
            float r_ast = (90.0f - el) * (float)(R - 10) / 90.0f;
            int ax = cx + (int)(sinf(rad) * r_ast);
            int ay = cy - (int)(cosf(rad) * r_ast);
            draw_line_seg(cx, cy, ax, ay, 1, th->info_txt);
            gfx_circle(ax, ay, 10, th->info_txt, 90);
            gfx_circle(ax, ay, 6,  th->info_txt, 256);
            gfx_circle(ax, ay, 2,  RGB(255, 255, 255), 256);
        }
        float dew = T.vE - T.vW;
        float dns = T.vN - T.vS;
        float dx = dew * 90.0f;
        float dy = -dns * 90.0f;
        float lim = (float)(R - 16);
        float mag = sqrtf(dx * dx + dy * dy);
        if (mag > lim && mag > 0.01f) { dx *= lim / mag; dy *= lim / mag; }
        int sx = cx + (int)dx, sy = cy + (int)dy;
        draw_line_seg(cx, cy, sx, sy, 2, T.online ? RGB(255, 196, 54) : th->sub);
        if (T.online) {
            gfx_circle(sx, sy, 14, RGB(255, 186, 36), 110);
            gfx_circle(sx, sy, 8,  RGB(255, 224, 72), 256);
        } else {
            gfx_circle(sx, sy, 7, th->sub, 256);
        }
    }
    gfx_text_c(&font_small, cx, 398, "Jaune: Capteurs LDR  |  Cyan: Astro  |  Vert: Zone V1", th->sub);

    /* Right Column: 3 Detail Cards (436..838) */
    int rx = 436, rw = 402;
    char d[72];

    /* Card 1: 4 LDR sensors + balance */
    gfx_rrect(rx, 52, rw, 152, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 52, rw, 152, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 12, 70, "CAPTEURS PHOTORESISTANCES (0..3.3 V)", th->accent);
    const char *LN[4] = { "EST  (E)", "OUEST(W)", "NORD (N)", "SUD  (S)" };
    const char *LA[4] = { ">>", "<<", " ^", " v" };
    float LV[4] = { T.vE, T.vW, T.vN, T.vS };
    int   LR[4] = { T.rlE, T.rlW, T.rlN, T.rlS };
    for (int i = 0; i < 4; i++) {
        int ry = 78 + i * 22;
        gfx_text(&font_small, rx + 12, ry + 13, LN[i], LR[i] ? th->warn_txt : th->txt);
        gfx_rrect(rx + 96, ry + 2, 206, 13, 5, th->card_in, 256);
        if (has_d && LV[i] > 0.01f) {
            int p = (int)(LV[i] * 100.0f / 3.3f); if (p > 100) p = 100;
            int bw = (206 * p) / 100; if (bw < 3) bw = 3;
            gfx_rrect(rx + 96, ry + 2, bw, 13, 5, LR[i] ? th->warn_txt : (T.online ? th->brand : th->sub), 256);
        }
        snprintf(d, sizeof d, has_d ? "%.2f V" : "-- V", LV[i]);
        gfx_text(&font_small, rx + 310, ry + 13, d, th->txt);
        if (LR[i]) gfx_text(&font_small, rx + 366, ry + 13, LA[i], th->warn_txt);
    }
    if (has_d) {
        float dew = T.vE - T.vW, dns = T.vN - T.vS;
        float vavg = (T.vE + T.vW + T.vN + T.vS) * 0.25f;
        snprintf(d, sizeof d, "dEW: %+.2fV  |  dNS: %+.2fV  (Seuil V1: %.2fV)", dew, dns, T.v1);
        gfx_text(&font_small, rx + 12, 178, d, (fabsf(dew) > T.v1 || fabsf(dns) > T.v1) ? th->warn_txt : th->ok_txt);
        snprintf(d, sizeof d, "Moy. LDR: %.2fV / V3: %.2fV (%s)", vavg, T.v3, vavg >= T.v3 ? "Soleil OK" : "Nuages/Nuit");
        gfx_text(&font_small, rx + 12, 196, d, vavg >= T.v3 ? th->ok_txt : th->sub);
    }

    /* Card 2: Astronomical Calculation & GPS */
    gfx_rrect(rx, 212, rw, 108, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 212, rw, 108, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 12, 230, "CALCUL ASTRONOMIQUE & POSITION GPS", th->info_txt);
    if (has_d && T.astOk) {
        snprintf(d, sizeof d, "Azimut (Sud=0): %+.1f deg   (Nord: %.0f deg)", T.astAz, astro_az_north(T.astAz));
        gfx_text(&font_small, rx + 12, 252, d, th->txt);
        snprintf(d, sizeof d, "Elevation: %+.1f deg   |   Suivi: %s", T.astEl, T.astOn ? "ASTRO ACTIF" : "Solaire LDR");
        gfx_text(&font_small, rx + 12, 274, d, T.astOn ? th->ok_txt : th->txt);
    } else {
        gfx_text(&font_small, rx + 12, 252, "Azimut / Elevation : en attente RTC/GPS", th->sub);
        gfx_text(&font_small, rx + 12, 274, "Suivi Astro : inactif", th->sub);
    }
    snprintf(d, sizeof d, "GPS NVS: %.4f N, %.4f E  |  hAs: %s", T.lat, T.lon, T.hAs ? "ON" : "OFF");
    gfx_text(&font_small, rx + 12, 296, d, th->sub);

    /* Card 3: Active Relays & Timing */
    gfx_rrect(rx, 328, rw, 82, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 328, rw, 82, 10, 1, th->card_bd);
    const char *RL[5] = { "EST", "OUEST", "NORD", "SUD", "BUTEE" };
    int RS[5] = { T.rlE, T.rlW, T.rlN, T.rlS, T.lim };
    for (int i = 0; i < 5; i++) {
        px_t bg = RS[i] ? (i == 4 ? RGB(204, 42, 54) : RGB(214, 134, 18)) : th->card_in;
        px_t bd = RS[i] ? (i == 4 ? RGB(255, 106, 118) : RGB(255, 206, 68)) : th->card_bd;
        px_t fg = RS[i] ? RGB(255, 255, 255) : th->sub;
        draw_btn(rx + 10 + i * 77, 338, 72, 32, RL[i], bg, bd, fg);
    }
    snprintf(d, sizeof d, "Pause E/W: %ds  |  N/S: %ds  |  Vent: %.1f km/h", T.tx, T.ty, T.windKmh);
    gfx_text(&font_small, rx + 12, 396, d, th->sub);

    /* Bottom Control Bar (418..480) */
    gfx_fill(0, 418, GFX_W, 62, th->bar_bg);
    gfx_fill(0, 418, GFX_W, 1, th->bar_ln);
    draw_btn(14,  428, 106, 38, "Horizon >", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(126, 428, 104, 38, "ST7920 6x", th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(240, 428, 104, 38, "Mode Auto", (T.online && T.st == 0) ? RGB(20, 152, 86) : RGB(24, 72, 54), RGB(56, 206, 132), RGB(240, 255, 246));
    draw_btn(350, 428, 108, 38, "Mise a plat", RGB(114, 32, 42), RGB(238, 88, 98), RGB(255, 238, 240));
    draw_btn(464, 428, 126, 38, T.hAs ? "Astro: ON" : "Astro: OFF",
             T.hAs ? RGB(22, 138, 84) : th->btn_bg, T.hAs ? RGB(68, 206, 140) : th->btn_bd,
             T.hAs ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(596, 428, 86,  38, "Pilote",    th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(744, 428, 96,  38, "Reduire",   th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    if (toast_txt[0] && now_ms() < toast_until) {
        gfx_rrect(GFX_W / 2 - 210, 48, 420, 30, 10, RGB(18, 124, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 68, toast_txt, RGB(255, 255, 255));
    }
}

/* ---- Fullscreen Zoom 2: HORIZON ARTIFICIEL MPU-6050 & INCLINOMETRE ---- */
static void render_horizon_zoom(uint32_t tick) {
    const theme_t *th = TH();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);
    draw_zoom_header(tick, "HORIZON MPU-6050 & INCLINOMETRE", th->accent);

    int has_d = T.online || ever_online;
    float roll = has_d ? T.roll : 0.0f;
    float pitch = has_d ? T.pitch : 0.0f;
    float r_cl = roll > 60.0f ? 60.0f : (roll < -60.0f ? -60.0f : roll);
    float p_cl = pitch > 60.0f ? 60.0f : (pitch < -60.0f ? -60.0f : pitch);
    float tilt = sqrtf(roll * roll + pitch * pitch);
    int is_flat = has_d && T.mpu && fabsf(roll) < 3.0f && fabsf(pitch) < 3.0f;

    /* Left Instrument Card: Precision Artificial Horizon (16, 52, 426, 358) */
    gfx_rrect(16, 52, 426, 358, 12, th->card_bg, 256);
    gfx_rrect_outline(16, 52, 426, 358, 12, 1, th->card_bd);

    int cx = 229, cy = 228, R = 118;
    gfx_circle(cx, cy, R, th->card_in, 256);
    draw_ring(cx, cy, R, th->card_bd);
    draw_ring(cx, cy, R - 1, th->card_bd);

    /* Graduated Roll Arc (-60..+60 deg) along top bezel */
    for (int deg = -60; deg <= 60; deg += 15) {
        float a = (float)deg * 0.01745329f;
        int r0 = (deg % 30 == 0) ? R - 11 : R - 6;
        int x0 = cx + (int)(sinf(a) * (float)r0);
        int y0 = cy - (int)(cosf(a) * (float)r0);
        int x1 = cx + (int)(sinf(a) * (float)R);
        int y1 = cy - (int)(cosf(a) * (float)R);
        draw_line_seg(x0, y0, x1, y1, (deg == 0) ? 2 : 1, (deg == 0) ? th->ok_txt : th->sub);
    }
    gfx_text_c(&font_small, cx, cy - R - 6, "0", th->ok_txt);
    gfx_text_c(&font_small, cx - 64, cy - R + 8, "-30", th->sub);
    gfx_text_c(&font_small, cx + 64, cy - R + 8, "+30", th->sub);

    /* Pitch Ladder (-30, -15, 0, +15, +30 deg) */
    for (int pd = -30; pd <= 30; pd += 15) {
        int ly = cy - (pd * 2);
        int hw = (pd == 0) ? (R - 14) : ((pd % 30 == 0) ? 46 : 24);
        gfx_fill(cx - hw, ly, hw * 2, 1, (pd == 0) ? th->card_bd : th->grid);
        if (pd == 30 || pd == -30) {
            char pl[8]; snprintf(pl, sizeof pl, "%+d", pd);
            gfx_text(&font_small, cx + hw + 5, ly + 4, pl, th->sub);
        }
    }
    gfx_fill(cx, cy - R + 16, 1, (R - 16) * 2, th->grid);

    /* Solar Panel Mast + Tilted 3D Beam + Normal Vector */
    float rad = r_cl * 0.01745329f;
    int half = 92;
    int dx = (int)(cosf(rad) * (float)half);
    int dy = (int)(sinf(rad) * (float)half);
    int py_off = -(int)(p_cl * 1.45f);
    if (py_off > 60) py_off = 60;
    if (py_off < -60) py_off = -60;

    /* Mounting pillar & base */
    gfx_fill(cx - 4, cy + py_off + 2, 8, (cy + 88) - (cy + py_off + 2), th->sub);
    gfx_rrect(cx - 28, cy + 84, 56, 8, 4, th->card_bd, 256);

    /* Normal vector (panel facing direction) */
    int nx = cx + (int)(sinf(rad) * 52.0f);
    int ny = cy + py_off - (int)(cosf(rad) * 52.0f);
    draw_line_seg(cx, cy + py_off, nx, ny, 2, th->brand);
    gfx_circle(nx, ny, 4, th->brand, 256);

    /* Panel beam */
    px_t pcol = (T.st == 5 || T.st == 6) ? th->err_txt : (is_flat ? th->ok_txt : th->accent);
    draw_line_seg(cx - dx, cy + py_off - dy, cx + dx, cy + py_off + dy, 7, pcol);
    gfx_circle(cx, cy + py_off, 7, RGB(255, 214, 72), 256);

    /* Roll pointer dot on top arc */
    int rxp = cx + (int)(sinf(rad) * (float)(R - 5));
    int ryp = cy - (int)(cosf(rad) * (float)(R - 5));
    gfx_circle(rxp, ryp, 5, pcol, 256);

    /* Corner Digital Readouts */
    char d[72];
    if (has_d && T.mpu) snprintf(d, sizeof d, "ROLL %+.1f", roll);
    else snprintf(d, sizeof d, "ROLL --");
    gfx_text(&font_body, 28, 76, d, th->txt);
    if (has_d && T.mpu) snprintf(d, sizeof d, "PITCH %+.1f", pitch);
    else snprintf(d, sizeof d, "PITCH --");
    gfx_text(&font_body, 430 - gfx_text_w(&font_body, d), 76, d, th->txt);

    if (has_d && T.mpu) {
        if (is_flat) snprintf(d, sizeof d, "POSITION PLAT 0 DEG OK  (Inclin. %.1f deg)", tilt);
        else snprintf(d, sizeof d, "INCLINAISON TOTALE : %.1f deg", tilt);
    } else {
        snprintf(d, sizeof d, "Capteur MPU-6050 hors ligne / absent");
    }
    gfx_text_c(&font_small, cx, 398, d, is_flat ? th->ok_txt : th->txt);

    /* Right Column: 3 Detail Cards (454..838) */
    int rx = 454, rw = 384;

    /* Card 1: Roll & Pitch centered bars + total tilt & temp */
    gfx_rrect(rx, 52, rw, 122, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 52, rw, 122, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 12, 70, "ANGLES MPU-6050 (-60 .. +60 DEG)", th->accent);

    /* Roll bar */
    gfx_text(&font_small, rx + 12, 95, "Roulis (E/W)", th->txt);
    gfx_rrect(rx + 108, 84, 186, 13, 5, th->card_in, 256);
    gfx_fill(rx + 201, 83, 1, 15, th->sub);
    if (has_d && T.mpu) {
        int off = (int)(r_cl * 92.0f / 60.0f);
        if (off > 0) gfx_rrect(rx + 201, 84, off, 13, 3, th->accent, 256);
        else if (off < 0) gfx_rrect(rx + 201 + off, 84, -off, 13, 3, th->accent, 256);
        snprintf(d, sizeof d, "%+.1f deg", roll);
    } else snprintf(d, sizeof d, "--");
    gfx_text(&font_small, rx + 302, 95, d, th->txt);

    /* Pitch bar */
    gfx_text(&font_small, rx + 12, 122, "Tangage(N/S)", th->txt);
    gfx_rrect(rx + 108, 111, 186, 13, 5, th->card_in, 256);
    gfx_fill(rx + 201, 110, 1, 15, th->sub);
    if (has_d && T.mpu) {
        int off = (int)(p_cl * 92.0f / 60.0f);
        if (off > 0) gfx_rrect(rx + 201, 111, off, 13, 3, th->brand, 256);
        else if (off < 0) gfx_rrect(rx + 201 + off, 111, -off, 13, 3, th->brand, 256);
        snprintf(d, sizeof d, "%+.1f deg", pitch);
    } else snprintf(d, sizeof d, "--");
    gfx_text(&font_small, rx + 302, 122, d, th->txt);

    snprintf(d, sizeof d, "Inclin. totale: %.1f deg  |  Temp MPU: %.1f C", tilt, T.mpuT);
    gfx_text(&font_small, rx + 12, 152, d, th->sub);
    snprintf(d, sizeof d, "Statut MPU: %s  |  CPU: %.0fC  RTC: %.0fC",
             (T.online && T.mpu) ? "OK" : "OFF", T.cpuT, T.rtcT);
    gfx_text(&font_small, rx + 12, 168, d, (T.online && T.mpu) ? th->ok_txt : th->err_txt);

    /* Card 2: Wind safety & Stow */
    gfx_rrect(rx, 182, rw, 108, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 182, rw, 108, 10, 1, (T.online && T.windKmh >= T.limKmh) ? th->err_txt : th->card_bd);
    gfx_text(&font_small, rx + 12, 200, "SECURITE VENT & MISE A PLAT AUTO", th->info_txt);
    snprintf(d, sizeof d, "Vent: %.1f km/h  /  Seuil V2: %.0f km/h", T.windKmh, T.limKmh);
    gfx_text(&font_body, rx + 12, 226, d, (T.online && T.windKmh >= T.limKmh) ? th->err_txt : th->info_txt);
    gfx_rrect(rx + 12, 236, rw - 24, 14, 6, th->card_in, 256);
    if (has_d && T.limKmh > 1.0f) {
        int wp = (int)(T.windKmh * 100.0f / T.limKmh); if (wp > 100) wp = 100;
        px_t wc = wp >= 90 ? th->err_txt : (wp >= 65 ? th->warn_txt : th->info_txt);
        if (wp > 2) gfx_rrect(rx + 12, 236, ((rw - 24) * wp) / 100, 14, 6, wc, 256);
    }
    snprintf(d, sizeof d, "MPU Plat Vent (mFl): %s  |  Butee LIM: %s",
             T.mFl ? "ON" : "OFF", T.lim ? "ACTIVE!" : "OK");
    gfx_text(&font_small, rx + 12, 274, d, T.lim ? th->err_txt : th->sub);

    /* Card 3: INA226 Current & Active Relays */
    gfx_rrect(rx, 298, rw, 112, 10, th->card_bg, 256);
    gfx_rrect_outline(rx, 298, rw, 112, 10, 1, th->card_bd);
    gfx_text(&font_small, rx + 12, 316, "CHARGE VERINS (INA226) & RELAIS", th->brand);
    snprintf(d, sizeof d, "%.2f A / 4.5 A   |   %.1f W   |   %.2f V", T.currA, T.powW, T.vSys);
    px_t ccol = (T.currA >= 3.8f) ? th->err_txt : (T.currA >= 2.5f ? th->warn_txt : th->ok_txt);
    gfx_text(&font_small, rx + 12, 338, d, ccol);
    gfx_rrect(rx + 12, 346, rw - 24, 12, 5, th->card_in, 256);
    if (has_d && T.currA > 0.02f) {
        int cp = (int)(T.currA * 100.0f / 4.5f); if (cp > 100) cp = 100;
        int cw = ((rw - 24) * cp) / 100; if (cw < 4) cw = 4;
        gfx_rrect(rx + 12, 346, cw, 12, 5, ccol, 256);
    }
    const char *RL2[4] = { "EST", "OUEST", "NORD", "SUD" };
    int RS2[4] = { T.rlE, T.rlW, T.rlN, T.rlS };
    for (int i = 0; i < 4; i++) {
        px_t bg = RS2[i] ? RGB(214, 134, 18) : th->card_in;
        px_t bd = RS2[i] ? RGB(255, 206, 68) : th->card_bd;
        px_t fg = RS2[i] ? RGB(255, 255, 255) : th->sub;
        draw_btn(rx + 12 + i * 91, 368, 86, 32, RL2[i], bg, bd, fg);
    }

    /* Bottom Control Bar (418..480) */
    gfx_fill(0, 418, GFX_W, 62, th->bar_bg);
    gfx_fill(0, 418, GFX_W, 1, th->bar_ln);
    draw_btn(14,  428, 110, 38, "< Boussole", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(130, 428, 102, 38, "ST7920 6x",  th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(242, 428, 118, 38, "Zero MPU 0", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(366, 428, 108, 38, "Mise a plat", RGB(114, 32, 42), RGB(238, 88, 98), RGB(255, 238, 240));
    draw_btn(480, 428, 148, 38, T.mFl ? "MPU Vent: ON" : "MPU Vent: OFF",
             T.mFl ? RGB(22, 138, 84) : th->btn_bg, T.mFl ? RGB(68, 206, 140) : th->btn_bd,
             T.mFl ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(634, 428, 86,  38, "Pilote",     th->btn_bg, th->btn_bd, th->btn_fg);
    draw_btn(744, 428, 96,  38, "Reduire",    th->accent_bg, th->accent_bd, RGB(255, 255, 255));

    if (toast_txt[0] && now_ms() < toast_until) {
        gfx_rrect(GFX_W / 2 - 210, 48, 420, 30, 10, RGB(18, 124, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 68, toast_txt, RGB(255, 255, 255));
    }
}

static void render(uint32_t tick) {
    if (lcd_zoom && !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
        render_lcd_zoom();
        return;
    }
    if (widget_zoom == 1 && !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
        render_compass_zoom(tick);
        return;
    }
    if (widget_zoom == 2 && !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
        render_horizon_zoom(tick);
        return;
    }
    if (chart_zoom >= 0 && !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
        render_chart_zoom();
        return;
    }
    if (kiosk_mode && !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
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
    px_t sbg = state_pill_color(tick);
    gfx_rrect(172, 8, 110, 28, 14, sbg, 256);
    char st_lbl[28];
    if (T.online) snprintf(st_lbl, sizeof st_lbl, "%s", T.label[0] ? T.label : STATE_NAMES[T.st < 10 ? T.st : 0]);
    else format_offline_lbl(st_lbl, sizeof st_lbl);
    gfx_text_c(&font_small, 227, 27, st_lbl, RGB(255, 255, 255));

    /* GamePad Battery */
    draw_gp_batt(285, 12);

    /* 8 Pro Station Utility Pills (358..844) */
    draw_btn(358, 7, 56, 30, lock_mode ? "VERR." : "Libre",
             lock_mode ? RGB(196, 98, 20) : th->btn_bg,
             lock_mode ? RGB(255, 196, 68) : th->btn_bd,
             lock_mode ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(418, 7, 54, 30, "Kiosq", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(476, 7, 56, 30, th->short_name, th->btn_bg, th->btn_bd, th->btn_fg);
    const char *lum_lbl = night_mode ? "15%*" : (auto_dimmed ? "Eco*" : "Lum.");
    draw_btn(536, 7, 52, 30, lum_lbl,
             (night_mode || auto_dimmed) ? RGB(112, 64, 178) : th->btn_bg, th->btn_bd,
             (night_mode || auto_dimmed) ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(592, 7, 50, 30, mute_alerts ? "Muet" : "Son",
             mute_alerts ? RGB(144, 46, 56) : th->btn_bg, th->btn_bd,
             mute_alerts ? RGB(255, 255, 255) : th->btn_fg);
    draw_btn(646, 7, 54, 30, "Diag", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(704, 7, 66, 30, "IP/Scan", th->btn_bg, th->accent_bd, th->btn_fg);
    draw_btn(774, 7, 70, 30, "Quitter", RGB(158, 40, 50), RGB(218, 76, 86), RGB(255, 238, 240));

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
    } else if (toast_txt[0] && now_ms() < toast_until) {
        gfx_rrect(GFX_W / 2 - 210, 48, 420, 30, 10, RGB(18, 128, 84), 242);
        gfx_text_c(&font_small, GFX_W / 2, 68, toast_txt, RGB(255, 255, 255));
    }

    if (modal_ip) render_ip_modal();
    if (modal_gps) render_gps_modal();
    if (modal_reboot) render_reboot_modal();
    if (modal_diag) render_diag_modal();
}

static void connect_to_ip(const char *ip_str) {
    state_lock();
    snprintf(host_ip, sizeof host_ip, "%s", ip_str);
    T_net.online = 0; t_dirty = 1;
    lcd_valid_net = 0; lcd_dirty = 1;
    ever_online = 0;
    state_unlock();
    ip_save_str(ip_str);
    snprintf(ip_edit, sizeof ip_edit, "%s", ip_str);
    T.online = 0; lcd_valid = 0; cfg_synced = 0; ip_changed = 1;
    modal_ip = 0; want_scan = 0;
    snd_ok();
    char tm[48];
    snprintf(tm, sizeof tm, "Connexion a %s...", ip_str);
    show_toast(tm);
}

static void hist_clear_all(void) {
    state_lock();
    memset(hist_net, 0, sizeof hist_net);
    hist_dirty = 1;
    state_unlock();
    memset(hist_ui, 0, sizeof hist_ui);
    chart_cursor = -1;
}

static int hit_cfg_stepper(int tx, int ty) {
    if (in_rect(tx, ty, 304, 94,  50, 34)) return 0;
    if (in_rect(tx, ty, 360, 94,  50, 34)) return 1;
    if (in_rect(tx, ty, 304, 146, 50, 34)) return 2;
    if (in_rect(tx, ty, 360, 146, 50, 34)) return 3;
    if (in_rect(tx, ty, 304, 198, 50, 34)) return 4;
    if (in_rect(tx, ty, 360, 198, 50, 34)) return 5;
    if (in_rect(tx, ty, 304, 250, 50, 34)) return 6;
    if (in_rect(tx, ty, 360, 250, 50, 34)) return 7;
    return -1;
}

static void apply_cfg_step(int id) {
    if (id == 0)      { if (ed_v2_kmh > 15.0f) ed_v2_kmh -= 1.0f; snd_step(0); }
    else if (id == 1) { if (ed_v2_kmh < 65.0f) ed_v2_kmh += 1.0f; snd_step(1); }
    else if (id == 2) { ed_v1 -= 0.01f; if (ed_v1 < 0.01f) ed_v1 = 0.01f; snd_step(0); }
    else if (id == 3) { ed_v1 += 0.01f; if (ed_v1 > 0.40f) ed_v1 = 0.40f; snd_step(1); }
    else if (id == 4) { ed_v3 -= 0.05f; if (ed_v3 < 0.50f) ed_v3 = 0.50f; snd_step(0); }
    else if (id == 5) { ed_v3 += 0.05f; if (ed_v3 > 3.50f) ed_v3 = 3.50f; snd_step(1); }
    else if (id == 6) { ed_tx -= 10; if (ed_tx < 10) ed_tx = 10; snd_step(0); }
    else if (id == 7) { ed_tx += 10; if (ed_tx > 300) ed_tx = 300; snd_step(1); }
}

int main(void) {
    wup_screen();
    sfx_init();
    ip_load();
    snprintf(ip_edit, sizeof ip_edit, "%s", host_ip);

    const wup_handoff_t *ho = wup_handoff();
    int orig_light = (ho && ho->light > 0) ? (int)(ho->light - 1) : 70;
    if (orig_light < 10) orig_light = 70;
    int applied_light = orig_light;

    g_lock = wup_sem_new(1, 1);
    int tid = wup_thread_start(net_thread, NULL, 12288, 0);

    int prev_t = 0, prev_alert = 0, prev_online = 0, prev_want_jog = 0;
    int prev_alarm_flags = 0;
    int lr_hold = 0, step_hold_id = -1;
    uint32_t tick = 0;
    uint64_t rumble_until = 0, next_alert_ms = 0, last_batt_ms = 0;
    uint64_t last_input_ms = now_ms(), step_start_ms = 0, step_next_ms = 0;

    for (;;) {
        sync_ui_snapshots();
        if (T.online && !cfg_synced) sync_ed_from_T();

        unsigned btns = wup_buttons();
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;
        g_touch_now = t_now; g_tx = tx; g_ty = ty;

        uint64_t cur_ms = now_ms();
        if (t_now || btns != 0) last_input_ms = cur_ms;
        if (last_batt_ms == 0 || cur_ms - last_batt_ms >= 3000ULL) {
            gp_batt = wup_battery(&gp_chg);
            last_batt_ms = cur_ms;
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

        if (modal_diag) {
            want_jog = 0; step_hold_id = -1;
            if (trig & WUP_B) { modal_diag = 0; snd_click(); }
            if (t_down) {
                if (in_rect(tx, ty, 721, 38, 80, 30)) { modal_diag = 0; snd_click(); }
                else if (in_rect(tx, ty, 443, 198, 348, 34)) {
                    eco_night ^= 1;
                    prefs_save();
                    if (eco_night) snd_ok(); else snd_click();
                    show_toast(eco_night ? "Eco-Nuit Auto 24/7 : ACTIF" : "Eco-Nuit Auto 24/7 : DESACTIVE");
                }
            }
        } else if (modal_reboot) {
            want_jog = 0; step_hold_id = -1;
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
            want_jog = 0; step_hold_id = -1;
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
            want_jog = 0; step_hold_id = -1;
            if (trig & WUP_B) { modal_ip = 0; want_scan = 0; snd_click(); }
            if (t_down) {
                int mx = 97, my = 26, mw = 660;
                int fx = mx + 426;
                if (in_rect(tx, ty, mx + mw - 96, my + 10, 80, 30)) { modal_ip = 0; want_scan = 0; snd_click(); }
                static const char *KEYS[12] = { "1","2","3","4","5","6","7","8","9",".","0","<-" };
                for (int i = 0; i < 12; i++) {
                    int r = i / 4, c = i % 4;
                    if (in_rect(tx, ty, mx + 20 + c * 100, my + 98 + r * 50, 92, 44)) {
                        size_t l = strlen(ip_edit);
                        if (i == 11) { if (l > 0) ip_edit[l - 1] = 0; snd_step(0); }
                        else {
                            if (l + 1 < 16) { ip_edit[l] = KEYS[i][0]; ip_edit[l + 1] = 0; }
                            snd_click();
                        }
                    }
                }
                if (in_rect(tx, ty, mx + 20, my + 258, 122, 42)) { ip_edit[0] = 0; snd_step(0); }
                else if (in_rect(tx, ty, mx + 150, my + 258, 132, 42)) { want_scan = !want_scan; set_scan_msg(""); snd_click(); }
                else if (in_rect(tx, ty, mx + 290, my + 258, 122, 42)) {
                    struct in_addr a;
                    if (inet_pton(AF_INET, ip_edit, &a) == 1) {
                        connect_to_ip(ip_edit);
                    } else {
                        snd_err();
                        set_scan_msg("Format IP invalide (ex. 192.168.1.9)");
                    }
                }
                /* 4 Multi-IP Favorite slots: 1-click connect or [M] store */
                for (int i = 0; i < MAX_FAV_IPS; i++) {
                    int ry = my + 82 + i * 54;
                    if (in_rect(tx, ty, fx + 8, ry, 158, 44)) {
                        if (fav_ips[i][0]) {
                            connect_to_ip(fav_ips[i]);
                        } else {
                            snd_err();
                            set_scan_msg("Favori vide : touchez [M] pour memoriser");
                        }
                    } else if (in_rect(tx, ty, fx + 170, ry, 38, 44)) {
                        struct in_addr a;
                        if (inet_pton(AF_INET, ip_edit, &a) == 1) {
                            snprintf(fav_ips[i], sizeof fav_ips[0], "%s", ip_edit);
                            fav_save();
                            snd_ok();
                            char m[56];
                            snprintf(m, sizeof m, "Favori #%d memorise : %s", i + 1, ip_edit);
                            set_scan_msg(m);
                        } else {
                            snd_err();
                            set_scan_msg("IP saisie invalide pour memorisation");
                        }
                    }
                }
                /* Quick AP Mode 192.168.4.1 button */
                if (in_rect(tx, ty, fx + 8, my + 306, 200, 38)) {
                    connect_to_ip("192.168.4.1");
                }
            }
            if (scan_found) {
                state_lock();
                snprintf(ip_edit, sizeof ip_edit, "%s", host_ip);
                state_unlock();
                scan_found = 0; cfg_synced = 0; snd_ok(); show_toast("HelioTrack S3 trouve !");
            }
        } else if (lcd_zoom) {
            want_jog = 0; step_hold_id = -1;
            if (trig & WUP_ZR) {
                night_mode ^= 1; snd_click();
                show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale");
            }
            if (trig & WUP_ZL) {
                mute_alerts ^= 1; if (!mute_alerts) snd_click();
                show_toast(mute_alerts ? "Alertes : MUET" : "Alertes : ACTIF");
            }
            if (trig & (WUP_Y | WUP_PLUS | WUP_MINUS)) { lcd_zoom = 0; snd_zoom(0); }
            if (trig & WUP_L)     { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
            if (trig & WUP_R)     { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
            if ((trig & WUP_X)     && check_unlocked()) queue_cmd("/api/key?k=menu");
            if ((trig & WUP_A)     && check_unlocked()) queue_cmd("/api/key?k=set");
            if ((trig & WUP_B)     && check_unlocked()) queue_cmd("/api/key?k=quit");
            if ((trig & WUP_UP)    && check_unlocked()) queue_cmd("/api/key?k=up");
            if ((trig & WUP_DOWN)  && check_unlocked()) queue_cmd("/api/key?k=down");
            if ((trig & WUP_LEFT)  && check_unlocked()) queue_cmd("/api/key?k=left");
            if ((trig & WUP_RIGHT) && check_unlocked()) queue_cmd("/api/key?k=right");

            if (t_down) {
                if (in_rect(tx, ty, 31, 6, 792, 408) || in_rect(tx, ty, 744, 428, 96, 38)) {
                    lcd_zoom = 0; snd_zoom(0);
                } else if (in_rect(tx, ty, 14,  428, 72, 38)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
                else if (in_rect(tx, ty, 92,  428, 92, 38)) queue_cmd("/api/page?auto=toggle");
                else if (in_rect(tx, ty, 190, 428, 72, 38)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
                else if (in_rect(tx, ty, 274, 428, 70, 38) && check_unlocked()) queue_cmd("/api/key?k=menu");
                else if (in_rect(tx, ty, 350, 428, 60, 38) && check_unlocked()) queue_cmd("/api/key?k=set");
                else if (in_rect(tx, ty, 416, 428, 64, 38) && check_unlocked()) queue_cmd("/api/key?k=quit");
                else if (in_rect(tx, ty, 490, 428, 56, 38) && check_unlocked()) queue_cmd("/api/key?k=up");
                else if (in_rect(tx, ty, 552, 428, 56, 38) && check_unlocked()) queue_cmd("/api/key?k=down");
                else if (in_rect(tx, ty, 614, 428, 56, 38) && check_unlocked()) queue_cmd("/api/key?k=left");
                else if (in_rect(tx, ty, 676, 428, 56, 38) && check_unlocked()) queue_cmd("/api/key?k=right");
            }
        } else if (widget_zoom > 0) {
            want_jog = 0; step_hold_id = -1;
            if (trig & WUP_ZR) {
                night_mode ^= 1; snd_click();
                show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale");
            }
            if (trig & WUP_ZL) {
                mute_alerts ^= 1; if (!mute_alerts) snd_click();
                show_toast(mute_alerts ? "Alertes : MUET" : "Alertes : ACTIF");
            }
            if (trig & (WUP_B | WUP_Y | WUP_PLUS | WUP_MINUS)) { widget_zoom = 0; snd_zoom(0); }
            if (trig & (WUP_L | WUP_R)) { widget_zoom = (widget_zoom == 1) ? 2 : 1; snd_page(); }

            if (t_down) {
                if (in_rect(tx, ty, 744, 428, 96, 38)) { widget_zoom = 0; snd_zoom(0); }
                else if (widget_zoom == 1) {
                    if (in_rect(tx, ty, 16, 52, 408, 358)) { widget_zoom = 0; snd_zoom(0); }
                    else if (in_rect(tx, ty, 14,  428, 106, 38)) { widget_zoom = 2; snd_page(); }
                    else if (in_rect(tx, ty, 126, 428, 104, 38)) { widget_zoom = 0; lcd_zoom = 1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 240, 428, 104, 38) && check_unlocked()) { queue_cmd("/api/mode?m=auto"); show_toast("Mode Auto"); }
                    else if (in_rect(tx, ty, 350, 428, 108, 38) && check_unlocked()) { queue_cmd("/api/mode?m=stow"); show_toast("Mise a plat 0 deg"); }
                    else if (in_rect(tx, ty, 464, 428, 126, 38) && check_unlocked()) { queue_cmd(T.hAs ? "/api/options?hAs=0" : "/api/options?hAs=1"); show_toast("Suivi Astro modifie"); }
                    else if (in_rect(tx, ty, 596, 428, 86,  38)) { widget_zoom = 0; cur_tab = 1; snd_tab(1); }
                } else {
                    if (in_rect(tx, ty, 16, 52, 426, 358)) { widget_zoom = 0; snd_zoom(0); }
                    else if (in_rect(tx, ty, 14,  428, 110, 38)) { widget_zoom = 1; snd_page(); }
                    else if (in_rect(tx, ty, 130, 428, 102, 38)) { widget_zoom = 0; lcd_zoom = 1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 242, 428, 118, 38) && check_unlocked()) { queue_cmd("/api/mpu/zero"); show_toast("Calibration Plat 0 deg OK"); }
                    else if (in_rect(tx, ty, 366, 428, 108, 38) && check_unlocked()) { queue_cmd("/api/mode?m=stow"); show_toast("Mise a plat 0 deg"); }
                    else if (in_rect(tx, ty, 480, 428, 148, 38) && check_unlocked()) { queue_cmd(T.mFl ? "/api/options?mFl=0" : "/api/options?mFl=1"); show_toast("MPU Plat Vent modifie"); }
                    else if (in_rect(tx, ty, 634, 428, 86,  38)) { widget_zoom = 0; cur_tab = 1; snd_tab(1); }
                }
            }
        } else if (chart_zoom >= 0) {
            want_jog = 0; step_hold_id = -1;
            int cnt = hist_ui[chart_scale % HIST_SCALES].count;
            if (trig & (WUP_B | WUP_Y | WUP_PLUS | WUP_MINUS)) { chart_zoom = -1; chart_cursor = -1; snd_zoom(0); }
            if (trig & WUP_L) { chart_zoom = (chart_zoom + 3) & 3; chart_cursor = -1; snd_page(); }
            if (trig & WUP_R) { chart_zoom = (chart_zoom + 1) & 3; chart_cursor = -1; snd_page(); }
            if (cnt >= 2) {
                if (trig & WUP_LEFT) {
                    if (chart_cursor < 0) chart_cursor = cnt - 1;
                    if (chart_cursor > 0) chart_cursor--;
                    snd_step(0);
                }
                if (trig & WUP_RIGHT) {
                    if (chart_cursor >= 0 && chart_cursor < cnt - 1) chart_cursor++;
                    else chart_cursor = -1;
                    snd_step(1);
                }
            }
            /* Touch & drag cursor inspection on plot area (gx=62, gy=88, gw=766, gh=302) */
            if (t_now && cnt >= 2 && in_rect(tx, ty, 54, 80, 780, 320)) {
                int rel = tx - 65;
                if (rel < 0) rel = 0;
                if (rel > 760) rel = 760;
                chart_cursor = (rel * (cnt - 1)) / 760;
            }
            if (t_down) {
                if (in_rect(tx, ty, 744, 428, 96, 38)) { chart_zoom = -1; chart_cursor = -1; snd_zoom(0); }
                else if (in_rect(tx, ty, 14,  428, 86, 38)) { chart_zoom = (chart_zoom + 3) & 3; chart_cursor = -1; snd_page(); }
                else if (in_rect(tx, ty, 106, 428, 86, 38)) { chart_zoom = (chart_zoom + 1) & 3; chart_cursor = -1; snd_page(); }
                else if (in_rect(tx, ty, 400, 428, 134, 38)) {
                    if (hist_export_csv(chart_scale) >= 0) { snd_ok(); show_toast("CSV exporte : /save/heliotrack/scada.csv"); }
                    else { snd_err(); show_toast("Aucune donnee a exporter !"); }
                }
                else if (in_rect(tx, ty, 540, 428, 84, 38)) { hist_clear_all(); snd_step(0); show_toast("Historique SCADA efface"); }
                else if (in_rect(tx, ty, 630, 428, 106, 38)) { chart_cursor = -1; snd_click(); show_toast("Curseur en suivi temps reel"); }
                else {
                    for (int s = 0; s < HIST_SCALES; s++) {
                        if (in_rect(tx, ty, 206 + s * 60, 428, 54, 38)) {
                            chart_scale = s; chart_cursor = -1; snd_click();
                        }
                    }
                }
            }
        } else if (kiosk_mode) {
            want_jog = 0; step_hold_id = -1;
            if (trig & WUP_ZR) {
                night_mode ^= 1; snd_click();
            }
            if (trig & (WUP_L | WUP_R)) { kiosk_mode = 0; lcd_zoom = 1; snd_zoom(1); }
            else if (t_down && in_rect(tx, ty, 704, 8, 58, 32)) {
                theme_idx = (theme_idx + 1) % 3; prefs_save(); snd_click();
            }
            else if (t_down || (trig & (WUP_A | WUP_B | WUP_Y | WUP_PLUS | WUP_MINUS))) {
                kiosk_mode = 0; snd_zoom(0);
            }
        } else {
            /* Global buttons */
            if (trig & WUP_ZR) {
                night_mode ^= 1; snd_click();
                show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale");
            }
            if (trig & WUP_ZL) {
                mute_alerts ^= 1; if (!mute_alerts) snd_click();
                show_toast(mute_alerts ? "Alertes son/vibreur : MUET" : "Alertes son/vibreur : ACTIF");
            }
            if (trig & WUP_PLUS)  { cur_tab = (cur_tab + 1) % 5; if (cur_tab == 4) want_logs_sms = 1; snd_tab(cur_tab); }
            if (trig & WUP_MINUS) { cur_tab = (cur_tab + 4) % 5; if (cur_tab == 4) want_logs_sms = 1; snd_tab(cur_tab); }
            if (trig & WUP_Y)     {
                state_lock(); snprintf(ip_edit, sizeof ip_edit, "%s", host_ip); state_unlock();
                modal_ip = 1; snd_click();
            }

            if (cur_tab == 0) {
                if ((trig & WUP_L) && !(btns & WUP_R)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 7) & 7); queue_cmd(p); }
                if ((trig & WUP_R) && !(btns & WUP_L)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", (T.page + 1) & 7); queue_cmd(p); }
                if ((trig & WUP_X)     && check_unlocked()) queue_cmd("/api/key?k=menu");
                if ((trig & WUP_A)     && check_unlocked()) queue_cmd("/api/key?k=set");
                if ((trig & WUP_B)     && check_unlocked()) queue_cmd("/api/key?k=quit");
                if ((trig & WUP_UP)    && check_unlocked()) queue_cmd("/api/key?k=up");
                if ((trig & WUP_DOWN)  && check_unlocked()) queue_cmd("/api/key?k=down");
                if ((trig & WUP_LEFT)  && check_unlocked()) queue_cmd("/api/key?k=left");
                if ((trig & WUP_RIGHT) && check_unlocked()) queue_cmd("/api/key?k=right");
            } else if (cur_tab == 1) {
                if (trig & WUP_B) { want_jog = 0; force_stop_jog = 1; snd_stop(); show_toast("STOP verins !"); }
            } else if (cur_tab == 4) {
                if (trig & WUP_UP)   { if (log_scroll > 0) { log_scroll--; snd_step(1); } }
                if (trig & WUP_DOWN) { log_scroll++; snd_step(0); }
                if (trig & WUP_X)    { want_logs_sms = 1; snd_click(); show_toast("Actualisation..."); }
            }

            /* Touch handling */
            if (t_down) {
                /* 8-Button Pro Top Bar (358..844) */
                if (in_rect(tx, ty, 774, 7, 70, 30)) break;
                else if (in_rect(tx, ty, 704, 7, 66, 30)) {
                    state_lock(); snprintf(ip_edit, sizeof ip_edit, "%s", host_ip); state_unlock();
                    set_scan_msg(""); modal_ip = 1; snd_click();
                }
                else if (in_rect(tx, ty, 646, 7, 54, 30)) { modal_diag = 1; want_jog = 0; snd_click(); }
                else if (in_rect(tx, ty, 592, 7, 50, 30)) { mute_alerts ^= 1; if (!mute_alerts) snd_click(); show_toast(mute_alerts ? "Alertes : MUET" : "Alertes : ACTIF"); }
                else if (in_rect(tx, ty, 536, 7, 52, 30)) { night_mode ^= 1; snd_click(); show_toast(night_mode ? "Mode Nuit (15%)" : "Luminosite normale"); }
                else if (in_rect(tx, ty, 476, 7, 56, 30)) {
                    theme_idx = (theme_idx + 1) % 3; prefs_save(); snd_click();
                    char tm[48]; snprintf(tm, sizeof tm, "Theme HMI : %s", TH()->name); show_toast(tm);
                }
                else if (in_rect(tx, ty, 418, 7, 54, 30)) { kiosk_mode = 1; want_jog = 0; snd_zoom(1); }
                else if (in_rect(tx, ty, 358, 7, 56, 30)) {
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
                    if (in_rect(tx, ty, 428, 252, 200, 172)) { widget_zoom = 1; want_jog = 0; snd_zoom(1); }
                    if (in_rect(tx, ty, 638, 252, 202, 172)) { widget_zoom = 2; want_jog = 0; snd_zoom(1); }
                    for (int i = 0; i < 4; i++)
                        if (in_rect(tx, ty, 16 + i * 80, 254, 76, 24)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", i); queue_cmd(p); }
                    if (in_rect(tx, ty, 336, 254, 78, 24)) queue_cmd("/api/page?auto=toggle");
                    for (int i = 4; i < 8; i++)
                        if (in_rect(tx, ty, 16 + (i - 4) * 80, 282, 76, 24)) { char p[32]; snprintf(p, sizeof p, "/api/page?p=%d", i); queue_cmd(p); }
                    if (in_rect(tx, ty, 336, 282, 78, 24) && check_unlocked()) queue_cmd("/api/key?k=menu");
                    static const char *RKAPI[6] = { "set","quit","up","down","left","right" };
                    for (int i = 0; i < 6; i++)
                        if (in_rect(tx, ty, 16 + i * 67, 310, 63, 24) && check_unlocked()) {
                            char p[32]; snprintf(p, sizeof p, "/api/key?k=%s", RKAPI[i]); queue_cmd(p);
                        }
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
                    else if (in_rect(tx, ty, 456, 52, 384, 180)) { widget_zoom = 2; want_jog = 0; snd_zoom(1); }
                }
                /* Tab 2 touches (SCADA Charts: Scale + Zoom + CSV Export + Clear) */
                else if (cur_tab == 2) {
                    if (in_rect(tx, ty, 16,  52,  406, 158)) { chart_zoom = 0; chart_cursor = -1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 432, 52,  408, 158)) { chart_zoom = 1; chart_cursor = -1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 16,  218, 406, 158)) { chart_zoom = 2; chart_cursor = -1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 432, 218, 408, 158)) { chart_zoom = 3; chart_cursor = -1; snd_zoom(1); }
                    else if (in_rect(tx, ty, 568, 390, 146, 30)) {
                        if (hist_export_csv(chart_scale) >= 0) { snd_ok(); show_toast("CSV exporte : /save/heliotrack/scada.csv"); }
                        else { snd_err(); show_toast("Aucune donnee a exporter !"); }
                    }
                    else if (in_rect(tx, ty, 722, 390, 110, 30)) {
                        hist_clear_all(); snd_step(0);
                        show_toast("Historique SCADA efface");
                    } else {
                        for (int s = 0; s < HIST_SCALES; s++) {
                            if (in_rect(tx, ty, 24 + s * 48, 390, 44, 30)) {
                                chart_scale = s; chart_cursor = -1; snd_click();
                            }
                        }
                    }
                }
                /* Tab 3 touches (Config NVS + Options + GPS + Carousel + Lang + Reboot) */
                else if (cur_tab == 3) {
                    int sid = hit_cfg_stepper(tx, ty);
                    if (sid >= 0) {
                        apply_cfg_step(sid);
                        step_hold_id = sid;
                        step_start_ms = cur_ms;
                        step_next_ms = cur_ms + 380ULL;
                    }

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
                        if (in_rect(tx, ty, 454 + c * 95, 232 + r * 32, 89, 27) && check_unlocked()) {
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
                /* Tab 4 touches (Logs ESP32 + Local Alarms & SMS) */
                else if (cur_tab == 4) {
                    if (in_rect(tx, ty, 26,  60, 146, 28)) { log_view = 0; log_scroll = 0; snd_click(); }
                    if (in_rect(tx, ty, 178, 60, 154, 28)) { log_view = 1; log_scroll = 0; snd_click(); }
                    if (in_rect(tx, ty, 342, 60, 56,  28) && log_scroll > 0) { log_scroll--; snd_step(1); }
                    if (in_rect(tx, ty, 404, 60, 56,  28)) { log_scroll++; snd_step(0); }
                    if (in_rect(tx, ty, 466, 60, 60,  28)) {
                        if (log_view == 0) { want_logs_sms = 1; snd_click(); show_toast("Actualisation..."); }
                        else if (check_unlocked()) { alarms_clear(); log_scroll = 0; snd_step(0); show_toast("Journal d'alarmes local efface"); }
                    }
                    if (in_rect(tx, ty, 560, 366, 268, 44) && check_unlocked()) { queue_cmd("/api/sms/test"); want_logs_sms = 1; show_toast("SMS de test envoye !"); }
                }
            }

            /* Touch auto-repeat on Tab 3 steppers (speeds up after 1.5 s hold) */
            if (cur_tab == 3 && t_now && step_hold_id >= 0) {
                if (hit_cfg_stepper(tx, ty) == step_hold_id) {
                    if (cur_ms >= step_next_ms) {
                        apply_cfg_step(step_hold_id);
                        uint64_t rate = (cur_ms - step_start_ms > 1500ULL) ? 60ULL : 100ULL;
                        step_next_ms = cur_ms + rate;
                    }
                } else {
                    step_hold_id = -1;
                }
            } else {
                step_hold_id = -1;
            }

            /* Continuous Jog input (strictly on Tab 1 Pilote, and blocked when lock_mode is ON!) */
            int j = 0;
            if (cur_tab == 1) {
                if (!lock_mode) {
                    if (t_now) {
                        if (in_rect(tx, ty, 164, 114, 130, 74)) j = 1;
                        else if (in_rect(tx, ty, 164, 278, 130, 74)) j = 2;
                        else if (in_rect(tx, ty, 302, 196, 130, 74)) j = 3;
                        else if (in_rect(tx, ty, 26,  196, 130, 74)) j = 4;
                    }
                    if (j == 0) {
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
                } else if (t_down &&
                           (in_rect(tx, ty, 164, 114, 130, 74) || in_rect(tx, ty, 164, 278, 130, 74) ||
                            in_rect(tx, ty, 302, 196, 130, 74) || in_rect(tx, ty, 26,  196, 130, 74))) {
                    check_unlocked();
                }
            }
            want_jog = j;
        }

        /* Connection / Disconnection audio cues + persistent local alarm log */
        int cur_online = T.online;
        if (cur_online && !prev_online) {
            snd_connect();
            char cur_ip[24], lm[56];
            state_lock(); snprintf(cur_ip, sizeof cur_ip, "%s", host_ip); state_unlock();
            snprintf(lm, sizeof lm, "Connexion OK (%s)", cur_ip);
            alarm_log_add(1, lm);
        } else if (!cur_online && prev_online) {
            snd_disconnect();
            char cur_ip[24], lm[56];
            state_lock(); snprintf(cur_ip, sizeof cur_ip, "%s", host_ip); state_unlock();
            snprintf(lm, sizeof lm, "Perte connexion (%s)", cur_ip);
            alarm_log_add(2, lm);
        }
        prev_online = cur_online;

        if (want_jog != 0 && prev_want_jog == 0) snd_jog_start();
        prev_want_jog = want_jog;

        /* Hardware Wind / Limit / Overcurrent / Low-Battery alert + edge-triggered local log */
        int aflags = 0;
        if (T.online) {
            if (T.st == 5 || T.st == 6 || (T.limKmh > 1.0f && T.windKmh >= T.limKmh)) aflags |= 1;
            if (T.lim) aflags |= 2;
            if (T.currA >= 4.0f) aflags |= 4;
            if (is_batt_low(T.vSys)) aflags |= 8;
            int newly = aflags & ~prev_alarm_flags;
            if (newly & 1) {
                char lm[56]; snprintf(lm, sizeof lm, "VENT FORT: %.1f km/h (seuil %.0f)", T.windKmh, T.limKmh);
                alarm_log_add(2, lm);
            }
            if (newly & 2) alarm_log_add(2, "BUTEE FIN DE COURSE (LIM!)");
            if (newly & 4) {
                char lm[56]; snprintf(lm, sizeof lm, "SURINTENSITE VERINS: %.2f A", T.currA);
                alarm_log_add(2, lm);
            }
            if (newly & 8) {
                char lm[56]; snprintf(lm, sizeof lm, "BATTERIE FAIBLE: %.2f V (<%.1fV)", T.vSys, batt_low_threshold(T.vSys));
                alarm_log_add(2, lm);
            }
            if (prev_alarm_flags != 0 && aflags == 0) {
                alarm_log_add(1, "Fin alarme - Retour normal");
            }
            prev_alarm_flags = aflags;
        } else {
            prev_alarm_flags = 0;
        }

        char alm_chk[8];
        int alert = build_alarm_text(alm_chk, sizeof alm_chk);
        if (alert) {
            wup_home_led(((tick >> 4) & 1) ? 80 : 15);
            if ((!prev_alert || cur_ms >= next_alert_ms) && !mute_alerts) {
                wup_rumble(1);
                rumble_until = cur_ms + 180ULL;
                snd_alert();
                next_alert_ms = cur_ms + 4000ULL;
            }
        } else {
            wup_home_led(0);
            next_alert_ms = 0;
        }
        prev_alert = alert;
        if (rumble_until && cur_ms >= rumble_until) { wup_rumble(0); rumble_until = 0; }

        /* Eco-Night Auto 24/7 Backlight Manager (wakes immediately on touch, button, sunrise, or alarm) */
        int want_eco_dim = 0;
        if (eco_night && !night_mode && !alert && want_jog == 0 &&
            !modal_ip && !modal_gps && !modal_reboot && !modal_diag) {
            uint64_t idle_ms = cur_ms - last_input_ms;
            if (T.online && (T.st == 3 || T.st == 4) && idle_ms >= 30000ULL) want_eco_dim = 1;
            else if (kiosk_mode && idle_ms >= 300000ULL) want_eco_dim = 1;
        }
        auto_dimmed = want_eco_dim;
        int target_light = (night_mode || want_eco_dim) ? 15 : orig_light;
        if (target_light != applied_light) {
            hw_backlight(target_light);
            applied_light = target_light;
        }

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
    if (g_lock >= 0) wup_sem_free(g_lock);
    sfx_close();
    return 0;
}
