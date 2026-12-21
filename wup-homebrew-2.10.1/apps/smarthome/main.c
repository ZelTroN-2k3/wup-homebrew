/* Smart Home Pro v1.0.0 — Dashboard Domotique & Meteo 5 jours pour Wii U GamePad (Dock Hub).
 *  - Onglet 1 (Tableau)   : Grande horloge dock, meteo actuelle detaillee, 6 tuiles rapides & previsions 5 jours
 *  - Onglet 2 (Meteo 5j)  : Station meteo Open-Meteo HTTPS (Auto-IP + 6 villes), 5 cartes + courbe Min/Max
 *  - Onglet 3 (Domotique) : 12 tuiles Wi-Fi (HTTP GET/POST, Home Assistant Bearer API, MQTT 3.1.1 TCP, ESP32/Shelly)
 *  - Onglet 4 (Reglages)  : Home Assistant, Broker MQTT, 3 themes, Mode Nuit Chevet (15%), editeur tactile & /save/ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netdb.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "wup_hw.h"
#include "wup_https.h"
#include "fs.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("Smart Home Pro");

#define CFG_PATH "/save/smarthome/config.ini"
#define NUM_TILES 12

/* ===================== Themes ===================== */
typedef struct {
    const char *name;
    px_t bg, panel, card, card2, bdr, txt, sub, accent, ok, warn, err, purple, sun;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre",
      RGB(10, 14, 23), RGB(17, 24, 38), RGB(24, 34, 52), RGB(34, 46, 68),
      RGB(50, 66, 94), RGB(242, 246, 252), RGB(148, 163, 184),
      RGB(14, 165, 233), RGB(16, 185, 129), RGB(245, 158, 11), RGB(239, 68, 68),
      RGB(168, 85, 247), RGB(251, 191, 36) },
    { "Clair",
      RGB(236, 242, 250), RGB(255, 255, 255), RGB(244, 248, 253), RGB(226, 234, 246),
      RGB(194, 208, 226), RGB(18, 24, 38), RGB(84, 98, 122),
      RGB(2, 132, 199), RGB(5, 150, 105), RGB(217, 119, 6), RGB(220, 38, 38),
      RGB(126, 34, 206), RGB(217, 119, 6) },
    { "OLED",
      RGB(0, 0, 0), RGB(10, 12, 18), RGB(16, 20, 30), RGB(25, 32, 46),
      RGB(42, 54, 76), RGB(244, 248, 255), RGB(136, 152, 176),
      RGB(6, 182, 212), RGB(16, 185, 129), RGB(245, 158, 11), RGB(248, 113, 113),
      RGB(192, 132, 252), RGB(251, 191, 36) },
};
static int theme_idx = 0;
static int night_mode = 0;
static int orig_bl = 80;
static int bl_pct = 80;
#define TH (THEMES[theme_idx])

/* ===================== Cities & Weather Data ===================== */
typedef struct { const char *name, *lat, *lon; } city_preset_t;
static const city_preset_t CITIES[7] = {
    { "Auto (IP)", "", "" },
    { "Paris",     "48.8566", "2.3522"  },
    { "Lyon",      "45.7640", "4.8357"  },
    { "Marseille", "43.2965", "5.3698"  },
    { "Bordeaux",  "44.8378", "-0.5792" },
    { "Bruxelles", "50.8503", "4.3517"  },
    { "Montreal",  "45.5017", "-73.5673"}
};
static int city_idx = 0;

static const char *const DAYS_FULL[7] = { "Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi" };
static const char *const DAYS_SHRT[7] = { "Dim", "Lun", "Mar", "Mer", "Jeu", "Ven", "Sam" };
static const char *const MONTHS_FR[12] = {
    "Jan", "Fev", "Mar", "Avr", "Mai", "Juin", "Juil", "Aout", "Sep", "Oct", "Nov", "Dec"
};

enum { WX_DEMO = 0, WX_LOADING, WX_LIVE, WX_ERR };

typedef struct {
    char day_lbl[12];
    int  code;
    int  tmin_x10;
    int  tmax_x10;
    int  rain_pct;
    int  wind_kmh;
} wx_day_t;

typedef struct {
    int state;
    char city[36];
    char lat[16], lon[16];
    int temp_x10;
    int feels_x10;
    int hum_pct;
    int wind_kmh;
    int press_hpa;
    int code;
    wx_day_t days[5];
} wx_data_t;

static wx_data_t wx;

/* ===================== Domotique Tiles & Broker Config ===================== */
enum { ACT_HTTP_GET = 0, ACT_HTTP_POST, ACT_HA_SVC, ACT_MQTT };
enum {
    TI_LAMP = 0, TI_PLUG, TI_BLIND, TI_FAN, TI_TV, TI_LOCK,
    TI_THERMO, TI_ESP, TI_SUN, TI_MOON, TI_MUSIC, TI_POWER
};
static const char *const PROTO_NAMES[4] = { "HTTP", "POST", "HA", "MQTT" };

typedef struct {
    char    label[20];
    char    sub[20];
    uint8_t proto;
    uint8_t icon;
    uint8_t r, g, b;
    uint8_t is_on;
    char    target[96];
    char    payload[96];
} domo_tile_t;

static domo_tile_t tiles[NUM_TILES];
static char ha_url[64]    = "http://192.168.1.50:8123";
static char ha_token[128] = "";
static char mqtt_host[48] = "192.168.1.50";
static char mqtt_port[8]  = "1883";
static char mqtt_user[32] = "";
static char mqtt_pass[32] = "";

/* ===================== Shared Worker Sync ===================== */
static int net_lock = -1;
static int net_tid = -1;
static volatile int net_quit = 0;
static volatile int wx_refresh_req = 1;
static volatile int tile_req_idx = -1;
static volatile int net_online = 0;
static char pad_ip_str[24] = "Hors ligne";

static char toast_msg[96] = "";
static px_t toast_col;
static uint32_t toast_until_ms = 0;
static int toast_pending = 0;
static char pending_toast_msg[96];
static int pending_toast_ok = 1;

static uint32_t led_until_ms = 0;
static uint32_t rumble_until_ms = 0;

/* ===================== Defaults & Config Persistence ===================== */
static void load_demo_weather(void) {
    memset(&wx, 0, sizeof wx);
    wx.state = WX_DEMO;
    snprintf(wx.city, sizeof wx.city, "%s", city_idx > 0 ? CITIES[city_idx].name : "Paris (Apercu)");
    snprintf(wx.lat, sizeof wx.lat, "48.86");
    snprintf(wx.lon, sizeof wx.lon, "2.35");
    wx.temp_x10 = 184;
    wx.feels_x10 = 178;
    wx.hum_pct = 58;
    wx.wind_kmh = 14;
    wx.press_hpa = 1018;
    wx.code = 1;

    static const wx_day_t d[5] = {
        { "Auj.", 1,  112, 194, 15, 14 },
        { "Dem.", 0,  104, 212,  5, 11 },
        { "J+2",  2,  125, 205, 25, 18 },
        { "J+3", 61,   98, 162, 75, 24 },
        { "J+4",  0,   89, 188, 10, 12 },
    };
    memcpy(wx.days, d, sizeof d);
}

static void set_tile(int i, const char *lbl, const char *sub, uint8_t proto, uint8_t ic,
                     uint8_t r, uint8_t g, uint8_t b, const char *target, const char *payload) {
    domo_tile_t *t = &tiles[i];
    memset(t, 0, sizeof *t);
    snprintf(t->label, sizeof t->label, "%s", lbl);
    snprintf(t->sub, sizeof t->sub, "%s", sub);
    t->proto = proto; t->icon = ic;
    t->r = r; t->g = g; t->b = b;
    snprintf(t->target, sizeof t->target, "%s", target);
    snprintf(t->payload, sizeof t->payload, "%s", payload);
}

static void init_default_tiles(void) {
    set_tile(0,  "Lampe Salon",  "Home Assist.", ACT_HA_SVC,   TI_LAMP,   251, 191,  36, "light/toggle",  "{\"entity_id\":\"light.salon\"}");
    set_tile(1,  "LED Bureau",   "WLED / HTTP",  ACT_HTTP_GET, TI_LAMP,    14, 165, 233, "http://192.168.1.52/win&T=2", "");
    set_tile(2,  "Prise TV",     "Shelly Relay", ACT_HTTP_GET, TI_PLUG,    16, 185, 129, "http://192.168.1.53/relay/0?turn=toggle", "");
    set_tile(3,  "Volets Salon", "Home Assist.", ACT_HA_SVC,   TI_BLIND,   99, 102, 241, "cover/toggle",  "{\"entity_id\":\"cover.salon\"}");
    set_tile(4,  "Relais ESP32", "HTTP ESP32",   ACT_HTTP_GET, TI_ESP,    168,  85, 247, "http://192.168.1.60/api/toggle", "");
    set_tile(5,  "Mode Nuit",    "Scene HA",     ACT_HA_SVC,   TI_MOON,   236,  72, 153, "scene/turn_on", "{\"entity_id\":\"scene.nuit\"}");
    set_tile(6,  "Prise PC",     "Tasmota MQTT", ACT_MQTT,     TI_POWER,  239,  68,  68, "cmnd/tasmota_pc/POWER", "TOGGLE");
    set_tile(7,  "Chauffage",    "Thermostat",   ACT_HA_SVC,   TI_THERMO, 245, 158,  11, "climate/toggle","{\"entity_id\":\"climate.salon\"}");
    set_tile(8,  "Ventilateur",  "MQTT Salon",   ACT_MQTT,     TI_FAN,     20, 184, 166, "home/salon/fan", "TOGGLE");
    set_tile(9,  "Portail",      "Impulsion",    ACT_HTTP_GET, TI_LOCK,    59, 130, 246, "http://192.168.1.61/open", "");
    set_tile(10, "Ambiance",     "Scene Jour",   ACT_HA_SVC,   TI_SUN,    251, 191,  36, "scene/turn_on", "{\"entity_id\":\"scene.jour\"}");
    set_tile(11, "Tout Eteindre","All Off HA",   ACT_HA_SVC,   TI_POWER,  239,  68,  68, "light/turn_off","{\"entity_id\":\"all\"}");
}

static void cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/smarthome");
    static char out[3600];
    int k = 0;
    k += snprintf(out + k, sizeof out - k,
                  "theme=%d\ncity=%d\nha_url=%s\nha_token=%s\nmqtt_host=%s\nmqtt_port=%s\nmqtt_user=%s\nmqtt_pass=%s\n",
                  theme_idx, city_idx, ha_url, ha_token, mqtt_host, mqtt_port, mqtt_user, mqtt_pass);
    for (int i = 0; i < NUM_TILES && k + 220 < (int)sizeof out; i++) {
        domo_tile_t *t = &tiles[i];
        k += snprintf(out + k, sizeof out - k, "tile%d=%s|%s|%u|%u|%u,%u,%u|%s|%s\n",
                      i, t->label, t->sub, t->proto, t->icon, t->r, t->g, t->b, t->target, t->payload);
    }
    fs_write(CFG_PATH, out, (uint32_t)k);
}

static void cfg_load(void) {
    if (!wup_fs_ok()) return;
    static char buf[3600];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;

    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        size_t ll = strlen(line);
        if (ll > 0 && line[ll - 1] == '\r') line[ll - 1] = 0;

        char *eq = strchr(line, '=');
        if (eq) {
            *eq = 0;
            const char *k = line, *v = eq + 1;
            if (!strcmp(k, "theme")) { int x = atoi(v); if (x >= 0 && x < 3) theme_idx = x; }
            else if (!strcmp(k, "city")) { int x = atoi(v); if (x >= 0 && x < 7) city_idx = x; }
            else if (!strcmp(k, "ha_url"))    snprintf(ha_url, sizeof ha_url, "%s", v);
            else if (!strcmp(k, "ha_token"))  snprintf(ha_token, sizeof ha_token, "%s", v);
            else if (!strcmp(k, "mqtt_host")) snprintf(mqtt_host, sizeof mqtt_host, "%s", v);
            else if (!strcmp(k, "mqtt_port")) snprintf(mqtt_port, sizeof mqtt_port, "%s", v);
            else if (!strcmp(k, "mqtt_user")) snprintf(mqtt_user, sizeof mqtt_user, "%s", v);
            else if (!strcmp(k, "mqtt_pass")) snprintf(mqtt_pass, sizeof mqtt_pass, "%s", v);
            else if (!strncmp(k, "tile", 4)) {
                int idx = atoi(k + 4);
                if (idx >= 0 && idx < NUM_TILES) {
                    char tmp[260]; snprintf(tmp, sizeof tmp, "%s", v);
                    char *f[7] = { 0 }; int fi = 0;
                    char *p = tmp;
                    while (fi < 7 && p) {
                        f[fi++] = p;
                        char *bar = strchr(p, '|');
                        if (bar) { *bar = 0; p = bar + 1; } else p = NULL;
                    }
                    if (fi >= 6) {
                        unsigned r = 14, g = 165, b = 233;
                        sscanf(f[4], "%u,%u,%u", &r, &g, &b);
                        set_tile(idx, f[0], f[1], (uint8_t)(atoi(f[2]) & 3), (uint8_t)atoi(f[3]),
                                 (uint8_t)r, (uint8_t)g, (uint8_t)b, f[5], fi >= 7 ? f[6] : "");
                    }
                }
            }
        }
        line = nl ? nl + 1 : NULL;
    }
}

/* ===================== Helpers & JSON Parsing ===================== */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void snd_tap(void) { sfx_tone(780, 960, 14, 90, 0); }
static void snd_ok(void)  { const int f[2] = { 660, 990 }; sfx_arp(f, 2, 34, 115, 0); }
static void snd_err(void) { sfx_tone(300, 190, 65, 115, 1); }

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int act) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, act ? 2 : 1, act ? TH.accent : gfx_mix(bg, TH.txt, 46));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_card(int x, int y, int w, int h) {
    gfx_rrect(x, y, w, h, 12, TH.panel, 256);
    gfx_rrect_outline(x, y, w, h, 12, 1, TH.bdr);
}

static void draw_trunc(const font_t *f, int x, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text(f, x, y, s, c); return; }
    char buf[120]; int n = (int)strlen(s);
    if (n > 115) n = 115;
    memcpy(buf, s, (size_t)n); buf[n] = 0;
    while (n > 3) {
        buf[n] = 0; buf[n - 1] = '.'; buf[n - 2] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text(f, x, y, buf, c);
}

static void draw_trunc_c(const font_t *f, int cx, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text_c(f, cx, y, s, c); return; }
    char buf[64]; int n = (int)strlen(s);
    if (n > 60) n = 60;
    memcpy(buf, s, (size_t)n); buf[n] = 0;
    while (n > 3) {
        buf[n] = 0; buf[n - 1] = '.'; buf[n - 2] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text_c(f, cx, y, buf, c);
}

static const char *wmo_label(int c) {
    if (c == 0) return "Ensoleille";
    if (c <= 2) return "Peu nuageux";
    if (c == 3) return "Couvert";
    if (c == 45 || c == 48) return "Brouillard";
    if (c >= 51 && c <= 57) return "Bruine";
    if (c >= 61 && c <= 67) return "Pluie";
    if (c >= 71 && c <= 77) return "Neige";
    if (c >= 80 && c <= 82) return "Averses";
    if (c >= 95) return "Orage";
    return "Variable";
}

/* Sakamoto weekday from YYYY-MM-DD (0 = Sunday .. 6 = Saturday) */
static int ymd_weekday(int y, int m, int d) {
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static int parse_x10(const char *s) {
    int neg = 0, v = 0, frac = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); }
    if (*s == '.' && s[1] >= '0' && s[1] <= '9') frac = s[1] - '0';
    v = v * 10 + frac;
    return neg ? -v : v;
}

static int json_str_val(const char *j, const char *key, char *out, int cap) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    p++; while (*p == ' ' || *p == '\t') p++;
    if (*p != '"') return 0;
    p++;
    int o = 0;
    while (*p && *p != '"' && o + 1 < cap) {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p) { p++; continue; }
        out[o++] = (c >= 32 && c <= 126) ? (char)c : ' ';
    }
    out[o] = 0;
    return o > 0;
}

static int json_num_val(const char *j, const char *key, char *out, int cap) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    p++; while (*p == ' ' || *p == '\t') p++;
    int o = 0;
    while ((*p == '-' || *p == '.' || (*p >= '0' && *p <= '9')) && o + 1 < cap) out[o++] = *p++;
    out[o] = 0;
    return o > 0;
}

static int json_num_array(const char *j, const char *key, int *out_x10, int max_n) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), '[');
    if (!p) return 0;
    p++;
    int cnt = 0;
    while (*p && *p != ']' && cnt < max_n) {
        while (*p == ' ' || *p == ',') p++;
        if (*p == ']') break;
        char nb[20]; int k = 0;
        while ((*p == '-' || *p == '.' || (*p >= '0' && *p <= '9')) && k < 18) nb[k++] = *p++;
        nb[k] = 0;
        if (k > 0) out_x10[cnt++] = parse_x10(nb);
        else { while (*p && *p != ',' && *p != ']') p++; out_x10[cnt++] = 0; }
    }
    return cnt;
}

static int json_str_array(const char *j, const char *key, char out[][12], int max_n) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), '[');
    if (!p) return 0;
    p++;
    int cnt = 0;
    while (*p && *p != ']' && cnt < max_n) {
        while (*p && *p != '"' && *p != ']') p++;
        if (*p != '"') break;
        p++;
        int k = 0;
        while (*p && *p != '"' && k < 11) out[cnt][k++] = *p++;
        out[cnt][k] = 0;
        if (*p == '"') p++;
        cnt++;
    }
    return cnt;
}

/* ===================== TCP Helpers: LAN HTTP & MQTT 3.1.1 ===================== */
static int tcp_connect_to(const char *host, int port, int timeout_ms) {
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char pstr[12]; snprintf(pstr, sizeof pstr, "%d", port);
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) return -1;

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return -1; }

    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    int r = connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    if (r < 0) {
        struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
        if (poll(&pfd, 1, timeout_ms) <= 0 || !(pfd.revents & POLLOUT)) { close(fd); return -1; }
        int err = 0; socklen_t el = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) < 0 || err != 0) { close(fd); return -1; }
    }
    if (fl >= 0) fcntl(fd, F_SETFL, fl);
    return fd;
}

static int parse_http_url(const char *url, char *host, int hsz, int *port, char *path, int psz) {
    const char *p = url;
    if (!strncmp(p, "http://", 7)) p += 7;
    else if (!strncmp(p, "https://", 8)) return -1; /* LAN plain HTTP */
    const char *sl = strchr(p, '/');
    const char *cl = strchr(p, ':');
    *port = 80;
    int hlen = sl ? (int)(sl - p) : (int)strlen(p);
    if (cl && (!sl || cl < sl)) {
        *port = atoi(cl + 1);
        hlen = (int)(cl - p);
    }
    if (hlen <= 0 || hlen >= hsz) return -1;
    memcpy(host, p, (size_t)hlen); host[hlen] = 0;
    snprintf(path, (size_t)psz, "%s", sl ? sl : "/");
    return 0;
}

static int lan_http_exec(int is_post, const char *url, const char *bearer, const char *body, char *out_msg, int msz) {
    char host[64], path[128];
    int port = 80;
    if (parse_http_url(url, host, sizeof host, &port, path, sizeof path) != 0) {
        snprintf(out_msg, (size_t)msz, "URL HTTP invalide (http://IP/...)");
        return 0;
    }
    int fd = tcp_connect_to(host, port, 2500);
    if (fd < 0) {
        snprintf(out_msg, (size_t)msz, "Hote injoignable (%s:%d)", host, port);
        return 0;
    }

    char req[640];
    int blen = body ? (int)strlen(body) : 0;
    int k = snprintf(req, sizeof req, "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n",
                     is_post ? "POST" : "GET", path, host, port);
    if (bearer && bearer[0])
        k += snprintf(req + k, sizeof req - k, "Authorization: Bearer %s\r\n", bearer);
    if (is_post)
        k += snprintf(req + k, sizeof req - k, "Content-Type: application/json\r\nContent-Length: %d\r\n", blen);
    k += snprintf(req + k, sizeof req - k, "\r\n");
    if (is_post && blen > 0 && k + blen < (int)sizeof req) {
        memcpy(req + k, body, (size_t)blen); k += blen;
    }

    send(fd, req, (size_t)k, 0);
    struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
    char resp[128] = "";
    int code = 0;
    if (poll(&pfd, 1, 2500) > 0 && (pfd.revents & POLLIN)) {
        int r = recv(fd, resp, sizeof resp - 1, 0);
        if (r > 0) {
            resp[r] = 0;
            const char *sp = strchr(resp, ' ');
            if (sp) code = atoi(sp + 1);
        }
    }
    close(fd);
    if (code >= 200 && code < 300) {
        snprintf(out_msg, (size_t)msz, "OK (HTTP %d) -> %s", code, host);
        return 1;
    }
    if (code > 0) snprintf(out_msg, (size_t)msz, "Erreur HTTP %d (%s)", code, host);
    else          snprintf(out_msg, (size_t)msz, "Pas de reponse (%s)", host);
    return 0;
}

static int mqtt_pub_qos0(const char *host, int port, const char *user, const char *pass,
                         const char *topic, const char *payload, char *out_msg, int msz) {
    if (!host[0] || !topic[0]) { snprintf(out_msg, (size_t)msz, "Broker MQTT ou topic vide"); return 0; }
    int fd = tcp_connect_to(host, port > 0 ? port : 1883, 2500);
    if (fd < 0) { snprintf(out_msg, (size_t)msz, "Broker MQTT injoignable (%s:%d)", host, port); return 0; }

    /* MQTT 3.1.1 CONNECT packet */
    uint8_t pkt[256];
    int k = 2; /* reserve fixed header (1 byte type + 1 byte rem len) */
    pkt[k++] = 0x00; pkt[k++] = 0x04; pkt[k++] = 'M'; pkt[k++] = 'Q'; pkt[k++] = 'T'; pkt[k++] = 'T';
    pkt[k++] = 0x04; /* Protocol Level 3.1.1 */
    uint8_t flags = 0x02; /* Clean Session */
    if (user && user[0]) flags |= 0x80;
    if (pass && pass[0]) flags |= 0x40;
    pkt[k++] = flags;
    pkt[k++] = 0x00; pkt[k++] = 15; /* KeepAlive 15s */
    const char *cid = "wup-home";
    pkt[k++] = 0; pkt[k++] = 8; memcpy(pkt + k, cid, 8); k += 8;
    if (user && user[0]) {
        int ul = (int)strlen(user);
        pkt[k++] = (uint8_t)(ul >> 8); pkt[k++] = (uint8_t)(ul & 0xFF);
        memcpy(pkt + k, user, (size_t)ul); k += ul;
    }
    if (pass && pass[0]) {
        int pl = (int)strlen(pass);
        pkt[k++] = (uint8_t)(pl >> 8); pkt[k++] = (uint8_t)(pl & 0xFF);
        memcpy(pkt + k, pass, (size_t)pl); k += pl;
    }
    pkt[0] = 0x10;
    pkt[1] = (uint8_t)(k - 2);
    send(fd, pkt, (size_t)k, 0);

    uint8_t ack[8] = { 0 };
    struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
    int ok = 0;
    if (poll(&pfd, 1, 2000) > 0 && recv(fd, ack, 4, 0) >= 4 && ack[0] == 0x20 && ack[3] == 0x00) {
        /* PUBLISH QoS 0 */
        int tl = (int)strlen(topic);
        int pl = payload ? (int)strlen(payload) : 0;
        int rl = 2 + tl + pl;
        if (rl < 126 && rl + 2 < (int)sizeof pkt) {
            int j = 0;
            pkt[j++] = 0x30;
            pkt[j++] = (uint8_t)rl;
            pkt[j++] = (uint8_t)(tl >> 8); pkt[j++] = (uint8_t)(tl & 0xFF);
            memcpy(pkt + j, topic, (size_t)tl); j += tl;
            if (pl > 0) { memcpy(pkt + j, payload, (size_t)pl); j += pl; }
            send(fd, pkt, (size_t)j, 0);
            uint8_t disc[2] = { 0xE0, 0x00 };
            send(fd, disc, 2, 0);
            ok = 1;
        }
    }
    close(fd);
    snprintf(out_msg, (size_t)msz, ok ? "MQTT OK -> %s" : "Echec MQTT (%s)", ok ? topic : host);
    return ok;
}

/* ===================== Background Weather & Domotique Thread ===================== */
typedef struct { char *b; int n, max; } body_t;
static int wx_collect(void *arg, const uint8_t *d, size_t n, long long total) {
    body_t *b = (body_t *)arg; (void)total;
    if (net_quit) return 1;
    for (size_t i = 0; i < n; i++) {
        if (b->n >= b->max - 1) return 1;
        b->b[b->n++] = (char)d[i];
    }
    b->b[b->n] = 0;
    return 0;
}

static int https_get_str(const char *url, char *out, int max) {
    body_t b = { out, 0, max }; out[0] = 0;
    wup_https_opts o;
    memset(&o, 0, sizeof o);
    o.timeout_ms = 9000;
    return wup_https_get(url, &o, wx_collect, &b) == 200 ? b.n : -1;
}

static void fetch_weather_5d(void) {
    static char buf[4096];
    char lat[16] = "", lon[16] = "", city[36] = "";

    wup_sem_wait(net_lock, -1);
    int cidx = city_idx;
    wup_sem_signal(net_lock);

    if (!wup_time_known()) wup_https_time();

    if (cidx > 0 && cidx < 7) {
        snprintf(city, sizeof city, "%s", CITIES[cidx].name);
        snprintf(lat, sizeof lat, "%s", CITIES[cidx].lat);
        snprintf(lon, sizeof lon, "%s", CITIES[cidx].lon);
    } else {
        if (https_get_str("https://ipwho.is/?fields=city,latitude,longitude", buf, sizeof buf) > 0) {
            json_str_val(buf, "city", city, sizeof city);
            json_num_val(buf, "latitude", lat, sizeof lat);
            json_num_val(buf, "longitude", lon, sizeof lon);
        }
        if ((!lat[0] || !lon[0]) && !net_quit) {
            if (https_get_str("https://ipapi.co/json/", buf, sizeof buf) > 0) {
                json_str_val(buf, "city", city, sizeof city);
                json_num_val(buf, "latitude", lat, sizeof lat);
                json_num_val(buf, "longitude", lon, sizeof lon);
            }
        }
        if (!lat[0] || !lon[0]) {
            snprintf(city, sizeof city, "Paris");
            snprintf(lat, sizeof lat, "48.8566");
            snprintf(lon, sizeof lon, "2.3522");
        }
    }

    char url[340];
    snprintf(url, sizeof url,
             "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
             "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,surface_pressure"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,wind_speed_10m_max"
             "&timezone=auto&forecast_days=5", lat, lon);

    if (https_get_str(url, buf, sizeof buf) <= 0) {
        wup_sem_wait(net_lock, -1);
        if (wx.state != WX_LIVE) wx.state = WX_ERR;
        wup_sem_signal(net_lock);
        return;
    }

    wx_data_t nw = wx;
    snprintf(nw.city, sizeof nw.city, "%s", city[0] ? city : "Meteo Locale");
    snprintf(nw.lat, sizeof nw.lat, "%s", lat);
    snprintf(nw.lon, sizeof nw.lon, "%s", lon);

    const char *cur = strstr(buf, "\"current\":{");
    if (cur) {
        char nb[20];
        if (json_num_val(cur, "temperature_2m", nb, sizeof nb))       nw.temp_x10  = parse_x10(nb);
        if (json_num_val(cur, "apparent_temperature", nb, sizeof nb)) nw.feels_x10 = parse_x10(nb);
        if (json_num_val(cur, "relative_humidity_2m", nb, sizeof nb)) nw.hum_pct   = atoi(nb);
        if (json_num_val(cur, "wind_speed_10m", nb, sizeof nb))       nw.wind_kmh  = (int)(parse_x10(nb) / 10);
        if (json_num_val(cur, "surface_pressure", nb, sizeof nb))     nw.press_hpa = atoi(nb);
        if (json_num_val(cur, "weather_code", nb, sizeof nb))         nw.code      = atoi(nb);
    }

    const char *day = strstr(buf, "\"daily\":{");
    if (day) {
        char dates[5][12];
        int codes[5] = { 0 }, tmax[5] = { 0 }, tmin[5] = { 0 }, rain[5] = { 0 }, wind[5] = { 0 };
        int nd = json_str_array(day, "time", dates, 5);
        json_num_array(day, "weather_code", codes, 5);
        json_num_array(day, "temperature_2m_max", tmax, 5);
        json_num_array(day, "temperature_2m_min", tmin, 5);
        json_num_array(day, "precipitation_probability_max", rain, 5);
        json_num_array(day, "wind_speed_10m_max", wind, 5);
        for (int i = 0; i < 5; i++) {
            if (i == 0) snprintf(nw.days[i].day_lbl, 12, "Auj.");
            else if (i == 1) snprintf(nw.days[i].day_lbl, 12, "Dem.");
            else if (i < nd) {
                int y = 0, m = 0, d = 0;
                if (sscanf(dates[i], "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12)
                    snprintf(nw.days[i].day_lbl, 12, "%s %d", DAYS_SHRT[ymd_weekday(y, m, d)], d);
                else snprintf(nw.days[i].day_lbl, 12, "J+%d", i);
            } else snprintf(nw.days[i].day_lbl, 12, "J+%d", i);
            nw.days[i].code     = codes[i] / 10;
            nw.days[i].tmax_x10 = tmax[i];
            nw.days[i].tmin_x10 = tmin[i];
            nw.days[i].rain_pct = rain[i] / 10;
            nw.days[i].wind_kmh = wind[i] / 10;
        }
    }
    nw.state = WX_LIVE;
    wup_sem_wait(net_lock, -1);
    wx = nw;
    wup_sem_signal(net_lock);
}

static void net_worker(void *arg) {
    (void)arg;
    int ok = (wup_net_init() == 0);
    net_online = ok;
    if (ok) {
        uint32_t ip = wup_net_ip();
        if (ip) snprintf(pad_ip_str, sizeof pad_ip_str, "%u.%u.%u.%u",
                         (unsigned)(ip & 255), (unsigned)((ip >> 8) & 255),
                         (unsigned)((ip >> 16) & 255), (unsigned)((ip >> 24) & 255));
    }
    int wx_timer = 0;
    while (!net_quit) {
        /* 1) Pending Domotique tile action (high priority!) */
        int tidx = tile_req_idx;
        if (tidx >= 0 && tidx < NUM_TILES) {
            tile_req_idx = -1;
            domo_tile_t t;
            char ha_u[64], ha_t[128], mh[48], mp[8], mu[32], mw[32];
            wup_sem_wait(net_lock, -1);
            t = tiles[tidx];
            snprintf(ha_u, sizeof ha_u, "%s", ha_url);
            snprintf(ha_t, sizeof ha_t, "%s", ha_token);
            snprintf(mh, sizeof mh, "%s", mqtt_host);
            snprintf(mp, sizeof mp, "%s", mqtt_port);
            snprintf(mu, sizeof mu, "%s", mqtt_user);
            snprintf(mw, sizeof mw, "%s", mqtt_pass);
            wup_sem_signal(net_lock);

            char msg[96];
            int res = 0;
            if (!net_online) {
                snprintf(msg, sizeof msg, "[Apercu] %s bascule (Wi-Fi requis pour LAN)", t.label);
                res = 1;
            } else if (t.proto == ACT_HTTP_GET) {
                res = lan_http_exec(0, t.target, NULL, NULL, msg, sizeof msg);
            } else if (t.proto == ACT_HTTP_POST) {
                res = lan_http_exec(1, t.target, NULL, t.payload, msg, sizeof msg);
            } else if (t.proto == ACT_HA_SVC) {
                char full[180];
                snprintf(full, sizeof full, "%s/api/services/%s", ha_u, t.target);
                res = lan_http_exec(1, full, ha_t, t.payload, msg, sizeof msg);
            } else {
                res = mqtt_pub_qos0(mh, atoi(mp), mu, mw, t.target, t.payload, msg, sizeof msg);
            }

            wup_sem_wait(net_lock, -1);
            if (res) tiles[tidx].is_on = !tiles[tidx].is_on;
            snprintf(pending_toast_msg, sizeof pending_toast_msg, "%s", msg);
            pending_toast_ok = res;
            toast_pending = 1;
            wup_sem_signal(net_lock);
        }

        /* 2) Weather fetch */
        if (wx_refresh_req && net_online) {
            wx_refresh_req = 0;
            wx_timer = 0;
            wup_sem_wait(net_lock, -1);
            if (wx.state != WX_LIVE) wx.state = WX_LOADING;
            wup_sem_signal(net_lock);
            fetch_weather_5d();
        } else if (wx_refresh_req && !net_online) {
            wx_refresh_req = 0;
            wup_sem_wait(net_lock, -1);
            load_demo_weather();
            wup_sem_signal(net_lock);
        }

        wup_thread_sleep(100);
        if (++wx_timer >= 15 * 60 * 10) { wx_timer = 0; wx_refresh_req = 1; }
    }
}

/* ===================== Vector Weather & Domotique Icons ===================== */
static void draw_wx_icon(int cx, int cy, int code, int scale) {
    px_t sun_c = night_mode ? RGB(200, 70, 50) : TH.sun;
    px_t cld_c = night_mode ? RGB(150, 50, 50) : RGB(212, 224, 240);
    px_t rn_c  = night_mode ? RGB(180, 60, 60) : TH.accent;
    int r = scale;

    if (code == 0) {
        /* Clear Sun */
        d2_disc(cx, cy, r, sun_c, 256);
        d2_ring(cx, cy, r + 5, 2, sun_c, 160);
    } else if (code <= 2) {
        /* Partly cloudy */
        d2_disc(cx - r / 2, cy - r / 3, r * 3 / 4, sun_c, 256);
        d2_disc(cx + r / 5, cy + r / 4, r * 3 / 4, cld_c, 256);
        d2_disc(cx - r / 3, cy + r / 3, r * 2 / 3, cld_c, 256);
        gfx_rrect(cx - r, cy + r / 5, r * 2, r * 2 / 3, r / 3, cld_c, 256);
    } else {
        /* Cloud base */
        d2_disc(cx - r / 3, cy - r / 6, r * 3 / 4, cld_c, 256);
        d2_disc(cx + r / 3, cy - r / 4, r * 2 / 3, cld_c, 256);
        gfx_rrect(cx - r, cy - r / 6, r * 2, r * 2 / 3, r / 3, cld_c, 256);
        if (code >= 95) {
            /* Lightning bolt */
            int pts[8] = { (cx + 2)*16, (cy + r/2)*16, (cx - 5)*16, (cy + r + 2)*16,
                           (cx + 1)*16, (cy + r + 2)*16, (cx - 3)*16, (cy + r + 9)*16 };
            gfx_poly(0, 0, pts, 4, sun_c);
        } else if (code >= 71 && code <= 77) {
            /* Snowflakes */
            d2_disc(cx - r / 2, cy + r * 3 / 4, 2, RGB(255, 255, 255), 256);
            d2_disc(cx,         cy + r,         2, RGB(255, 255, 255), 256);
            d2_disc(cx + r / 2, cy + r * 3 / 4, 2, RGB(255, 255, 255), 256);
        } else if (code >= 51) {
            /* Rain drops */
            d2_line(cx - r / 2, cy + r / 2 + 2, cx - r / 2 - 2, cy + r + 2, 1, rn_c, 256);
            d2_line(cx,         cy + r / 2 + 3, cx - 2,         cy + r + 3, 1, rn_c, 256);
            d2_line(cx + r / 2, cy + r / 2 + 2, cx + r / 2 - 2, cy + r + 2, 1, rn_c, 256);
        }
    }
}

static void draw_tile_icon(int cx, int cy, uint8_t ic, px_t c) {
    switch (ic) {
    case TI_LAMP:
        d2_disc(cx, cy - 3, 9, c, 256);
        gfx_rrect(cx - 5, cy + 6, 10, 5, 2, c, 256);
        break;
    case TI_PLUG:
        gfx_fill(cx - 5, cy - 11, 3, 7, c);
        gfx_fill(cx + 2, cy - 11, 3, 7, c);
        gfx_rrect(cx - 8, cy - 4, 16, 10, 4, c, 256);
        gfx_fill(cx - 2, cy + 6, 4, 6, c);
        break;
    case TI_BLIND:
        gfx_rrect_outline(cx - 11, cy - 10, 22, 20, 3, 2, c);
        gfx_fill(cx - 9, cy - 5, 18, 2, c);
        gfx_fill(cx - 9, cy,     18, 2, c);
        gfx_fill(cx - 9, cy + 5, 18, 2, c);
        break;
    case TI_FAN:
        d2_ring(cx, cy, 11, 2, c, 256);
        d2_disc(cx, cy, 4, c, 256);
        d2_line(cx - 8, cy, cx + 8, cy, 1, c, 256);
        d2_line(cx, cy - 8, cx, cy + 8, 1, c, 256);
        break;
    case TI_LOCK:
        d2_ring(cx, cy - 4, 6, 2, c, 256);
        gfx_rrect(cx - 9, cy - 1, 18, 12, 3, c, 256);
        break;
    case TI_THERMO:
        gfx_rrect(cx - 3, cy - 11, 6, 15, 3, c, 256);
        d2_disc(cx, cy + 6, 6, c, 256);
        break;
    case TI_ESP:
        gfx_rrect_outline(cx - 8, cy - 8, 16, 16, 3, 2, c);
        d2_disc(cx, cy, 3, c, 256);
        gfx_fill(cx - 12, cy - 4, 4, 2, c); gfx_fill(cx - 12, cy + 2, 4, 2, c);
        gfx_fill(cx + 8,  cy - 4, 4, 2, c); gfx_fill(cx + 8,  cy + 2, 4, 2, c);
        break;
    case TI_SUN:
        d2_disc(cx, cy, 7, c, 256);
        d2_ring(cx, cy, 11, 1, c, 200);
        break;
    case TI_MOON:
        d2_disc(cx, cy, 9, c, 256);
        d2_disc(cx + 5, cy - 3, 7, TH.card, 256);
        break;
    default: /* TI_POWER / TV / MUSIC */
        d2_ring(cx, cy + 1, 9, 2, c, 256);
        gfx_fill(cx - 1, cy - 11, 3, 10, c);
        break;
    }
}

/* ===================== On-Screen Touch Keyboard & Tile Editor ===================== */
static int tab = 0; /* 0: Tableau, 1: Meteo 5j, 2: Domotique, 3: Reglages */
static int edit_mode = 0;
static int edit_tile_idx = -1;

static int kbd_open = 0, kbd_shift = 0;
static char *kbd_target = NULL;
static int kbd_max = 0;
static char kbd_title[48], kbd_buf[128];

static void open_kbd(const char *title, char *target, int max_len) {
    kbd_open = 1; kbd_shift = 0;
    kbd_target = target;
    kbd_max = max_len < (int)sizeof(kbd_buf) ? max_len : (int)sizeof(kbd_buf);
    snprintf(kbd_title, sizeof kbd_title, "%s", title);
    snprintf(kbd_buf, sizeof kbd_buf, "%s", target);
}

static const char *KBD_LO[4] = { "1234567890-_", "azertyuiop./", "qsdfghjklm:@", "wxcvbn{}\"=& " };
static const char *KBD_HI[4] = { "1234567890-_", "AZERTYUIOP./", "QSDFGHJKLM:@", "WXCVBN?!+&# " };

static void draw_kbd_modal(void) {
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 185);
    int mx = 52, my = 54, mw = 750, mh = 372;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, TH.accent);
    gfx_text(&font_body, mx + 22, my + 32, kbd_title, TH.accent);

    gfx_rrect(mx + 20, my + 46, mw - 40, 40, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 20, my + 46, mw - 40, 40, 8, 1, TH.bdr);
    char d[132]; snprintf(d, sizeof d, "%s_", kbd_buf);
    draw_trunc(&font_body, mx + 32, my + 72, mw - 64, d, TH.txt);

    const char **rows = kbd_shift ? KBD_HI : KBD_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            int kx = mx + 20 + c * 59, ky = my + 100 + r * 52;
            char ch[4] = { rows[r][c], 0, 0, 0 };
            if (ch[0] == ' ') strcpy(ch, "ESP");
            draw_btn(kx, ky, 54, 44, ch, TH.card, TH.txt, 0);
        }
    }
    draw_btn(mx + 20,  my + 314, 110, 42, kbd_shift ? "MAJ: ON" : "maj: off", kbd_shift ? TH.accent : TH.card2, TH.txt, kbd_shift);
    draw_btn(mx + 140, my + 314, 130, 42, "Effacer <-", TH.warn, RGB(12, 16, 24), 0);
    draw_btn(mx + 280, my + 314, 110, 42, "Vider", TH.card2, TH.err, 0);
    draw_btn(mx + 470, my + 314, 120, 42, "Annuler (B)", TH.card2, TH.sub, 0);
    draw_btn(mx + 600, my + 314, 130, 42, "Valider (A)", TH.ok, RGB(255, 255, 255), 1);
}

static void handle_kbd_input(unsigned p, int clicked, int tx, int ty) {
    int mx = 52, my = 54;
    if (p & WUP_B) { kbd_open = 0; snd_tap(); return; }
    if (p & WUP_A) {
        if (kbd_target) { snprintf(kbd_target, (size_t)kbd_max, "%s", kbd_buf); cfg_save(); }
        kbd_open = 0; snd_ok(); return;
    }
    if (!clicked) return;
    const char **rows = kbd_shift ? KBD_HI : KBD_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            if (in_r(tx, ty, mx + 20 + c * 59, my + 100 + r * 52, 54, 44)) {
                int len = (int)strlen(kbd_buf);
                if (len + 1 < kbd_max) { kbd_buf[len] = rows[r][c]; kbd_buf[len + 1] = 0; snd_tap(); }
                return;
            }
        }
    }
    if (in_r(tx, ty, mx + 20, my + 314, 110, 42)) { kbd_shift = !kbd_shift; snd_tap(); }
    else if (in_r(tx, ty, mx + 140, my + 314, 130, 42)) { int l = (int)strlen(kbd_buf); if (l > 0) kbd_buf[l - 1] = 0; snd_tap(); }
    else if (in_r(tx, ty, mx + 280, my + 314, 110, 42)) { kbd_buf[0] = 0; snd_tap(); }
    else if (in_r(tx, ty, mx + 470, my + 314, 120, 42)) { kbd_open = 0; snd_tap(); }
    else if (in_r(tx, ty, mx + 600, my + 314, 130, 42)) {
        if (kbd_target) { snprintf(kbd_target, (size_t)kbd_max, "%s", kbd_buf); cfg_save(); }
        kbd_open = 0; snd_ok();
    }
}

static void draw_tile_editor_modal(void) {
    domo_tile_t *t = &tiles[edit_tile_idx];
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 180);
    int mx = 97, my = 62, mw = 660, mh = 356;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, TH.accent);

    char ttl[48]; snprintf(ttl, sizeof ttl, "Editer la tuile #%d (%s)", edit_tile_idx + 1, t->label);
    gfx_text(&font_body, mx + 22, my + 34, ttl, TH.accent);
    draw_btn(mx + mw - 122, my + 12, 100, 32, "Fermer (B)", TH.card2, TH.txt, 0);

    gfx_text(&font_small, mx + 22, my + 72, "Nom :", TH.sub);
    gfx_rrect(mx + 22, my + 80, 290, 34, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 22, my + 80, 290, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, mx + 32, my + 102, 270, t->label, TH.txt);

    gfx_text(&font_small, mx + 334, my + 72, "Sous-titre :", TH.sub);
    gfx_rrect(mx + 334, my + 80, 304, 34, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 334, my + 80, 304, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, mx + 344, my + 102, 284, t->sub, TH.txt);

    gfx_text(&font_small, mx + 22, my + 136, "Protocole :", TH.sub);
    for (int i = 0; i < 4; i++)
        draw_btn(mx + 22 + i * 156, my + 144, 148, 34, PROTO_NAMES[i],
                 t->proto == i ? TH.accent : TH.card, t->proto == i ? RGB(255,255,255) : TH.sub, t->proto == i);

    const char *tlbl = t->proto == ACT_HA_SVC ? "Service HA (ex: light/toggle) :"
                     : t->proto == ACT_MQTT   ? "Topic MQTT (ex: home/salon/light) :"
                                              : "URL HTTP (ex: http://192.168.1.50/...) :";
    gfx_text(&font_small, mx + 22, my + 200, tlbl, TH.sub);
    gfx_rrect(mx + 22, my + 208, 616, 34, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 22, my + 208, 616, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, mx + 32, my + 230, 596, t->target, TH.txt);

    gfx_text(&font_small, mx + 22, my + 264, "Payload JSON / MQTT (optionnel) :", TH.sub);
    gfx_rrect(mx + 22, my + 272, 616, 34, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 22, my + 272, 616, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, mx + 32, my + 294, 596, t->payload[0] ? t->payload : "(vide)", TH.txt);

    gfx_text(&font_small, mx + 22, my + 334, "Touchez un champ pour l'editer au clavier (sauvegarde auto dans /save/smarthome/config.ini).", TH.sub);
}

/* ===================== Drawing: Header & Footer ===================== */
static void draw_header(void) {
    px_t pbg = night_mode ? RGB(10, 4, 4) : TH.panel;
    px_t pbdr = night_mode ? RGB(54, 18, 18) : TH.bdr;
    px_t ptxt = night_mode ? RGB(220, 72, 62) : TH.txt;
    px_t pacc = night_mode ? RGB(180, 44, 38) : TH.accent;

    gfx_fill(0, 0, GFX_W, 50, pbg);
    gfx_fill(0, 49, GFX_W, 1, pbdr);

    /* Home + Sun Emblem */
    gfx_rrect(12, 7, 36, 36, 9, pacc, 256);
    int rpts[6] = { 18*16, 25*16, 30*16, 14*16, 42*16, 25*16 };
    gfx_poly(0, 0, rpts, 3, RGB(255, 255, 255));
    gfx_rrect(22, 24, 16, 12, 2, RGB(255, 255, 255), 256);
    gfx_text(&font_body, 56, 31, "Smart Home", ptxt);

    const char *tabs[4] = { "Tableau", "Meteo 5j", "Domotique", "Reglages" };
    for (int i = 0; i < 4; i++) {
        int bx = 196 + i * 118;
        int act = (tab == i);
        draw_btn(bx, 7, 112, 36, tabs[i], act ? pacc : (night_mode ? RGB(24, 10, 10) : TH.card),
                 act ? RGB(255, 255, 255) : (night_mode ? RGB(170, 68, 62) : TH.sub), act);
    }

    /* Battery / Dock AC + Night button */
    int chg = 0, bat = wup_battery(&chg);
    char bstr[20];
    if (bat >= 0) snprintf(bstr, sizeof bstr, "%d%%%s", bat, chg ? "+" : "");
    else strcpy(bstr, "Dock");
    gfx_rrect(676, 10, 62, 30, 7, night_mode ? RGB(24, 10, 10) : TH.card, 256);
    gfx_text_c(&font_small, 707, 30, bstr, chg ? TH.ok : ptxt);

    draw_btn(744, 10, 98, 30, night_mode ? "Jour (N)" : "Nuit (N)",
             night_mode ? RGB(150, 32, 28) : TH.card2, night_mode ? RGB(255, 220, 220) : TH.txt, night_mode);
}

static void draw_footer(uint32_t now_ms) {
    px_t pbg = night_mode ? RGB(10, 4, 4) : TH.panel;
    px_t pbdr = night_mode ? RGB(54, 18, 18) : TH.bdr;
    px_t psub = night_mode ? RGB(160, 60, 54) : TH.sub;

    gfx_fill(0, GFX_H - 28, GFX_W, 28, pbg);
    gfx_fill(0, GFX_H - 28, GFX_W, 1, pbdr);
    gfx_text(&font_small, 14, GFX_H - 9,
             "L/R Onglets  |  ZR Maj Meteo  |  X Nuit/Editer  |  Y Theme  |  HOME", psub);

    char right[40];
    snprintf(right, sizeof right, "%s  |  %s", wx.state == WX_LIVE ? "Open-Meteo OK" : "Apercu", pad_ip_str);
    int rw = gfx_text_w(&font_small, right);
    gfx_text(&font_small, GFX_W - rw - 14, GFX_H - 9, right, wx.state == WX_LIVE ? TH.ok : psub);

    if (now_ms < toast_until_ms && toast_msg[0]) {
        int tw = gfx_text_w(&font_small, toast_msg) + 34;
        if (tw > 780) tw = 780;
        int tx = (GFX_W - tw) / 2;
        gfx_rrect(tx, GFX_H - 68, tw, 34, 10, TH.card2, 245);
        gfx_rrect_outline(tx, GFX_H - 68, tw, 34, 10, 2, toast_col);
        gfx_text_c(&font_small, GFX_W / 2, GFX_H - 46, toast_msg, TH.txt);
    }
}

/* ===================== Tab 0: Dock Hub (Clock + Weather + 6 Quick Tiles + 5d Strip) ===================== */
static void render_tab_dashboard(void) {
    px_t pbg = night_mode ? RGB(14, 6, 6) : TH.panel;
    px_t pbd = night_mode ? RGB(58, 20, 20) : TH.bdr;
    px_t ptx = night_mode ? RGB(230, 74, 64) : TH.txt;
    px_t psu = night_mode ? RGB(160, 60, 54) : TH.sub;
    px_t pcd = night_mode ? RGB(24, 10, 10) : TH.card;

    /* Left Card: Big Dock Clock + Current Weather Hero */
    gfx_rrect(14, 60, 408, 256, 12, pbg, 256);
    gfx_rrect_outline(14, 60, 408, 256, 12, 1, pbd);

    time_t now_t = time(NULL);
    struct tm *tm = localtime(&now_t);
    char clk[16] = "15:45", dline[48] = "Station Dock Connectee";
    if (wup_time_known() && tm) {
        snprintf(clk, sizeof clk, "%02d:%02d", tm->tm_hour, tm->tm_min);
        int wd = (tm->tm_wday >= 0 && tm->tm_wday < 7) ? tm->tm_wday : 0;
        int mo = (tm->tm_mon >= 0 && tm->tm_mon < 12) ? tm->tm_mon : 0;
        snprintf(dline, sizeof dline, "%s %d %s %d", DAYS_FULL[wd], tm->tm_mday, MONTHS_FR[mo], tm->tm_year + 1900);
    }
    gfx_text(&font_big, 32, 118, clk, night_mode ? RGB(245, 76, 66) : TH.accent);
    gfx_text(&font_small, 32, 144, dline, psu);

    /* Divider */
    gfx_fill(30, 158, 376, 1, pbd);

    /* Current Weather inside Left Card */
    draw_wx_icon(68, 210, wx.code, 18);
    char tstr[20];
    snprintf(tstr, sizeof tstr, "%d.%d C", wx.temp_x10 / 10, abs(wx.temp_x10 % 10));
    gfx_text(&font_title, 112, 206, tstr, ptx);
    draw_trunc(&font_body, 224, 202, 186, wx.city, night_mode ? ptx : TH.accent);
    char cdesc[64];
    snprintf(cdesc, sizeof cdesc, "%s  |  Ressenti %d.%d C",
             wmo_label(wx.code), wx.feels_x10 / 10, abs(wx.feels_x10 % 10));
    draw_trunc(&font_small, 112, 232, 296, cdesc, psu);

    /* 3 mini metric pills */
    char m1[24], m2[24], m3[24];
    snprintf(m1, sizeof m1, "Hum %d%%", wx.hum_pct);
    snprintf(m2, sizeof m2, "Vent %d km/h", wx.wind_kmh);
    snprintf(m3, sizeof m3, "%d hPa", wx.press_hpa);
    const char *ms[3] = { m1, m2, m3 };
    for (int i = 0; i < 3; i++) {
        gfx_rrect(30 + i * 127, 266, 120, 34, 8, pcd, 256);
        gfx_text_c(&font_small, 30 + i * 127 + 60, 288, ms[i], ptx);
    }

    /* Right Card: 6 Quick Domotique Controls (2 cols x 3 rows) */
    gfx_rrect(434, 60, 406, 256, 12, pbg, 256);
    gfx_rrect_outline(434, 60, 406, 256, 12, 1, pbd);
    gfx_text(&font_small, 450, 82, "Commandes Rapides Domotique (1 clic)", night_mode ? ptx : TH.accent);

    for (int i = 0; i < 6; i++) {
        int col = i % 2, row = i / 2;
        int bx = 448 + col * 192, by = 94 + row * 71;
        domo_tile_t *t = &tiles[i];
        px_t kc = night_mode ? RGB(190, 56, 48) : RGB(t->r, t->g, t->b);
        px_t fill = t->is_on ? gfx_mix(pcd, kc, 78) : pcd;
        gfx_rrect(bx, by, 184, 62, 10, fill, 256);
        gfx_rrect_outline(bx, by, 184, 62, 10, t->is_on ? 2 : 1, t->is_on ? kc : pbd);

        d2_disc(bx + 26, by + 31, 16, gfx_mix(TH.bg, kc, 42), 256);
        draw_tile_icon(bx + 26, by + 31, t->icon, kc);
        draw_trunc(&font_small, bx + 50, by + 27, 114, t->label, ptx);
        draw_trunc(&font_small, bx + 50, by + 46, 114, t->is_on ? "ACTIF (ON)" : t->sub, t->is_on ? kc : psu);
        d2_disc(bx + 170, by + 14, 4, t->is_on ? TH.ok : pbd, 256);
    }

    /* Bottom Strip: 5-Day Forecast Cards */
    gfx_rrect(14, 326, 826, 116, 12, pbg, 256);
    gfx_rrect_outline(14, 326, 826, 116, 12, 1, pbd);
    for (int i = 0; i < 5; i++) {
        int fx = 24 + i * 162;
        gfx_rrect(fx, 336, 154, 96, 10, pcd, 256);
        gfx_text(&font_small, fx + 12, 356, wx.days[i].day_lbl, ptx);
        char rp[12]; snprintf(rp, sizeof rp, "%d%%", wx.days[i].rain_pct);
        int rw = gfx_text_w(&font_small, rp);
        gfx_text(&font_small, fx + 144 - rw, 356, rp, night_mode ? psu : TH.accent);

        draw_wx_icon(fx + 38, 392, wx.days[i].code, 12);
        char tmx[16], tmn[16];
        snprintf(tmx, sizeof tmx, "%d C", (wx.days[i].tmax_x10 + 5) / 10);
        snprintf(tmn, sizeof tmn, "%d C", (wx.days[i].tmin_x10 + 5) / 10);
        gfx_text(&font_body,  fx + 74, 390, tmx, ptx);
        gfx_text(&font_small, fx + 74, 412, tmn, psu);
    }
}

/* ===================== Tab 1: Meteo 5 Jours Detaillee ===================== */
static void render_tab_weather(void) {
    /* Top city quick selector bar */
    draw_card(14, 60, 826, 52);
    for (int i = 0; i < 7; i++) {
        int bx = 24 + i * 102;
        draw_btn(bx, 70, 96, 32, CITIES[i].name,
                 city_idx == i ? TH.accent : TH.card,
                 city_idx == i ? RGB(255, 255, 255) : TH.sub, city_idx == i);
    }
    draw_btn(742, 70, 88, 32, "Maj (ZR)", TH.ok, RGB(255, 255, 255), 0);

    /* Middle: 5 detailed day cards */
    for (int i = 0; i < 5; i++) {
        int fx = 14 + i * 167;
        draw_card(fx, 122, 158, 176);
        gfx_text_c(&font_body, fx + 79, 148, wx.days[i].day_lbl, TH.accent);
        draw_wx_icon(fx + 79, 186, wx.days[i].code, 15);
        draw_trunc_c(&font_small, fx + 79, 224, 144, wmo_label(wx.days[i].code), TH.sub);

        char tline[28], rline[28];
        snprintf(tline, sizeof tline, "%d.%d / %d.%d C",
                 wx.days[i].tmax_x10 / 10, abs(wx.days[i].tmax_x10 % 10),
                 wx.days[i].tmin_x10 / 10, abs(wx.days[i].tmin_x10 % 10));
        snprintf(rline, sizeof rline, "Pluie %d%%  | %dkm/h", wx.days[i].rain_pct, wx.days[i].wind_kmh);
        gfx_text_c(&font_small, fx + 79, 250, tline, TH.txt);
        gfx_text_c(&font_small, fx + 79, 272, rline, TH.sub);

        /* Rain probability mini bar */
        gfx_rrect(fx + 14, 282, 130, 6, 3, TH.bg, 256);
        int rw = (130 * wx.days[i].rain_pct) / 100;
        if (rw > 3) gfx_rrect(fx + 14, 282, rw, 6, 3, TH.accent, 256);
    }

    /* Bottom: 5-Day Min/Max Temperature Curve */
    draw_card(14, 308, 826, 134);
    char chdr[88];
    snprintf(chdr, sizeof chdr, "Courbe Temperatures 5 Jours - %s (%s, %s)", wx.city, wx.lat, wx.lon);
    gfx_text(&font_small, 30, 330, chdr, TH.txt);
    gfx_fill(634, 320, 12, 6, TH.sun);    gfx_text(&font_small, 652, 329, "Max C", TH.sub);
    gfx_fill(730, 320, 12, 6, TH.accent); gfx_text(&font_small, 748, 329, "Min C", TH.sub);

    int gx = 46, gy = 342, gw = 760, gh = 86;
    gfx_rrect(gx, gy, gw, gh, 8, TH.bg, 256);
    int lo = 999, hi = -999;
    for (int i = 0; i < 5; i++) {
        if (wx.days[i].tmin_x10 < lo) lo = wx.days[i].tmin_x10;
        if (wx.days[i].tmax_x10 > hi) hi = wx.days[i].tmax_x10;
    }
    lo -= 20; hi += 20;
    if (hi <= lo) hi = lo + 100;

    int px_max[5], py_max[5], px_min[5], py_min[5];
    for (int i = 0; i < 5; i++) {
        px_max[i] = px_min[i] = gx + 54 + (i * (gw - 108)) / 4;
        py_max[i] = gy + gh - 12 - ((wx.days[i].tmax_x10 - lo) * (gh - 24)) / (hi - lo);
        py_min[i] = gy + gh - 12 - ((wx.days[i].tmin_x10 - lo) * (gh - 24)) / (hi - lo);
    }
    for (int i = 0; i < 4; i++) {
        d2_line(px_max[i], py_max[i], px_max[i + 1], py_max[i + 1], 2, TH.sun, 256);
        d2_line(px_min[i], py_min[i], px_min[i + 1], py_min[i + 1], 2, TH.accent, 256);
    }
    for (int i = 0; i < 5; i++) {
        d2_disc(px_max[i], py_max[i], 5, TH.sun, 256);
        d2_disc(px_min[i], py_min[i], 5, TH.accent, 256);
        char lbl[12];
        snprintf(lbl, sizeof lbl, "%dC", (wx.days[i].tmax_x10 + 5) / 10);
        gfx_text_c(&font_small, px_max[i], py_max[i] - 8, lbl, TH.sun);
    }
}

/* ===================== Tab 2: Domotique 12 Tiles (4x3) ===================== */
static void render_tab_domo(void) {
    gfx_text(&font_small, 18, 76,
             edit_mode ? "MODE EDITION : touchez une tuile pour modifier son action"
                       : "Domotique Wi-Fi (HTTP / HA / MQTT / ESP32) - touchez une tuile",
             edit_mode ? TH.warn : TH.sub);
    draw_btn(684, 56, 156, 28, edit_mode ? "Terminer Edition" : "Editer Tuiles (X)",
             edit_mode ? TH.warn : TH.card2, edit_mode ? RGB(12, 16, 24) : TH.txt, edit_mode);

    for (int i = 0; i < NUM_TILES; i++) {
        int col = i % 4, row = i / 4;
        int x = 14 + col * 209, y = 92 + row * 116;
        int w = 199, h = 106;
        domo_tile_t *t = &tiles[i];
        px_t kc = RGB(t->r, t->g, t->b);
        px_t fill = t->is_on ? gfx_mix(TH.card, kc, 76) : TH.panel;

        gfx_rrect(x, y, w, h, 12, fill, 256);
        gfx_rrect_outline(x, y, w, h, 12, (t->is_on || edit_mode) ? 2 : 1,
                          edit_mode ? TH.warn : (t->is_on ? kc : TH.bdr));

        /* Protocol badge top-left & status LED top-right */
        gfx_rrect(x + 10, y + 10, 48, 20, 5, gfx_mix(TH.bg, kc, 55), 256);
        gfx_text_c(&font_small, x + 34, y + 25, PROTO_NAMES[t->proto & 3], kc);
        d2_disc(x + w - 16, y + 18, 5, t->is_on ? TH.ok : TH.bdr, 256);

        d2_disc(x + w / 2, y + 40, 17, gfx_mix(TH.bg, kc, 45), 256);
        draw_tile_icon(x + w / 2, y + 40, t->icon, kc);

        draw_trunc_c(&font_small, x + w / 2, y + 76, w - 16, t->label, TH.txt);
        draw_trunc_c(&font_small, x + w / 2, y + 95, w - 16, t->is_on ? "ALLUME (ON)" : t->sub, t->is_on ? kc : TH.sub);
    }
}

/* ===================== Tab 3: Reglages (HA / MQTT / Themes / Dock) ===================== */
static void render_tab_settings(void) {
    /* Left Card: Home Assistant & MQTT Broker */
    draw_card(14, 60, 466, 382);
    gfx_text(&font_body, 30, 88, "Passerelles Domotique (LAN Wi-Fi)", TH.accent);

    gfx_text(&font_small, 30, 118, "URL Home Assistant (touchez pour editer) :", TH.sub);
    gfx_rrect(30, 126, 434, 34, 8, TH.bg, 256);
    gfx_rrect_outline(30, 126, 434, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, 40, 148, 414, ha_url, TH.txt);

    gfx_text(&font_small, 30, 178, "Token Home Assistant (Bearer Long-Lived) :", TH.sub);
    gfx_rrect(30, 186, 434, 34, 8, TH.bg, 256);
    gfx_rrect_outline(30, 186, 434, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, 40, 208, 414, ha_token[0] ? "******** (configure)" : "(non defini - touchez pour saisir)", TH.txt);

    gfx_text(&font_small, 30, 240, "Broker MQTT (IP / Hote) & Port :", TH.sub);
    gfx_rrect(30, 248, 314, 34, 8, TH.bg, 256);
    gfx_rrect_outline(30, 248, 314, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, 40, 270, 294, mqtt_host, TH.txt);
    gfx_rrect(354, 248, 110, 34, 8, TH.bg, 256);
    gfx_rrect_outline(354, 248, 110, 34, 8, 1, TH.bdr);
    gfx_text_c(&font_small, 409, 270, mqtt_port, TH.txt);

    gfx_text(&font_small, 30, 302, "Utilisateur & Mot de passe MQTT (optionnel) :", TH.sub);
    gfx_rrect(30, 310, 210, 34, 8, TH.bg, 256);
    gfx_rrect_outline(30, 310, 210, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, 40, 332, 190, mqtt_user[0] ? mqtt_user : "(anonyme)", TH.txt);
    gfx_rrect(254, 310, 210, 34, 8, TH.bg, 256);
    gfx_rrect_outline(254, 310, 210, 34, 8, 1, TH.bdr);
    draw_trunc(&font_small, 264, 332, 190, mqtt_pass[0] ? "********" : "(sans mdp)", TH.txt);

    gfx_text(&font_small, 30, 376, "Fichier editable depuis PC / Console Web :", TH.sub);
    gfx_text(&font_small, 30, 398, "/save/smarthome/config.ini", TH.ok);
    gfx_text(&font_small, 30, 420, "Astuce : ideale pour coller un long token Home Assistant !", TH.sub);

    /* Right Card: Dock Display, Themes & Reset */
    draw_card(494, 60, 346, 382);
    gfx_text(&font_body, 510, 88, "Affichage Dock & Preferences", TH.accent);

    gfx_text(&font_small, 510, 122, "Theme d'interface :", TH.sub);
    for (int i = 0; i < 3; i++) {
        draw_btn(510 + i * 106, 132, 98, 38, THEMES[i].name,
                 theme_idx == i ? TH.accent : TH.card,
                 theme_idx == i ? RGB(255, 255, 255) : TH.sub, theme_idx == i);
    }

    gfx_text(&font_small, 510, 198, "Luminosite ecran GamePad :", TH.sub);
    draw_btn(510, 208, 90, 40, "-10%", TH.card2, TH.txt, 0);
    char bs[16]; snprintf(bs, sizeof bs, "%d%%", bl_pct);
    gfx_rrect(610, 208, 114, 40, 8, TH.bg, 256);
    gfx_text_c(&font_body, 667, 234, bs, TH.txt);
    draw_btn(734, 208, 90, 40, "+10%", TH.card2, TH.txt, 0);

    draw_btn(510, 270, 314, 44, night_mode ? "Desactiver Mode Nuit Chevet" : "Activer Mode Nuit Chevet (15%)",
             night_mode ? TH.err : TH.purple, RGB(255, 255, 255), night_mode);

    draw_btn(510, 326, 314, 42, "Actualiser Meteo Open-Meteo", TH.ok, RGB(255, 255, 255), 0);
    draw_btn(510, 380, 314, 42, "Reinitialiser 12 tuiles par defaut", TH.card2, TH.warn, 0);
}

/* ===================== Main Loop ===================== */
int main(void) {
    wup_screen();
    sfx_init();
    load_demo_weather();
    init_default_tiles();

    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET)) theme_idx = (ho->ui & WUP_UI_DARK) ? 0 : 1;
    orig_bl = wup_backlight_level();
    if (orig_bl < 20) orig_bl = 80;
    bl_pct = orig_bl;

    cfg_load();

    net_lock = wup_sem_new(1, 1);
    net_tid = wup_thread_start(net_worker, NULL, 16384, -1);

    uint32_t start_us = wup_us();
    uint32_t last_draw_ms = 0;
    int was_touch = 0, dirty = 1;

#ifdef HOME_SHOT_VIEW
    if (HOME_SHOT_VIEW == 1) { tab = 0; tiles[0].is_on = 1; tiles[2].is_on = 1; }
    else if (HOME_SHOT_VIEW == 2) { tab = 1; }
    else if (HOME_SHOT_VIEW == 3) { tab = 2; tiles[0].is_on = 1; tiles[1].is_on = 1; tiles[4].is_on = 1; }
#endif

    for (;;) {
        uint32_t up_ms = (wup_us() - start_us) / 1000u;

        if (led_until_ms && up_ms >= led_until_ms) { wup_home_led(0); led_until_ms = 0; }
        if (rumble_until_ms && up_ms >= rumble_until_ms) { wup_rumble(0); rumble_until_ms = 0; }

        /* Check background worker toast */
        wup_sem_wait(net_lock, -1);
        if (toast_pending) {
            snprintf(toast_msg, sizeof toast_msg, "%s", pending_toast_msg);
            toast_col = pending_toast_ok ? TH.ok : TH.err;
            toast_until_ms = up_ms + 3200u;
            toast_pending = 0;
            dirty = 1;
            wup_home_led(pending_toast_ok ? 75 : 100);
            led_until_ms = up_ms + 260u;
            if (pending_toast_ok) snd_ok(); else snd_err();
        }
        wup_sem_signal(net_lock);

        unsigned p = wup_repeat();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;

        if (kbd_open) {
            if (p || clicked) { handle_kbd_input(p, clicked, tx, ty); dirty = 1; }
        } else if (edit_tile_idx >= 0) {
            if (p & WUP_B) { edit_tile_idx = -1; snd_tap(); dirty = 1; }
            else if (clicked) {
                int mx = 97, my = 62, mw = 660;
                domo_tile_t *t = &tiles[edit_tile_idx];
                if (in_r(tx, ty, mx + mw - 122, my + 12, 100, 32)) { edit_tile_idx = -1; snd_tap(); }
                else if (in_r(tx, ty, mx + 22, my + 80, 290, 34)) { open_kbd("Nom de la tuile", t->label, sizeof t->label); snd_tap(); }
                else if (in_r(tx, ty, mx + 334, my + 80, 304, 34)) { open_kbd("Sous-titre de la tuile", t->sub, sizeof t->sub); snd_tap(); }
                else if (in_r(tx, ty, mx + 22, my + 208, 616, 34)) { open_kbd("URL / Service HA / Topic MQTT", t->target, sizeof t->target); snd_tap(); }
                else if (in_r(tx, ty, mx + 22, my + 272, 616, 34)) { open_kbd("Payload JSON / MQTT", t->payload, sizeof t->payload); snd_tap(); }
                else {
                    for (int i = 0; i < 4; i++) {
                        if (in_r(tx, ty, mx + 22 + i * 156, my + 144, 148, 34)) {
                            t->proto = (uint8_t)i; cfg_save(); snd_tap();
                        }
                    }
                }
                dirty = 1;
            }
        } else {
            if (p || clicked) dirty = 1;
            if (p & WUP_L) { tab = (tab + 3) % 4; edit_mode = 0; snd_tap(); }
            if (p & WUP_R) { tab = (tab + 1) % 4; edit_mode = 0; snd_tap(); }
            if (p & WUP_Y) { theme_idx = (theme_idx + 1) % 3; night_mode = 0; wup_backlight(bl_pct); cfg_save(); snd_tap(); }
            if (p & WUP_ZR) { wx_refresh_req = 1; snd_tap(); }
            if (p & WUP_X) {
                if (tab == 2) { edit_mode = !edit_mode; snd_tap(); }
                else { night_mode = !night_mode; wup_backlight(night_mode ? 15 : bl_pct); snd_tap(); }
            }

            if (clicked) {
                /* Header tabs & Night button */
                for (int i = 0; i < 4; i++) {
                    if (in_r(tx, ty, 196 + i * 118, 7, 112, 36)) { tab = i; edit_mode = 0; snd_tap(); }
                }
                if (in_r(tx, ty, 744, 10, 98, 30)) {
                    night_mode = !night_mode; wup_backlight(night_mode ? 15 : bl_pct); snd_tap();
                }

                if (tab == 0) {
                    /* 6 Quick Domotique tiles */
                    for (int i = 0; i < 6; i++) {
                        int bx = 448 + (i % 2) * 192, by = 94 + (i / 2) * 71;
                        if (in_r(tx, ty, bx, by, 184, 62)) {
                            tile_req_idx = i;
                            wup_rumble(1); rumble_until_ms = up_ms + 30u;
                            snd_tap();
                        }
                    }
                    /* Tap 5-day strip -> jump to Meteo 5j */
                    if (in_r(tx, ty, 14, 326, 826, 116)) { tab = 1; snd_tap(); }
                } else if (tab == 1) {
                    for (int i = 0; i < 7; i++) {
                        if (in_r(tx, ty, 24 + i * 102, 70, 96, 32)) {
                            city_idx = i; cfg_save(); wx_refresh_req = 1; snd_tap();
                        }
                    }
                    if (in_r(tx, ty, 742, 70, 88, 32)) { wx_refresh_req = 1; snd_tap(); }
                } else if (tab == 2) {
                    if (in_r(tx, ty, 684, 56, 156, 28)) { edit_mode = !edit_mode; snd_tap(); }
                    for (int i = 0; i < NUM_TILES; i++) {
                        int x = 14 + (i % 4) * 209, y = 92 + (i / 4) * 116;
                        if (in_r(tx, ty, x, y, 199, 106)) {
                            if (edit_mode) { edit_tile_idx = i; snd_tap(); }
                            else { tile_req_idx = i; wup_rumble(1); rumble_until_ms = up_ms + 30u; snd_tap(); }
                        }
                    }
                } else if (tab == 3) {
                    if (in_r(tx, ty, 30, 126, 434, 34)) { open_kbd("URL Home Assistant", ha_url, sizeof ha_url); snd_tap(); }
                    else if (in_r(tx, ty, 30, 186, 434, 34)) { open_kbd("Token Home Assistant (Bearer)", ha_token, sizeof ha_token); snd_tap(); }
                    else if (in_r(tx, ty, 30, 248, 314, 34)) { open_kbd("IP / Hote Broker MQTT", mqtt_host, sizeof mqtt_host); snd_tap(); }
                    else if (in_r(tx, ty, 354, 248, 110, 34)) { open_kbd("Port MQTT", mqtt_port, sizeof mqtt_port); snd_tap(); }
                    else if (in_r(tx, ty, 30, 310, 210, 34)) { open_kbd("Utilisateur MQTT", mqtt_user, sizeof mqtt_user); snd_tap(); }
                    else if (in_r(tx, ty, 254, 310, 210, 34)) { open_kbd("Mot de passe MQTT", mqtt_pass, sizeof mqtt_pass); snd_tap(); }
                    for (int i = 0; i < 3; i++) {
                        if (in_r(tx, ty, 510 + i * 106, 132, 98, 38)) {
                            theme_idx = i; night_mode = 0; wup_backlight(bl_pct); cfg_save(); snd_tap();
                        }
                    }
                    if (in_r(tx, ty, 510, 208, 90, 40)) { bl_pct = bl_pct > 20 ? bl_pct - 10 : 10; night_mode = 0; wup_backlight(bl_pct); snd_tap(); }
                    else if (in_r(tx, ty, 734, 208, 90, 40)) { bl_pct = bl_pct < 100 ? bl_pct + 10 : 100; night_mode = 0; wup_backlight(bl_pct); snd_tap(); }
                    else if (in_r(tx, ty, 510, 270, 314, 44)) { night_mode = !night_mode; wup_backlight(night_mode ? 15 : bl_pct); snd_tap(); }
                    else if (in_r(tx, ty, 510, 326, 314, 42)) { wx_refresh_req = 1; snd_ok(); }
                    else if (in_r(tx, ty, 510, 380, 314, 42)) { init_default_tiles(); cfg_save(); snd_ok(); }
                }
            }
        }

        if (dirty || (toast_until_ms && up_ms >= toast_until_ms) || up_ms - last_draw_ms >= 1000u) {
            if (toast_until_ms && up_ms >= toast_until_ms) toast_until_ms = 0;
            last_draw_ms = up_ms;
            dirty = 0;

            gfx_fill(0, 0, GFX_W, GFX_H, night_mode ? RGB(4, 0, 0) : TH.bg);
            draw_header();
            if (tab == 0) render_tab_dashboard();
            else if (tab == 1) render_tab_weather();
            else if (tab == 2) render_tab_domo();
            else render_tab_settings();
            draw_footer(up_ms);
            if (edit_tile_idx >= 0) draw_tile_editor_modal();
            if (kbd_open) draw_kbd_modal();
            gfx_present_all();
        }
        wup_sleep(16);
    }

    net_quit = 1;
    if (net_tid >= 0) {
        if (wup_thread_join(net_tid, 400)) wup_thread_kill(net_tid);
    }
    if (net_lock >= 0) wup_sem_free(net_lock);
    wup_rumble(0);
    wup_home_led(0);
    wup_backlight(orig_bl);
    sfx_close();
    return 0;
}
