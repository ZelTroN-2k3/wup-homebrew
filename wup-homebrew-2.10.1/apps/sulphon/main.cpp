/* Sulphon Clock v1.3.0 — 12 Animated Clock Faces, Living Audio, Buddy, Alarm/Timer,
 * Auto Night Mode (23h-7h) & Automatic Homebrew Menu Screensaver for Wii U GamePad.
 * Ported from Sulphon OS (by Ishaan) to libwup / ARM926 854x480 60 FPS.
 */
#include "sulphon_shim.h"
#include "sulphon_audio.h"
#include "sulphon_faces.h"
extern "C" {
#include "wup_https.h"
}

WUP_APP("Sulphon Clock");

#define CFG_DIR  "/save/sulphon"
#define CFG_PATH "/save/sulphon/config.cfg"

/* ---- App state ---- */
static int g_view_mode = 0;      /* 0 = Station HD, 1 = Fullscreen 4x, 2 = Fullscreen 16:9 */
static int g_auto_cycle = 0;     /* 1 = auto-switch face every 30s */
static uint32_t g_last_cycle_ms = 0;
static int g_bright = 70;
static int g_orig_light = 70;
static int g_night_auto = 1;     /* 1 = Auto Night Mode (23h-7h: red theme + 15% brightness + quiet) */
static int g_panel = 0;          /* 0 = Controls sidebar, 1 = Alarm & Timer sidebar */
static int g_al_tone = 2;        /* 0..5 = Classic, Rising, Chime, Arcade, Gentle, Birds */
static int g_rumble_on = 1;      /* 1 = vibrate GamePad while ringing */
static bool g_saver_mode = false;
static uint32_t g_start_ms = 0;
static uint32_t g_ring_start_ms = 0, g_ring_last_beep = 0;
static int g_rumble_state = 0;
static char g_toast[64] = "";
static uint32_t g_toast_until = 0;

static const char* tone_name(int i) {
    static const char* const FR[6] = {"Classique", "Montant", "Carillon", "Arcade", "Doux", "Oiseaux"};
    static const char* const EN[6] = {"Classic", "Rising", "Chime", "Arcade", "Gentle", "Birds"};
    int k = (i >= 0 && i < 6) ? i : 0;
    return g_lang_fr ? FR[k] : EN[k];
}

/* Read the Wii U GamePad Homebrew Menu language setting directly from SPI flash (WCFG) */
static uint32_t wcfg_crc32(const uint8_t* p, uint32_t n) {
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static bool menu_lang_fr() {
    struct WcfgRec { uint32_t magic, version, seq, len, crc; uint8_t data[76]; };
    WcfgRec a = {}, b = {};
    auto rd = [](uint32_t addr, WcfgRec* r) -> bool {
        if (fs_flash_read(addr, r, sizeof *r) != 0) return false;
        return r->magic == 0x47464357u && r->version == 1 && r->len == 76 &&
               r->crc == wcfg_crc32(r->data, 76);
    };
    bool va = rd(0x000b0000u, &a), vb = rd(0x000b1000u, &b);
    if (!va && !vb) return true; /* default French */
    const WcfgRec* newest = (!vb || (va && a.seq >= b.seq)) ? &a : &b;
    return ((newest->data[0] >> 5) & 1) != 0; /* config_t::lang_fr = bit 5 of byte 0 */
}

static void show_toast(const char* msg) {
    snprintf(g_toast, sizeof g_toast, "%s", msg);
    g_toast_until = millis() + 2200;
}

static const char* wx_mode_name(int m) {
    static const char* const FR[7] = {"Reelle", "Soleil", "Nuages", "Pluie", "Neige", "Orage", "Brouillard"};
    static const char* const EN[7] = {"Live", "Sunny", "Cloudy", "Rain", "Snow", "Storm", "Fog"};
    int k = (m >= 0 && m < 7) ? m : 0;
    return g_lang_fr ? FR[k] : EN[k];
}
static const char* view_mode_name(int m) {
    static const char* const FR[3] = {"Station HD", "Plein Ecran 4x", "Plein Ecran 16:9"};
    static const char* const EN[3] = {"Desk Station", "Fullscreen 4x", "Fullscreen 16:9"};
    int k = (m >= 0 && m < 3) ? m : 0;
    return g_lang_fr ? FR[k] : EN[k];
}

/* ---- Config persistence (/save/sulphon/config.cfg) ---- */
static void cfg_load() {
    S.al[0] = {false, 7, 30, 0x7F};
    if (!wup_fs_ok()) return;
    char buf[384];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int face = S.face, theme = S.theme, vm = g_view_mode, ac = g_auto_cycle;
    int h24 = S.h24 ? 1 : 0, wxm = g_wx_override;
    int snd = sa_enabled, sky = bdSkyEnable ? 1 : 0, na = g_night_auto;
    int al_on = 0, al_h = 7, al_m = 30, al_t = g_al_tone, rmb = g_rumble_on;
    for (char* line = strtok(buf, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
        int v = 0;
        if (sscanf(line, "face=%d", &v) == 1 && v >= 0 && v < FACE_N) face = v;
        else if (sscanf(line, "theme=%d", &v) == 1 && v >= 0 && v < THEME_N) theme = v;
        else if (sscanf(line, "view=%d", &v) == 1 && v >= 0 && v < 3) vm = v;
        else if (sscanf(line, "cycle=%d", &v) == 1) ac = v ? 1 : 0;
        else if (sscanf(line, "h24=%d", &v) == 1) h24 = v ? 1 : 0;
        else if (sscanf(line, "wx=%d", &v) == 1 && v >= 0 && v < 7) wxm = v;
        else if (sscanf(line, "sound=%d", &v) == 1) snd = v ? 1 : 0;
        else if (sscanf(line, "sky=%d", &v) == 1) sky = v ? 1 : 0;
        else if (sscanf(line, "night_auto=%d", &v) == 1) na = v ? 1 : 0;
        else if (sscanf(line, "al_on=%d", &v) == 1) al_on = v ? 1 : 0;
        else if (sscanf(line, "al_h=%d", &v) == 1 && v >= 0 && v < 24) al_h = v;
        else if (sscanf(line, "al_m=%d", &v) == 1 && v >= 0 && v < 60) al_m = v;
        else if (sscanf(line, "al_tone=%d", &v) == 1 && v >= 0 && v < 6) al_t = v;
        else if (sscanf(line, "rumble=%d", &v) == 1) rmb = v ? 1 : 0;
    }
    S.face = (uint8_t)face;
    S.theme = (uint8_t)theme;
    g_view_mode = vm;
    g_auto_cycle = ac;
    S.h24 = (h24 != 0);
    g_wx_override = wxm;
    sa_enabled = snd;
    bdSkyEnable = (sky != 0);
    g_night_auto = na;
    S.al[0] = {al_on != 0, (int8_t)al_h, (int8_t)al_m, 0x7F};
    g_al_tone = al_t;
    g_rumble_on = rmb;
}

static void cfg_save() {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, CFG_DIR);
    char buf[384];
    int n = snprintf(buf, sizeof buf,
        "face=%d\ntheme=%d\nview=%d\ncycle=%d\nh24=%d\nfr=%d\nwx=%d\nsound=%d\nsky=%d\n"
        "night_auto=%d\nal_on=%d\nal_h=%d\nal_m=%d\nal_tone=%d\nrumble=%d\n",
        (int)S.face, (int)S.theme, g_view_mode, g_auto_cycle, S.h24 ? 1 : 0,
        g_lang_fr ? 1 : 0, (int)g_wx_override, (int)sa_enabled, bdSkyEnable ? 1 : 0,
        g_night_auto, S.al[0].on ? 1 : 0, (int)S.al[0].h, (int)S.al[0].m, g_al_tone, g_rumble_on);
    if (n > 0) fs_write(CFG_PATH, buf, (uint32_t)n);
}

static void sync_builder_wx() {
    static const uint8_t MAP[7] = { 0, 1, 1, 3, 5, 4, 2 };
    bdWxMode = MAP[g_wx_override % 7];
}

/* ---- Auto Night Mode (23h-7h) + Ringing Engine ---- */
static void update_night_and_backlight() {
    struct tm t; localNow(t);
    bool want_night = (g_night_auto != 0) && R.timeSynced && (t.tm_hour >= 23 || t.tm_hour < 7) && !g_ring_kind;
    if (want_night != g_auto_night_active) {
        g_auto_night_active = want_night;
        applyTheme();
        hw_backlight(g_auto_night_active ? 15 : g_bright);
    }
}

static void start_ring(uint8_t kind) {
    g_ring_kind = kind;
    g_ring_start_ms = millis();
    g_ring_last_beep = 0;
    g_auto_night_active = false;
    applyTheme();
    hw_backlight(max(70, g_bright));
    sa_play_force((SaSfx)(SA_TONE_CLASSIC + (g_al_tone % 6)));
    g_ring_last_beep = g_ring_start_ms;
}

static void stop_ring(bool snooze) {
    if (snooze && g_ring_kind == 1) {
        R.snoozeUntil = nowS() + 300;
        show_toast(g_lang_fr ? "Alarme reportee (+5 min)" : "Snoozed (+5 min)");
    } else {
        R.snoozeUntil = 0;
    }
    g_ring_kind = 0;
    if (g_rumble_state) { wup_rumble(0); g_rumble_state = 0; }
    wup_home_led(0);
    sa_play(SA_OFF);
    update_night_and_backlight();
}

static void service_alarm_timer() {
    uint32_t n = nowS();
    uint32_t ms = millis();
    if (!g_ring_kind) {
        if (R.timeSynced && S.al[0].on) {
            uint32_t a = alarmNext(n > 60 ? n - 60 : 0);
            if (a && a <= n && R.alarmFired != a) {
                R.alarmFired = a;
                start_ring(1);
            }
        }
        if (!g_ring_kind && R.snoozeUntil && n >= R.snoozeUntil) {
            R.snoozeUntil = 0;
            start_ring(1);
        }
        if (!g_ring_kind && R.tmrState == TS_RUN && (int32_t)(R.tmrEnd - n) <= 0) {
            R.tmrState = TS_IDLE;
            R.tmrRemain = R.tmrSet;
            start_ring(2);
        }
    } else {
        /* Keep ringing melody + gentle pulse rumble + HOME LED */
        if (ms - g_ring_last_beep >= 1650u) {
            g_ring_last_beep = ms;
            sa_play_force((SaSfx)(SA_TONE_CLASSIC + (g_al_tone % 6)));
        }
        int want_rmb = (g_rumble_on && ((ms / 450u) % 2 == 0) && ((ms % 450u) < 220u)) ? 1 : 0;
        if (want_rmb != g_rumble_state) { wup_rumble(want_rmb); g_rumble_state = want_rmb; }
        wup_home_led(((ms / 300u) % 2) ? 100 : 15);
        /* Auto-stop after 2 minutes unattended */
        if (ms - g_ring_start_ms > 120000u) stop_ring(false);
    }
}

/* ---- Background HTTPS Weather Thread (IP geolocation + Open-Meteo) ---- */
static volatile int wx_stop = 0;
static volatile int wx_want = 1;
static volatile int wx_status = 0; /* 0=loading, 1=ok, 2=offline, 3=err */

typedef struct { char* b; int n, max; } body_t;
static int wx_collect(void* arg, const uint8_t* d, size_t n, long long) {
    body_t* b = (body_t*)arg;
    if (wx_stop) return 1;
    for (size_t i = 0; i < n; i++) {
        if (b->n >= b->max - 1) return 1;
        b->b[b->n++] = (char)d[i];
    }
    b->b[b->n] = 0;
    return 0;
}
static int wx_http_get(const char* url, char* out, int max) {
    body_t b = { out, 0, max }; out[0] = 0;
    wup_https_opts o = {};
    o.timeout_ms = 9000;
    return wup_https_get(url, &o, wx_collect, &b) == 200 ? b.n : -1;
}
static int j_str(const char* j, const char* key, char* out, int cap) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char* p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':'); if (!p) return 0;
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
static int j_num(const char* j, const char* key, float* out) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char* p = strstr(j, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':'); if (!p) return 0;
    p++; while (*p == ' ' || *p == '\t') p++;
    char num[24]; int o = 0;
    while ((*p == '-' || *p == '.' || (*p >= '0' && *p <= '9')) && o + 1 < (int)sizeof num) num[o++] = *p++;
    num[o] = 0;
    if (!o) return 0;
    *out = (float)atof(num);
    return 1;
}
static int j_num_array(const char* j, const char* key, float* arr, int maxn) {
    char pat[48]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char* p = strstr(j, pat); if (!p) return 0;
    p = strchr(p + strlen(pat), '['); if (!p) return 0;
    p++;
    int cnt = 0;
    while (*p && *p != ']' && cnt < maxn) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (*p == ']') break;
        char num[24]; int o = 0;
        while ((*p == '-' || *p == '.' || (*p >= '0' && *p <= '9')) && o + 1 < (int)sizeof num) num[o++] = *p++;
        num[o] = 0;
        arr[cnt++] = o ? (float)atof(num) : 0.f;
        while (*p && *p != ',' && *p != ']') p++;
    }
    return cnt;
}

static void wx_thread_fn(void*) {
    static char buf[3072];
    if (wup_net_init() != 0) { wx_status = 2; return; }
    if (!wup_time_known()) wup_https_time();

    bool geo_ok = false;
    while (!wx_stop) {
        if (wx_want) {
            wx_want = 0;
            if (!geo_ok) {
                float la = 0, lo = 0;
                char city[32] = "";
                if (wx_http_get("https://ipwho.is/?fields=latitude,longitude,city", buf, sizeof buf) > 0 &&
                    j_num(buf, "latitude", &la) && j_num(buf, "longitude", &lo)) {
                    j_str(buf, "city", city, sizeof city);
                    S.lat = la; S.lon = lo;
                    if (city[0]) snprintf(S.city, sizeof S.city, "%s", city);
                    geo_ok = true;
                } else if (wx_http_get("https://ipapi.co/json/", buf, sizeof buf) > 0 &&
                           j_num(buf, "latitude", &la) && j_num(buf, "longitude", &lo)) {
                    j_str(buf, "city", city, sizeof city);
                    S.lat = la; S.lon = lo;
                    if (city[0]) snprintf(S.city, sizeof S.city, "%s", city);
                    geo_ok = true;
                }
            }
            char url[320];
            snprintf(url, sizeof url,
                     "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
                     "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,cloud_cover,is_day"
                     "&hourly=temperature_2m,precipitation_probability&forecast_hours=12"
                     "&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto",
                     (double)S.lat, (double)S.lon);
            if (wx_http_get(url, buf, sizeof buf) > 0) {
                const char* cur = strstr(buf, "\"current\"");
                float tv = 18, hv = 55, wv = 8, cv = 0, clv = 20, dv = 1;
                if (cur && j_num(cur, "temperature_2m", &tv)) {
                    j_num(cur, "relative_humidity_2m", &hv);
                    j_num(cur, "wind_speed_10m", &wv);
                    j_num(cur, "weather_code", &cv);
                    j_num(cur, "cloud_cover", &clv);
                    j_num(cur, "is_day", &dv);
                    Wx w = R.wx;
                    w.valid = true;
                    w.t = tv; w.feels = tv; w.hum = (uint8_t)constrain((int)hv, 0, 100);
                    w.wind = wv; w.code = (uint8_t)constrain((int)cv, 0, 99);
                    w.cloud = (uint8_t)constrain((int)clv, 0, 100);
                    w.day = (dv > 0.5f);
                    struct tm lt; localNow(lt); w.h0 = (uint8_t)lt.tm_hour;
                    const char* hr = strstr(buf, "\"hourly\"");
                    if (hr) {
                        float ht[12] = {}, hp[12] = {};
                        int nt = j_num_array(hr, "temperature_2m", ht, 12);
                        int np = j_num_array(hr, "precipitation_probability", hp, 12);
                        for (int i = 0; i < 12; i++) {
                            w.hT[i] = (i < nt) ? (int16_t)roundf(ht[i] * 10.f) : (int16_t)roundf(tv * 10.f);
                            w.hP[i] = (i < np) ? (uint8_t)constrain((int)hp[i], 0, 100) : 0;
                        }
                    }
                    const char* dy = strstr(buf, "\"daily\"");
                    if (dy) {
                        float mx[2] = {}, mn[2] = {};
                        if (j_num_array(dy, "temperature_2m_max", mx, 1) > 0) w.dMax[0] = (int16_t)roundf(mx[0] * 10.f);
                        if (j_num_array(dy, "temperature_2m_min", mn, 1) > 0) w.dMin[0] = (int16_t)roundf(mn[0] * 10.f);
                    }
                    R.wx = w;
                    wx_status = 1;
                } else {
                    wx_status = 3;
                }
            } else {
                wx_status = 3;
            }
        }
        for (int i = 0; i < 15 * 60 * 5 && !wx_stop && !wx_want; i++) wup_thread_sleep(200);
        if (!wx_stop && !wx_want) wx_want = 1;
    }
}

/* ---- Fast RGB565 blitters ---- */
static int lutX854[GFX_W], lutY480[GFX_H];
static void init_scale_luts() {
    for (int x = 0; x < GFX_W; x++) lutX854[x] = (x * W) / GFX_W;
    for (int y = 0; y < GFX_H; y++) lutY480[y] = SB + (y * CH) / GFX_H;
}

static void blit_4x(int dstX, int dstY) {
    const uint16_t* src = (const uint16_t*)spr.getPointer();
    px_t* fb = gfx_fb();
    if (!src || !fb) return;
    for (int sy = 0; sy < CH; sy++) {
        const uint16_t* srow = src + (sy + SB) * W;
        px_t* d0 = fb + (dstY + sy * 4) * GFX_W + dstX;
        px_t* d1 = d0 + GFX_W;
        px_t* d2 = d1 + GFX_W;
        px_t* d3 = d2 + GFX_W;
        for (int sx = 0; sx < W; sx++) {
            uint16_t p = bswap16(srow[sx]);
            int dx = sx * 4;
            d0[dx] = d0[dx + 1] = d0[dx + 2] = d0[dx + 3] = p;
        }
        memcpy(d1, d0, W * 4 * sizeof(px_t));
        memcpy(d2, d0, W * 4 * sizeof(px_t));
        memcpy(d3, d0, W * 4 * sizeof(px_t));
    }
}

/* Blit Buddy's 160x16 status bar (rows 0..15 of spr) at 2x (320x32) into the HD top bar! */
static void blit_buddy_bar_2x(int dstX) {
    const uint16_t* src = (const uint16_t*)spr.getPointer();
    px_t* fb = gfx_fb();
    if (!src || !fb) return;
    for (int sy = 0; sy < SB; sy++) {
        const uint16_t* srow = src + sy * W;
        px_t* d0 = fb + (sy * 2) * GFX_W + dstX;
        px_t* d1 = d0 + GFX_W;
        for (int sx = 0; sx < W; sx++) {
            uint16_t p = bswap16(srow[sx]);
            d0[sx * 2] = d0[sx * 2 + 1] = p;
        }
        memcpy(d1, d0, W * 2 * sizeof(px_t));
    }
}

static void blit_fullscreen_16_9() {
    const uint16_t* src = (const uint16_t*)spr.getPointer();
    px_t* fb = gfx_fb();
    if (!src || !fb) return;
    int last_sy = -1;
    for (int y = 0; y < GFX_H; y++) {
        int sy = lutY480[y];
        px_t* dst = fb + y * GFX_W;
        if (sy == last_sy) {
            memcpy(dst, dst - GFX_W, GFX_W * sizeof(px_t));
            continue;
        }
        last_sy = sy;
        const uint16_t* srow = src + sy * W;
        for (int x = 0; x < GFX_W; x++) dst[x] = bswap16(srow[lutX854[x]]);
    }
}

/* ---- Native HD UI Chrome (Mode 0: Top bar + Right 214px Sidebar) ---- */
static const char* const DAYS_FR[7] = {"Dimanche","Lundi","Mardi","Mercredi","Jeudi","Vendredi","Samedi"};
static const char* const DAYS_EN[7] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
static const char* const MONS_FR[12] = {"Jan","Fev","Mar","Avr","Mai","Juin","Juil","Aout","Sep","Oct","Nov","Dec"};
static const char* const MONS_EN[12] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};

static void draw_pill_btn(int x, int y, int w, int h, px_t bg, px_t border, const char* label, px_t fg) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, 1, border);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, label, fg);
}

static void draw_station_chrome(const struct tm& t, int pct, int chg, int ac) {
    px_t bar_bg = rgb565_alpha(210, T->bgTop, COL_BLACK);
    px_t side_bg = rgb565_alpha(180, T->bgBot, COL_BLACK);
    px_t card_bg = T->card;
    px_t card_bd = rgb565_alpha(110, T->pri, T->card);
    px_t pri = T->pri, acc = T->acc, txtc = T->txt, sub = T->sub;

    /* Top bar (y = 0..31) */
    gfx_fill(0, 0, GFX_W, 32, bar_bg);
    if (S.face != 11) {
        /* Blit Buddy + 12 face dots at 2x right in the center of the top bar! */
        blit_buddy_bar_2x(266);
    } else if (bdDemo) {
        gfx_rrect(330, 5, 190, 22, 6, rgb565_alpha(100, acc, bar_bg), 256);
        gfx_text_c(&font_small, 425, 21, g_lang_fr ? "SPECTACLE DEMO ON" : "DEMO SHOW ON", txtc);
    } else if (g_auto_cycle) {
        gfx_rrect(360, 5, 120, 22, 6, rgb565_alpha(90, acc, bar_bg), 256);
        gfx_text_c(&font_small, 420, 21, g_lang_fr ? "DIAPO 30s" : "AUTO 30s", txtc);
    }
    gfx_fill(0, 31, GFX_W, 1, card_bd);

    char topL[48];
    snprintf(topL, sizeof topL, "%d/%d  %s", (int)S.face + 1, FACE_N, faceName(S.face));
    gfx_text(&font_small, 14, 21, topL, pri);

    char topR[32];
    if (g_lang_fr) snprintf(topR, sizeof topR, "%02d/%02d/%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    else           snprintf(topR, sizeof topR, "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    gfx_text(&font_small, 594, 21, topR, sub);

    /* Battery indicator on top right */
    int bx = GFX_W - 140;
    gfx_rrect_outline(bx, 8, 32, 16, 3, 1, sub);
    gfx_fill(bx + 32, 12, 3, 8, sub);
    int fw = (pct * 26) / 100; if (fw > 26) fw = 26;
    px_t bc = chg ? COL_OK : (pct <= 15 ? COL_BAD : pri);
    if (fw > 0) gfx_fill(bx + 3, 11, fw, 10, bc);
    char bs[24];
    snprintf(bs, sizeof bs, chg ? "%d%% CHG" : (ac ? "%d%% AC" : "%d%%"), pct);
    gfx_text(&font_small, bx + 42, 21, bs, chg ? COL_OK : txtc);

    /* Right Sidebar (x = 640..853, y = 32..479, width = 214) */
    const int sx = 640, sw = GFX_W - 640;
    gfx_fill(sx, 32, sw, GFX_H - 32, side_bg);
    gfx_fill(sx, 32, 1, GFX_H - 32, card_bd);
    int x0 = sx + 11, cw = sw - 22;

    if (g_panel == 1) {
        /* ---- TAB 2: Alarm & Timer Panel ---- */
        char lbl[40];
        gfx_text_c(&font_body, x0 + cw / 2, 58, g_lang_fr ? "REVEIL & MINUTEUR" : "ALARM & TIMER", pri);

        /* Alarm card (y = 70..248) */
        gfx_rrect(x0, 70, cw, 178, 10, card_bg, 256);
        gfx_rrect_outline(x0, 70, cw, 178, 10, 1, S.al[0].on ? COL_OK : card_bd);

        snprintf(lbl, sizeof lbl, "%s : %s", g_lang_fr ? "Alarme" : "Alarm", S.al[0].on ? "ON" : "OFF");
        draw_pill_btn(x0 + 8, 76, cw - 16, 26, S.al[0].on ? rgb565_alpha(95, COL_OK, card_bg) : side_bg, S.al[0].on ? COL_OK : card_bd, lbl, txtc);

        char at[16]; snprintf(at, sizeof at, "%02d : %02d", (int)S.al[0].h, (int)S.al[0].m);
        gfx_text_c(&font_big, x0 + cw / 2, 138, at, S.al[0].on ? pri : sub);

        int hw = (cw - 24) / 4;
        draw_pill_btn(x0 + 6,              150, hw, 26, side_bg, card_bd, "-1h", txtc);
        draw_pill_btn(x0 + 10 + hw,        150, hw, 26, side_bg, card_bd, "+1h", txtc);
        draw_pill_btn(x0 + 14 + hw * 2,    150, hw, 26, side_bg, card_bd, "-5m", txtc);
        draw_pill_btn(x0 + 18 + hw * 3,    150, hw, 26, side_bg, card_bd, "+5m", txtc);

        snprintf(lbl, sizeof lbl, "%s: %s", g_lang_fr ? "Son" : "Tone", tone_name(g_al_tone));
        draw_pill_btn(x0 + 8, 182, cw - 16, 26, side_bg, card_bd, lbl, txtc);

        snprintf(lbl, sizeof lbl, "%s : %s", g_lang_fr ? "Vibreur" : "Rumble", g_rumble_on ? "ON" : "OFF");
        draw_pill_btn(x0 + 8, 214, cw - 16, 26, g_rumble_on ? rgb565_alpha(60, acc, card_bg) : side_bg, card_bd, lbl, txtc);

        /* Timer card (y = 256..436) */
        gfx_rrect(x0, 256, cw, 178, 10, card_bg, 256);
        gfx_rrect_outline(x0, 256, cw, 178, 10, 1, R.tmrState == TS_RUN ? acc : card_bd);
        gfx_text_c(&font_small, x0 + cw / 2, 276, g_lang_fr ? "MINUTEUR" : "TIMER", sub);

        char tt[16]; fmtDur(tt, sizeof tt, tmrRemaining());
        gfx_text_c(&font_big, x0 + cw / 2, 316, tt, R.tmrState == TS_RUN ? acc : pri);

        int tw3 = (cw - 20) / 3;
        draw_pill_btn(x0 + 6,              336, tw3, 30, side_bg, card_bd, "+1m", txtc);
        draw_pill_btn(x0 + 10 + tw3,       336, tw3, 30, side_bg, card_bd, "+5m", txtc);
        draw_pill_btn(x0 + 14 + tw3 * 2,   336, tw3, 30, side_bg, card_bd, "0:00", sub);

        draw_pill_btn(x0 + 8, 374, cw - 16, 34,
                      R.tmrState == TS_RUN ? rgb565_alpha(95, acc, card_bg) : rgb565_alpha(80, pri, card_bg),
                      R.tmrState == TS_RUN ? acc : pri,
                      R.tmrState == TS_RUN ? (g_lang_fr ? "Pause" : "Pause") : (g_lang_fr ? "Demarrer" : "Start"), txtc);

        draw_pill_btn(x0, 442, cw, 30, card_bg, pri, g_lang_fr ? "< Retour" : "< Back", pri);
        return;
    }

    /* ---- TAB 1: Main Controls Sidebar ---- */
    /* Card 1: Face switcher (< Face >) */
    gfx_rrect(x0, 40, cw, 58, 10, card_bg, 256);
    gfx_rrect_outline(x0, 40, cw, 58, 10, 1, card_bd);
    gfx_text_c(&font_small, x0 + cw / 2, 58, g_lang_fr ? "CADRAN (L / R)" : "FACE (L / R)", sub);
    gfx_text_c(&font_body, x0 + cw / 2, 85, faceName(S.face), pri);
    gfx_text(&font_body, x0 + 10, 85, "<", txtc);
    gfx_text(&font_body, x0 + cw - 20, 85, ">", txtc);

    /* Card 2: Date & Live Weather */
    gfx_rrect(x0, 104, cw, 86, 10, card_bg, 256);
    gfx_rrect_outline(x0, 104, cw, 86, 10, 1, card_bd);
    int wd = (t.tm_wday >= 0 && t.tm_wday < 7) ? t.tm_wday : 0;
    int mo = (t.tm_mon >= 0 && t.tm_mon < 12) ? t.tm_mon : 0;
    char d1[32], d2[32];
    snprintf(d1, sizeof d1, "%s %d %s", g_lang_fr ? DAYS_FR[wd] : DAYS_EN[wd], t.tm_mday, g_lang_fr ? MONS_FR[mo] : MONS_EN[mo]);
    gfx_text_c(&font_small, x0 + cw / 2, 122, d1, txtc);

    Wx w = wxCopy();
    if (w.valid) {
        snprintf(d2, sizeof d2, "%d C  %s", (int)lroundf(w.t), S.city);
        gfx_text_c(&font_small, x0 + cw / 2, 144, d2, acc);
        gfx_text_c(&font_small, x0 + cw / 2, 163, wxText(w.code), sub);
        SunInfo si = sunToday();
        if (si.rise >= 0 && si.set >= 0) {
            snprintf(d2, sizeof d2, "%02d:%02d - %02d:%02d", si.rise / 60, si.rise % 60, si.set / 60, si.set % 60);
            gfx_text_c(&font_small, x0 + cw / 2, 181, d2, sub);
        }
    } else {
        gfx_text_c(&font_small, x0 + cw / 2, 154, wx_status == 2 ? (g_lang_fr ? "Wi-Fi hors ligne" : "Wi-Fi offline") : (g_lang_fr ? "Meteo Wi-Fi..." : "Loading weather..."), sub);
    }

    char lbl[40];
    /* Row 1 (y=196..226): Action + Demo */
    int aw = cw - 70;
    draw_pill_btn(x0, 196, aw, 30, rgb565_alpha(80, pri, card_bg), pri, g_lang_fr ? "[A] Action !" : "[A] Action!", txtc);
    draw_pill_btn(x0 + aw + 4, 196, 66, 30, bdDemo ? rgb565_alpha(110, acc, card_bg) : card_bg, bdDemo ? acc : card_bd,
                  bdDemo ? "STOP" : "Demo", bdDemo ? txtc : acc);

    /* Row 2 (y=232..262): Theme */
    snprintf(lbl, sizeof lbl, "[X] Theme: %s", T->name);
    draw_pill_btn(x0, 232, cw, 30, card_bg, card_bd, lbl, txtc);

    /* Row 3 (y=268..298): Weather + Sky/Dark on Builder */
    if (S.face == 11) {
        int mw = cw - 72;
        snprintf(lbl, sizeof lbl, "[Y] %s", wx_mode_name(g_wx_override));
        draw_pill_btn(x0, 268, mw, 30, card_bg, card_bd, lbl, txtc);
        draw_pill_btn(x0 + mw + 4, 268, 68, 30, bdSkyEnable ? rgb565_alpha(80, pri, card_bg) : card_bg, card_bd,
                      bdSkyEnable ? (g_lang_fr ? "Ciel" : "Sky") : (g_lang_fr ? "Sombre" : "Dark"), bdSkyEnable ? txtc : sub);
    } else {
        snprintf(lbl, sizeof lbl, "[Y] %s: %s", g_lang_fr ? "Meteo" : "Wx", wx_mode_name(g_wx_override));
        draw_pill_btn(x0, 268, cw, 30, card_bg, card_bd, lbl, txtc);
    }

    /* Row 4 (y=304..334): Alarm & Timer panel button (live status!) */
    bool al_act = S.al[0].on || R.tmrState == TS_RUN;
    if (R.tmrState == TS_RUN) {
        char tb[16]; fmtDur(tb, sizeof tb, tmrRemaining());
        snprintf(lbl, sizeof lbl, "%s %s", g_lang_fr ? "Min:" : "Tmr:", tb);
    } else if (S.al[0].on) {
        snprintf(lbl, sizeof lbl, "%s %02d:%02d", g_lang_fr ? "Reveil" : "Alarm", (int)S.al[0].h, (int)S.al[0].m);
    } else {
        snprintf(lbl, sizeof lbl, "%s", g_lang_fr ? "Reveil & Minuteur" : "Alarm & Timer");
    }
    draw_pill_btn(x0, 304, cw, 30, al_act ? rgb565_alpha(85, COL_OK, card_bg) : card_bg, al_act ? COL_OK : card_bd, lbl, txtc);

    /* Row 5 (y=340..370): Diapo + Nuit Auto (23h-7h) */
    int hw2 = (cw - 4) / 2;
    draw_pill_btn(x0, 340, hw2, 30, g_auto_cycle ? rgb565_alpha(85, acc, card_bg) : card_bg, card_bd,
                  g_lang_fr ? (g_auto_cycle ? "Diapo 30s" : "Diapo OFF") : (g_auto_cycle ? "Cycle 30s" : "Cycle OFF"), g_auto_cycle ? txtc : sub);
    draw_pill_btn(x0 + hw2 + 4, 340, cw - hw2 - 4, 30, g_night_auto ? rgb565_alpha(85, pri, card_bg) : card_bg, card_bd,
                  g_lang_fr ? (g_night_auto ? "Nuit:ON" : "Nuit:OFF") : (g_night_auto ? "Night:ON" : "Night:OFF"), g_night_auto ? txtc : sub);

    /* Row 6 (y=376..404): Fullscreen */
    draw_pill_btn(x0, 376, cw, 28, card_bg, card_bd, g_lang_fr ? "[-] Plein Ecran" : "[-] Fullscreen", pri);

    /* Row 7 (y=410..436): 24h/12h | Son | Lum */
    int bw3 = (cw - 8) / 3;
    snprintf(lbl, sizeof lbl, "%s", S.h24 ? "24h" : "12h");
    draw_pill_btn(x0, 410, bw3, 26, card_bg, card_bd, lbl, sub);
    draw_pill_btn(x0 + bw3 + 4, 410, bw3, 26, sa_enabled ? rgb565_alpha(80, pri, card_bg) : card_bg, card_bd,
                  sa_enabled ? (g_lang_fr ? "Son" : "SFX") : (g_lang_fr ? "Muet" : "Mute"), sa_enabled ? txtc : sub);
    snprintf(lbl, sizeof lbl, "%d%%", g_bright);
    draw_pill_btn(x0 + (bw3 + 4) * 2, 410, cw - (bw3 + 4) * 2, 26, card_bg, card_bd, lbl, sub);

    /* Row 8 (y=442..472): Quit */
    draw_pill_btn(x0, 442, cw, 30, rgb565_alpha(70, COL_BAD, card_bg), rgb565_alpha(130, COL_BAD, card_bg), g_lang_fr ? "[B / HOME] Quitter" : "[B / HOME] Exit", txtc);
}

static void draw_fullscreen_bg() {
    px_t* fb = gfx_fb();
    if (!fb) return;
    for (int y = 0; y < GFX_H; y++) {
        uint8_t a = (uint8_t)(y * 255 / (GFX_H - 1));
        px_t c = rgb565_alpha(a, T->bgBot, T->bgTop);
        px_t* row = fb + y * GFX_W;
        for (int x = 0; x < GFX_W; x++) row[x] = c;
    }
}

static void draw_ring_overlay() {
    if (!g_ring_kind) return;
    int bw = 460, bh = 164, bx = (GFX_W - bw) / 2, by = (GFX_H - bh) / 2;
    bool pulse = ((millis() / 300u) % 2) == 0;
    px_t bd = pulse ? COL_WARN : T->pri;
    gfx_rrect(bx, by, bw, bh, 18, rgb565_alpha(235, T->card, COL_BLACK), 256);
    gfx_rrect_outline(bx, by, bw, bh, 18, 3, bd);
    char ttl[48];
    if (g_ring_kind == 1) snprintf(ttl, sizeof ttl, "%s  %02d:%02d", g_lang_fr ? "REVEIL" : "ALARM", (int)S.al[0].h, (int)S.al[0].m);
    else                  snprintf(ttl, sizeof ttl, "%s", g_lang_fr ? "MINUTEUR TERMINE !" : "TIMER DONE!");
    gfx_text_c(&font_big, GFX_W / 2, by + 56, ttl, COL_WHITE);
    if (g_ring_kind == 1) {
        draw_pill_btn(bx + 26, by + 98, 194, 44, rgb565_alpha(100, T->pri, T->card), T->pri, g_lang_fr ? "[A] +5 min (Snooze)" : "[A] Snooze 5m", COL_WHITE);
        draw_pill_btn(bx + 240, by + 98, 194, 44, rgb565_alpha(110, COL_BAD, T->card), COL_BAD, g_lang_fr ? "[B] Arreter" : "[B] Stop", COL_WHITE);
    } else {
        draw_pill_btn(bx + 110, by + 98, 240, 44, rgb565_alpha(110, COL_BAD, T->card), COL_BAD, g_lang_fr ? "[A / B] Arreter" : "[A / B] Stop", COL_WHITE);
    }
}

static void draw_toast_overlay() {
    if (g_ring_kind || !g_toast[0] || (int32_t)(g_toast_until - millis()) <= 0) return;
    int tw = (int)strlen(g_toast) * 9 + 36;
    if (tw < 180) tw = 180;
    if (tw > 560) tw = 560;
    int x = (GFX_W - tw) / 2, y = GFX_H - 46;
    gfx_rrect(x, y, tw, 34, 12, rgb565_alpha(220, T->card, COL_BLACK), 256);
    gfx_rrect_outline(x, y, tw, 34, 12, 1, T->pri);
    gfx_text_c(&font_small, GFX_W / 2, y + 22, g_toast, T->txt);
}

/* ---- Main ---- */
int main(void) {
    wup_screen();
    s_rng ^= wup_us() ^ (uint32_t)time(nullptr);

    const wup_handoff_t* ho = wup_handoff();
    g_orig_light = (ho && ho->light > 0) ? (int)(ho->light - 1) : 70;
    if (g_orig_light < 10) g_orig_light = 70;
    g_bright = g_orig_light;

    const char* arg = wup_arg();
    g_saver_mode = (arg && !strcmp(arg, "saver"));

    S.face = 11; /* Default Builder */
    S.theme = 0;
    S.h24 = true;
    g_lang_fr = menu_lang_fr(); /* Automatically match Homebrew Menu language (FR/EN) */
    cfg_load();

    if (g_saver_mode) {
        g_view_mode = 2; /* Fullscreen 16:9 edge-to-edge (854x480) in Screensaver mode */
        if (!wup_power_ac()) {
            g_bright = max(20, g_orig_light * 70 / 100);
            hw_backlight(g_bright);
        }
    }

    R.timeSynced = wup_time_known() != 0;
    update_night_and_backlight();
    applyTheme();
    sync_builder_wx();

    spr.setColorDepth(16);
    spr.createSprite(W, H);
    init_scale_luts();

    int wx_tid = wup_thread_start(wx_thread_fn, nullptr, 16384, -1);
    sa_init();
    if (!g_saver_mode && !nightNow) sa_play(SA_BOOT);

    unsigned prev_b = wup_buttons();
    int t_was = 0;
    uint32_t prev_us = wup_us();
    g_start_ms = millis();
    uint32_t last_batt_ms = 0, last_night_ms = 0;
    int pct = 100, chg = 0, ac = 0;
    int last_chime_hour = -1;
    g_last_cycle_ms = g_start_ms;

    auto change_face = [&](int delta, bool play_sfx = true) {
        if (bdDemo) builderDemo(false);
        S.face = (uint8_t)((S.face + FACE_N + delta) % FACE_N);
        g_last_cycle_ms = millis();
        if (play_sfx && !nightNow) sa_play(delta >= 0 ? SA_NEXT : SA_PREV);
        char m[48];
        snprintf(m, sizeof m, "%d/%d  %s", (int)S.face + 1, FACE_N, faceName(S.face));
        show_toast(m);
    };

    for (;;) {
        uint32_t now_u = wup_us();
        float dt = (float)(now_u - prev_us) / 1000000.f;
        prev_us = now_u;
        if (dt < 0.004f) dt = 0.004f;
        if (dt > 0.08f) dt = 0.08f;
        fdt = dt;
        uint32_t now_m = millis();

        if (!g_ring_kind) {
            if (homeLedFlashUntil && (int32_t)(homeLedFlashUntil - now_m) > 0) wup_home_led(100);
            else if (homeLedFlashUntil) { wup_home_led(0); homeLedFlashUntil = 0; }
        }

        if (!last_batt_ms || now_m - last_batt_ms > 4000) {
            last_batt_ms = now_m;
            pct = wup_battery(&chg); if (pct < 0) pct = 100;
            ac = wup_power_ac();
            R.battPctVal = pct; R.charging = (chg != 0); R.hasBatt = true;
        }
        R.timeSynced = wup_time_known() != 0;
#ifdef SULPHON_SHOT_DEMO
        R.timeSynced = true;
        if (!R.wx.valid) {
            R.wx.valid = true; R.wx.day = true; R.wx.t = 14.f; R.wx.wind = 9.f;
            R.wx.hum = 52; R.wx.code = 1; R.wx.cloud = 20; R.wx.dMax[0] = 160; R.wx.dMin[0] = 70;
            snprintf(S.city, sizeof S.city, "Paris");
            S.al[0] = {true, 7, 30, 0x7F};
        }
#endif
        if (!last_night_ms || now_m - last_night_ms > 5000) {
            last_night_ms = now_m;
            update_night_and_backlight();
        }
        service_alarm_timer();

        /* Input */
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        bool tap = (td && !t_was);
        t_was = td;

        /* Ringing overlay intercepts all input */
        if (g_ring_kind) {
            if (pr & WUP_A) { stop_ring(g_ring_kind == 1); }
            else if (pr & (WUP_B | WUP_HOME | WUP_X | WUP_Y | WUP_PLUS)) { stop_ring(false); }
            else if (tap) {
                if (g_ring_kind == 1 && tx < GFX_W / 2) stop_ring(true);
                else stop_ring(false);
            }
        } else if (g_saver_mode) {
            /* Automatic Screensaver mode: L/R peeks faces; any other button, touch or stick wakes back to menu! */
            int stick_m = abs(wup_stick(0, 0)) > 350 || abs(wup_stick(0, 1)) > 350 ||
                          abs(wup_stick(1, 0)) > 350 || abs(wup_stick(1, 1)) > 350;
            if (pr & (WUP_R | WUP_RIGHT)) change_face(+1, false);
            else if (pr & (WUP_L | WUP_LEFT)) change_face(-1, false);
            else if ((pr || tap || stick_m) && (now_m - g_start_ms) > 600u) break;
        } else {
            if (pr & WUP_HOME) break;
            if (pr & WUP_B) {
                if (g_panel != 0) { g_panel = 0; sa_play(SA_CLICK); }
                else break;
            }
            if (pr & (WUP_R | WUP_RIGHT)) change_face(+1);
            if (pr & (WUP_L | WUP_LEFT))  change_face(-1);
            if (pr & WUP_A) {
                faceTap();
                if (S.face != 11) buddyTap();
                if (S.face == 11) { sa_play(SA_ACTION); show_toast(g_lang_fr ? "Builder : Coucou !" : "Builder: Wave!"); }
                else if (S.face == 8) { sa_play(SA_SAND); show_toast(g_lang_fr ? "Sand : Secousse !" : "Sand: Shake!"); }
                else if (S.face == 9) { sa_play(SA_ACTION); show_toast(g_lang_fr ? "Life : Nouvelle vague !" : "Life: Reseed!"); }
                else if (S.face == 7) { sa_play(SA_ACTION); show_toast(g_lang_fr ? "Window : Timelapse 24h !" : "Window: 24h Timelapse!"); }
                else { sa_play(SA_CLICK); show_toast(faceName(S.face)); }
            }
            if (pr & WUP_X) {
                g_auto_night_active = false;
                S.theme = (uint8_t)((S.theme + 1) % THEME_N);
                applyTheme();
                sa_play(SA_CLICK);
                char m[40]; snprintf(m, sizeof m, "Theme : %s", T->name); show_toast(m);
            }
            if (pr & WUP_Y) {
                g_wx_override = (g_wx_override + 1) % 7;
                sync_builder_wx();
                sa_play(SA_CLICK);
                char m[48]; snprintf(m, sizeof m, "%s : %s", g_lang_fr ? "Meteo" : "Weather", wx_mode_name(g_wx_override)); show_toast(m);
            }
            if (pr & WUP_PLUS) {
                g_auto_cycle = !g_auto_cycle;
                g_last_cycle_ms = now_m;
                sa_play(g_auto_cycle ? SA_ON : SA_OFF);
                show_toast(g_auto_cycle ? (g_lang_fr ? "Diaporama auto : ON (30s)" : "Auto-cycle: ON (30s)")
                                        : (g_lang_fr ? "Diaporama auto : OFF" : "Auto-cycle: OFF"));
            }
            if (pr & WUP_MINUS) {
                g_view_mode = (g_view_mode + 1) % 3;
                sa_play(SA_CLICK);
                show_toast(view_mode_name(g_view_mode));
            }
            if (pr & WUP_UP) {
                g_bright = min(100, g_bright + 10);
                hw_backlight(g_bright);
                sa_play(SA_CLICK);
                char m[32]; snprintf(m, sizeof m, "%s : %d%%", g_lang_fr ? "Luminosite" : "Brightness", g_bright); show_toast(m);
            }
            if (pr & WUP_DOWN) {
                g_bright = max(10, g_bright - 10);
                hw_backlight(g_bright);
                sa_play(SA_CLICK);
                char m[32]; snprintf(m, sizeof m, "%s : %d%%", g_lang_fr ? "Luminosite" : "Brightness", g_bright); show_toast(m);
            }
            if (pr & WUP_ZL) {
                bdSkyEnable = !bdSkyEnable;
                sa_play(SA_CLICK);
                show_toast(bdSkyEnable ? (g_lang_fr ? "Ciel Builder : Vivant" : "Builder Sky: Live")
                                       : (g_lang_fr ? "Ciel Builder : Sombre" : "Builder Sky: Dark"));
            }
            if (pr & WUP_ZR) {
                wx_want = 1; sa_play(SA_CLICK);
                show_toast(g_lang_fr ? "Actualisation meteo..." : "Refreshing weather...");
            }
            if (pr & WUP_R3) {
                sa_enabled = !sa_enabled;
                if (sa_enabled) sa_play(SA_ON);
                show_toast(sa_enabled ? (g_lang_fr ? "Son : Active" : "Sound: ON") : (g_lang_fr ? "Son : Muet" : "Sound: Mute"));
            }

            /* Touch handling */
            if (tap) {
                if (g_view_mode == 0 && ty < 32 && tx >= 266 && tx <= 586 && S.face != 11) {
                    /* Tapped Buddy on top bar! */
                    buddyTap(); sa_play(SA_ACTION);
                } else if (g_view_mode == 0 && tx >= 640) {
                    if (g_panel == 1) {
                        /* Alarm & Timer panel touch zones */
                        if (ty >= 78 && ty <= 108) {
                            S.al[0].on = !S.al[0].on;
                            sa_play(S.al[0].on ? SA_ON : SA_OFF);
                        } else if (ty >= 146 && ty <= 178) {
                            int col = (tx - 651) / 48;
                            if (col <= 0)      S.al[0].h = (int8_t)((S.al[0].h + 23) % 24);
                            else if (col == 1) S.al[0].h = (int8_t)((S.al[0].h + 1) % 24);
                            else if (col == 2) S.al[0].m = (int8_t)((S.al[0].m + 55) % 60);
                            else               S.al[0].m = (int8_t)((S.al[0].m + 5) % 60);
                            sa_play(SA_CLICK);
                        } else if (ty >= 180 && ty <= 210) {
                            g_al_tone = (g_al_tone + 1) % 6;
                            sa_play_force((SaSfx)(SA_TONE_CLASSIC + g_al_tone));
                        } else if (ty >= 212 && ty <= 242) {
                            g_rumble_on = !g_rumble_on;
                            sa_play(g_rumble_on ? SA_ON : SA_OFF);
                        } else if (ty >= 334 && ty <= 368) {
                            int col = (tx - 651) / 64;
                            if (col <= 0)      { R.tmrSet = min<int32_t>(99 * 60, R.tmrSet + 60); R.tmrRemain = R.tmrSet; }
                            else if (col == 1) { R.tmrSet = min<int32_t>(99 * 60, R.tmrSet + 300); R.tmrRemain = R.tmrSet; }
                            else               { R.tmrState = TS_IDLE; R.tmrSet = 0; R.tmrRemain = 0; }
                            if (R.tmrState == TS_RUN) R.tmrEnd = nowS() + R.tmrRemain;
                            sa_play(SA_CLICK);
                        } else if (ty >= 372 && ty <= 410) {
                            if (R.tmrState == TS_RUN) {
                                R.tmrRemain = tmrRemaining(); R.tmrState = TS_PAUSE; sa_play(SA_OFF);
                            } else if (R.tmrRemain > 0 || R.tmrSet > 0) {
                                if (R.tmrState == TS_IDLE) R.tmrRemain = R.tmrSet;
                                R.tmrEnd = nowS() + R.tmrRemain; R.tmrState = TS_RUN; sa_play(SA_ON);
                            }
                        } else if (ty >= 440) {
                            g_panel = 0; sa_play(SA_CLICK);
                        }
                    } else {
                        /* Main Controls Sidebar touch zones */
                        if (ty >= 40 && ty <= 98) {
                            if (tx < 747) change_face(-1); else change_face(+1);
                        } else if (ty >= 104 && ty <= 190) {
                            wx_want = 1; sa_play(SA_CLICK); show_toast(g_lang_fr ? "Actualisation meteo..." : "Refreshing weather...");
                        } else if (ty >= 196 && ty <= 226) {
                            if (tx >= 776) {
                                builderDemo(!bdDemo);
                                sa_play(bdDemo ? SA_ON : SA_OFF);
                                show_toast(bdDemo ? (g_lang_fr ? "Mode Spectacle Builder ON !" : "Builder Demo ON!")
                                                  : (g_lang_fr ? "Mode Spectacle OFF" : "Demo OFF"));
                            } else {
                                faceTap();
                                if (S.face == 11) { bdDebug("fire", nullptr); sa_play(SA_SPARKLE); show_toast(g_lang_fr ? "Feu d'artifice !" : "Fireworks!"); }
                                else if (S.face == 8) sa_play(SA_SAND);
                                else { buddyTap(); sa_play(SA_ACTION); }
                            }
                        } else if (ty >= 232 && ty <= 262) {
                            g_auto_night_active = false;
                            S.theme = (uint8_t)((S.theme + 1) % THEME_N); applyTheme(); sa_play(SA_CLICK);
                        } else if (ty >= 268 && ty <= 298) {
                            if (S.face == 11 && tx >= 770) {
                                bdSkyEnable = !bdSkyEnable; sa_play(SA_CLICK);
                                show_toast(bdSkyEnable ? (g_lang_fr ? "Ciel Builder : Vivant" : "Builder Sky: Live")
                                                       : (g_lang_fr ? "Ciel Builder : Sombre" : "Builder Sky: Dark"));
                            } else {
                                g_wx_override = (g_wx_override + 1) % 7; sync_builder_wx(); sa_play(SA_CLICK);
                            }
                        } else if (ty >= 304 && ty <= 334) {
                            g_panel = 1; sa_play(SA_CLICK);
                        } else if (ty >= 340 && ty <= 370) {
                            if (tx < 747) {
                                g_auto_cycle = !g_auto_cycle; g_last_cycle_ms = now_m; sa_play(g_auto_cycle ? SA_ON : SA_OFF);
                            } else {
                                g_night_auto = !g_night_auto;
                                update_night_and_backlight();
                                sa_play(g_night_auto ? SA_ON : SA_OFF);
                                show_toast(g_night_auto ? (g_lang_fr ? "Mode Nuit auto (23h-7h) : ON" : "Auto Night (23h-7h): ON")
                                                        : (g_lang_fr ? "Mode Nuit auto : OFF" : "Auto Night: OFF"));
                            }
                        } else if (ty >= 376 && ty <= 404) {
                            g_view_mode = 1; sa_play(SA_CLICK); show_toast(view_mode_name(g_view_mode));
                        } else if (ty >= 410 && ty <= 436) {
                            if (tx < 712) {
                                S.h24 = !S.h24;
                                sa_play(SA_CLICK);
                                show_toast(S.h24 ? (g_lang_fr ? "Format : 24h" : "Format: 24h")
                                                 : (g_lang_fr ? "Format : 12h (AM/PM)" : "Format: 12h (AM/PM)"));
                            } else if (tx < 780) {
                                sa_enabled = !sa_enabled;
                                if (sa_enabled) sa_play(SA_ON);
                                show_toast(sa_enabled ? (g_lang_fr ? "Son : Active" : "Sound: ON") : (g_lang_fr ? "Son : Muet" : "Sound: Mute"));
                            } else {
                                g_bright = (g_bright >= 100) ? 20 : g_bright + 20; hw_backlight(g_bright); sa_play(SA_CLICK);
                            }
                        } else if (ty >= 442) {
                            break;
                        }
                    }
                } else {
                    /* Touch on clock canvas */
                    if (g_view_mode != 0 && tx < 90) change_face(-1);
                    else if (g_view_mode != 0 && tx > GFX_W - 90) change_face(+1);
                    else if (g_view_mode != 0 && ty < 48) { g_view_mode = (g_view_mode + 1) % 3; sa_play(SA_CLICK); show_toast(view_mode_name(g_view_mode)); }
                    else { faceTap(); if (S.face != 11) buddyTap(); sa_play(S.face == 8 ? SA_SAND : SA_ACTION); }
                }
            }
        }

        /* Auto-cycle screensaver carousel (every 30s, quiet) */
        if ((g_auto_cycle || g_saver_mode) && !bdDemo && (now_m - g_last_cycle_ms) >= 30000u) {
            if (g_auto_cycle) change_face(+1, false);
        }

        /* ---- Render Sulphon face into 160x128 sprite ---- */
        vpReset();
        spr.fillRectVGradient(0, 0, W, H, T->bgTop, T->bgBot);
        /* Top 16px bar inside spr: 12 face dots + Buddy on non-Builder faces! */
        if (S.face != 11) {
            spr.fillRect(0, 0, W, SB, rgb565_alpha(210, T->bgTop, COL_BLACK));
            int dot0 = 16, step = 12;
            for (int f = 0; f < FACE_N; f++) {
                int dx = dot0 + f * step;
                if (f == S.face) spr.fillSmoothCircle((float)dx, SB - 2.5f, 1.8f, T->pri);
                else             spr.drawPixel(dx, SB - 2, T->dim);
            }
            buddyDraw(dot0 + (int)S.face * step);
        }
        if (S.face != 6 && S.face != 7 && S.face != 9 && S.face != 11) drawParticles();
        vpSet(0, SB, W, CH);
        pageClock();
        vpReset();

        /* ---- Present to 854x480 GamePad screen ---- */
        struct tm nowTm; localNow(nowTm);
        if (R.timeSynced && nowTm.tm_min == 0 && nowTm.tm_sec < 3 && last_chime_hour != nowTm.tm_hour) {
            last_chime_hour = nowTm.tm_hour;
            if (!nightNow && !g_saver_mode) sa_play(SA_HOUR);
        }

        if (g_view_mode == 0) {
            blit_4x(0, 32);
            draw_station_chrome(nowTm, pct, chg, ac);
        } else if (g_view_mode == 1) {
            draw_fullscreen_bg();
            blit_4x((GFX_W - W * 4) / 2, (GFX_H - CH * 4) / 2);
        } else {
            blit_fullscreen_16_9();
        }
        draw_ring_overlay();
        draw_toast_overlay();
        gfx_present_all();

        uint32_t frame_us = wup_us() - now_u;
        if (frame_us < 15500u) wup_sleep((int)((16000u - frame_us) / 1000u));
    }

    if (!g_saver_mode) cfg_save();
    if (g_rumble_state) wup_rumble(0);
    sa_shutdown();
    wx_stop = 1;
    if (wx_tid >= 0) {
        if (wup_thread_join(wx_tid, 250)) wup_thread_kill(wx_tid);
    }
    wup_home_led(0);
    hw_backlight(g_orig_light);
    return 0;
}
