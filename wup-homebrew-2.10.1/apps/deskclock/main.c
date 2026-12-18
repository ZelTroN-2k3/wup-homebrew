/* Horloge de bureau / Station de charge + Meteo locale Wi-Fi (HTTPS sans cle).
 * Grande horloge numerique 7 segments adaptee au socle Wii U, date en francais,
 * indicateur de charge / batterie, 5 themes, Mode Nuit (rouge tamise + retroeclairage 15%)
 * et meteo locale automatique (ipwho.is / ipapi.co + Open-Meteo HTTPS). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wup.h"
#include "wup_hw.h"
#include "wup_https.h"

WUP_APP("Horloge Bureau");

static const uint8_t SEG7[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};
static const char *const DAYS[7] = { "Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi" };
static const char *const MONTHS[12] = {
    "Janvier", "Fevrier", "Mars", "Avril", "Mai", "Juin",
    "Juillet", "Aout", "Septembre", "Octobre", "Novembre", "Decembre"
};

static const struct { const char *name; rgb24_t bg0, bg1; px_t dig, dim; } THEMES[5] = {
    { "Wii U",    C24(8, 16, 28),  C24(14, 28, 46), RGB(0, 195, 245),   RGB(22, 46, 70) },
    { "Emeraude", C24(6, 20, 16),  C24(10, 34, 26), RGB(46, 230, 140),  RGB(20, 52, 38) },
    { "Ambre",    C24(24, 14, 6),  C24(38, 22, 10), RGB(255, 178, 56),  RGB(58, 36, 16) },
    { "Violet",   C24(18, 10, 28), C24(32, 18, 50), RGB(192, 128, 255), RGB(46, 28, 68) },
    { "Blanc",    C24(14, 16, 20), C24(24, 28, 34), RGB(242, 246, 252), RGB(42, 48, 58) },
};

/* ---- Live weather state (updated from background thread) */
enum { WX_NONE = 0, WX_LOADING, WX_OK, WX_OFFLINE, WX_ERR };
static volatile int wx_state = WX_LOADING;
static volatile int wx_dirty = 1;
static volatile int wx_stop = 0;
static volatile int wx_want_refresh = 1;
static char wx_city[40];
static char wx_temp[16];
static char wx_wind[16];
static int wx_code = -1;

typedef struct { char *b; int n, max; } body_t;
static int wx_collect(void *arg, const uint8_t *d, size_t n, long long total) {
    body_t *b = arg; (void)total;
    if (wx_stop) return 1;
    for (size_t i = 0; i < n; i++) {
        if (b->n >= b->max - 1) return 1;
        b->b[b->n++] = (char)d[i];
    }
    b->b[b->n] = 0;
    return 0;
}
static int wx_get(const char *url, char *out, int max) {
    body_t b = { out, 0, max }; out[0] = 0;
    wup_https_opts o = { 0 };
    o.timeout_ms = 9000;
    return wup_https_get(url, &o, wx_collect, &b) == 200 ? b.n : -1;
}
static int json_str(const char *json, const char *key, char *out, int cap) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(json, pat);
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
        /* Keep ASCII-safe characters for gfx font_body/font_small */
        out[o++] = (c >= 32 && c <= 126) ? (char)c : ' ';
    }
    out[o] = 0;
    return o > 0;
}
static int json_num(const char *json, const char *key, char *out, int cap) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    p++; while (*p == ' ' || *p == '\t') p++;
    int o = 0;
    while ((*p == '-' || *p == '.' || (*p >= '0' && *p <= '9')) && o + 1 < cap) out[o++] = *p++;
    out[o] = 0;
    return o > 0;
}
static const char *wmo_text(int c) {
    if (c == 0) return "Ensoleille";
    if (c <= 2) return "Peu nuageux";
    if (c == 3) return "Couvert";
    if (c == 45 || c == 48) return "Brouillard";
    if (c >= 51 && c <= 57) return "Bruine";
    if (c >= 61 && c <= 67) return "Pluie";
    if (c >= 71 && c <= 77) return "Neige";
    if (c >= 80 && c <= 82) return "Averses";
    if (c >= 85 && c <= 86) return "Averses neige";
    if (c >= 95) return "Orage";
    return "Variable";
}

static void wx_thread_fn(void *arg) {
    (void)arg;
    static char buf[1536];
    static char lat[20], lon[20];
    int net_ok = (wup_net_init() == 0);
    if (!net_ok) {
        wx_state = WX_OFFLINE; wx_dirty = 1;
        return;
    }
    /* Wait briefly for time (needed for TLS certificate validation) */
    if (!wup_time_known()) wup_https_time();

    while (!wx_stop) {
        if (wx_want_refresh) {
            wx_want_refresh = 0;
            if (wx_state != WX_OK) { wx_state = WX_LOADING; wx_dirty = 1; }
            if (!wup_time_known()) wup_https_time();

            /* 1) Auto-locate via IP (once per run, or retry if missing) */
            if (!lat[0] || !lon[0]) {
                if (wx_get("https://ipwho.is/?fields=city,latitude,longitude", buf, sizeof buf) > 0) {
                    json_str(buf, "city", wx_city, sizeof wx_city);
                    json_num(buf, "latitude", lat, sizeof lat);
                    json_num(buf, "longitude", lon, sizeof lon);
                }
                if ((!lat[0] || !lon[0]) && !wx_stop) {
                    if (wx_get("https://ipapi.co/json/", buf, sizeof buf) > 0) {
                        json_str(buf, "city", wx_city, sizeof wx_city);
                        json_num(buf, "latitude", lat, sizeof lat);
                        json_num(buf, "longitude", lon, sizeof lon);
                    }
                }
            }

            /* 2) Fetch live weather from Open-Meteo (free HTTPS, no API key) */
            int ok = 0;
            if (lat[0] && lon[0] && !wx_stop) {
                char url[220];
                snprintf(url, sizeof url,
                         "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,weather_code,wind_speed_10m",
                         lat, lon);
                if (wx_get(url, buf, sizeof buf) > 0) {
                    const char *cur = strstr(buf, "\"current\"");
                    if (cur) {
                        char tbuf[16] = "", wbuf[16] = "", cbuf[16] = "";
                        if (json_num(cur, "temperature_2m", tbuf, sizeof tbuf)) {
                            json_num(cur, "wind_speed_10m", wbuf, sizeof wbuf);
                            json_num(cur, "weather_code", cbuf, sizeof cbuf);
                            /* Round temperature & wind cleanly to nearest integer or 1 decimal */
                            snprintf(wx_temp, sizeof wx_temp, "%s C", tbuf);
                            snprintf(wx_wind, sizeof wx_wind, "%s km/h", wbuf[0] ? wbuf : "0");
                            wx_code = cbuf[0] ? atoi(cbuf) : 0;
                            ok = 1;
                        }
                    }
                }
            }
            wx_state = ok ? WX_OK : WX_ERR;
            wx_dirty = 1;
        }
        /* Sleep 15 minutes in small steps so exit & manual refresh respond immediately */
        for (int s = 0; s < 15 * 60 * 5 && !wx_stop && !wx_want_refresh; s++) wup_thread_sleep(200);
        if (!wx_stop && !wx_want_refresh) wx_want_refresh = 1;
    }
}

/* ---- Drawing helpers */
static void draw_digit(int x, int y, int w, int h, int th, int d, px_t on, px_t off) {
    uint8_t m = (d >= 0 && d <= 9) ? SEG7[d] : 0;
    int mid = y + h / 2 - th / 2;
    int hh = h / 2 - th - 4;
    gfx_rrect(x + th, y, w - 2 * th, th, th / 2, (m & 0x01) ? on : off, 256);
    gfx_rrect(x + th, y + h - th, w - 2 * th, th, th / 2, (m & 0x08) ? on : off, 256);
    gfx_rrect(x + th, mid, w - 2 * th, th, th / 2, (m & 0x40) ? on : off, 256);
    gfx_rrect(x, y + th + 2, th, hh, th / 2, (m & 0x20) ? on : off, 256);
    gfx_rrect(x + w - th, y + th + 2, th, hh, th / 2, (m & 0x02) ? on : off, 256);
    gfx_rrect(x, mid + th + 2, th, hh, th / 2, (m & 0x10) ? on : off, 256);
    gfx_rrect(x + w - th, mid + th + 2, th, hh, th / 2, (m & 0x04) ? on : off, 256);
}

static void draw_battery(int x, int y, int pct, int chg, int ac, px_t col, px_t dim) {
    gfx_rrect_outline(x, y, 52, 24, 5, 2, col);
    gfx_rrect(x + 52, y + 7, 4, 10, 2, col, 256);
    int fw = pct > 0 ? (pct * 44 / 100) : 0;
    if (fw > 44) fw = 44;
    px_t fc = chg ? RGB(46, 220, 120) : (pct <= 15 ? RGB(235, 68, 60) : col);
    if (fw > 0) gfx_rrect(x + 4, y + 4, fw, 16, 3, fc, 256);
    char s[40];
    if (chg) snprintf(s, sizeof s, "%d%%  En charge", pct);
    else if (ac) snprintf(s, sizeof s, "%d%%  Secteur (Plein)", pct);
    else snprintf(s, sizeof s, "%d%%", pct);
    gfx_text(&font_body, x + 66, y + 19, s, chg ? RGB(46, 220, 120) : dim);
}

static void draw_weather_icon(int cx, int cy, int code, int night, px_t fg) {
    px_t sun = night ? fg : RGB(255, 200, 48);
    px_t cld = night ? RGB(130, 35, 30) : RGB(210, 222, 236);
    px_t rain = night ? fg : RGB(64, 185, 250);
    if (code == 0) {
        gfx_circle(cx, cy, 13, sun, 256);
        for (int a = 0; a < 4; a++) {
            int dx = a == 0 ? 19 : a == 1 ? -19 : 0;
            int dy = a == 2 ? 19 : a == 3 ? -19 : 0;
            gfx_circle(cx + dx, cy + dy, 3, sun, 256);
        }
    } else if (code <= 2) {
        gfx_circle(cx - 8, cy - 6, 10, sun, 256);
        gfx_rrect(cx - 12, cy, 28, 12, 6, cld, 256);
        gfx_circle(cx - 2, cy, 9, cld, 256);
        gfx_circle(cx + 8, cy + 2, 7, cld, 256);
    } else if (code == 3 || code == 45 || code == 48) {
        gfx_rrect(cx - 18, cy - 2, 36, 14, 7, cld, 256);
        gfx_circle(cx - 6, cy - 4, 10, cld, 256);
        gfx_circle(cx + 7, cy - 2, 8, cld, 256);
    } else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95) {
        gfx_rrect(cx - 18, cy - 10, 36, 13, 6, cld, 256);
        gfx_circle(cx - 6, cy - 11, 9, cld, 256);
        gfx_circle(cx + 7, cy - 9, 8, cld, 256);
        if (code >= 95) {
            gfx_rrect(cx - 2, cy + 4, 5, 13, 2, sun, 256);
        } else {
            gfx_rrect(cx - 10, cy + 7, 3, 9, 1, rain, 256);
            gfx_rrect(cx,      cy + 9, 3, 9, 1, rain, 256);
            gfx_rrect(cx + 10, cy + 7, 3, 9, 1, rain, 256);
        }
    } else {
        /* Snow */
        gfx_rrect(cx - 18, cy - 10, 36, 13, 6, cld, 256);
        gfx_circle(cx - 6, cy - 11, 9, cld, 256);
        gfx_circle(cx - 9, cy + 10, 3, RGB(240, 248, 255), 256);
        gfx_circle(cx + 1, cy + 12, 3, RGB(240, 248, 255), 256);
        gfx_circle(cx + 11, cy + 10, 3, RGB(240, 248, 255), 256);
    }
}

int main(void) {
    wup_screen();
    const wup_handoff_t *ho = wup_handoff();
    int orig_light = (ho && ho->light > 0) ? (int)(ho->light - 1) : 70;
    if (orig_light < 10) orig_light = 70;

    int wx_tid = wup_thread_start(wx_thread_fn, NULL, 12288, -1);

    int theme = 0, night = 0, show_sec = 1;
    int last_sec = -1;
    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;
        int dirty = 0;

        if (pr & (WUP_X | WUP_L | WUP_R)) { night = !night; hw_backlight(night ? 15 : orig_light); dirty = 1; }
        if (pr & (WUP_Y | WUP_RIGHT)) { theme = (theme + 1) % 5; dirty = 1; }
        if (pr & WUP_LEFT) { theme = (theme + 4) % 5; dirty = 1; }
        if (pr & WUP_A) { show_sec = !show_sec; dirty = 1; }
        if (pr & (WUP_ZL | WUP_ZR)) { wx_want_refresh = 1; wx_state = WX_LOADING; dirty = 1; }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was) {
            if (ty >= 404) {
                if (tx < 284) { night = !night; hw_backlight(night ? 15 : orig_light); dirty = 1; }
                else if (tx < 568) { theme = (theme + 1) % 5; dirty = 1; }
                else break;
            } else if (ty >= 312 && ty < 394) {
                wx_want_refresh = 1; wx_state = WX_LOADING; dirty = 1;
            } else {
                show_sec = !show_sec; dirty = 1;
            }
        }
        t_was = td;

        int known = wup_time_known();
        time_t now = time(NULL);
        struct tm *tm = localtime(&now);
        int sec = tm ? tm->tm_sec : (int)((wup_us() / 1000000u) % 60u);
        if (sec != last_sec) { last_sec = sec; dirty = 1; }
        if (wx_dirty) { wx_dirty = 0; dirty = 1; }

        if (dirty) {
            if (night) gfx_fill(0, 0, GFX_W, GFX_H, RGB(4, 2, 2));
            else gfx_vgrad24(0, 0, GFX_W, GFX_H, THEMES[theme].bg0, THEMES[theme].bg1);

            px_t fg = night ? RGB(175, 28, 22) : THEMES[theme].dig;
            px_t dm = night ? RGB(28, 8, 8)    : THEMES[theme].dim;
            px_t tx_dim = night ? RGB(115, 32, 28) : RGB(175, 190, 210);
            px_t card_bg = night ? RGB(18, 6, 6) : RGB(20, 30, 44);

            /* Top bar: battery & charging stand status */
            int chg = 0, pct = wup_battery(&chg), ac = wup_power_ac();
            if (pct < 0) pct = 100;
            draw_battery(36, 20, pct, chg, ac, fg, tx_dim);
            if (ac) {
                gfx_rrect(GFX_W - 216, 16, 180, 32, 10, night ? RGB(28, 8, 8) : RGB(24, 54, 42), 256);
                gfx_text_c(&font_small, GFX_W - 126, 37, "STATION DE CHARGE", night ? fg : RGB(70, 230, 145));
            }

            /* Giant 7-segment clock */
            int hh = known && tm ? tm->tm_hour : 0;
            int mm = known && tm ? tm->tm_min  : 0;
            int ss = known && tm ? tm->tm_sec  : 0;
            const int dw = 104, dh = 166, th = 18, gap = 20, colon_w = 38;
            int total_w = 4 * dw + 2 * gap + colon_w + (show_sec ? 104 : 0);
            int sx = (GFX_W - total_w) / 2, sy = 76;

            draw_digit(sx, sy, dw, dh, th, hh / 10, fg, dm);
            draw_digit(sx + dw + gap, sy, dw, dh, th, hh % 10, fg, dm);
            int cx = sx + 2 * dw + gap + colon_w / 2;
            px_t col_c = (sec & 1) ? fg : dm;
            gfx_circle(cx, sy + dh / 3, 9, col_c, 256);
            gfx_circle(cx, sy + 2 * dh / 3, 9, col_c, 256);
            int mx = sx + 2 * dw + gap + colon_w;
            draw_digit(mx, sy, dw, dh, th, mm / 10, fg, dm);
            draw_digit(mx + dw + gap, sy, dw, dh, th, mm % 10, fg, dm);

            if (show_sec) {
                int sxx = mx + 2 * dw + gap + 18;
                draw_digit(sxx, sy + 92, 38, 74, 7, ss / 10, fg, dm);
                draw_digit(sxx + 46, sy + 92, 38, 74, 7, ss % 10, fg, dm);
            }

            /* Date line */
            char dline[64];
            if (known && tm) {
                int wd = (tm->tm_wday >= 0 && tm->tm_wday < 7) ? tm->tm_wday : 0;
                int mo = (tm->tm_mon >= 0 && tm->tm_mon < 12) ? tm->tm_mon : 0;
                snprintf(dline, sizeof dline, "%s %d %s %d", DAYS[wd], tm->tm_mday, MONTHS[mo], tm->tm_year + 1900);
            } else {
                snprintf(dline, sizeof dline, "Connectez le Wi-Fi dans le menu pour synchroniser l'heure");
            }
            gfx_text_c(&font_body, GFX_W / 2, 284, dline, tx_dim);

            /* Live Weather Card (y = 312..392) */
            gfx_rrect(36, 312, GFX_W - 72, 78, 16, card_bg, 256);
            if (wx_state == WX_OK) {
                draw_weather_icon(86, 351, wx_code, night, fg);
                gfx_text(&font_big, 134, 362, wx_temp, fg);
                char winfo[96];
                snprintf(winfo, sizeof winfo, "%s  |  Vent %s", wmo_text(wx_code), wx_wind);
                gfx_text(&font_body, 290, 344, wx_city[0] ? wx_city : "Meteo locale", night ? fg : RGB(240, 246, 252));
                gfx_text(&font_small, 290, 372, winfo, tx_dim);
                gfx_text(&font_small, GFX_W - 154, 356, "[ZR] Maj", tx_dim);
            } else if (wx_state == WX_LOADING) {
                gfx_text_c(&font_body, GFX_W / 2, 358, "Meteo locale : chargement en cours...", tx_dim);
            } else if (wx_state == WX_OFFLINE) {
                gfx_text_c(&font_body, GFX_W / 2, 358, "Meteo locale : connectez le Wi-Fi dans le menu", tx_dim);
            } else {
                gfx_text_c(&font_body, GFX_W / 2, 358, "Meteo indisponible (appuyez sur ZR pour reessayer)", tx_dim);
            }

            /* Bottom touchable pill buttons */
            gfx_rrect(36, 412, 240, 44, 12, card_bg, 256);
            gfx_text_c(&font_small, 156, 440, night ? "[X] Mode Jour" : "[X] Mode Nuit", fg);

            gfx_rrect(306, 412, 240, 44, 12, card_bg, 256);
            char ths[32]; snprintf(ths, sizeof ths, "[Y] Theme : %s", THEMES[theme].name);
            gfx_text_c(&font_small, 426, 440, ths, fg);

            gfx_rrect(576, 412, 240, 44, 12, card_bg, 256);
            gfx_text_c(&font_small, 696, 440, "[B / HOME] Quitter", tx_dim);

            gfx_present_all();
        }
        wup_sleep(30);
    }

    wx_stop = 1;
    if (wx_tid >= 0) {
        if (wup_thread_join(wx_tid, 250)) wup_thread_kill(wx_tid);
    }
    hw_backlight(orig_light);
    return 0;
}
