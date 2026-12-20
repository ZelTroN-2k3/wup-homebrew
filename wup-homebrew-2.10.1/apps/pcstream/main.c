/* PC Stream v1.0.1 PRO — Application .wup dediee pour le streaming PC sans fil sur Wii U GamePad.
 * 100 % compatible protocole libwupstream v3 (WUP PC Stream Pro, Cemu, melonDS, Azahar) :
 *   - Decodage materiel H.264 854x480 60 FPS + Audio 48 kHz stereo + Controles 128 octets
 *   - Micro, Camera H.264, NFC, Infrarouge, Barre capteurs, Vibrations
 *   - Ecran d'attente moderne ultra-leger (GamePad <-> ligne de transfert animee <-> PC)
 *   - Infos reseau en direct (IP GamePad, Wi-Fi dBm, batterie, horloge), 3 themes,
 *     menu HOME tactile en francais avec telemetrie temps reel, luminosite rapide,
 *     reconnexion fluide, alertes audio/haptiques, LED HOME respirante et eco-veille 2 min.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "wup.h"
#include "handoff.h"
#include "wup_hw.h"

WUP_APP("PC Stream");

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define CLOCK (*(volatile u32 *)0xf0000408u) /* ~997.3 kHz */
#define PREFS_PATH "/save/pcstream/prefs.txt"
#define ECO_IDLE_MS 120000u /* 2 minutes */

static u32 ms_, last_clk, frac;
static u32 clock_ms(void) {
    u32 c = CLOCK;
    frac += c - last_clk;
    last_clk = c;
    ms_ += frac / 997;
    frac %= 997;
    return ms_;
}

/* Onde triangulaire entiere 0..255 (zero flottant sur ARM9 sans FPU) */
static int tri_wave(u32 now, u32 period) {
    u32 p = now % period;
    u32 half = period / 2u;
    return p < half ? (int)(p * 255u / half) : (int)((period - p) * 255u / half);
}

/* ============================================================================
 * Preferences sauvegardees (/save/pcstream/prefs.txt)
 * ============================================================================ */
enum { THEME_DARK = 0, THEME_LIGHT = 1, THEME_NIGHT = 2, THEME_COUNT = 3 };
enum { ALERT_ALL = 0, ALERT_VIB = 1, ALERT_OFF = 2, ALERT_COUNT = 3 };

static struct {
    int theme;       /* 0: Sombre Pro, 1: Clair Wii U, 2: Nuit OLED */
    int alerts;      /* 0: Son+Vib, 1: Vib seule, 2: Silencieux */
    int eco_sleep;   /* 1: baisse luminosite apres 2 min d'inactivite */
    int bright_lvl;  /* 0: niveau du menu, 1..6: niveau manuel */
} prefs = { THEME_DARK, ALERT_ALL, 1, 0 };

static void prefs_load(void) {
    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET)) {
        if (ho->ui & WUP_UI_QUIET) prefs.alerts = ALERT_VIB;
    }
    if (!wup_fs_ok()) return;
    char buf[128];
    int n = fs_read(PREFS_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int t = prefs.theme, a = prefs.alerts, e = prefs.eco_sleep, b = prefs.bright_lvl;
    if (sscanf(buf, "%d %d %d %d", &t, &a, &e, &b) >= 3) {
        if (t >= 0 && t < THEME_COUNT) prefs.theme = t;
        if (a >= 0 && a < ALERT_COUNT) prefs.alerts = a;
        prefs.eco_sleep = e ? 1 : 0;
        if (b >= 0 && b <= 6) prefs.bright_lvl = b;
    }
}

static void prefs_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/pcstream");
    char buf[64];
    int n = snprintf(buf, sizeof buf, "%d %d %d %d\n", prefs.theme, prefs.alerts, prefs.eco_sleep, prefs.bright_lvl);
    if (n > 0) fs_write(PREFS_PATH, buf, (u32)n);
}

static int user_backlight_level(void) {
    if (prefs.bright_lvl >= 1 && prefs.bright_lvl <= 6) return prefs.bright_lvl;
    int p = wup_backlight_level(), best = 1;
    for (int l = 2; l <= 6; l++)
        if (abs(hw_backlight_percent(l) - p) < abs(hw_backlight_percent(best) - p)) best = l;
    return best;
}

static int user_backlight_pct(void) {
    if (prefs.bright_lvl >= 1 && prefs.bright_lvl <= 6) return hw_backlight_percent(prefs.bright_lvl);
    return wup_backlight_level();
}

/* ============================================================================
 * Palette de themes
 * ============================================================================ */
typedef struct {
    const char *name;
    rgb24_t bg_top, bg_bot;
    px_t hdr_bg, card_bg, card_bdr, pill_bg, pill_bdr;
    px_t accent, accent2, ok, warn, err;
    px_t txt, txt_dim;
    px_t dev_body, dev_bdr, dev_scr, dev_ctrl;
    px_t btn_bg, btn_sel;
} theme_t;

static const theme_t THEMES[THEME_COUNT] = {
    /* 0: Sombre Pro (assorti a WUP PC Stream.exe) */
    {
        "Sombre Pro",
        C24(0x0A, 0x10, 0x1E), C24(0x12, 0x1C, 0x33),
        RGB(0x0D, 0x15, 0x26), RGB(0x14, 0x20, 0x36), RGB(0x27, 0x3B, 0x5B),
        RGB(0x18, 0x27, 0x42), RGB(0x2B, 0x41, 0x66),
        RGB(0x22, 0xD3, 0xEE), RGB(0x60, 0xA5, 0xFA),
        RGB(0x10, 0xB9, 0x81), RGB(0xF5, 0x9E, 0x0B), RGB(0xEF, 0x44, 0x44),
        RGB(0xF1, 0xF5, 0xF9), RGB(0x94, 0xA3, 0xB8),
        RGB(0x1E, 0x29, 0x3B), RGB(0x47, 0x55, 0x69), RGB(0x08, 0x12, 0x24), RGB(0x33, 0x41, 0x55),
        RGB(0x1D, 0x2D, 0x4A), RGB(0x02, 0x84, 0xC7)
    },
    /* 1: Clair Wii U */
    {
        "Clair Wii U",
        C24(0xEE, 0xF4, 0xFA), C24(0xDC, 0xE7, 0xF3),
        RGB(0xF8, 0xFA, 0xFC), RGB(0xFF, 0xFF, 0xFF), RGB(0xC6, 0xD5, 0xE6),
        RGB(0xF4, 0xF8, 0xFC), RGB(0xC4, 0xD4, 0xE6),
        RGB(0x00, 0x9A, 0xC7), RGB(0x25, 0x63, 0xEB),
        RGB(0x05, 0x96, 0x69), RGB(0xD9, 0x77, 0x06), RGB(0xDC, 0x26, 0x26),
        RGB(0x0F, 0x17, 0x2A), RGB(0x64, 0x74, 0x8B),
        RGB(0xF1, 0xF5, 0xF9), RGB(0x94, 0xA3, 0xB8), RGB(0x1E, 0x29, 0x3B), RGB(0xCB, 0xD5, 0xE1),
        RGB(0xE8, 0xF0, 0xF8), RGB(0x00, 0x9A, 0xC7)
    },
    /* 2: Nuit OLED */
    {
        "Nuit OLED",
        C24(0x02, 0x04, 0x08), C24(0x06, 0x0B, 0x15),
        RGB(0x05, 0x08, 0x10), RGB(0x0B, 0x11, 0x1D), RGB(0x1E, 0x2B, 0x42),
        RGB(0x0E, 0x16, 0x26), RGB(0x1F, 0x2E, 0x47),
        RGB(0x38, 0xBD, 0xF8), RGB(0x81, 0x8C, 0xF8),
        RGB(0x34, 0xD3, 0x99), RGB(0xFB, 0xBF, 0x24), RGB(0xF8, 0x71, 0x71),
        RGB(0xE2, 0xE8, 0xF0), RGB(0x7C, 0x8D, 0xA6),
        RGB(0x11, 0x18, 0x27), RGB(0x33, 0x41, 0x55), RGB(0x03, 0x07, 0x12), RGB(0x1F, 0x29, 0x37),
        RGB(0x14, 0x1E, 0x30), RGB(0x03, 0x69, 0xA1)
    }
};

static const theme_t *cur_theme(void) { return &THEMES[prefs.theme]; }

/* ============================================================================
 * Audio carillon 100% entier (zero flottant) & retour haptique non bloquant
 * ============================================================================ */
static const int16_t SIN64[64] = {
       0,  235,  468,  696,  918, 1131, 1333, 1523,
    1697, 1855, 1995, 2116, 2217, 2297, 2354, 2389,
    2400, 2389, 2354, 2297, 2217, 2116, 1995, 1855,
    1697, 1523, 1333, 1131,  918,  696,  468,  235,
       0, -235, -468, -696, -918,-1131,-1333,-1523,
   -1697,-1855,-1995,-2116,-2217,-2297,-2354,-2389,
   -2400,-2389,-2354,-2297,-2217,-2116,-1995,-1855,
   -1697,-1523,-1333,-1131, -918, -696, -468, -235
};

static u32 haptic_until;
static int haptic_on;

static void trigger_haptic(u32 now, u32 dur_ms) {
    if (prefs.alerts == ALERT_OFF) return;
    wup_rumble(1);
    haptic_on = 1;
    haptic_until = now + dur_ms;
}

/* Carillon ultra-rapide (< 0.2 ms CPU, entier pur) : utilise uniquement hors stream */
static void play_chime(int up) {
    if (prefs.alerts != ALERT_ALL) return;
    /* Pas de phase en virgule fixe 16.16 sur table 64 entrees a 48 kHz : step = f * 64 * 65536 / 48000 */
    const u32 st1 = up ? 45739u : 57627u; /* ~523 Hz / ~659 Hz */
    const u32 st2 = up ? 68531u : 45739u; /* ~784 Hz / ~523 Hz */
    const int n_note = 2400;              /* 50 ms par note (100 ms total) */
    static int16_t buf[256 * 2];
    for (int note = 0; note < 2; note++) {
        u32 step = note == 0 ? st1 : st2;
        u32 ph = 0;
        int done = 0;
        while (done < n_note) {
            int chunk = n_note - done;
            if (chunk > 256) chunk = 256;
            for (int i = 0; i < chunk; i++) {
                int idx = done + i;
                int env = 256;
                if (idx < 192) env = (idx * 256) / 192;
                else if (idx > n_note - 512) env = ((n_note - idx) * 256) / 512;
                int16_t v = (int16_t)((SIN64[(ph >> 16) & 63u] * env) >> 8);
                ph += step;
                buf[2 * i] = v;
                buf[2 * i + 1] = v;
            }
            if (wup_audio_room() < chunk) break;
            wup_audio_queue(buf, chunk);
            done += chunk;
        }
    }
}

/* ============================================================================
 * Reseau & moteur Streamer (protocole libwupstream v3 — strictement identique a menu/stream)
 * ============================================================================ */
static int sock = -1;
static int net_ok;
static struct sockaddr_in peer_sa;
static u32 peer_on, last_ms, quiet_until, beacon_ms, in_ms, stat_ms;
static u16 in_seq;

static void send_to(const struct sockaddr_in *to, const void *d, u32 n) {
    sendto(sock, d, n, 0, (const struct sockaddr *)to, sizeof *to);
}
static void send_peer(const void *d, u32 n) {
    if (peer_on) send_to(&peer_sa, d, n);
}
static int send_peer_ok(const void *d, u32 n) {
    return peer_on && sendto(sock, d, n, MSG_DONTWAIT, (const struct sockaddr *)&peer_sa, sizeof peer_sa) == (int)n ? 0 : -1;
}

/* Etat video & ecran */
static u32 von, need_idr = 1, frames, shown, lit_at, lit_ms;
static u32 level, leave_ms;
static int wait_lit;        /* 1 quand l'ecran d'attente est allume (256) */
static int eco_dimmed;      /* 1 quand la veille eco 2 min a baisse le retroeclairage */
static u32 last_activity_ms;
static int menu_on;
static char peer_name[25];
static char peer_ip_str[20];
static char last_peer_name[25];
static char last_peer_ip[20];
static int ever_connected;
static int can_quit;

static void hello_name(const u8 *d) {
    for (int i = 0; i < 24; i++) {
        char c = (char)d[8 + i];
        peer_name[i] = (c >= 32 && c <= 126) ? c : (c == 0 ? 0 : ' ');
    }
    peer_name[24] = 0;
}

/* Compteurs & telemetrie */
static u32 keys, lost, stalls, gap_max, poll_ms, full, t_start;
static u32 fps_now, fps_frames_prev, fps_ms_prev;
static u32 resent;

/* Forward declarations UI */
static void wait_show_fadein(u32 now);

static void eco_wake(u32 now) {
    last_activity_ms = now;
    if (eco_dimmed) {
        eco_dimmed = 0;
        wup_backlight(user_backlight_pct());
    }
}

/* CRITIQUE : zero gfx_fade / zero blocage dans frame_done (identique a menu/stream/main.c) */
static int frame_done(const u8 *data, u32 len, int idr, u32 now) {
    if (!idr && (need_idr || wup_video_need_key())) { need_idr = 1; return -1; }
    if (!shown) {
        wait_lit = 0;
        gfx_brightness(0);
        if (wup_video_open()) return -1;
        shown = 1;
        lit_at = 0;
    }
    if (wup_video_frame(data, len, idr)) {
        need_idr = 1;
        if (von) stalls++;
        von = 0;
        return -1;
    }
    von = 1;
    need_idr = 0;
    frames++;
    if (idr) keys++;
    if (shown == 1 && ++lit_at == 3) {
        shown = 2;
        lit_ms = now;
        level = 0;
    }
    return 0;
}
static u32 waiting(void) { return von ? (u32)wup_video_waiting() : 0; }

/* Reassemblage video 4 trames (700 KB) */
#define NASM 4
#define FRAME_MAX (128 * 1400u)
static struct { u32 len, npk, have, got[4], t_rx, t_nack, t_head; u8 known, idr; u8 *data; } as[NASM];
static u32 next_f, seen_f, sync;
static void nack(u32 now);
static void as_clear(int i) { u8 *d = as[i].data; memset(&as[i], 0, sizeof as[i]); as[i].data = d; }
static void as_reset(u32 f) { for (int i = 0; i < NASM; i++) as_clear(i); next_f = seen_f = f; sync = 1; }

static void video(const u8 *d16, u32 len, const u8 *h, u32 now) {
    u32 fno = *(u32 *)(h + 4), off = *(u32 *)(h + 8), total = *(u32 *)(h + 12), n = len - 16u, idr = h[1] & 1;
    if (idr && (!sync || fno != next_f || !as[0].idr)) {
        if (sync && (int)(fno - next_f) < 0) return;
        as_reset(fno); as[0].idr = 1; as[0].t_head = now;
    }
    if (!sync || (need_idr && !as[0].idr)) return;
    int d = (int)(fno - next_f);
    if (d < 0) return;
    if (d >= NASM) { lost++; need_idr = 1; sync = 0; return; }
    if ((int)(fno - seen_f) > 0) seen_f = fno;
    if (!as[d].known) {
        if (!total || total > FRAME_MAX) { full++; need_idr = 1; sync = 0; return; }
        as[d].known = 1; as[d].len = total; as[d].npk = (total + 1399) / 1400; as[d].have = 0; as[d].idr = (u8)idr;
        memset(as[d].got, 0, sizeof as[d].got);
    }
    u32 k = off / 1400;
    if (off % 1400 || k >= as[d].npk || off + n > as[d].len || (n != 1400 && off + n != as[d].len)) return;
    if (!(as[d].got[k / 32] >> (k % 32) & 1)) {
        memcpy(as[d].data + off, d16, n);
        as[d].got[k / 32] |= 1u << (k % 32);
        as[d].have++;
    }
    as[d].t_rx = now;
    if (d > 0 && as[d - 1].have != as[d - 1].npk) nack(now);
    while (as[0].known && as[0].have == as[0].npk) {
        if (frame_done(as[0].data, as[0].len, as[0].idr, now) && !as[0].idr) { sync = 0; return; }
        u8 *d0 = as[0].data;
        for (int i = 0; i < NASM - 1; i++) as[i] = as[i + 1];
        as[NASM - 1].data = d0; as_clear(NASM - 1);
        next_f++; as[0].t_head = now;
    }
}

static void watchdog(u32 now) {
    static u32 step_ms;
    if (shown < 2 || now - step_ms < 8) return;
    step_ms = now;
    u32 to = leave_ms ? (now - leave_ms < GFX_FADE_MS ? 256 - (now - leave_ms) * 256 / GFX_FADE_MS : 0)
                      : (now - lit_ms < 50 ? 0 : now - lit_ms - 50 < GFX_FADE_MS ? (now - lit_ms - 50) * 256 / GFX_FADE_MS : 256);
    if (leave_ms && to > level) to = level;
    if (to != level) gfx_brightness((int)(level = to));
}

static void nack(u32 now) {
    u8 m[4 + 8 * 40] = { 'N' }; u32 c = 0;
    for (int i = 0; i < NASM && (int)(next_f + i - seen_f) <= 0 && c < 40; i++) {
        int newest = next_f + i == seen_f;
        if (as[i].known && as[i].have == as[i].npk) continue;
        if (now - as[i].t_nack < 8 && as[i].t_nack) continue;
        if (newest && as[i].known && now - as[i].t_rx < 6) continue;
        u32 f = next_f + i;
        if (!as[i].known) {
            memcpy(m + 4 + 8 * c, &f, 4);
            m[8 + 8 * c] = m[9 + 8 * c] = 0xff;
            m[10 + 8 * c] = m[11 + 8 * c] = 0;
            c++;
        } else {
            for (u32 k = 0; k < as[i].npk && c < 40; k++) {
                if (!(as[i].got[k / 32] >> (k % 32) & 1)) {
                    memcpy(m + 4 + 8 * c, &f, 4);
                    m[8 + 8 * c] = (u8)k; m[9 + 8 * c] = (u8)(k >> 8);
                    m[10 + 8 * c] = m[11 + 8 * c] = 0;
                    c++;
                }
            }
        }
        as[i].t_nack = now ? now : 1;
    }
    if (!c || !peer_on) return;
    m[1] = (u8)c;
    resent += c;
    send_peer(m, 4 + 8 * c);
}

/* ---- Audio, vibrations, micro, camera, NFC, IR, barre capteurs, LED, retroeclairage */
static void audio(const u8 *d8, u32 len) {
    u32 n = (len - 8u) & ~15u;
    if (n && wup_audio_queued() < 48000 * 128 / 1000)
        wup_audio_queue((const int16_t *)d8, (int)(n / 4));
}

static u32 motor_ms, motor_on;
static void motor(int on, u32 now) {
    if (on) { if (!motor_on) wup_rumble(1); motor_on = 1; motor_ms = now; }
    else if (motor_on) { wup_rumble(0); motor_on = 0; }
}

static u32 mic_on, mic_seq;
static void mic(int on) {
    if (on == (int)mic_on) return;
    if (on) wup_mic_open(); else wup_mic_close();
    mic_on = (u32)on;
}
static void mic_poll(u32 now) {
    static u8 m[8 + 1024] __attribute__((aligned(4))) = { 'M' };
    static u32 have, first_ms;
    while (have < 512) {
        int n = wup_mic_read((int16_t *)(m + 8) + have, (int)(512 - have));
        if (n <= 0) break;
        if (!have) first_ms = now;
        have += (u32)n;
    }
    if (have == 512 || (have && now - first_ms >= 15)) {
        memcpy(m + 4, &mic_seq, 4); mic_seq += have;
        send_peer(m, 8 + 2 * have);
        have = 0;
    }
}

#define CAMF 0x10000
static u8 *cam_f, *cam_new;
static u32 cam_on, cam_want, cam_len, cam_pos, cam_no, cam_sent, cam_drop, cam_idx, cam_asked, cam_busy, cam_restarts;
static u8 cam_run, cam_seen;
static void cam(int on) {
    cam_want = (u32)on;
    if (on == (int)cam_on || (on && !von)) return;
    if (on) { if (wup_camera_encode_open()) return; cam_len = cam_pos = 0; cam_seen = 0xff; }
    else wup_camera_encode_close();
    cam_on = (u32)on;
}
static void cam_poll(void) {
    for (;;) {
        int n = wup_camera_encode_read(cam_len ? cam_new : cam_f, CAMF);
        if (n <= 0) break;
        u8 run = (u8)wup_camera_encode_starts();
        if (run != cam_seen) { cam_seen = run; cam_idx = 0; }
        if (cam_len) cam_drop++; else { cam_len = (u32)n; cam_pos = 0; cam_no = cam_idx; cam_run = run; }
        cam_idx++;
    }
    for (int parts = 0; cam_len && parts < 4 && wup_net_tx_room() > 6; parts++) {
        static u8 m[8 + 1024] __attribute__((aligned(4))) = { 'C' };
        u32 k = cam_len - cam_pos < 1024 ? cam_len - cam_pos : 1024;
        m[1] = cam_run; m[2] = (u8)(cam_pos / 1024); m[3] = (u8)((cam_len + 1023) / 1024);
        memcpy(m + 4, &cam_no, 4); memcpy(m + 8, cam_f + cam_pos, k);
        if (send_peer_ok(m, 8 + k)) { cam_busy++; break; }
        cam_pos += k;
        if (cam_pos == cam_len) { cam_len = 0; cam_sent++; }
    }
}

static struct { u8 present, proto, uid_len, sak, whole, atqa[2]; u16 len; u8 uid[10]; u8 data[231 * 4]; } nfc_cur;
static volatile u32 nfc_want, nfc_change, nfc_quit;
static int nfc_lock = -1, nfc_thread = -1;
static u32 nfc_sent = ~0u, nfc_ms;
static void nfc_publish(const wup_nfc_tag_t *t, const u8 *data, int len) {
    wup_sem_wait(nfc_lock, -1);
    memset(&nfc_cur, 0, sizeof nfc_cur);
    if (t) {
        nfc_cur.present = 1; nfc_cur.proto = t->protocol; nfc_cur.uid_len = t->uid_len; nfc_cur.sak = t->sak;
        memcpy(nfc_cur.atqa, t->atqa, 2); memcpy(nfc_cur.uid, t->uid, t->uid_len);
        if (len > 0) { nfc_cur.whole = 1; nfc_cur.len = (u16)len; memcpy(nfc_cur.data, data, (size_t)len); }
    }
    nfc_change++;
    wup_sem_signal(nfc_lock);
}
static void nfc_run(void *unused) {
    (void)unused;
    static u8 mem[231 * 4];
    int open = 0, have = 0, misses = 0;
    wup_nfc_tag_t cur;
    while (!nfc_quit) {
        if (!nfc_want) {
            if (open) { wup_nfc_close(); open = 0; if (have) { have = 0; nfc_publish(NULL, NULL, 0); } }
            wup_thread_sleep(100); continue;
        }
        if (!open) {
            if (wup_nfc_open()) { wup_thread_sleep(2000); continue; }
            open = 1;
        }
        wup_nfc_tag_t t;
        int r = wup_nfc_poll(&t);
        if (r == 1 && (!have || t.uid_len != cur.uid_len || memcmp(t.uid, cur.uid, t.uid_len))) {
            int len = 0;
            if (t.protocol == WUP_NFC_T2T) {
                int pages = wup_nfc_t2_pages();
                if (pages > 0 && !wup_nfc_t2_read(0, pages, mem)) len = pages * 4;
            }
            cur = t; have = 1; misses = 0;
            nfc_publish(&t, mem, len);
        } else if (r == 1) {
            u8 rd[2] = { 0x30, 0x00 }, b[16];
            if (t.protocol != WUP_NFC_T2T || wup_nfc_transceive(rd, 2, b, sizeof b, 100) < 0) {
                wup_nfc_release();
                if (t.protocol == WUP_NFC_T2T) { have = 0; nfc_publish(NULL, NULL, 0); }
            }
            misses = 0;
        } else if (have && ++misses >= 4) { have = 0; nfc_publish(NULL, NULL, 0); }
        wup_thread_sleep(have ? 300 : 100);
    }
    if (open) wup_nfc_close();
}
static void nfc(int on) {
    nfc_want = (u32)on;
    if (on && nfc_thread < 0) {
        if (nfc_lock < 0) nfc_lock = wup_sem_new(1, 1);
        nfc_quit = 0; nfc_thread = wup_thread_start(nfc_run, NULL, 8192, -1);
    }
}
static void nfc_report(u32 now) {
    if (!nfc_want || nfc_lock < 0 || (nfc_sent == nfc_change && now - nfc_ms < 500)) return;
    static u8 m[28 + sizeof nfc_cur.data] __attribute__((aligned(4)));
    wup_sem_wait(nfc_lock, -1);
    u32 c = nfc_change;
    memset(m, 0, 28);
    m[0] = 'T'; m[1] = nfc_cur.present; m[2] = nfc_cur.proto; m[3] = nfc_cur.uid_len; memcpy(m + 4, &c, 4);
    m[8] = nfc_cur.atqa[0]; m[9] = nfc_cur.atqa[1]; m[10] = nfc_cur.sak; m[11] = nfc_cur.whole;
    m[12] = (u8)nfc_cur.len; m[13] = (u8)(nfc_cur.len >> 8); memcpy(m + 16, nfc_cur.uid, 10);
    memcpy(m + 28, nfc_cur.data, nfc_cur.len);
    u32 n = 28u + nfc_cur.len;
    wup_sem_signal(nfc_lock);
    send_peer(m, n); nfc_sent = c; nfc_ms = now;
}

#define IR_MAX 340
static struct { u8 id, kind; u32 arg; int n; u32 us[IR_MAX]; } ir_req;
static u32 ir_us[IR_MAX];
static volatile u32 ir_busy, ir_have;
static volatile int ir_result, ir_n;
static u8 ir_id, ir_kind;
static int ir_thread = -1;
static void ir_run(void *unused) {
    (void)unused;
    ir_n = 0;
    if (ir_req.kind == 1) ir_result = wup_ir_send(ir_req.arg, ir_req.us, ir_req.n);
    else { int n = wup_ir_learn(ir_us, IR_MAX, (int)(ir_req.arg > 15000 ? 15000 : ir_req.arg)); ir_result = n; ir_n = n > 0 ? n : 0; }
    ir_have = 1; ir_busy = 0;
}
static void ir_answer(void) {
    static u8 m[12 + 4 * IR_MAX] __attribute__((aligned(4)));
    int r = ir_result; u16 n = (u16)ir_n;
    memset(m, 0, 12);
    m[0] = 'Y'; m[1] = ir_id; m[2] = ir_kind; memcpy(m + 4, &r, 4); memcpy(m + 8, &n, 2);
    memcpy(m + 12, ir_us, 4u * n);
    send_peer(m, 12u + 4u * n);
}
static void ir_request(const u8 *d, u32 len) {
    u32 arg; u16 n;
    if (len < 12 || ir_busy) return;
    if (ir_have && d[1] == ir_id) { ir_answer(); return; }
    memcpy(&arg, d + 4, 4); memcpy(&n, d + 8, 2);
    if ((d[2] != 1 && d[2] != 2) || n > IR_MAX || len < 12u + 4u * n || (d[2] == 1 && !n)) return;
    if (ir_thread >= 0) { wup_thread_join(ir_thread, 100); ir_thread = -1; }
    ir_req.id = ir_id = d[1]; ir_req.kind = ir_kind = d[2]; ir_req.arg = arg; ir_req.n = n;
    memcpy(ir_req.us, d + 12, 4u * n);
    ir_have = 0; ir_busy = 1;
    ir_thread = wup_thread_start(ir_run, NULL, 4096, -1);
    if (ir_thread < 0) { ir_result = -1; ir_n = 0; ir_have = 1; ir_busy = 0; }
}

static u32 bar_on, led_now;
static void bar(u32 on) { if (on != bar_on) { hw_sensorbar((int)on); bar_on = on; } }
static void led(u32 v) { if (v > 100) v = 100; if (v != led_now) { wup_home_led((int)v); led_now = v; } }

static u32 light_now, light_off;
static int level_now(void) {
    if (light_now & 7) return (int)(light_now & 7) > 6 ? 6 : (int)(light_now & 7);
    return user_backlight_level();
}
static void light(u32 v) {
    if (v == light_now) return;
    light_now = v;
    if (v & 0x40) { if (!light_off) wup_backlight(0); light_off = 1; return; }
    light_off = 0;
    wup_backlight(light_now & 7 ? hw_backlight_percent(level_now()) : user_backlight_pct());
}

static void black(void) {
    wup_screen();
    gfx_fill(0, 0, GFX_W, GFX_H, RGB(0, 0, 0));
    gfx_present_all();
}

static void end_session(int show_waiting, u32 now) {
    u32 was = shown;
    int was_menu = menu_on;
    if (peer_name[0]) { strncpy(last_peer_name, peer_name, sizeof last_peer_name - 1); last_peer_name[24] = 0; }
    if (peer_ip_str[0]) { strncpy(last_peer_ip, peer_ip_str, sizeof last_peer_ip - 1); last_peer_ip[19] = 0; }
    cam(0); cam_want = 0;
    if (was) {
        if (level) gfx_fade((int)level, 0);
        level = 0;
        gfx_brightness(0);
        wup_video_close();
    } else if (was_menu) {
        gfx_fade(256, 0);
        gfx_brightness(0);
    }
    motor(0, 0); mic(0); nfc(0); bar(0); led(0);
    light_off = 0;
    light_now = 0;
    eco_dimmed = 0;
    wup_backlight(user_backlight_pct());
    peer_on = von = sync = shown = menu_on = 0;
    need_idr = 1;
    fps_now = 0;
    last_activity_ms = now;
    if (show_waiting) {
        play_chime(0);
        trigger_haptic(now, 45);
        wait_show_fadein(now);
    } else {
        black();
    }
    wup_log("pcstream: session ended\n");
}

static void packet(const u8 *d, u32 len, const struct sockaddr_in *from, u32 now) {
    u8 h[16] __attribute__((aligned(4)));
    u32 n = len < 16 ? len : 16;
    memcpy(h, d, n);
    if (n < 4 || (int)(now - quiet_until) < 0) return;
    if (h[0] == 'H' && (len < 32 || h[1] != 3)) return;
    if (!peer_on && h[0] == 'H') {
        /* Coupe instantanement l'ecran d'attente (0 ms de blocage!) avant la 1re frame H.264 */
        if (wait_lit) { gfx_brightness(0); wait_lit = 0; }
        peer_sa = *from;
        peer_on = 1;
        ever_connected = 1;
        ir_have = 0;
        need_idr = 1;
        frames = keys = lost = resent = stalls = full = gap_max = 0;
        fps_now = 0;
        fps_frames_prev = 0;
        fps_ms_prev = now;
        stat_ms = t_start = now;
        const char *ips = inet_ntoa(from->sin_addr);
        if (ips) { strncpy(peer_ip_str, ips, sizeof peer_ip_str - 1); peer_ip_str[19] = 0; }
        else peer_ip_str[0] = 0;
        eco_wake(now);
        trigger_haptic(now, 50);
        wup_log("pcstream: stream started\n");
    }
    if (!peer_on || from->sin_addr.s_addr != peer_sa.sin_addr.s_addr || from->sin_port != peer_sa.sin_port) return;
    last_ms = now;
    if (h[0] == 'H') {
        hello_name(d);
        can_quit = h[2] >> 4 & 1;
        mic(h[2] & 1);
        cam(h[2] >> 1 & 1);
        nfc(h[2] >> 2 & 1);
        bar(h[2] >> 3 & 1);
        light(h[3]);
        led(h[4]);
    }
    if (menu_on && (h[0] == 'V' || h[0] == 'A')) return;
    if (h[0] == 'V' && n == 16) video(d + 16, len, h, now);
    else if (h[0] == 'A' && len > 8) audio(d + 8, len);
    else if (h[0] == 'R') motor(h[1] & 1, now);
    else if (h[0] == 'X') ir_request(d, len);
    else if (h[0] == 'K' && cam_on && now - cam_asked > 200) { wup_camera_encode_restart(); cam_asked = now; cam_len = 0; cam_restarts++; }
    else if (h[0] == 'Q') { end_session(1, now); quiet_until = now + 1000; }
}

static void tick(u32 now) {
    if (now - poll_ms > gap_max && poll_ms) gap_max = now - poll_ms;
    poll_ms = now;
    if (haptic_on && (int)(now - haptic_until) >= 0) {
        if (!motor_on) wup_rumble(0);
        haptic_on = 0;
    }
    if (peer_on && now - last_ms > 1500) {
        end_session(1, now);
        return;
    }
    if (!peer_on) {
        if (now - beacon_ms >= 1000) {
            u8 b[4] = { 'B', 3 };
            struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(50001), .sin_addr.s_addr = 0xffffffffu };
            send_to(&to, b, 4);
            beacon_ms = now;
        }
        return;
    }
    if (now - fps_ms_prev >= 1000) {
        u32 dt = now - fps_ms_prev;
        fps_now = (frames - fps_frames_prev) * 1000u / (dt ? dt : 1u);
        fps_frames_prev = frames;
        fps_ms_prev = now;
    }
    if (sync && (int)(seen_f - next_f) >= 0 && as[0].t_head) {
        if (now - as[0].t_head > 45 && (as[0].known ? as[0].have != as[0].npk : seen_f != next_f)) { lost++; need_idr = 1; sync = 0; }
        else nack(now);
    }
    watchdog(now);
    if (motor_on && now - motor_ms > 100) motor(0, now);
    if (mic_on) mic_poll(now);
    if (cam_want && !cam_on && von) cam(1);
    if (cam_on) cam_poll();
    nfc_report(now);
    if (ir_have == 1) { ir_have = 2; ir_answer(); }
    if (now - stat_ms >= 5000) {
        char l[220];
        snprintf(l, sizeof l,
                 "pcstream: fps=%lu frames=%lu keys=%lu lost=%lu resent=%lu stalls=%lu full=%lu gap=%lu cam=%lu drop=%lu busy=%lu rst=%lu\n",
                 (unsigned long)fps_now, (unsigned long)frames, (unsigned long)keys,
                 (unsigned long)lost, (unsigned long)resent, (unsigned long)stalls,
                 (unsigned long)full, (unsigned long)gap_max, (unsigned long)cam_sent,
                 (unsigned long)cam_drop, (unsigned long)cam_busy, (unsigned long)cam_restarts);
        wup_log(l);
        stat_ms = now;
        gap_max = 0;
    }
    const volatile u8 *report = wup_input_report();
    u16 seq = (u16)(report[0] | report[1] << 8);
    if (seq != in_seq || now - in_ms > 50) {
        u8 m[8 + 128] = { 'I', (u8)(need_idr | waiting() << 1) };
        u32 since = wup_us_since_vblank();
        m[2] = (u8)since; m[3] = (u8)(since >> 8);
        m[4] = (u8)(light_off ? 0 : level_now());
        for (int i = 0; i < 128; i++) m[8 + i] = report[i];
        if (menu_on) {
            m[8 + 2] = m[8 + 3] = 0;
            m[8 + 0x50] &= 0x1f;
            for (int i = 0; i < 4; i++) { m[8 + 6 + 2 * i] = 0x00; m[8 + 7 + 2 * i] = 0x08; }
            for (int i = 36; i < 76; i++) m[8 + i] = 0;
        }
        send_peer(m, sizeof m);
        in_seq = seq;
        in_ms = now;
    }
}

/* ============================================================================
 * Primitives graphiques ultra-rapides : statut, GamePad, PC, ligne de transfert
 * ============================================================================ */
static void draw_wifi_bars(int x, int y, int rssi, const theme_t *th) {
    int bars = 0;
    if (net_ok && rssi < 0) {
        if (rssi >= -55) bars = 4;
        else if (rssi >= -67) bars = 3;
        else if (rssi >= -77) bars = 2;
        else bars = 1;
    }
    px_t on_c = bars >= 3 ? th->ok : (bars == 2 ? th->warn : th->err);
    px_t off_c = gfx_mix(th->hdr_bg, th->txt_dim, 75);
    for (int i = 0; i < 4; i++) {
        int bh = 5 + i * 4;
        gfx_rrect(x + i * 6, y + (17 - bh), 4, bh, 1, i < bars ? on_c : off_c, 256);
    }
}

static void draw_battery_icon(int x, int y, int pct, int chg, const theme_t *th) {
    int w = 30, h = 16;
    px_t bdr = th->txt_dim;
    gfx_rrect_outline(x, y, w, h, 3, 2, bdr);
    gfx_rrect(x + w, y + 4, 3, 8, 1, bdr, 256);
    if (pct >= 0) {
        int fw = (pct * (w - 6) + 50) / 100;
        if (fw > w - 6) fw = w - 6;
        if (fw < 2 && pct > 0) fw = 2;
        px_t fc = chg ? th->accent : (pct <= 15 ? th->err : (pct <= 35 ? th->warn : th->ok));
        if (fw > 0) gfx_rrect(x + 3, y + 3, fw, h - 6, 1, fc, 256);
    }
}

/* Barre d'etat en haut a droite (mise a jour 1x/sec uniquement) */
static void draw_hdr_status(const theme_t *th) {
    gfx_fill(430, 0, GFX_W - 430, 55, th->hdr_bg);

    int rssi = net_ok ? wup_wifi_rssi() : 0;
    int chg = 0, batt = wup_battery(&chg);

    char clk_s[16] = "--:--";
    if (wup_time_known()) {
        time_t t = time(NULL);
        struct tm *tm = localtime(&t);
        if (tm) snprintf(clk_s, sizeof clk_s, "%02d:%02d", tm->tm_hour, tm->tm_min);
    }
    int x_clk = GFX_W - 24 - gfx_text_w(&font_body, clk_s);
    gfx_text(&font_body, x_clk, 36, clk_s, th->txt);

    char batt_s[16];
    if (batt >= 0) snprintf(batt_s, sizeof batt_s, "%d%%%s", batt, chg ? "+" : "");
    else snprintf(batt_s, sizeof batt_s, "--%%");
    int bw_txt = gfx_text_w(&font_body, batt_s);
    int x_batt_txt = x_clk - 18 - bw_txt;
    gfx_text(&font_body, x_batt_txt, 36, batt_s, th->txt);
    draw_battery_icon(x_batt_txt - 40, 21, batt, chg, th);

    char rssi_s[20];
    if (net_ok && rssi < 0) snprintf(rssi_s, sizeof rssi_s, "%d dBm", rssi);
    else if (net_ok) snprintf(rssi_s, sizeof rssi_s, "Wi-Fi OK");
    else snprintf(rssi_s, sizeof rssi_s, "Hors ligne");
    int rw_txt = gfx_text_w(&font_small, rssi_s);
    int x_rssi_txt = x_batt_txt - 56 - rw_txt;
    gfx_text(&font_small, x_rssi_txt, 35, rssi_s, net_ok ? th->txt_dim : th->err);
    draw_wifi_bars(x_rssi_txt - 30, 19, rssi, th);
}

/* Illustration stylisee Wii U GamePad (statique propre, zero gfx_shadow lent) */
static void draw_gamepad_gfx(int cx, int cy, int state, const theme_t *th) {
    int w = 216, h = 122;
    int x = cx - w / 2, y = cy - h / 2;
    px_t glow_c = state == 2 ? th->ok : (state == 0 ? th->err : th->accent);

    /* Gachettes L / R */
    gfx_rrect(x + 22, y - 5, 36, 9, 4, th->dev_bdr, 256);
    gfx_rrect(x + w - 58, y - 5, 36, 9, 4, th->dev_bdr, 256);

    /* Coque externe du GamePad */
    gfx_rrect(x, y, w, h, 28, th->dev_body, 256);
    gfx_rrect_outline(x, y, w, h, 28, 2, th->dev_bdr);
    gfx_fill_a(x + 34, y + 3, w - 68, 2, RGB(255, 255, 255), 35);

    /* Ecran interne 16:9 */
    int sw = 112, sh = 66;
    int sx = cx - sw / 2, sy = cy - sh / 2 - 4;
    gfx_rrect(sx - 3, sy - 3, sw + 6, sh + 6, 6, th->dev_bdr, 256);
    gfx_rrect(sx, sy, sw, sh, 4, th->dev_scr, 256);
    gfx_fill_a(sx + 4, sy + 4, sw - 8, 10, glow_c, 28);
    /* Mini icones d'affichage stream dans l'ecran du GamePad */
    gfx_rrect(sx + 12, sy + 18, 44, 6, 2, glow_c, 200);
    gfx_rrect(sx + 12, sy + 29, 76, 5, 2, glow_c, 130);
    gfx_rrect(sx + 12, sy + 39, 58, 5, 2, th->accent2, 140);
    gfx_rrect(sx + 12, sy + 49, 36, 5, 2, th->txt_dim, 110);

    /* Camera frontale */
    gfx_circle(cx, sy - 11, 3, th->dev_ctrl, 256);
    gfx_circle(cx, sy - 11, 1, glow_c, 180);

    /* Stick gauche + D-Pad */
    int lx = x + 28, ly = y + 38;
    gfx_circle(lx, ly, 14, th->dev_bdr, 256);
    gfx_circle(lx, ly, 11, th->dev_ctrl, 256);
    gfx_circle(lx, ly, 6, gfx_mix(th->dev_ctrl, th->dev_body, 110), 256);

    int dx = x + 28, dy = y + 78;
    gfx_rrect(dx - 12, dy - 4, 24, 8, 2, th->dev_ctrl, 256);
    gfx_rrect(dx - 4, dy - 12, 8, 24, 2, th->dev_ctrl, 256);

    /* Stick droit + ABXY */
    int rx = x + w - 28, ry = y + 38;
    gfx_circle(rx, ry, 14, th->dev_bdr, 256);
    gfx_circle(rx, ry, 11, th->dev_ctrl, 256);
    gfx_circle(rx, ry, 6, gfx_mix(th->dev_ctrl, th->dev_body, 110), 256);

    int bx = x + w - 28, by = y + 78;
    gfx_circle(bx, by - 10, 4, th->dev_ctrl, 256);
    gfx_circle(bx, by + 10, 4, th->dev_ctrl, 256);
    gfx_circle(bx - 10, by, 4, th->dev_ctrl, 256);
    gfx_circle(bx + 10, by, 4, glow_c, 220);

    /* Bouton HOME + anneau lumineux */
    int hy = y + h - 14;
    gfx_circle(cx, hy, 8, glow_c, 175);
    gfx_circle(cx, hy, 5, th->dev_body, 256);
    gfx_circle(cx, hy, 2, glow_c, 230);

    gfx_circle(cx - 28, hy, 2, th->dev_bdr, 256);
    gfx_circle(cx + 28, hy, 2, th->dev_bdr, 256);
    gfx_circle(x + w - 42, hy - 2, 2, th->ok, 190);
}

/* Illustration stylisee PC (Ecran + Tour) */
static void draw_pc_gfx(int cx, int cy, int state, const theme_t *th) {
    px_t glow_c = state == 2 ? th->ok : (state == 0 ? th->err : th->accent);

    int mw = 148, mh = 94;
    int mx = cx - 106, my = cy - 58;
    gfx_rrect(mx, my, mw, mh, 10, th->dev_body, 256);
    gfx_rrect_outline(mx, my, mw, mh, 10, 2, th->dev_bdr);

    int sx = mx + 7, sy = my + 7, sw = mw - 14, sh = mh - 18;
    gfx_rrect(sx, sy, sw, sh, 4, th->dev_scr, 256);

    /* Barre fenetre simulee */
    gfx_fill_a(sx, sy, sw, 11, th->dev_ctrl, 160);
    gfx_circle(sx + 7, sy + 5, 2, th->err, 220);
    gfx_circle(sx + 14, sy + 5, 2, th->warn, 220);
    gfx_circle(sx + 21, sy + 5, 2, th->ok, 220);

    /* Apercu fenetre PC + barres */
    gfx_rrect(sx + 8, sy + 18, 56, 36, 4, gfx_mix(th->dev_scr, glow_c, 45), 256);
    gfx_rrect_outline(sx + 8, sy + 18, 56, 36, 4, 1, glow_c);
    static const int BARS[5] = { 16, 28, 22, 34, 24 };
    for (int i = 0; i < 5; i++) {
        gfx_rrect(sx + 74 + i * 10, sy + 52 - BARS[i], 6, BARS[i], 2, glow_c, 200);
    }
    gfx_rrect(sx + 14, sy + 25, 34, 4, 2, glow_c, 220);
    gfx_rrect(sx + 14, sy + 34, 42, 4, 2, th->txt_dim, 150);
    gfx_rrect(sx + 14, sy + 42, 28, 4, 2, th->txt_dim, 110);

    gfx_circle(mx + mw / 2, my + mh - 5, 2, glow_c, 220);

    /* Pied moniteur */
    gfx_rrect(mx + mw / 2 - 12, my + mh, 24, 16, 2, th->dev_bdr, 256);
    gfx_rrect(mx + mw / 2 - 36, my + mh + 13, 72, 7, 3, th->dev_ctrl, 256);
    gfx_rrect_outline(mx + mw / 2 - 36, my + mh + 13, 72, 7, 3, 1, th->dev_bdr);

    /* Tour PC */
    int tw = 56, th_h = 114;
    int tx = mx + mw + 10, ty = my + 6;
    gfx_rrect(tx, ty, tw, th_h, 8, th->dev_body, 256);
    gfx_rrect_outline(tx, ty, tw, th_h, 8, 2, th->dev_bdr);
    gfx_rrect(tx + 7, ty + 12, 4, th_h - 24, 2, glow_c, 210);
    gfx_circle(tx + tw / 2 + 4, ty + 20, 5, glow_c, 220);
    gfx_circle(tx + tw / 2 + 4, ty + 20, 2, th->dev_body, 256);
    for (int i = 0; i < 4; i++) gfx_rrect(tx + 18, ty + 42 + i * 10, 28, 4, 2, th->dev_ctrl, 256);
    gfx_rrect(tx + 18, ty + th_h - 20, 12, 4, 1, th->dev_bdr, 256);
    gfx_rrect(tx + 34, ty + th_h - 20, 12, 4, 1, glow_c, 180);
}

/* Zone animee centrale UNIQUEMENT (292 x 106 px -> ~3 ms par frame!) */
#define LINK_X 280
#define LINK_Y 114
#define LINK_W 294
#define LINK_H 106

static void draw_transfer_link(u32 now, int state, const theme_t *th) {
    int x1 = 288, x2 = 566, cy = 166;
    int span = x2 - x1;
    int mid = (x1 + x2) / 2;
    px_t c_dl = state == 2 ? th->ok : (state == 0 ? th->err : th->accent);
    px_t c_ul = state == 2 ? th->ok : (state == 0 ? th->err : th->accent2);
    px_t rail_c = gfx_mix(th->card_bg, th->txt_dim, 80);

    /* Efface uniquement le rectangle central */
    gfx_fill(LINK_X, LINK_Y, LINK_W, LINK_H, th->card_bg);

    int y_top = cy - 16; /* PC -> GamePad */
    int y_bot = cy + 16; /* GamePad -> PC */

    gfx_circle(x1, y_top, 5, c_dl, 180);
    gfx_circle(x2, y_top, 5, c_dl, 180);
    gfx_circle(x1, y_bot, 5, c_ul, 180);
    gfx_circle(x2, y_bot, 5, c_ul, 180);

    gfx_fill(x1 + 6, y_top - 1, span - 12, 2, rail_c);
    gfx_fill(x1 + 6, y_bot - 1, span - 12, 2, rail_c);

    if (state == 0) {
        gfx_circle(mid, cy, 20, th->err, 50);
        gfx_rrect(mid - 15, cy - 15, 30, 30, 15, th->err, 235);
        gfx_text_c(&font_label, mid, cy + 8, "!", RGB(255, 255, 255));
        return;
    }

    /* Paquets PC -> GamePad (haut, droite vers gauche) */
    u32 spd_dl = 1600u;
    for (int i = 0; i < 3; i++) {
        u32 pos = (now + (u32)i * (spd_dl / 3u)) % spd_dl;
        int px = x2 - 8 - (int)((pos * (u32)(span - 16)) / spd_dl);
        for (int tr = 1; tr <= 3; tr++) {
            int tx = px + tr * 10;
            if (tx < x2 - 6) gfx_fill_a(tx - 4, y_top - 2, 8, 4, c_dl, 165 - tr * 42);
        }
        gfx_rrect(px - 6, y_top - 3, 12, 6, 3, c_dl, 256);
        gfx_fill(px - 3, y_top - 1, 4, 2, RGB(255, 255, 255));
    }

    /* Paquets GamePad -> PC (bas, gauche vers droite) */
    u32 spd_ul = 2100u;
    for (int i = 0; i < 2; i++) {
        u32 pos = (now + (u32)i * (spd_ul / 2u)) % spd_ul;
        int px = x1 + 8 + (int)((pos * (u32)(span - 16)) / spd_ul);
        for (int tr = 1; tr <= 3; tr++) {
            int tx = px - tr * 10;
            if (tx > x1 + 6) gfx_fill_a(tx - 3, y_bot - 2, 7, 4, c_ul, 150 - tr * 40);
        }
        gfx_rrect(px - 5, y_bot - 3, 10, 6, 3, c_ul, 256);
        gfx_fill(px, y_bot - 1, 3, 2, RGB(255, 255, 255));
    }

    gfx_text_c(&font_small, mid, y_top - 14, "<< Video / Audio 60 FPS", c_dl);
    gfx_text_c(&font_small, mid, y_bot + 26, "Controles / Tactile >>", c_ul);

    /* Noeud central pulsant */
    int pr = 11 + (int)((now / 50u) % 14u);
    int pa = 85 - (pr - 11) * 5;
    if (pa > 0) gfx_circle(mid, cy, pr, c_dl, pa);
    gfx_circle(mid, cy, 10, th->card_bg, 256);
    gfx_circle(mid, cy, 8, c_dl, 60);
    gfx_circle(mid, cy, 4, c_dl, 256);
}

/* ============================================================================
 * Zones tactiles & rendu de l'ecran d'attente
 * ============================================================================ */
typedef struct { int x, y, w, h; } rect_t;

static const rect_t R_BTN_THEME  = { 350, 336, 152, 62 };
static const rect_t R_BTN_ALERTS = { 514, 336, 152, 62 };
static const rect_t R_BTN_ECO    = { 678, 336, 152, 62 };
static const rect_t R_BTN_QUIT   = { 690, 424, 140, 42 };

static int in_rect(int tx, int ty, rect_t r) {
    return tx >= r.x && tx < r.x + r.w && ty >= r.y && ty < r.y + r.h;
}

static void draw_toggle_pill(rect_t r, const char *top, const char *val, int active, const theme_t *th) {
    gfx_rrect(r.x, r.y, r.w, r.h, 12, th->pill_bg, 256);
    gfx_rrect_outline(r.x, r.y, r.w, r.h, 12, 1, active ? th->accent : th->pill_bdr);
    gfx_text_c(&font_small, r.x + r.w / 2, r.y + 23, top, th->txt_dim);
    gfx_text_c(&font_body,  r.x + r.w / 2, r.y + 49, val, active ? th->accent : th->txt);
}

static void wait_draw_full(u32 now) {
    const theme_t *th = cur_theme();
    int state = !net_ok ? 0 : 1;
    px_t st_c = state == 0 ? th->err : th->accent;

    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* En-tete */
    gfx_fill(0, 0, GFX_W, 56, th->hdr_bg);
    gfx_fill(0, 56, GFX_W, 1, th->card_bdr);

    gfx_rrect(24, 13, 30, 30, 8, st_c, 256);
    gfx_rrect(30, 20, 18, 12, 2, th->hdr_bg, 256);
    gfx_fill(36, 34, 6, 3, th->hdr_bg);
    int x_badge = gfx_text(&font_label, 64, 37, "PC Stream", th->txt) + 12;

    gfx_rrect(x_badge, 17, 74, 24, 12, gfx_mix(th->hdr_bg, st_c, 55), 256);
    gfx_rrect_outline(x_badge, 17, 74, 24, 12, 1, st_c);
    gfx_text_c(&font_small, x_badge + 37, 34, "v1.0 PRO", st_c);

    draw_hdr_status(th);

    /* Carte centrale Hero */
    int cx = 24, cy = 70, cw = GFX_W - 48, ch = 252;
    gfx_rrect(cx, cy, cw, ch, 18, th->card_bg, 256);
    gfx_rrect_outline(cx, cy, cw, ch, 18, 2, th->card_bdr);

    int dev_y = 166;
    draw_gamepad_gfx(168, dev_y, state, th);
    draw_pc_gfx(684, dev_y, state, th);
    draw_transfer_link(now, state, th);

    const char *my_ip = net_ok ? wup_net_ip_str() : "0.0.0.0";
    gfx_text_c(&font_body, 168, 252, "Wii U GamePad", th->txt);
    gfx_text_c(&font_small, 168, 272, my_ip, st_c);

    gfx_text_c(&font_body, 684, 252, "PC Windows / Emu", th->txt);
    gfx_text_c(&font_small, 684, 272, "UDP 50000", th->txt_dim);

    const char *st_title;
    if (!net_ok) st_title = "Wi-Fi non connecte";
    else if (eco_dimmed) st_title = "Mode Eco-Veille actif";
    else if (ever_connected) st_title = "Session terminee - Pret a reconnecter";
    else st_title = "Pret a se connecter";

    char sub_buf[96];
    if (!net_ok) snprintf(sub_buf, sizeof sub_buf, "Connectez le GamePad au Wi-Fi depuis le Homebrew Menu.");
    else if (eco_dimmed) snprintf(sub_buf, sizeof sub_buf, "Touchez l'ecran ou lancez le stream sur le PC pour reveiller.");
    else if (ever_connected && last_peer_name[0])
        snprintf(sub_buf, sizeof sub_buf, "Derniere session : %s (%s)  |  Relancez sur PC pour reprendre", last_peer_name, last_peer_ip);
    else snprintf(sub_buf, sizeof sub_buf, "Ouvrez WUP PC Stream.exe (ou Cemu / melonDS / Azahar) sur votre PC");

    gfx_text_c(&font_label, GFX_W / 2, 294, st_title, st_c);
    gfx_text_c(&font_small, GFX_W / 2, 314, sub_buf, th->txt_dim);

    /* Rangee d'infos reseau + boutons tactiles */
    gfx_rrect(24, 336, 314, 62, 12, th->pill_bg, 256);
    gfx_rrect_outline(24, 336, 314, 62, 12, 1, th->pill_bdr);
    char ip_line[48];
    snprintf(ip_line, sizeof ip_line, "IP GamePad : %s", my_ip);
    gfx_text(&font_body, 38, 362, ip_line, th->txt);
    char net_line[64];
    snprintf(net_line, sizeof net_line, "UDP 50000  |  Beacon 50001  |  Lum %d%%", user_backlight_pct());
    gfx_text(&font_small, 38, 385, net_line, th->txt_dim);

    draw_toggle_pill(R_BTN_THEME, "Y  Theme", th->name, 1, th);
    const char *al_s = prefs.alerts == ALERT_ALL ? "Son + Vib" : (prefs.alerts == ALERT_VIB ? "Vib seule" : "Silencieux");
    draw_toggle_pill(R_BTN_ALERTS, "X  Alertes", al_s, prefs.alerts != ALERT_OFF, th);
    draw_toggle_pill(R_BTN_ECO, "L  Eco-Veille", prefs.eco_sleep ? "2 min : ON" : "Desactive", prefs.eco_sleep, th);

    /* Pied de page */
    gfx_fill(0, 412, GFX_W, 68, th->hdr_bg);
    gfx_fill(0, 412, GFX_W, 1, th->card_bdr);
    gfx_text(&font_small, 24, 449, "ZL/ZR Luminosite   |   Y Theme   |   X Alertes   |   L Eco-Veille", th->txt_dim);

    gfx_rrect(R_BTN_QUIT.x, R_BTN_QUIT.y, R_BTN_QUIT.w, R_BTN_QUIT.h, 21, th->btn_bg, 256);
    gfx_rrect_outline(R_BTN_QUIT.x, R_BTN_QUIT.y, R_BTN_QUIT.w, R_BTN_QUIT.h, 21, 1, th->card_bdr);
    gfx_circle(R_BTN_QUIT.x + 24, R_BTN_QUIT.y + 21, 11, th->txt_dim, 75);
    gfx_text_c(&font_small, R_BTN_QUIT.x + 24, R_BTN_QUIT.y + 26, "B", th->txt);
    gfx_text(&font_body, R_BTN_QUIT.x + 44, R_BTN_QUIT.y + 28, "Quitter", th->txt);

    gfx_present_all();
}

static void wait_draw_anim(u32 now) {
    const theme_t *th = cur_theme();
    draw_transfer_link(now, net_ok ? 1 : 0, th);
    gfx_present(LINK_X, LINK_Y, LINK_W, LINK_H);
}

static void wait_show_fadein(u32 now) {
    wup_screen();
    gfx_brightness(0);
    wait_draw_full(now);
    gfx_fade(0, 256);
    wait_lit = 1;
}

/* ============================================================================
 * Menu HOME modernise pendant le stream (FR + Tactile + Telemetrie + Luminosite)
 * ============================================================================ */
static int menu_sel, quitting;
static u32 quit_ms, menu_draw_ms;
static int menu_touch_prev;

enum { M_RESUME, M_QUIT_GAME, M_DISCONNECT, M_EXIT_APP };

static int menu_items(int *it) {
    int n = 0;
    it[n++] = M_RESUME;
    if (can_quit) it[n++] = M_QUIT_GAME;
    it[n++] = M_DISCONNECT;
    it[n++] = M_EXIT_APP;
    return n;
}

static rect_t menu_btn_rect(int i, int n) {
    int bw = 560, bh = (n == 4 ? 44 : 52), gap = (n == 4 ? 10 : 12);
    int y0 = 236;
    rect_t r = { (GFX_W - bw) / 2, y0 + i * (bh + gap), bw, bh };
    return r;
}

static const rect_t R_BRIGHT_MINUS = { 321, 174, 48, 38 };
static const rect_t R_BRIGHT_PLUS  = { 701, 174, 48, 38 };

static void menu_draw(u32 now) {
    const theme_t *th = cur_theme();
    int it[4], n = menu_items(it);

    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    int cx = 82, cy = 22, cw = GFX_W - 164, ch = 436;
    gfx_rrect(cx, cy, cw, ch, 18, th->card_bg, 256);
    gfx_rrect_outline(cx, cy, cw, ch, 18, 2, th->card_bdr);

    const char *title = peer_name[0] ? peer_name : "PC Stream";
    gfx_text(&font_title, cx + 24, cy + 42, title, th->txt);

    gfx_rrect(cx + cw - 134, cy + 18, 110, 28, 14, gfx_mix(th->card_bg, th->ok, 55), 256);
    gfx_rrect_outline(cx + cw - 134, cy + 18, 110, 28, 14, 1, th->ok);
    gfx_text_c(&font_small, cx + cw - 79, cy + 37, "CONNECTE", th->ok);

    u32 sec = (now - t_start) / 1000u;
    int chg = 0, batt = wup_battery(&chg);
    char meta[96];
    snprintf(meta, sizeof meta, "PC : %s   |   Duree : %02lu:%02lu   |   Batterie : %d%%%s",
             peer_ip_str[0] ? peer_ip_str : "-",
             (unsigned long)(sec / 60u), (unsigned long)(sec % 60u),
             batt >= 0 ? batt : 0, chg ? "+" : "");
    gfx_text(&font_small, cx + 24, cy + 64, meta, th->txt_dim);

    const char *k_lbl[4] = { "FPS VIDEO", "IMAGES RECUES", "PAQUETS PERDUS", "SIGNAL WI-FI" };
    char k_val[4][24];
    snprintf(k_val[0], sizeof k_val[0], "%lu FPS", (unsigned long)fps_now);
    snprintf(k_val[1], sizeof k_val[1], "%lu", (unsigned long)frames);
    snprintf(k_val[2], sizeof k_val[2], "%lu (R:%lu)", (unsigned long)lost, (unsigned long)resent);
    int rssi = wup_wifi_rssi();
    if (rssi < 0) snprintf(k_val[3], sizeof k_val[3], "%d dBm", rssi);
    else snprintf(k_val[3], sizeof k_val[3], "OK");

    px_t k_col[4] = {
        fps_now >= 50 ? th->ok : (fps_now >= 25 ? th->warn : th->accent),
        th->txt,
        lost == 0 ? th->ok : (lost < 10 ? th->warn : th->err),
        rssi >= -65 ? th->ok : (rssi >= -77 ? th->warn : th->err)
    };

    int tw = 152, th_b = 58, tgap = 12, tx0 = cx + 23, ty0 = cy + 78;
    for (int i = 0; i < 4; i++) {
        int bx = tx0 + i * (tw + tgap);
        gfx_rrect(bx, ty0, tw, th_b, 10, th->pill_bg, 256);
        gfx_rrect_outline(bx, ty0, tw, th_b, 10, 1, th->pill_bdr);
        gfx_text_c(&font_small, bx + tw / 2, ty0 + 21, k_lbl[i], th->txt_dim);
        gfx_text_c(&font_body,  bx + tw / 2, ty0 + 46, k_val[i], k_col[i]);
    }

    gfx_text(&font_body, cx + 24, 200, "Luminosite (L/R)", th->txt);
    gfx_rrect(R_BRIGHT_MINUS.x, R_BRIGHT_MINUS.y, R_BRIGHT_MINUS.w, R_BRIGHT_MINUS.h, 10, th->btn_bg, 256);
    gfx_rrect_outline(R_BRIGHT_MINUS.x, R_BRIGHT_MINUS.y, R_BRIGHT_MINUS.w, R_BRIGHT_MINUS.h, 10, 1, th->pill_bdr);
    gfx_text_c(&font_label, R_BRIGHT_MINUS.x + R_BRIGHT_MINUS.w / 2, R_BRIGHT_MINUS.y + 27, "-", th->txt);

    int cur_lvl = user_backlight_level();
    for (int l = 1; l <= 6; l++) {
        int lx = 381 + (l - 1) * 52;
        gfx_rrect(lx, 180, 44, 26, 6, l <= cur_lvl ? th->accent : th->pill_bg, 256);
        gfx_rrect_outline(lx, 180, 44, 26, 6, 1, l <= cur_lvl ? th->accent : th->pill_bdr);
    }

    gfx_rrect(R_BRIGHT_PLUS.x, R_BRIGHT_PLUS.y, R_BRIGHT_PLUS.w, R_BRIGHT_PLUS.h, 10, th->btn_bg, 256);
    gfx_rrect_outline(R_BRIGHT_PLUS.x, R_BRIGHT_PLUS.y, R_BRIGHT_PLUS.w, R_BRIGHT_PLUS.h, 10, 1, th->pill_bdr);
    gfx_text_c(&font_label, R_BRIGHT_PLUS.x + R_BRIGHT_PLUS.w / 2, R_BRIGHT_PLUS.y + 27, "+", th->txt);

    for (int i = 0; i < n; i++) {
        rect_t r = menu_btn_rect(i, n);
        int sel = (i == menu_sel);
        int kind = it[i];
        int is_danger = (kind == M_QUIT_GAME || kind == M_EXIT_APP);
        px_t bg = sel ? (is_danger ? th->err : th->btn_sel) : th->btn_bg;
        px_t tc = sel ? RGB(255, 255, 255) : (is_danger ? th->err : th->txt);
        gfx_rrect(r.x, r.y, r.w, r.h, r.h / 2, bg, 256);
        if (!sel) gfx_rrect_outline(r.x, r.y, r.w, r.h, r.h / 2, 1, th->pill_bdr);

        const char *lbl = "Reprendre le stream";
        if (kind == M_QUIT_GAME) lbl = quitting ? "Fermeture du jeu en cours..." : "Quitter le jeu (PC)";
        else if (kind == M_DISCONNECT) lbl = "Deconnecter (Retour attente)";
        else if (kind == M_EXIT_APP) lbl = "Quitter PC Stream (Menu Wii U)";

        gfx_text_c(&font_body, r.x + r.w / 2, r.y + (r.h + font_body.ascent) / 2 - 2, lbl, tc);
    }

    gfx_present_all();
    menu_draw_ms = now;
}

static void adjust_brightness(int delta) {
    int l = user_backlight_level() + delta;
    if (l < 1) l = 1;
    if (l > 6) l = 6;
    prefs.bright_lvl = l;
    prefs_save();
    eco_dimmed = 0;
    if (!light_off) wup_backlight(hw_backlight_percent(l));
}

static void menu_open(u32 now) {
    if (level) gfx_fade((int)level, 0);
    gfx_brightness(0);
    level = 0;
    if (shown) wup_video_close();
    von = sync = shown = 0;
    need_idr = 1;
    menu_on = 1;
    menu_sel = 0;
    quitting = 0;
    menu_touch_prev = 0;
    wup_screen();
    menu_draw(now);
    gfx_fade(0, 256);
}

static void menu_resume(void) {
    gfx_fade(256, 0);
    gfx_brightness(0);
    black();
    menu_on = 0;
    need_idr = 1;
}

static int menu_step(unsigned pressed, u32 now) {
    int it[4], n = menu_items(it);
    if (quitting) {
        if (now - quit_ms > 250) { u8 m[4] = { 'E', 1 }; send_peer(m, 4); quit_ms = now; }
        if (pressed & WUP_B) { quitting = 0; menu_draw(now); }
        return 0;
    }

    int redraw = 0;
    int pick = -1;

    if ((pressed & WUP_UP) && menu_sel > 0) { menu_sel--; redraw = 1; }
    if ((pressed & WUP_DOWN) && menu_sel < n - 1) { menu_sel++; redraw = 1; }
    if (pressed & (WUP_L | WUP_ZL)) { adjust_brightness(-1); redraw = 1; }
    if (pressed & (WUP_R | WUP_ZR)) { adjust_brightness(+1); redraw = 1; }
    if (pressed & WUP_A) pick = menu_sel;
    if (pressed & (WUP_B | WUP_HOME)) pick = 0;

    int tx = 0, ty = 0;
    int touched = wup_touch(&tx, &ty);
    if (touched && !menu_touch_prev) {
        if (in_rect(tx, ty, R_BRIGHT_MINUS)) { adjust_brightness(-1); redraw = 1; }
        else if (in_rect(tx, ty, R_BRIGHT_PLUS)) { adjust_brightness(+1); redraw = 1; }
        else if (ty >= 174 && ty <= 212 && tx >= 381 && tx < 693) {
            int l = 1 + (tx - 381) / 52;
            if (l < 1) l = 1;
            if (l > 6) l = 6;
            prefs.bright_lvl = l;
            prefs_save();
            if (!light_off) wup_backlight(hw_backlight_percent(l));
            redraw = 1;
        } else {
            for (int i = 0; i < n; i++) {
                if (in_rect(tx, ty, menu_btn_rect(i, n))) {
                    menu_sel = i;
                    pick = i;
                    break;
                }
            }
        }
    }
    menu_touch_prev = touched;

    if (redraw || now - menu_draw_ms >= 500) menu_draw(now);
    if (pick < 0) return 0;

    if (it[pick] == M_RESUME) { menu_resume(); return 0; }
    if (it[pick] == M_QUIT_GAME) { quitting = 1; quit_ms = now - 1000; menu_draw(now); return 0; }
    if (it[pick] == M_DISCONNECT) return 1;
    return 2;
}

/* ============================================================================
 * Point d'entree principal
 * ============================================================================ */
int main(void) {
    wup_screen_own();
    last_clk = CLOCK;
    prefs_load();

    for (int i = 0; i < NASM; i++) if (!(as[i].data = malloc(FRAME_MAX))) return 1;
    if (!(cam_f = malloc(CAMF)) || !(cam_new = malloc(CAMF))) return 1;

    net_ok = (wup_net_init() == 0);
    if (net_ok) {
        sock = socket(AF_INET, SOCK_DGRAM, 0);
        int one = 1;
        setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
        struct sockaddr_in me = { .sin_family = AF_INET, .sin_port = htons(50000), .sin_addr.s_addr = INADDR_ANY };
        if (sock < 0 || bind(sock, (struct sockaddr *)&me, sizeof me)) net_ok = 0;
    }

    wup_audio_open();
    wup_backlight(user_backlight_pct());

    u32 now = clock_ms();
    last_activity_ms = now;
    wait_show_fadein(now);

    unsigned held = wup_buttons();
    int touch_prev = 0;
    u32 anim_ms = now;
    u32 hdr_ms = now;
    u32 led_ms = now;
    static u8 buf[1536] __attribute__((aligned(4)));

    for (;;) {
        wup_sleep(peer_on ? 1 : 16);
        now = clock_ms();

        if (net_ok) {
            for (;;) {
                struct sockaddr_in from;
                socklen_t fl = sizeof from;
                int n = (int)recvfrom(sock, buf, sizeof buf, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
                if (n <= 0) break;
                packet(buf, (u32)n, &from, clock_ms());
            }
            tick(clock_ms());
        } else if (haptic_on && (int)(now - haptic_until) >= 0) {
            wup_rumble(0);
            haptic_on = 0;
        }

        unsigned b = wup_buttons(), pressed = b & ~held;
        held = b;

        /* 1. Menu HOME actif pendant un stream */
        if (menu_on) {
            int act = menu_step(pressed, now);
            if (act == 1) {
                end_session(1, now);
                quiet_until = now + 2000;
            } else if (act == 2) {
                end_session(0, now);
                break;
            }
            continue;
        }

        /* 2. Stream actif : strictement aucune operation gfx/UI tant que le PC stream! */
        if (peer_on) {
            if ((pressed & WUP_HOME) && !leave_ms) {
                if (shown == 2) { menu_open(now); continue; }
                if (!level) { end_session(0, now); break; }
                leave_ms = now ? now : 1;
            }
            if (leave_ms && (!level || now - leave_ms > 2 * GFX_FADE_MS)) {
                end_session(0, now);
                break;
            }
            continue;
        }

        /* 3. Ecran d'attente interactif */
        int tx = 0, ty = 0;
        int touched = wup_touch(&tx, &ty);
        int tap = (touched && !touch_prev);
        touch_prev = touched;

        if (pressed || tap) {
            int was_dim = eco_dimmed;
            eco_wake(now);
            if (was_dim) {
                wait_draw_full(now);
                anim_ms = hdr_ms = now;
                continue;
            }
        }

        if ((pressed & (WUP_B | WUP_HOME)) || (tap && in_rect(tx, ty, R_BTN_QUIT))) {
            break;
        }
        if ((pressed & WUP_Y) || (tap && in_rect(tx, ty, R_BTN_THEME))) {
            prefs.theme = (prefs.theme + 1) % THEME_COUNT;
            prefs_save();
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }
        if ((pressed & WUP_X) || (tap && in_rect(tx, ty, R_BTN_ALERTS))) {
            prefs.alerts = (prefs.alerts + 1) % ALERT_COUNT;
            prefs_save();
            if (prefs.alerts == ALERT_ALL) play_chime(1);
            if (prefs.alerts != ALERT_OFF) trigger_haptic(now, 40);
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }
        if ((pressed & WUP_L) || (tap && in_rect(tx, ty, R_BTN_ECO))) {
            prefs.eco_sleep = !prefs.eco_sleep;
            prefs_save();
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }
        if (pressed & WUP_ZL) {
            adjust_brightness(-1);
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }
        if (pressed & WUP_ZR) {
            adjust_brightness(+1);
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }

        /* Eco-veille apres 2 minutes sans activite */
        if (prefs.eco_sleep && !eco_dimmed && now - last_activity_ms >= ECO_IDLE_MS) {
            eco_dimmed = 1;
            wup_backlight(15);
            wait_draw_full(now);
            anim_ms = hdr_ms = now;
        }

        /* Respiration douce de la LED HOME (100 % entier) */
        if (now - led_ms >= 60) {
            led_ms = now;
            if (eco_dimmed) led(4);
            else if (net_ok) led((u32)(5 + (tri_wave(now, 3200u) * 42) / 255));
            else led((now / 400u) & 1u ? 35u : 0u);
        }

        /* Mise a jour legere de l'en-tete (Wi-Fi / batterie / heure) 1 fois par seconde */
        if (now - hdr_ms >= 1000) {
            draw_hdr_status(cur_theme());
            gfx_present(430, 0, GFX_W - 430, 55);
            hdr_ms = now;
        }

        /* Animation ultra-rapide de la ligne de transfert uniquement (~3 ms par trame) */
        if (now - anim_ms >= 33) {
            wait_draw_anim(now);
            anim_ms = now;
        }
    }

    /* Sortie propre vers le Homebrew Menu */
    if (peer_on) end_session(0, clock_ms());
    led(0);
    wup_rumble(0);
    if (wait_lit) { gfx_fade(256, 0); wait_lit = 0; }
    gfx_brightness(0);
    wup_backlight(wup_backlight_level());
    if (ir_thread >= 0) wup_thread_join(ir_thread, 300);
    if (nfc_thread >= 0) { nfc_quit = 1; wup_thread_join(nfc_thread, 3000); }
    return 0;
}
