#pragma once
/* sulphon_shim.h — Sulphon OS runtime, themes, astronomy, weather & GFX bridge for Wii U GamePad */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>
#include <algorithm>
#include "wup.h"
#include "wup_hw.h"
#include "wup_sprite.h"

using std::min;
using std::max;

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#ifndef DEG2RAD
#define DEG2RAD 0.0174532925f
#endif
#ifndef RAD2DEG
#define RAD2DEG 57.2957795f
#endif

#define W   160
#define H   128
#define SB   16
#define CH  (H - SB)

static constexpr uint16_t C565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
#define COL_OK    C565(60, 230, 120)
#define COL_WARN  C565(255, 180, 40)
#define COL_BAD   C565(255, 70, 70)
#define COL_BLACK 0x0000
#define COL_WHITE 0xFFFF

template <typename A, typename B, typename C>
static inline A constrain(A v, B lo, C hi) {
    return v < (A)lo ? (A)lo : v > (A)hi ? (A)hi : v;
}

static uint32_t s_rng = 0x12345678u;
static inline uint32_t s_rand32() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}
static inline long random(long hi) { return hi <= 0 ? 0 : (long)(s_rand32() % (uint32_t)hi); }
static inline long random(long lo, long hi) { return hi <= lo ? lo : lo + (long)(s_rand32() % (uint32_t)(hi - lo)); }

static inline uint32_t millis() { return (uint32_t)(wup_us() / 1000u); }
static inline uint32_t micros() { return (uint32_t)wup_us(); }

struct NullSerial {
    void printf(const char*, ...) {}
} Serial;

/* Language flag (1 = French, 0 = English) */
static bool g_lang_fr = true;

/* Themes (identical to Sulphon OS + Night Red) */
struct Theme {
    const char* name;
    uint16_t bgTop, bgBot, card, cardHi, pri, acc, txt, sub, dim;
    uint8_t  lr, lg, lb;
};
static const Theme THEMES[] = {
    {"Aurora", C565(6,10,30),  C565(22,6,44),  C565(24,30,62), C565(44,52,96),  C565(0,220,255),  C565(200,120,255), COL_WHITE, C565(150,165,205), C565(60,70,110),  25,170,255},
    {"Ember",  C565(22,6,4),   C565(44,12,6),  C565(58,26,20), C565(92,42,30),  C565(255,122,40), C565(255,214,90),  COL_WHITE, C565(215,172,150), C565(104,62,50),  255,50,0},
    {"Mint",   C565(2,20,18),  C565(4,34,26),  C565(14,52,44), C565(26,82,68),  C565(40,240,170), C565(180,255,90),  COL_WHITE, C565(150,208,192), C565(50,92,82),   30,255,90},
    {"Sakura", C565(28,8,22),  C565(42,12,36), C565(66,28,54), C565(102,46,82), C565(255,112,182),C565(140,205,255), COL_WHITE, C565(222,172,202), C565(102,62,92),  255,40,120},
    {"Mono",   C565(8,8,10),   C565(22,22,26), C565(36,36,42), C565(62,62,72),  C565(236,236,242),C565(255,182,60),  COL_WHITE, C565(152,152,162), C565(72,72,82),   170,150,140},
    {"Solar",  C565(0,0,6),    C565(4,4,20),   C565(18,18,38), C565(38,38,66),  C565(255,198,30), C565(70,192,255),  COL_WHITE, C565(142,152,192), C565(50,56,88),   255,110,0},
    {"Ocean",  C565(0,12,28),  C565(0,30,52),  C565(8,40,70),  C565(16,64,104), C565(60,200,255), C565(0,255,200),   COL_WHITE, C565(140,190,220), C565(40,80,110),  10,150,255},
    {"Nuit",   C565(4,0,0),    C565(10,0,0),   C565(26,4,4),   C565(44,8,8),    C565(210,36,26),  C565(165,48,14),   C565(205,46,36), C565(130,34,24), C565(64,14,12), 40,0,0},
};
#define THEME_N 8
static const Theme* T = &THEMES[0];

enum Page : uint8_t { P_CLOCK = 0, P_COUNT };
static const char* const FACE_TXT_EN[12] = {
    "Neon", "Analog", "Orbit", "Retro", "Rings", "Words",
    "Matrix", "Window", "Sand", "Life", "Day", "Builder"
};
static const char* const FACE_TXT_FR[12] = {
    "Neon", "Analogique", "Orbite", "Retro", "Anneaux", "Mots",
    "Matrix", "Fenetre", "Sable", "Vie", "Jour", "Builder"
};
static inline const char* faceName(int idx) {
    int k = (idx >= 0 && idx < 12) ? idx : 0;
    return g_lang_fr ? FACE_TXT_FR[k] : FACE_TXT_EN[k];
}
#define FACE_N 12

#define ALARM_N 4
struct Alarm { bool on; int8_t h, m; uint8_t days; };
struct Settings {
    uint8_t theme = 0, face = 11;
    bool h24 = true, leds = true;
    Alarm al[ALARM_N] = {};
    float lat = 48.8566f, lon = 2.3522f; /* default Paris, updated via IP geolocation */
    char city[32] = "Paris";
    char note[48] = "";
};
static Settings S;
static char alName[ALARM_N][13] = {};

struct Wx {
    bool valid = false, day = true;
    float t = 18.f, feels = 18.f, wind = 8.f;
    uint8_t hum = 55, code = 0, h0 = 0, cloud = 20;
    int16_t aqi = 28;
    int16_t hT[12] = {};
    uint8_t hP[12] = {};
    int16_t dMax[4] = {}, dMin[4] = {};
};
enum { PS_IDLE = 0, PS_RUN, PS_PAUSE };
enum { TS_IDLE = 0, TS_RUN, TS_PAUSE };
static const char* const PH_TXT[] = {"FOCUS", "PAUSE", "REPOS"};

struct Runtime {
    bool timeSynced = true;
    uint32_t snoozeUntil = 0;
    uint32_t alarmFired = 0;
    uint8_t pomState = PS_IDLE, pomPhase = 0;
    uint8_t tmrState = TS_IDLE;
    int32_t tmrSet = 5 * 60, tmrRemain = 5 * 60;
    uint32_t tmrEnd = 0;
    bool swRun = false;
    bool charging = false, hasBatt = true;
    int battPctVal = 100;
    Wx wx;
};
static Runtime R;

/* Globals referenced by s_faces.h & s_builder.h */
static TFT_eSPI tft;
static TFT_eSprite spr(&tft);
static uint8_t page = P_CLOCK;
static int curDX = 0;
static float fdt = 0.016f;
static bool nightNow = false;
static bool buddyOn = true;
static volatile uint8_t pw = 0;
static uint8_t transSlow = 1;
static uint32_t homeLedFlashUntil = 0;
static char toastMsg[48] = "";
static uint32_t toastAt = 0, toastDur = 0;
uint32_t lastAct = 0;

static bool g_auto_night_active = false;
static inline void applyTheme() {
    bool forceNight = g_auto_night_active || (S.theme == 7);
    T = forceNight ? &THEMES[7] : &THEMES[S.theme % THEME_N];
    nightNow = forceNight;
}
static inline void ledFlash(uint8_t, uint8_t, uint8_t) { homeLedFlashUntil = millis() + 180; }
static inline void goPage(uint8_t p, int) { page = p; }
static inline uint8_t battPct() { return (uint8_t)constrain(R.battPctVal, 0, 100); }
static inline uint32_t nowS() { return (uint32_t)time(nullptr); }
static inline int64_t nowMs() { struct timeval tv; gettimeofday(&tv, nullptr); return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000; }

static void localNow(struct tm& t) {
#ifdef SULPHON_SHOT_DEMO
    memset(&t, 0, sizeof t);
    t.tm_year = 126; t.tm_mon = 11; t.tm_mday = 22; t.tm_wday = 2; t.tm_yday = 355;
    t.tm_hour = 14; t.tm_min = 25; t.tm_sec = 38;
    return;
#endif
    time_t n = time(nullptr);
    struct tm* lt = localtime(&n);
    if (lt) t = *lt;
    else { memset(&t, 0, sizeof t); t.tm_hour = 12; t.tm_mday = 22; t.tm_mon = 11; t.tm_year = 126; }
}
static int32_t localOffsetS() {
    time_t n = time(nullptr);
    struct tm lt, gt;
    struct tm* lp = localtime(&n);
    struct tm* gp = gmtime(&n);
    if (!lp || !gp) return 3600;
    lt = *lp; gt = *gp;
    int32_t d = (lt.tm_hour - gt.tm_hour) * 3600 + (lt.tm_min - gt.tm_min) * 60;
    int dd = lt.tm_yday - gt.tm_yday;
    if (dd > 1) dd = -1;
    if (dd < -1) dd = 1;
    return d + dd * 86400;
}
static void fmtHM(char* b, size_t n, int h, int m, bool h24) {
    if (h24) snprintf(b, n, "%02d:%02d", h, m);
    else { int hh = h % 12; if (!hh) hh = 12; snprintf(b, n, "%d:%02d", hh, m); }
}
static void fmtDur(char* b, size_t n, int32_t s) {
    if (s < 0) s = 0;
    if (s >= 3600) snprintf(b, n, "%ld:%02ld:%02ld", (long)(s / 3600), (long)((s / 60) % 60), (long)(s % 60));
    else snprintf(b, n, "%02ld:%02ld", (long)(s / 60), (long)(s % 60));
}
static void upcase(char* s) { for (; *s; s++) *s = (char)toupper((unsigned char)*s); }

/* Short localized day & month names (ASCII-safe for 5x7 Sulphon font) */
static const char* shortDay(int wday) {
    static const char* const FR[7] = {"DIM","LUN","MAR","MER","JEU","VEN","SAM"};
    static const char* const EN[7] = {"SUN","MON","TUE","WED","THU","FRI","SAT"};
    int k = (wday >= 0 && wday < 7) ? wday : 0;
    return g_lang_fr ? FR[k] : EN[k];
}
static const char* shortMon(int mon) {
    static const char* const FR[12] = {"JAN","FEV","MAR","AVR","MAI","JUN","JUL","AOU","SEP","OCT","NOV","DEC"};
    static const char* const EN[12] = {"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};
    int k = (mon >= 0 && mon < 12) ? mon : 0;
    return g_lang_fr ? FR[k] : EN[k];
}
static void fmtShortDate(char* out, size_t cap, const struct tm& t) {
    snprintf(out, cap, "%s %02d %s", shortDay(t.tm_wday), t.tm_mday, shortMon(t.tm_mon));
}

/* Real Alarm & Timer logic (integrated with Neon, Builder, Sand, Day & Buddy!) */
static uint8_t g_ring_kind = 0; /* 0=none, 1=alarm, 2=timer */
static uint32_t alarmNext(uint32_t after, uint8_t* idx = nullptr) {
    if (!R.timeSynced) return 0;
    uint32_t best = 0;
    time_t x = (time_t)after;
    struct tm* lp = localtime(&x);
    if (!lp) return 0;
    struct tm base = *lp;
    for (uint8_t i = 0; i < ALARM_N; i++) {
        const Alarm& a = S.al[i];
        if (!a.on) continue;
        for (int d = 0; d < 8; d++) {
            struct tm c = base;
            c.tm_mday += d; c.tm_hour = a.h; c.tm_min = a.m; c.tm_sec = 0; c.tm_isdst = -1;
            time_t e = mktime(&c);
            if (e > (time_t)after && (a.days == 0 || (a.days >> c.tm_wday & 1))) {
                if (!best || (uint32_t)e < best) { best = (uint32_t)e; if (idx) *idx = i; }
                break;
            }
        }
    }
    return best;
}
static inline uint8_t alarmsOn() { uint8_t c = 0; for (int i = 0; i < ALARM_N; i++) c += S.al[i].on ? 1 : 0; return c; }
static inline int32_t pomRemaining() { return 0; }
static inline int32_t tmrRemaining() {
    if (R.tmrState == TS_RUN) { int32_t rem = (int32_t)(R.tmrEnd - nowS()); return rem > 0 ? rem : 0; }
    return R.tmrRemain;
}
static inline int64_t swElapsed() { return 0; }
static inline uint8_t ringKind() { return g_ring_kind; }

/* Weather state + optional manual demo override */
static volatile int g_wx_override = 0; /* 0 = live Wi-Fi, 1..6 = Sun/Cloud/Rain/Snow/Storm/Fog */
static Wx wxCopy() {
    Wx w = R.wx;
    if (g_wx_override > 0) {
        static const uint8_t DEMO_CODES[6] = { 0, 2, 63, 73, 95, 45 };
        w.valid = true;
        w.code = DEMO_CODES[(g_wx_override - 1) % 6];
        w.wind = (g_wx_override == 5) ? 26.f : (g_wx_override == 3) ? 14.f : 7.f;
        w.cloud = (g_wx_override == 1) ? 5 : (g_wx_override == 2) ? 45 : 85;
        if (g_wx_override == 4 && w.t > 1.f) w.t = -2.f;
    }
    return w;
}

enum WxIcon { WI_SUN, WI_PARTLY, WI_CLOUD, WI_FOG, WI_DRIZZLE, WI_RAIN, WI_SNOW, WI_STORM };
static WxIcon wxIcon(uint8_t c) {
    if (c == 0) return WI_SUN;
    if (c <= 2) return WI_PARTLY;
    if (c == 3) return WI_CLOUD;
    if (c == 45 || c == 48) return WI_FOG;
    if (c >= 51 && c <= 57) return WI_DRIZZLE;
    if ((c >= 61 && c <= 67) || (c >= 80 && c <= 82)) return WI_RAIN;
    if ((c >= 71 && c <= 77) || c == 85 || c == 86) return WI_SNOW;
    if (c >= 95) return WI_STORM;
    return WI_CLOUD;
}
static const char* wxText(uint8_t c) {
    if (g_lang_fr) {
        if (c == 0) return "Ciel degage";
        if (c == 1) return "Peu nuageux";
        if (c == 2) return "Eclaircies";
        if (c == 3) return "Couvert";
        if (c == 45 || c == 48) return "Brouillard";
        if (c >= 51 && c <= 57) return "Bruine";
        if (c >= 61 && c <= 67) return "Pluie";
        if (c >= 71 && c <= 77) return "Neige";
        if (c >= 80 && c <= 82) return "Averses";
        if (c == 85 || c == 86) return "Averses neige";
        if (c >= 95) return "Orage";
        return "--";
    }
    if (c == 0) return "Clear sky";
    if (c == 1) return "Mostly clear";
    if (c == 2) return "Partly cloudy";
    if (c == 3) return "Overcast";
    if (c == 45 || c == 48) return "Fog";
    if (c >= 51 && c <= 57) return "Drizzle";
    if (c >= 61 && c <= 67) return "Rain";
    if (c >= 71 && c <= 77) return "Snow";
    if (c >= 80 && c <= 82) return "Showers";
    if (c == 85 || c == 86) return "Snow showers";
    if (c >= 95) return "Thunderstorm";
    return "--";
}

/* Astronomy (NOAA sunrise/sunset & moon phase) */
static float sunEventUT(int doy, float lat, float lon, bool rising, float zenith = 90.833f) {
    float lngH = lon / 15.f, t = doy + ((rising ? 6 : 18) - lngH) / 24.f;
    float M = 0.9856f * t - 3.289f;
    float L = fmodf(M + 1.916f * sinf(M * DEG2RAD) + 0.020f * sinf(2 * M * DEG2RAD) + 282.634f + 720, 360);
    float RA = fmodf(atanf(0.91764f * tanf(L * DEG2RAD)) * RAD2DEG + 720, 360);
    RA += floorf(L / 90) * 90 - floorf(RA / 90) * 90; RA /= 15;
    float sinD = 0.39782f * sinf(L * DEG2RAD), cosD = cosf(asinf(sinD));
    float cosH = (cosf(zenith * DEG2RAD) - sinD * sinf(lat * DEG2RAD)) / (cosD * cosf(lat * DEG2RAD));
    if (cosH > 1 || cosH < -1) return -1;
    float Hh = (rising ? 360 - acosf(cosH) * RAD2DEG : acosf(cosH) * RAD2DEG) / 15;
    float Tt = Hh + RA - 0.06571f * t - 6.622f;
    return fmodf(Tt - lngH + 48, 24);
}
struct SunInfo { int16_t rise, set, dawn, dusk; float elev; float dayLen; };
static SunInfo sunToday() {
    static bool s_valid = false;
    static int s_yday = -1, s_hour = -1, s_min = -1;
    static float s_lat = 999.f, s_lon = 999.f;
    static SunInfo s_cache = {-1, -1, -1, -1, 20.f, 12.f};
    if (!R.timeSynced) return {-1, -1, -1, -1, 20.f, 12.f};
    struct tm t; localNow(t);
    if (s_valid && t.tm_yday == s_yday && t.tm_hour == s_hour && t.tm_min == s_min &&
        S.lat == s_lat && S.lon == s_lon) {
        return s_cache;
    }
    SunInfo s = {-1, -1, -1, -1, 20.f, 12.f};
    float off = localOffsetS() / 3600.f;
    auto loc = [&](float ut) -> int16_t { return ut < 0 ? -1 : (int16_t)(fmodf(ut + off + 48, 24) * 60); };
    s.rise = loc(sunEventUT(t.tm_yday + 1, S.lat, S.lon, true));
    s.set  = loc(sunEventUT(t.tm_yday + 1, S.lat, S.lon, false));
    s.dawn = loc(sunEventUT(t.tm_yday + 1, S.lat, S.lon, true, 96));
    s.dusk = loc(sunEventUT(t.tm_yday + 1, S.lat, S.lon, false, 96));
    if (s.rise >= 0 && s.set >= 0) s.dayLen = ((s.set - s.rise + 1440) % 1440) / 60.f;
    float hr = t.tm_hour + t.tm_min / 60.f - off;
    float g = 2 * PI / 365 * (t.tm_yday + (hr - 12) / 24);
    float eqt = 229.18f * (0.000075f + 0.001868f * cosf(g) - 0.032077f * sinf(g) - 0.014615f * cosf(2 * g) - 0.040849f * sinf(2 * g));
    float decl = 0.006918f - 0.399912f * cosf(g) + 0.070257f * sinf(g) - 0.006758f * cosf(2 * g) + 0.000907f * sinf(2 * g);
    float tst = hr * 60 + eqt + 4 * S.lon;
    float ha = (tst / 4 - 180) * DEG2RAD, la = S.lat * DEG2RAD;
    s.elev = asinf(constrain(sinf(la) * sinf(decl) + cosf(la) * cosf(decl) * cosf(ha), -1.f, 1.f)) * RAD2DEG;
    s_cache = s; s_yday = t.tm_yday; s_hour = t.tm_hour; s_min = t.tm_min;
    s_lat = S.lat; s_lon = S.lon; s_valid = true;
    return s;
}
static float moonPhase() {
    double days = (nowS() / 86400.0 + 2440587.5) - 2451550.26;
    double p = fmod(days / 29.530588853, 1.0);
    if (p < 0) p += 1.0;
    return (float)p;
}
static float moonIllum(float p) { return (1.f - cosf(p * 2 * PI)) / 2.f; }

/* ---- Sulphon GFX primitives (ported from s_gfx.h) ---- */
static inline uint16_t mixc(uint16_t fg, uint16_t bg, uint8_t a) { return spr.alphaBlend(a, fg, bg); }
static inline float wave(uint32_t ms, float div) { uint32_t p = (uint32_t)(div * 6.2831853f + .5f); return (float)(ms % p) / div; }
static inline uint16_t bgAt(int yAbs) { return mixc(T->bgBot, T->bgTop, (uint8_t)constrain(yAbs * 255 / (H - 1), 0, 255)); }
static inline uint16_t bgv(int y) { return bgAt(y + SB); }

struct VPRect { int x, y, w, h; };
static VPRect vpCur = {0, 0, W, H};
static inline void vpSet(int x, int y, int w, int h) { vpCur = {x, y, w, h}; spr.setViewport(x, y, w, h, true); }
static inline void vpReset() { vpCur = {0, 0, W, H}; spr.resetViewport(); }
template <class F> static inline void absDraw(F f) {
    spr.setViewport(vpCur.x, vpCur.y, vpCur.w, vpCur.h, false);
    f(vpCur.x, vpCur.y);
    spr.setViewport(vpCur.x, vpCur.y, vpCur.w, vpCur.h, true);
}
static int16_t txt(const char* s, int x, int y, uint8_t font, uint16_t col, uint8_t datum = TL_DATUM) {
    spr.setTextFont(font); spr.setTextDatum(datum); spr.setTextColor(col);
    int16_t w = 0; absDraw([&](int ox, int oy) { w = spr.drawString(s, x + ox, y + oy); });
    return w;
}
static void txtGlow(const char* s, int x, int y, uint8_t font, uint16_t col, uint16_t bg, uint8_t datum = MC_DATUM) {
    txt(s, x + 1, y + 1, font, mixc(col, bg, 50), datum);
    txt(s, x - 1, y, font, mixc(col, bg, 28), datum);
    txt(s, x, y, font, col, datum);
}
static void txtFit(const char* s, int x, int y, uint8_t font, uint16_t col, int maxW, uint8_t datum = TL_DATUM) {
    if (spr.textWidth(s, font) <= maxW) { txt(s, x, y, font, col, datum); return; }
    char b[48]; strncpy(b, s, sizeof b - 1); b[sizeof b - 1] = 0;
    int n = (int)strlen(b);
    while (n > 1) { b[--n] = 0; b[n - 1] = '.'; if (n > 2) b[n - 2] = '.'; if (spr.textWidth(b, font) <= maxW) break; }
    txt(b, x, y, font, col, datum);
}
static void wLine(float ax, float ay, float bx, float by, float wd, uint32_t fg, uint32_t bg) {
    absDraw([&](int ox, int oy) { spr.drawWideLine(ax + ox, ay + oy, bx + ox, by + oy, wd, fg, bg); });
}
static void wSpot(float cx, float cy, float r, uint32_t fg, uint32_t bg) {
    absDraw([&](int ox, int oy) { spr.drawSpot(cx + ox, cy + oy, r, fg, bg); });
}
static void wArc(int cx, int cy, int r, int ir, uint32_t sa, uint32_t ea, uint32_t fg, uint32_t bg, bool round) {
    absDraw([&](int ox, int oy) { spr.drawSmoothArc(cx + ox, cy + oy, r, ir, sa, ea, fg, bg, round); });
}
static inline void clipBegin(int x, int y, int w, int h) { vpSet(curDX + x, SB + y, w, h); }
static inline void clipEnd() { vpSet(curDX, SB, W, CH); }
static inline void card(int x, int y, int w, int h, int r, uint16_t c) { spr.fillSmoothRoundRect((float)x, (float)y, (float)w, (float)h, (float)r, c); }

static void arcFrac(int cx, int cy, int r, int ir, float f, uint16_t fg, uint16_t bg) {
    f = constrain(f, 0.f, 1.f); if (f < 0.004f) return;
    uint32_t deg = (uint32_t)(f * 360.f + .5f);
    if (deg >= 360) { wArc(cx, cy, r, ir, 0, 360, fg, bg, false); return; }
    uint32_t e = 180 + deg;
    if (e <= 360) wArc(cx, cy, r, ir, 180, e, fg, bg, false);
    else { wArc(cx, cy, r, ir, 180, 360, fg, bg, false); if (e > 361) wArc(cx, cy, r, ir, 0, e - 360, fg, bg, false); }
    float rm = (r + ir) / 2.f, hw = (r - ir) / 2.f, a = f * 6.28318f;
    wSpot((float)cx, cy - rm, hw, fg, bg);
    wSpot(cx + rm * sinf(a), cy - rm * cosf(a), hw, fg, bg);
}
static void drawDeg(int x, int y, int r, uint16_t c) { spr.drawCircle(x, y, r, c); if (r > 2) spr.drawCircle(x, y, r - 1, c); }
static int degText(const char* s, int x, int y, uint8_t font, uint16_t col, uint8_t datum) {
    int w = txt(s, x, y, font, col, datum);
    int fh = TFT_eSprite::fontHeight(font);
    int left = (datum == TC_DATUM || datum == MC_DATUM) ? x - w / 2 : (datum == TR_DATUM || datum == MR_DATUM) ? x - w : x;
    int top = (datum == MC_DATUM || datum == ML_DATUM || datum == MR_DATUM) ? y - fh / 2 : y;
    int r = font >= 4 ? 3 : font == 2 ? 2 : 1;
    drawDeg(left + w + r + 1, top + r + 1, r, col);
    return w + 2 * r + 2;
}
static void iconBell(int x, int y, uint16_t c) {
    spr.fillSmoothCircle((float)x, (float)(y - 1), 3, c); spr.fillRect(x - 3, y - 1, 7, 3, c);
    spr.drawFastHLine(x - 4, y + 2, 9, c); spr.fillRect(x - 1, y + 3, 2, 2, c);
}
static void cloudShape(float cx, float cy, float s, uint16_t c, uint16_t bg) {
    spr.fillSmoothCircle(cx - 8 * s, cy + 2 * s, 7 * s, c, bg);
    spr.fillSmoothCircle(cx + 1 * s, cy - 4 * s, 10 * s, c, bg);
    spr.fillSmoothCircle(cx + 10 * s, cy + 3 * s, 6 * s, c, bg);
    spr.fillSmoothRoundRect(cx - 15 * s, cy + 1 * s, 31 * s, 9 * s, 4 * s, c, bg);
}
static void sunShape(float cx, float cy, float s, uint16_t bg, bool rays) {
    uint16_t core = C565(255, 200, 40), glow = mixc(C565(255, 150, 0), bg, 70);
    float rot = wave(millis(), 2600.f);
    if (rays) for (int i = 0; i < 8; i++) {
        float a = rot + i * 0.7854f;
        wLine(cx + cosf(a) * 13 * s, cy + sinf(a) * 13 * s, cx + cosf(a) * 18 * s, cy + sinf(a) * 18 * s, max(1.f, 2.5f * s), core, bg);
    }
    spr.fillSmoothCircle(cx, cy, 11 * s, glow, bg);
    spr.fillSmoothCircle(cx, cy, 9 * s, core, bg);
    spr.fillSmoothCircle(cx - 3 * s, cy - 3 * s, 3 * s, C565(255, 240, 170), core);
}
static void moonShape(float cx, float cy, float s, uint16_t bg) {
    spr.fillSmoothCircle(cx, cy, 10 * s, C565(235, 235, 210), bg);
    spr.fillSmoothCircle(cx + 5 * s, cy - 4 * s, 9 * s, bg, bg);
}
static void drawWxIcon(WxIcon k, int cx, int cy, float s, bool day, uint16_t bg) {
    uint32_t t = millis();
    uint16_t cw = C565(230, 236, 250), cg = C565(150, 160, 185);
    switch (k) {
        case WI_SUN: if (day) sunShape((float)cx, (float)cy, s, bg, true); else moonShape((float)cx, (float)cy, s * 1.2f, bg); break;
        case WI_PARTLY:
            if (day) sunShape(cx - 7 * s, cy - 7 * s, s * .8f, bg, true); else moonShape(cx - 7 * s, cy - 8 * s, s, bg);
            cloudShape(cx + 3 * s + sinf(wave(t, 900.f)) * 1.5f * s, cy + 5 * s, s * .85f, cw, bg); break;
        case WI_CLOUD:
            cloudShape(cx - 6 * s, cy - 5 * s, s * .65f, cg, bg);
            cloudShape(cx + 3 * s + sinf(wave(t, 1100.f)) * 2 * s, cy + 3 * s, s * .9f, cw, bg); break;
        case WI_FOG:
            for (int i = 0; i < 4; i++) { float o = sinf(wave(t, 700.f) + i) * 4 * s;
                wLine(cx - 16 * s + o, cy - 9 * s + i * 7 * s, cx + 16 * s + o, cy - 9 * s + i * 7 * s, 2.5f * s, cg, bg); }
            break;
        case WI_DRIZZLE: case WI_RAIN: case WI_STORM: {
            cloudShape((float)cx, cy - 6 * s, s * .95f, k == WI_STORM ? cg : cw, bg);
            int drops = k == WI_DRIZZLE ? 3 : 5;
            for (int i = 0; i < drops; i++) {
                float ph = fmodf((t % 500) / 500.f + i * .37f, 1.f);
                float x = cx - 12 * s + i * (24.f * s / (drops - 1)) - ph * 3 * s, y = cy + 6 * s + ph * 14 * s;
                wLine(x, y, x - 2 * s, y + 5 * s, 1.6f * s, mixc(C565(90, 170, 255), bg, (uint8_t)(255 * (1 - ph))), bg);
            }
            if (k == WI_STORM && (t % 2200) < 180) {
                spr.fillTriangle(cx + 1 * s, cy + 2 * s, cx - 6 * s, cy + 14 * s, cx + 1 * s, cy + 12 * s, C565(255, 230, 60));
                spr.fillTriangle(cx + 1 * s, cy + 10 * s, cx + 6 * s, cy + 10 * s, cx - 3 * s, cy + 24 * s, C565(255, 230, 60));
            }
        } break;
        case WI_SNOW:
            cloudShape((float)cx, cy - 6 * s, s * .95f, cw, bg);
            for (int i = 0; i < 5; i++) { float ph = fmodf((t % 1400) / 1400.f + i * .29f, 1.f);
                spr.fillSmoothCircle(cx - 12 * s + i * 6 * s + sinf(ph * 6 + i) * 2 * s, cy + 6 * s + ph * 15 * s, 1.6f * s, cw, bg); }
            break;
    }
}
static void drawMoon(int cx, int cy, int r, float phase, uint16_t bg) {
    uint16_t lit = C565(236, 232, 210), dark = mixc(C565(60, 62, 80), bg, 200);
    float k = cosf(phase * 2 * PI);
    for (int y = -r; y <= r; y++) {
        float w = sqrtf((float)(r * r - y * y));
        spr.drawFastHLine(cx - (int)w, cy + y, (int)(2 * w) + 1, dark);
        float a, b;
        if (phase < .5f) { a = w * k; b = w; } else { a = -w; b = -w * k; }
        if (b > a) spr.drawFastHLine(cx + (int)roundf(a), cy + y, (int)roundf(b - a) + 1, lit);
    }
    spr.drawSmoothCircle((float)cx, (float)cy, (float)r, mixc(lit, bg, 90), bg);
    if (moonIllum(phase) > .3f) {
        spr.fillSmoothCircle((float)(cx - r / 3), (float)(cy - r / 4), (float)max(1, r / 6), mixc(C565(180, 176, 160), lit, 120));
        spr.fillSmoothCircle((float)(cx + r / 4), (float)(cy + r / 3), (float)max(1, r / 7), mixc(C565(180, 176, 160), lit, 120));
    }
}
struct Pt { float x, y, v; uint8_t b; };
static Pt pts[26];
static bool ptsInit = false;
static void drawParticles() {
    if (!ptsInit) { for (auto& p : pts) { p.x = (float)random(W); p.y = (float)(SB + random(CH)); p.v = 2 + random(60) / 10.f; p.b = (uint8_t)(30 + random(90)); } ptsInit = true; }
    bool stars = (S.theme == 5) || nightNow;
    uint32_t t = millis();
    for (int i = 0; i < 26; i++) {
        Pt& p = pts[i];
        if (stars) {
            uint8_t tw = (uint8_t)(p.b * (.55f + .45f * sinf(wave(t, 400.f) + i * 1.7f)));
            spr.drawPixel((int)p.x, (int)p.y, mixc(nightNow ? T->pri : COL_WHITE, bgAt((int)p.y), nightNow ? tw / 3 : tw));
        } else {
            p.y -= p.v * fdt; if (p.y < SB) { p.y = H - 1; p.x = (float)random(W); }
            spr.drawPixel((int)p.x, (int)p.y, mixc(T->pri, bgAt((int)p.y), p.b / 2));
        }
    }
}
