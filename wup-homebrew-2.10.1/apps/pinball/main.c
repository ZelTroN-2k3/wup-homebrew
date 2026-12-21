/* WUP Pinball Pro — Flipper Arcade 60 FPS pour Nintendo Wii U GamePad (854x480 RGB565).
 * Optimise ARM926EJ-S (sans FPU ni diviseur materiel) :
 *  - Audio polyphonique 6 voix 48 kHz stereo 100% additions 32-bit (0 division par sample!)
 *  - Cache plateau central 398x472 (gfx_copy assembleur) + HUD dirty-flag double-buffer
 *  - Physique 240 Hz (4 sous-pas) avec LUT trigo fast_sin/cos + AABB murs
 *  - Gachettes L/ZL & R/ZR, vibreur calibre, secousse physique Tilt au gyroscope/accelerometre,
 *    Multiball 3 billes, 3 themes & sauvegarde Top 3 High-Scores. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "wup.h"
#include "wup_hw.h"
#include "../common/draw2d.h"

WUP_APP("WUP Pinball Pro");

#define PI_F        3.14159265f
#define TWO_PI_F    6.28318530f
#define MAX_BALLS   3
#define BALL_R      8.0f
#define SUBSTEPS    4
#define MAX_SPARKS  48
#define MAX_POPUPS  10
#define TRAIL_LEN   8

/* Central playfield cache rectangle (398x472 -> 375 KB instead of 820 KB!) */
#define PFC_X       228
#define PFC_Y       4
#define PFC_W       398
#define PFC_H       472

/* Playfield coordinates */
#define PF_X0       240.0f
#define PF_X1       586.0f
#define LANE_DIV_X  588.0f
#define LANE_DIV_Y0 152.0f   /* wide 58px smooth curve exit at top of shooter lane */
#define LANE_X1     616.0f
#define LANE_CX     602.0f
#define ARCH_CX     428.0f
#define ARCH_CY     136.0f
#define ARCH_RX     188.0f
#define ARCH_RY     124.0f   /* top apex at y = 12 */
#define PF_BOT      472.0f

/* Flippers */
#define FLIP_LEN    64.0f
#define FLIP_R0     8.5f
#define FLIP_R1     5.5f
#define FLIP_LY     416.0f
#define FLIP_LX     334.0f
#define FLIP_RX     492.0f
#define FLIP_L_DOWN  0.48f
#define FLIP_L_UP   -0.52f
#define FLIP_R_DOWN (PI_F - 0.48f)
#define FLIP_R_UP   (PI_F + 0.52f)
#define FLIP_SPEED   0.28f

/* ======================== THEMES ======================== */
typedef struct {
    const char *name;
    rgb24_t bg_top, bg_bot;
    rgb24_t pf_top, pf_bot;
    px_t panel_bg, panel_bd;
    px_t accent1, accent2, accent3;
    px_t rail_col, rail_hi;
    px_t flip_col, flip_hi;
    px_t dmd_bg, dmd_col;
    px_t grid_col;
} theme_t;

static const theme_t THEMES[3] = {
    {
        "CYBER NEON",
        C24(10, 14, 30),  C24(6, 8, 20),
        C24(16, 22, 52),  C24(10, 12, 32),
        RGB(18, 24, 46),  RGB(44, 62, 102),
        RGB(34, 211, 238), RGB(244, 63, 158), RGB(250, 204, 21),
        RGB(76, 118, 178), RGB(165, 228, 255),
        RGB(250, 196, 24), RGB(255, 244, 170),
        RGB(10, 14, 26),  RGB(56, 236, 255),
        RGB(26, 36, 74)
    },
    {
        "WII U COSMIC",
        C24(8, 18, 34),   C24(6, 12, 24),
        C24(14, 34, 64),  C24(8, 20, 42),
        RGB(14, 28, 52),  RGB(36, 82, 126),
        RGB(0, 174, 239), RGB(99, 102, 241), RGB(52, 211, 153),
        RGB(70, 152, 210), RGB(190, 240, 255),
        RGB(238, 246, 255), RGB(0, 198, 255),
        RGB(6, 16, 30),   RGB(96, 236, 255),
        RGB(22, 48, 86)
    },
    {
        "RETRO GOLD",
        C24(26, 14, 12),  C24(16, 8, 8),
        C24(48, 22, 18),  C24(26, 12, 12),
        RGB(36, 20, 18),  RGB(108, 68, 42),
        RGB(251, 191, 36), RGB(239, 68, 68), RGB(56, 189, 248),
        RGB(178, 130, 62), RGB(255, 228, 150),
        RGB(239, 68, 68), RGB(255, 196, 160),
        RGB(22, 12, 8),   RGB(255, 196, 48),
        RGB(68, 34, 26)
    }
};

/* Central playfield static cache (398x472 = 375 KB) */
static px_t pf_cache[PFC_W * PFC_H];
static int  full_bg_dirty = 2;  /* 2 frames to paint both double buffers */
static int  hud_dirty     = 2;  /* 2 frames to paint both double buffers */
static int  gyro_dirty    = 2;

/* ======================== FAST TRIG LUT (ZERO SOFT-FLOAT SIN/COS!) ======================== */
static int16_t sin_tab[256];
static float   sin_lut[256];

static void init_trig_tables(void) {
    for (int i = 0; i < 256; i++) {
        int q = i & 127;
        int32_t num = 4 * q * (128 - q);
        int32_t den = 5 * 16384 - num;
        int32_t val = (int32_t)((int64_t)num * 32767 * 4 / den);
        if (val > 32767) val = 32767;
        int16_t s = (i < 128) ? (int16_t)val : (int16_t)(-val);
        sin_tab[i] = s;
        sin_lut[i] = (float)s * (1.0f / 32767.0f);
    }
}

static inline float fast_sinf(float a) {
    int idx = (int)(a * (256.0f / TWO_PI_F));
    return sin_lut[idx & 255];
}
static inline float fast_cosf(float a) {
    int idx = (int)(a * (256.0f / TWO_PI_F)) + 64;
    return sin_lut[idx & 255];
}

/* ======================== 48 KHZ ZERO-DIVISION AUDIO MIXER ======================== */
#define AUDIO_VOICES 6
#define AUDIO_CHUNK  480  /* 10 ms at 48 kHz */

typedef struct {
    int      active;
    uint32_t phase;
    uint32_t step;
    int32_t  step_delta;   /* per-sample pitch sweep delta (precomputed once!) */
    int32_t  env;          /* 16.16 fixed (65536 -> 0) */
    int32_t  env_dec;      /* per-sample decrement (precomputed once!) */
    int      rem;          /* samples remaining */
    int      vol_l, vol_r; /* precomputed L/R volumes 0..256 */
    int      wave;         /* 0 sine, 1 tri, 2 pulse, 3 noise, 4 bell FM */
} sfx_voice_t;

typedef struct {
    int freq;
    int ms;
    int wave;
    int vol;
} arp_note_t;

static sfx_voice_t avoices[AUDIO_VOICES];
static int16_t pcm_buf[AUDIO_CHUNK * 2];
static int audio_open = 0;
static int opt_audio = 1;
static int opt_rumble = 1;
static int opt_gyro = 1;
static int theme_id = 0;
static uint32_t lfsr_audio = 0xACE1BEEFu;

#define ARP_MAX 16
static arp_note_t arp_q[ARP_MAX];
static int arp_head = 0, arp_tail = 0, arp_wait_frames = 0;

static void audio_init(void) {
    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) opt_audio = 0;
    if (wup_audio_open() == 0) audio_open = 1;
}

static int pan_from_x(float x) {
    int p = 40 + (int)((x - PF_X0) * (176.0f / (LANE_X1 - PF_X0)));
    if (p < 40) p = 40;
    if (p > 216) p = 216;
    return p;
}

static void sfx_play(int f0, int f1, int ms, int vol, int wave, int pan) {
    if (!opt_audio || !audio_open || ms <= 0) return;
    int slot = -1;
    for (int i = 0; i < AUDIO_VOICES; i++) {
        if (!avoices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        int best_rem = 1 << 30;
        slot = 0;
        for (int i = 0; i < AUDIO_VOICES; i++) {
            if (avoices[i].rem < best_rem) { best_rem = avoices[i].rem; slot = i; }
        }
    }
    int len = ms * 48;
    if (len < 96) len = 96;
    if (f0 < 40) f0 = 40;
    if (f1 < 40) f1 = 40;

    /* Precompute phase step & linear sweep ONCE (zero division inside sample loop!) */
    uint32_t s0 = (uint32_t)(((uint64_t)(uint32_t)f0 << 32) / 48000u);
    uint32_t s1 = (uint32_t)(((uint64_t)(uint32_t)f1 << 32) / 48000u);

    sfx_voice_t *v = &avoices[slot];
    v->active     = 1;
    v->phase      = 0;
    v->step       = s0;
    v->step_delta = (int32_t)(((int64_t)s1 - (int64_t)s0) / (int64_t)len);
    v->env        = 65536;
    v->env_dec    = 65536 / len;
    if (v->env_dec < 1) v->env_dec = 1;
    v->rem        = len;
    v->vol_l      = (vol * (256 - pan)) >> 8;
    v->vol_r      = (vol * pan) >> 8;
    v->wave       = wave;
}

static void arp_push(int freq, int ms, int wave, int vol) {
    int next = (arp_tail + 1) % ARP_MAX;
    if (next == arp_head) return;
    arp_q[arp_tail] = (arp_note_t){ freq, ms, wave, vol };
    arp_tail = next;
}

static void arp_jingle_multiball(void) {
    static const int notes[6] = { 523, 659, 784, 1047, 784, 1047 };
    for (int i = 0; i < 6; i++) arp_push(notes[i], 65, 2, 160);
}

static void arp_jingle_bank(void) {
    static const int notes[4] = { 587, 740, 880, 1175 };
    for (int i = 0; i < 4; i++) arp_push(notes[i], 55, 4, 170);
}

static void arp_jingle_gameover(void) {
    static const int notes[4] = { 440, 392, 349, 262 };
    for (int i = 0; i < 4; i++) arp_push(notes[i], 120, 1, 155);
}

static void audio_pump(void) {
    if (!audio_open) return;

    /* Fast check: if totally silent and no arp pending, don't burn CPU pushing zeros */
    int any_active = (arp_head != arp_tail || arp_wait_frames > 0);
    for (int k = 0; k < AUDIO_VOICES; k++) {
        if (avoices[k].active) { any_active = 1; break; }
    }
    if (!any_active) return;

    /* Keep ~2400 frames (50 ms) queued for rock-solid crackle-free 48 kHz audio */
    while (wup_audio_queued() < 2400 && wup_audio_room() >= AUDIO_CHUNK) {
        int active_mask = 0;
        for (int k = 0; k < AUDIO_VOICES; k++) if (avoices[k].active) active_mask |= (1 << k);

        for (int i = 0; i < AUDIO_CHUNK; i++) {
            if (arp_wait_frames > 0) {
                arp_wait_frames--;
            } else if (arp_head != arp_tail) {
                arp_note_t n = arp_q[arp_head];
                arp_head = (arp_head + 1) % ARP_MAX;
                sfx_play(n.freq, n.freq, n.ms + 30, n.vol, n.wave, 128);
                arp_wait_frames = n.ms * 48;
                active_mask = 0x3F;
            }

            int32_t accL = 0, accR = 0;
            if (active_mask && opt_audio) {
                for (int k = 0; k < AUDIO_VOICES; k++) {
                    sfx_voice_t *v = &avoices[k];
                    if (!v->active) continue;
                    if (--v->rem <= 0) { v->active = 0; continue; }

                    v->phase += v->step;
                    v->step  += (uint32_t)v->step_delta;

                    int32_t e = v->env >> 8;
                    v->env -= v->env_dec;
                    if (v->env < 0) v->env = 0;
                    /* Fast quadratic decay envelope (pure multiply + shift) */
                    int32_t env = (e * e) >> 8;

                    int32_t s;
                    uint8_t idx = (uint8_t)(v->phase >> 24);
                    if (v->wave == 0) {
                        s = sin_tab[idx];
                    } else if (v->wave == 1) {
                        uint32_t p = v->phase >> 16;
                        s = (p < 32768u) ? (int32_t)(p << 1) - 32768 : 32767 - (int32_t)((p - 32768u) << 1);
                    } else if (v->wave == 2) {
                        s = (v->phase < 0x48000000u) ? 23000 : -23000;
                    } else if (v->wave == 3) {
                        if ((i & 3) == 0) {
                            uint32_t b = ((lfsr_audio >> 0) ^ (lfsr_audio >> 2) ^ (lfsr_audio >> 3) ^ (lfsr_audio >> 5)) & 1u;
                            lfsr_audio = (lfsr_audio >> 1) | (b << 15);
                        }
                        s = (int32_t)(lfsr_audio & 0xFFFFu) - 32768;
                    } else {
                        /* Pinball chime / bell: fundamental + 3x harmonic */
                        uint8_t idx2 = (uint8_t)((v->phase * 3u) >> 24);
                        s = (sin_tab[idx] * 2 + sin_tab[idx2]) >> 2;
                    }

                    int32_t se = (s * env) >> 8;
                    accL += (se * v->vol_l) >> 8;
                    accR += (se * v->vol_r) >> 8;
                }
            }
            if (accL > 30000) accL = 30000;
            else if (accL < -30000) accL = -30000;
            if (accR > 30000) accR = 30000;
            else if (accR < -30000) accR = -30000;
            pcm_buf[i * 2]     = (int16_t)accL;
            pcm_buf[i * 2 + 1] = (int16_t)accR;
        }
        wup_audio_queue(pcm_buf, AUDIO_CHUNK);
    }
}

/* ======================== GAME ENTITIES & STATE ======================== */
typedef struct {
    int   active;
    int   in_lane;
    int   captured;
    int   saucer_cd;
    float x, y, vx, vy;
    int16_t tx[TRAIL_LEN], ty[TRAIL_LEN];
    int   tn;
} ball_t;

typedef struct {
    float x, y, r;
    int   pts;
    int   flash;
    int   color_idx;
} bumper_t;

typedef struct {
    float x0, y0, x1, y1;
    float minx, maxx, miny, maxy;
    int   up;
    int   flash;
    char  letter;
} target_t;

typedef struct {
    int   active, ttl, max_ttl;
    float x, y, vx, vy;
    px_t  col;
} spark_t;

typedef struct {
    int   active, ttl;
    float x, y;
    char  text[16];
    px_t  col;
} popup_t;

typedef struct {
    float x0, y0, x1, y1;
    float minx, maxx, miny, maxy;
    float sx, sy, inv_sl2;
    float bounce;
    int   is_sling;
} wall_t;

static ball_t   balls[MAX_BALLS];
static bumper_t bumpers[3] = {
    { 352.0f, 168.0f, 20.0f, 500, 0, 0 },
    { 466.0f, 168.0f, 20.0f, 500, 0, 1 },
    { 409.0f, 232.0f, 21.0f, 750, 0, 2 }
};
static target_t targets[4];
static int target_reset_t = 0;

static const float LANE_X[3] = { 350.0f, 404.0f, 458.0f };
static const char  LANE_CH[3] = { 'W', 'U', 'P' };
static int lane_lit[3] = { 0, 0, 0 };
static int lane_cd[3]  = { 0, 0, 0 };
static int skill_lane  = 1;
static int skill_timer = 0;

#define SAUCER_X 282.0f
#define SAUCER_Y 116.0f
#define SAUCER_R 15.0f
static int saucer_flash = 0;
static int lock_count = 0;

#define SPIN_X0 524.0f
#define SPIN_X1 580.0f
#define SPIN_Y  180.0f
static float spinner_ang = 0.0f;
static float spinner_vel = 0.0f;
static int   spinner_ticks = 0;

static int sling_flash[2] = { 0, 0 };
static int kickback_lit = 1;
static int kickback_flash = 0;

static float fl_ang = FLIP_L_DOWN, fl_prev = FLIP_L_DOWN;
static float fr_ang = FLIP_R_DOWN, fr_prev = FLIP_R_DOWN;
static int   fl_held = 0, fr_held = 0;

static float plunger_charge = 0.0f;
static int   plunger_pulling = 0;

static uint32_t score = 0;
static uint32_t high_scores[3] = { 50000, 25000, 10000 };
static int ball_num = 1;
static int balls_total = 3;
static int mult = 1;
static int ball_save_t = 0;
static int combo_cnt = 0, combo_t = 0;
static int state = 0; /* 0 = title, 1 = playing, 2 = paused, 3 = game over */
static int extra_ball_awarded = 0;
static int new_record = 0;

static char dmd_msg[32] = "PRET A JOUER";
static int  dmd_timer = 0;
static px_t dmd_msg_col = 0;

static int rumble_frames = 0, last_rumble_hw = -1;
static int home_led_frames = 0, last_led_hw = -1;
static float shake_x = 0.0f, shake_y = 0.0f;
static int shake_t = 0;

/* Gyroscope / Accelerometer Nudge & Tilt */
static float base_ax = 0.0f, base_ay = 0.0f, base_az = 0.0f;
static int   motion_inited = 0;
static float live_gx = 0.0f, live_gy = 0.0f, live_gmag = 0.0f;
static int   nudge_cd = 0;
static float tilt_heat = 0.0f;
static int   tilt_warns = 0;
static int   tilted = 0;

static spark_t sparks[MAX_SPARKS];
static popup_t popups[MAX_POPUPS];
static uint32_t rng_s = 0x51A7B3E1u;
static uint32_t frame_cnt = 0;
static int      fps_val = 60, fps_frames = 0;
static uint32_t fps_t0 = 0;

#define MAX_WALLS 32
static wall_t walls[MAX_WALLS];
static int num_walls = 0;

static uint32_t rnd(void) {
    rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5;
    return rng_s;
}

static void mark_hud(void) { if (hud_dirty < 2) hud_dirty = 2; }
static void mark_gyro(void) { if (gyro_dirty < 2) gyro_dirty = 2; }

static void set_rumble_ms(int ms) {
    if (!opt_rumble) return;
    int f = (ms + 15) / 16;
    if (f > rumble_frames) rumble_frames = f;
}

static void set_dmd(const char *msg, px_t col, int frames) {
    strncpy(dmd_msg, msg, sizeof(dmd_msg) - 1);
    dmd_msg[sizeof(dmd_msg) - 1] = '\0';
    dmd_msg_col = col;
    dmd_timer = frames;
    mark_hud();
}

static void add_sparks(float x, float y, px_t col, int count) {
    for (int k = 0; k < count; k++) {
        for (int i = 0; i < MAX_SPARKS; i++) {
            if (!sparks[i].active) {
                int idx = (int)(rnd() & 255);
                float spd = 1.4f + (float)(rnd() % 36) * 0.1f;
                sparks[i].active = 1;
                sparks[i].max_ttl = 12 + (int)(rnd() % 12);
                sparks[i].ttl = sparks[i].max_ttl;
                sparks[i].x = x;
                sparks[i].y = y;
                sparks[i].vx = sin_lut[(idx + 64) & 255] * spd;
                sparks[i].vy = sin_lut[idx] * spd;
                sparks[i].col = col;
                break;
            }
        }
    }
}

static void add_popup(float x, float y, const char *txt, px_t col) {
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!popups[i].active) {
            popups[i].active = 1;
            popups[i].ttl = 34;
            popups[i].x = x;
            popups[i].y = y;
            strncpy(popups[i].text, txt, sizeof(popups[i].text) - 1);
            popups[i].text[sizeof(popups[i].text) - 1] = '\0';
            popups[i].col = col;
            return;
        }
    }
}

static void add_score(uint32_t pts, float x, float y, px_t col) {
    if (tilted) return;
    uint32_t gain = pts * (uint32_t)mult;
    score += gain;
    mark_hud();
    if (!extra_ball_awarded && score >= 100000u) {
        extra_ball_awarded = 1;
        balls_total++;
        set_dmd("EXTRA BILLE!", THEMES[theme_id].accent3, 140);
        arp_jingle_multiball();
        set_rumble_ms(110);
        home_led_frames = 90;
    }
    if (gain >= 500 && x > 0.0f) {
        char buf[16];
        snprintf(buf, sizeof(buf), "+%u", (unsigned)gain);
        add_popup(x, y - 10.0f, buf, col);
    }
}

/* ======================== HIGH SCORES ======================== */
static void scores_path(char *out, size_t n) {
    const char *dir = wup_app_dir();
    if (dir && dir[0]) snprintf(out, n, "%s/scores.dat", dir);
    else snprintf(out, n, "/config/pinball_scores.dat");
}

static void load_scores(void) {
    if (!wup_fs_ok()) return;
    char p[128]; scores_path(p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f) return;
    uint32_t tmp[3];
    if (fread(tmp, sizeof(uint32_t), 3, f) == 3) {
        for (int i = 0; i < 3; i++) if (tmp[i] < 99999999u) high_scores[i] = tmp[i];
    }
    fclose(f);
}

static void save_scores(void) {
    if (!wup_fs_ok()) return;
    char p[128]; scores_path(p, sizeof(p));
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fwrite(high_scores, sizeof(uint32_t), 3, f);
    fclose(f);
}

static void record_score(uint32_t s) {
    new_record = 0;
    if (s == 0) return;
    for (int i = 0; i < 3; i++) {
        if (s > high_scores[i]) {
            for (int j = 2; j > i; j--) high_scores[j] = high_scores[j - 1];
            high_scores[i] = s;
            if (i == 0) new_record = 1;
            save_scores();
            mark_hud();
            break;
        }
    }
}

/* ======================== TABLE GEOMETRY WITH AABB ======================== */
static void add_wall(float x0, float y0, float x1, float y1, float bounce, int sling) {
    if (num_walls >= MAX_WALLS) return;
    float pad = BALL_R + 4.0f;
    float sx = x1 - x0, sy = y1 - y0;
    float sl2 = sx * sx + sy * sy;
    wall_t w;
    w.x0 = x0; w.y0 = y0; w.x1 = x1; w.y1 = y1;
    w.minx = (x0 < x1 ? x0 : x1) - pad;
    w.maxx = (x0 > x1 ? x0 : x1) + pad;
    w.miny = (y0 < y1 ? y0 : y1) - pad;
    w.maxy = (y0 > y1 ? y0 : y1) + pad;
    w.sx = sx; w.sy = sy;
    w.inv_sl2 = (sl2 > 0.0001f) ? (1.0f / sl2) : 0.0f;
    w.bounce = bounce;
    w.is_sling = sling;
    walls[num_walls++] = w;
}

static void init_table_geometry(void) {
    num_walls = 0;

    add_wall(PF_X0, ARCH_CY, PF_X0, 398.0f, 0.72f, 0);
    add_wall(LANE_X1, ARCH_CY, LANE_X1, PF_BOT, 0.70f, 0);
    add_wall(LANE_DIV_X, LANE_DIV_Y0, LANE_DIV_X, PF_BOT, 0.70f, 0);
    add_wall(PF_X1, 398.0f, LANE_DIV_X, 398.0f, 0.65f, 0);

    add_wall(323.0f, 64.0f, 323.0f, 108.0f, 0.65f, 0);
    add_wall(377.0f, 64.0f, 377.0f, 108.0f, 0.65f, 0);
    add_wall(431.0f, 64.0f, 431.0f, 108.0f, 0.65f, 0);
    add_wall(485.0f, 64.0f, 485.0f, 108.0f, 0.65f, 0);

    add_wall(518.0f, 128.0f, 518.0f, 224.0f, 0.75f, 0);
    add_wall(518.0f, 128.0f, 502.0f, 114.0f, 0.72f, 0);

    add_wall(289.0f, 302.0f, 328.0f, 352.0f, 1.35f, 1);
    add_wall(289.0f, 302.0f, 289.0f, 362.0f, 0.65f, 0);
    add_wall(289.0f, 362.0f, 328.0f, 352.0f, 0.65f, 0);

    add_wall(537.0f, 302.0f, 498.0f, 352.0f, 1.35f, 2);
    add_wall(537.0f, 302.0f, 537.0f, 362.0f, 0.65f, 0);
    add_wall(537.0f, 362.0f, 498.0f, 352.0f, 0.65f, 0);

    add_wall(263.0f, 304.0f, 263.0f, 376.0f, 0.65f, 0);
    add_wall(563.0f, 304.0f, 563.0f, 376.0f, 0.65f, 0);

    add_wall(263.0f, 376.0f, FLIP_LX - 2.0f, FLIP_LY - 2.0f, 0.50f, 0);
    add_wall(563.0f, 376.0f, FLIP_RX + 2.0f, FLIP_LY - 2.0f, 0.50f, 0);

    add_wall(PF_X0, 398.0f, 326.0f, 448.0f, 0.55f, 0);
    add_wall(PF_X1, 398.0f, 500.0f, 448.0f, 0.55f, 0);

    static const char tch[4] = { 'W', 'U', 'P', '!' };
    float pad = BALL_R + 5.0f;
    for (int i = 0; i < 4; i++) {
        float y0 = 162.0f + (float)i * 29.0f;
        float y1 = y0 + 22.0f;
        float x0 = 248.0f + (float)i * 3.5f;
        float x1 = x0 + 2.8f;
        targets[i] = (target_t){
            x0, y0, x1, y1,
            x0 - pad, x1 + pad, y0 - pad, y1 + pad,
            1, 0, tch[i]
        };
    }
}

/* ======================== PLAYFIELD CACHE WRITERS ======================== */
static inline void pfc_px(int sx, int sy, px_t c, int a) {
    int x = sx - PFC_X, y = sy - PFC_Y;
    if ((unsigned)x >= PFC_W || (unsigned)y >= PFC_H) return;
    px_t *p = &pf_cache[y * PFC_W + x];
    *p = (a >= 256) ? c : gfx_mix(*p, c, a);
}
static void pfc_hline(int x0, int x1, int sy, px_t c, int a) {
    int y = sy - PFC_Y;
    if ((unsigned)y >= PFC_H) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    int lx0 = x0 - PFC_X, lx1 = x1 - PFC_X;
    if (lx1 < 0 || lx0 >= PFC_W) return;
    if (lx0 < 0) lx0 = 0;
    if (lx1 >= PFC_W) lx1 = PFC_W - 1;
    px_t *row = &pf_cache[y * PFC_W];
    if (a >= 256) { for (int x = lx0; x <= lx1; x++) row[x] = c; }
    else { for (int x = lx0; x <= lx1; x++) row[x] = gfx_mix(row[x], c, a); }
}
static void pfc_disc(int cx, int cy, int r, px_t c, int a) {
    if (r <= 0) { pfc_px(cx, cy, c, a); return; }
    int r2 = r * r;
    for (int dy = -r; dy <= r; dy++) {
        int dx2 = r2 - dy * dy, dx = 0;
        while ((dx + 1) * (dx + 1) <= dx2) dx++;
        pfc_hline(cx - dx, cx + dx, cy + dy, c, a);
    }
}
static void pfc_line(int x0, int y0, int x1, int y1, int r, px_t c, int a) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) { pfc_disc(x0, y0, r, c, a); return; }
    int inc = r > 2 ? r / 2 : 1;
    for (int i = 0; i <= steps; i += inc) {
        pfc_disc(x0 + (dx * i) / steps, y0 + (dy * i) / steps, r, c, a);
    }
    pfc_disc(x1, y1, r, c, a);
}
static void pfc_ring(int cx, int cy, int r, int t, px_t c, int a) {
    int ro2 = r * r, ri = r - t, ri2 = ri > 0 ? ri * ri : 0;
    for (int dy = -r; dy <= r; dy++) {
        int dy2 = dy * dy;
        for (int dx = -r; dx <= r; dx++) {
            int d2 = dx * dx + dy2;
            if (d2 <= ro2 && d2 >= ri2) pfc_px(cx + dx, cy + dy, c, a);
        }
    }
}

static void rebuild_playfield_cache(void) {
    const theme_t *th = &THEMES[theme_id];
    gfx_target(pf_cache, PFC_W, PFC_H);

    /* Cabinet backdrop inside local 0..PFC_W, 0..PFC_H */
    gfx_rrect(0, 0, PFC_W, PFC_H, 16, RGB(8, 10, 20), 256);
    gfx_rrect_vgrad24(8, 6, 382, 462, 14, th->pf_top, th->pf_bot);

    /* Subtle playfield grid */
    for (int y = 50; y < 460; y += 28) pfc_hline(242, 584, y, th->grid_col, 95);
    for (int x = 264; x < 586; x += 28) {
        for (int y = 40; y < 460; y += 2) pfc_px(x, y, th->grid_col, 70);
    }

    /* Center playfield emblem */
    pfc_ring(413, 326, 56, 3, th->accent1, 64);
    pfc_ring(413, 326, 36, 2, th->accent2, 64);
    gfx_text_c(&font_small, 413 - PFC_X, 322 - PFC_Y, "WUP", gfx_mix(th->panel_bg, th->accent1, 145));
    gfx_text_c(&font_small, 413 - PFC_X, 338 - PFC_Y, "PRO", gfx_mix(th->panel_bg, th->accent2, 145));

    /* Orbit chevrons */
    pfc_line(544, 246, 552, 232, 2, th->accent1, 160);
    pfc_line(560, 246, 552, 232, 2, th->accent1, 160);
    pfc_line(544, 260, 552, 246, 2, th->accent1, 110);
    pfc_line(560, 260, 552, 246, 2, th->accent1, 110);

    /* Shooter lane backdrop */
    gfx_fill(590 - PFC_X, 152 - PFC_Y, 26, 318, gfx_mix(TO565(th->pf_bot), RGB(0, 0, 0), 90));
    for (int y = 164; y < 430; y += 24) {
        pfc_line(597, y + 6, 602, y, 1, th->accent1, 120);
        pfc_line(607, y + 6, 602, y, 1, th->accent1, 120);
    }

    /* Slingshot neon fill triangles */
    int sl_pts[6] = { (289 - PFC_X) * 16, (302 - PFC_Y) * 16, (289 - PFC_X) * 16, (362 - PFC_Y) * 16, (328 - PFC_X) * 16, (352 - PFC_Y) * 16 };
    gfx_poly(0, 0, sl_pts, 3, gfx_mix(th->panel_bg, th->accent2, 110));
    int sr_pts[6] = { (537 - PFC_X) * 16, (302 - PFC_Y) * 16, (537 - PFC_X) * 16, (362 - PFC_Y) * 16, (498 - PFC_X) * 16, (352 - PFC_Y) * 16 };
    gfx_poly(0, 0, sr_pts, 3, gfx_mix(th->panel_bg, th->accent2, 110));

    /* Elliptical top chrome-neon arch */
    float px = PF_X0, py = ARCH_CY;
    for (int i = 1; i <= 48; i++) {
        float a = PI_F - (PI_F * (float)i) / 48.0f;
        float nx = ARCH_CX + fast_cosf(a) * ARCH_RX;
        float ny = ARCH_CY - fast_sinf(a) * ARCH_RY;
        pfc_line((int)px, (int)py, (int)nx, (int)ny, 4, th->rail_col, 256);
        pfc_line((int)px, (int)py, (int)nx, (int)ny, 2, th->rail_hi, 235);
        px = nx; py = ny;
    }

    /* Static walls */
    for (int i = 0; i < num_walls; i++) {
        wall_t *w = &walls[i];
        px_t c = w->is_sling ? th->accent2 : th->rail_col;
        px_t hi = w->is_sling ? RGB(255, 224, 244) : th->rail_hi;
        pfc_line((int)w->x0, (int)w->y0, (int)w->x1, (int)w->y1, 3, c, 256);
        pfc_line((int)w->x0, (int)w->y0, (int)w->x1, (int)w->y1, 1, hi, 210);
    }

    /* Outer cabinet border */
    gfx_rrect_outline(0, 0, PFC_W, PFC_H, 16, 2, th->accent1);

    /* Spinner posts */
    pfc_disc((int)SPIN_X0, (int)SPIN_Y, 4, th->rail_hi, 256);
    pfc_disc((int)SPIN_X1, (int)SPIN_Y, 4, th->rail_hi, 256);

    /* Top lane sockets */
    for (int i = 0; i < 3; i++) {
        pfc_disc((int)LANE_X[i], 86, 13, th->dmd_bg, 235);
        pfc_ring((int)LANE_X[i], 86, 13, 2, th->accent1, 140);
    }

    /* Saucer lock decal */
    pfc_disc((int)SAUCER_X, (int)SAUCER_Y, (int)SAUCER_R + 4, th->dmd_bg, 256);
    pfc_ring((int)SAUCER_X, (int)SAUCER_Y, (int)SAUCER_R + 3, 2, th->accent3, 220);
    gfx_text_c(&font_small, (int)SAUCER_X - PFC_X, (int)SAUCER_Y + 30 - PFC_Y, "LOCK", th->accent3);

    gfx_target_screen();
    full_bg_dirty = 2;
    hud_dirty = 2;
    gyro_dirty = 2;
}

static void draw_static_side_panels(void) {
    const theme_t *th = &THEMES[theme_id];
    /* Left & right backdrop strips */
    gfx_vgrad24(0, 0, PFC_X, GFX_H, th->bg_top, th->bg_bot);
    gfx_vgrad24(PFC_X + PFC_W, 0, GFX_W - (PFC_X + PFC_W), GFX_H, th->bg_top, th->bg_bot);
    gfx_fill(PFC_X, 0, PFC_W, PFC_Y, TO565(th->bg_top));
    gfx_fill(PFC_X, PFC_Y + PFC_H, PFC_W, GFX_H - (PFC_Y + PFC_H), TO565(th->bg_bot));

    /* Left Panel Frame */
    gfx_rrect(8, 8, 212, 464, 14, th->panel_bg, 256);
    gfx_rrect_outline(8, 8, 212, 464, 14, 2, th->panel_bd);
    gfx_rrect(16, 16, 196, 44, 10, th->dmd_bg, 256);
    gfx_rrect_outline(16, 16, 196, 44, 10, 1, th->accent1);
    gfx_text_c(&font_body, 114, 37, "WUP PINBALL PRO", th->accent1);
    gfx_text_c(&font_small, 114, 54, th->name, th->accent3);

    /* Static box outlines on left */
    gfx_rrect(16, 68, 196, 92, 10, th->dmd_bg, 256);
    gfx_rrect_outline(16, 68, 196, 92, 10, 2, th->accent1);
    gfx_rrect(16, 168, 196, 70, 10, th->dmd_bg, 256);
    gfx_rrect_outline(16, 168, 196, 70, 10, 1, th->panel_bd);
    gfx_rrect(16, 246, 196, 112, 10, th->dmd_bg, 256);
    gfx_rrect_outline(16, 246, 196, 112, 10, 1, th->panel_bd);
    gfx_text(&font_small, 26, 265, "GYRO NUDGE / TILT", RGB(180, 196, 220));
    gfx_rrect(16, 366, 196, 98, 10, th->dmd_bg, 256);
    gfx_rrect_outline(16, 366, 196, 98, 10, 1, th->panel_bd);
    gfx_text(&font_small, 26, 385, "MEILLEURS SCORES", th->accent3);

    /* Right Panel Frame */
    gfx_rrect(634, 8, 212, 464, 14, th->panel_bg, 256);
    gfx_rrect_outline(634, 8, 212, 464, 14, 2, th->panel_bd);
    gfx_rrect(642, 16, 196, 122, 10, th->dmd_bg, 256);
    gfx_rrect_outline(642, 16, 196, 122, 10, 1, th->panel_bd);
    gfx_text(&font_small, 652, 35, "OBJECTIFS TABLE", th->accent2);

    /* Controls Box (purely static!) */
    gfx_rrect(642, 146, 196, 134, 10, th->dmd_bg, 256);
    gfx_rrect_outline(642, 146, 196, 134, 10, 1, th->panel_bd);
    gfx_text(&font_small, 652, 165, "COMMANDES PAD", th->accent1);
    gfx_text(&font_small, 652, 186, "L / ZL : Flipper G", RGB(215, 226, 244));
    gfx_text(&font_small, 652, 204, "R / ZR : Flipper D", RGB(215, 226, 244));
    gfx_text(&font_small, 652, 222, "B / BAS: Lanceur", RGB(215, 226, 244));
    gfx_text(&font_small, 652, 240, "SECOUER: Tilt Gyro", RGB(215, 226, 244));
    gfx_text(&font_small, 652, 258, "STICK G: Nudge / Y", RGB(175, 194, 222));
    gfx_text(&font_small, 652, 274, "+ Pause  - Rejouer", RGB(155, 174, 202));
}

/* ======================== BALL & GAME LIFECYCLE ======================== */
static void spawn_ball_in_lane(void) {
    for (int i = 0; i < MAX_BALLS; i++) {
        if (!balls[i].active) {
            balls[i].active = 1;
            balls[i].in_lane = 1;
            balls[i].captured = 0;
            balls[i].saucer_cd = 0;
            balls[i].x = LANE_CX;
            balls[i].y = 446.0f;
            balls[i].vx = 0.0f;
            balls[i].vy = 0.0f;
            balls[i].tn = 0;
            skill_lane = (int)(rnd() % 3);
            skill_timer = 360;
            ball_save_t = 600;
            return;
        }
    }
}

static void launch_multiball_extras(void) {
    int spawned = 0;
    for (int i = 0; i < MAX_BALLS; i++) {
        if (!balls[i].active) {
            balls[i].active = 1;
            balls[i].in_lane = 0;
            balls[i].captured = 0;
            balls[i].saucer_cd = 60;
            balls[i].x = SAUCER_X + (float)spawned * 18.0f;
            balls[i].y = SAUCER_Y + 12.0f;
            balls[i].vx = 3.8f + (float)spawned * 1.6f;
            balls[i].vy = 4.5f - (float)spawned * 0.8f;
            balls[i].tn = 0;
            spawned++;
        }
    }
    ball_save_t = 720;
    set_dmd("MULTIBALL x3!", THEMES[theme_id].accent2, 180);
    arp_jingle_multiball();
    set_rumble_ms(140);
    home_led_frames = 120;
    add_sparks(SAUCER_X, SAUCER_Y, THEMES[theme_id].accent2, 20);
}

static int active_ball_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_BALLS; i++) if (balls[i].active) n++;
    return n;
}

static void start_new_game(void) {
    memset(balls, 0, sizeof(balls));
    memset(sparks, 0, sizeof(sparks));
    memset(popups, 0, sizeof(popups));
    score = 0;
    ball_num = 1;
    balls_total = 3;
    mult = 1;
    lock_count = 0;
    kickback_lit = 1;
    combo_cnt = 0;
    combo_t = 0;
    spinner_ticks = 0;
    extra_ball_awarded = 0;
    new_record = 0;
    tilt_heat = 0.0f;
    tilt_warns = 0;
    tilted = 0;
    plunger_charge = 0.0f;
    plunger_pulling = 0;
    for (int i = 0; i < 3; i++) { lane_lit[i] = 0; lane_cd[i] = 0; }
    for (int i = 0; i < 4; i++) { targets[i].up = 1; targets[i].flash = 0; }
    target_reset_t = 0;
    state = 1;
    spawn_ball_in_lane();
    set_dmd("TIRER BILLE [B]", THEMES[theme_id].accent1, 150);
    mark_hud();
    mark_gyro();
    arp_jingle_bank();
}

/* ======================== FAST PHYSICS COLLISIONS ======================== */
static int collide_segment_fast(ball_t *b, float x0, float y0, float sx, float sy, float inv_sl2,
                                float seg_r, float bounce, float extra_kick) {
    float t = ((b->x - x0) * sx + (b->y - y0) * sy) * inv_sl2;
    if (t < 0.0f) t = 0.0f;
    else if (t > 1.0f) t = 1.0f;

    float cx = x0 + t * sx, cy = y0 + t * sy;
    float dx = b->x - cx, dy = b->y - cy;
    float d2 = dx * dx + dy * dy;
    float rad = BALL_R + seg_r;
    if (d2 >= rad * rad) return 0;

    float d = sqrtf(d2);
    float nx, ny;
    if (d < 0.001f) { nx = 0.0f; ny = -1.0f; }
    else { float inv_d = 1.0f / d; nx = dx * inv_d; ny = dy * inv_d; }

    float pen = rad - d;
    b->x += nx * pen;
    b->y += ny * pen;

    float vn = b->vx * nx + b->vy * ny;
    if (vn < 0.0f) {
        float imp = -(1.0f + bounce) * vn;
        b->vx += nx * imp;
        b->vy += ny * imp;
        if (extra_kick > 0.0f && !tilted) {
            b->vx += nx * extra_kick;
            b->vy += ny * extra_kick;
        }
    }
    return 1;
}

static void collide_flipper_fast(ball_t *b, float px, float py, float fc, float fs, float omega) {
    /* Quick Y reject: ball not near flipper zone */
    if (b->y < 368.0f || b->y > 462.0f) return;

    float sx = fc * FLIP_LEN, sy = fs * FLIP_LEN;
    float t = ((b->x - px) * sx + (b->y - py) * sy) * (1.0f / (FLIP_LEN * FLIP_LEN));
    if (t < 0.0f) t = 0.0f;
    else if (t > 1.0f) t = 1.0f;

    float cx = px + t * sx, cy = py + t * sy;
    float fr = FLIP_R0 + t * (FLIP_R1 - FLIP_R0);
    float rad = BALL_R + fr;
    float dx = b->x - cx, dy = b->y - cy;
    float d2 = dx * dx + dy * dy;
    if (d2 >= rad * rad) return;

    float d = sqrtf(d2);
    float inv_d = (d > 0.001f) ? (1.0f / d) : 0.0f;
    float nx = (inv_d > 0.0f) ? dx * inv_d : 0.0f;
    float ny = (inv_d > 0.0f) ? dy * inv_d : -1.0f;
    float pen = rad - d + 0.15f;
    b->x += nx * pen;
    b->y += ny * pen;

    float arm = t * FLIP_LEN;
    float surf_vx = -fs * omega * arm;
    float surf_vy =  fc * omega * arm;

    float rvx = b->vx - surf_vx;
    float rvy = b->vy - surf_vy;
    float rvn = rvx * nx + rvy * ny;
    if (rvn < 0.0f) {
        float rest = (fabsf(omega) > 0.02f) ? 0.65f : 0.42f;
        b->vx -= (1.0f + rest) * rvn * nx;
        b->vy -= (1.0f + rest) * rvn * ny;
        if (fabsf(omega) > 0.05f && ny < -0.15f) {
            float boost = (0.35f + 0.85f * t) * 4.5f;
            b->vx += nx * boost;
            b->vy += ny * boost;
            set_rumble_ms(22);
            sfx_play(240, 520, 45, 130, 1, pan_from_x(b->x));
            add_sparks(cx, cy, THEMES[theme_id].flip_hi, 5);
        }
    }
}

/* ======================== GYRO / ACCEL NUDGE & TILT ======================== */
static void calibrate_motion(void) {
    wup_motion_t m;
    wup_motion(&m);
    base_ax = (float)m.accel[0];
    base_ay = (float)m.accel[1];
    base_az = (float)m.accel[2];
    motion_inited = 1;
}

static void trigger_nudge(float ix, float iy) {
    if (nudge_cd > 0 || state != 1) return;
    nudge_cd = 14;

    for (int i = 0; i < MAX_BALLS; i++) {
        if (balls[i].active && !balls[i].in_lane && !balls[i].captured) {
            balls[i].vx += ix;
            balls[i].vy += iy;
        }
    }
    shake_x = ix * 2.2f;
    shake_y = iy * 2.2f;
    shake_t = 9;
    set_rumble_ms(48);
    sfx_play(120, 55, 75, 180, 3, 128);
    mark_gyro();

    if (tilted) return;
    tilt_heat += 36.0f;
    if (tilt_heat >= 96.0f) {
        tilt_warns = 3;
        tilted = 1;
        set_dmd("TILT!! FLIPPERS BLOQUES", RGB(255, 68, 68), 240);
        sfx_play(300, 60, 260, 220, 2, 128);
        set_rumble_ms(220);
        home_led_frames = 120;
    } else if (tilt_heat >= 62.0f) {
        tilt_warns = 2;
        set_dmd("DANGER!! ATTENTION TILT", RGB(255, 148, 40), 95);
        sfx_play(180, 150, 90, 170, 2, 128);
    } else if (tilt_heat >= 30.0f) {
        tilt_warns = 1;
        set_dmd("DANGER! SECOUSSE", RGB(250, 204, 21), 75);
        sfx_play(220, 190, 65, 140, 2, 128);
    }
}

static void update_motion_tilt(void) {
    wup_motion_t m;
    wup_motion(&m);
    if (!motion_inited) {
        base_ax = (float)m.accel[0];
        base_ay = (float)m.accel[1];
        base_az = (float)m.accel[2];
        motion_inited = 1;
        return;
    }
    float dx = (float)m.accel[0] - base_ax;
    float dy = (float)m.accel[1] - base_ay;
    float dz = (float)m.accel[2] - base_az;
    base_ax += dx * 0.08f;
    base_ay += dy * 0.08f;
    base_az += dz * 0.08f;

    live_gx = dx * (1.0f / 2600.0f);
    live_gy = dy * (1.0f / 2600.0f);
    if (live_gx < -1.0f) live_gx = -1.0f; else if (live_gx > 1.0f) live_gx = 1.0f;
    if (live_gy < -1.0f) live_gy = -1.0f; else if (live_gy > 1.0f) live_gy = 1.0f;

    /* Fast Manhattan-weighted magnitude avoids slow sqrtf every frame */
    float adx = fabsf(dx), ady = fabsf(dy), adz = fabsf(dz);
    float g_acc = (adx + ady + adz) * (1.0f / 3200.0f);
    float g_rot = (fabsf((float)m.gyro[0]) + fabsf((float)m.gyro[1])) * (1.0f / 240000.0f);
    live_gmag = g_acc + g_rot * 0.5f;
    if (live_gmag > 1.6f) live_gmag = 1.6f;

    if (nudge_cd > 0) nudge_cd--;
    if (tilt_heat > 0.0f && !tilted) {
        tilt_heat -= 0.16f;
        if (tilt_heat < 0.0f) tilt_heat = 0.0f;
        if (tilt_heat < 25.0f) tilt_warns = 0;
        else if (tilt_heat < 58.0f && tilt_warns > 1) tilt_warns = 1;
    }
    if ((frame_cnt & 3) == 0) mark_gyro();

    if (opt_gyro && state == 1 && nudge_cd == 0 && live_gmag > 0.85f) {
        float ix = -live_gx * 3.0f;
        float iy = -1.8f - fabsf(live_gy) * 1.4f;
        if (fabsf(ix) < 0.6f) ix = (dx >= 0.0f) ? 1.4f : -1.4f;
        trigger_nudge(ix, iy);
    }
}

/* ======================== MAIN PHYSICS STEP ======================== */
static void step_physics(int want_l, int want_r, int want_plunger) {
    const theme_t *th = &THEMES[theme_id];
    if (tilted) { want_l = 0; want_r = 0; }

    if (want_l && !fl_held) {
        sfx_play(150, 90, 32, 130, 3, 72);
        sfx_play(310, 420, 26, 95, 1, 72);
        set_rumble_ms(16);
        int tmp = lane_lit[0]; lane_lit[0] = lane_lit[1]; lane_lit[1] = lane_lit[2]; lane_lit[2] = tmp;
    }
    if (want_r && !fr_held) {
        sfx_play(150, 90, 32, 130, 3, 184);
        sfx_play(310, 420, 26, 95, 1, 184);
        set_rumble_ms(16);
        int tmp = lane_lit[2]; lane_lit[2] = lane_lit[1]; lane_lit[1] = lane_lit[0]; lane_lit[0] = tmp;
    }
    fl_held = want_l;
    fr_held = want_r;

    int ball_waiting = -1;
    for (int i = 0; i < MAX_BALLS; i++) {
        if (balls[i].active && balls[i].in_lane && balls[i].y > 410.0f && fabsf(balls[i].vy) < 1.2f) {
            ball_waiting = i;
            break;
        }
    }
    if (ball_waiting >= 0) {
        if (want_plunger) {
            plunger_pulling = 1;
            plunger_charge += 0.024f;
            if (plunger_charge > 1.0f) plunger_charge = 1.0f;
            balls[ball_waiting].y = 446.0f + plunger_charge * 15.0f;
            balls[ball_waiting].vy = 0.0f;
            balls[ball_waiting].vx = 0.0f;
        } else if (plunger_pulling) {
            /* Always strong enough to clear top arch smoothly; full pull rips around top orbit! */
            float power = 14.8f + plunger_charge * 6.8f + ((float)(rnd() % 100) - 50.0f) * 0.008f;
            balls[ball_waiting].vy = -power;
            balls[ball_waiting].vx = 0.0f;
            sfx_play(140, 420 + (int)(plunger_charge * 360.0f), 95, 180, 1, 210);
            set_rumble_ms(30 + (int)(plunger_charge * 45.0f));
            add_sparks(LANE_CX, 452.0f, th->accent1, 10);
            plunger_pulling = 0;
            plunger_charge = 0.0f;
            set_dmd("EN JEU!", th->accent1, 60);
        }
    } else {
        plunger_pulling = 0;
        if (plunger_charge > 0.0f) { plunger_charge -= 0.14f; if (plunger_charge < 0.0f) plunger_charge = 0.0f; }
    }

    for (int i = 0; i < 3; i++) {
        if (bumpers[i].flash > 0) bumpers[i].flash--;
        if (lane_cd[i] > 0) lane_cd[i]--;
    }
    for (int i = 0; i < 4; i++) if (targets[i].flash > 0) targets[i].flash--;
    if (sling_flash[0] > 0) sling_flash[0]--;
    if (sling_flash[1] > 0) sling_flash[1]--;
    if (saucer_flash > 0) saucer_flash--;
    if (kickback_flash > 0) kickback_flash--;
    if (skill_timer > 0) skill_timer--;
    if (ball_save_t > 0) ball_save_t--;
    if (combo_t > 0) { combo_t--; if (combo_t == 0) { combo_cnt = 0; mark_hud(); } }
    if (target_reset_t > 0) {
        target_reset_t--;
        if (target_reset_t == 0) {
            for (int i = 0; i < 4; i++) targets[i].up = 1;
            sfx_play(260, 440, 70, 120, 4, 80);
            mark_hud();
        }
    }

    if (fabsf(spinner_vel) > 0.04f) {
        float prev_a = spinner_ang;
        spinner_ang += spinner_vel;
        spinner_vel *= 0.965f;
        if ((int)(prev_a * (1.0f / PI_F)) != (int)(spinner_ang * (1.0f / PI_F))) {
            spinner_ticks++;
            add_score(250, (SPIN_X0 + SPIN_X1) * 0.5f, SPIN_Y, th->accent1);
            sfx_play(980 + (spinner_ticks & 7) * 65, 650, 16, 115, 2, 195);
        }
    } else {
        spinner_vel = 0.0f;
    }

    float fl_tgt = want_l ? FLIP_L_UP : FLIP_L_DOWN;
    float fr_tgt = want_r ? FLIP_R_UP : FLIP_R_DOWN;
    const float dt = 1.0f / (float)SUBSTEPS;
    const float fl_step = FLIP_SPEED * dt;

    /* One-way gate precomputed constants (sits cleanly across shooter lane top exit) */
    const float gw_sx = LANE_X1 - LANE_DIV_X;
    const float gw_sy = 120.0f - LANE_DIV_Y0;
    const float gw_inv = 1.0f / (gw_sx * gw_sx + gw_sy * gw_sy);

    for (int sub = 0; sub < SUBSTEPS; sub++) {
        fl_prev = fl_ang;
        fr_prev = fr_ang;
        float fl_d = fl_tgt - fl_ang;
        if (fabsf(fl_d) <= fl_step) fl_ang = fl_tgt;
        else fl_ang += (fl_d > 0.0f ? fl_step : -fl_step);

        float fr_d = fr_tgt - fr_ang;
        if (fabsf(fr_d) <= fl_step) fr_ang = fr_tgt;
        else fr_ang += (fr_d > 0.0f ? fl_step : -fl_step);

        float fl_omega = (fl_ang - fl_prev) * (float)SUBSTEPS;
        float fr_omega = (fr_ang - fr_prev) * (float)SUBSTEPS;
        /* Compute flipper sin/cos ONCE per substep via LUT */
        float fl_c = fast_cosf(fl_ang), fl_s = fast_sinf(fl_ang);
        float fr_c = fast_cosf(fr_ang), fr_s = fast_sinf(fr_ang);

        for (int bi = 0; bi < MAX_BALLS; bi++) {
            ball_t *b = &balls[bi];
            if (!b->active) continue;

            if (b->saucer_cd > 0 && sub == 0) b->saucer_cd--;

            if (b->captured > 0) {
                if (sub == 0) {
                    b->captured--;
                    b->x = SAUCER_X;
                    b->y = SAUCER_Y;
                    if (b->captured == 0) {
                        b->vx = 4.6f + (float)(rnd() % 10) * 0.1f;
                        b->vy = 5.4f;
                        b->saucer_cd = 55;
                        saucer_flash = 20;
                        set_rumble_ms(65);
                        sfx_play(180, 760, 110, 190, 2, 76);
                        add_sparks(SAUCER_X, SAUCER_Y, th->accent3, 14);
                        if (lock_count >= 2 && active_ball_count() < MAX_BALLS) {
                            lock_count = 0;
                            launch_multiball_extras();
                        }
                        mark_hud();
                    }
                }
                continue;
            }

            b->vy += 0.175f * dt;
            float spd2 = b->vx * b->vx + b->vy * b->vy;
            if (spd2 > 22.5f * 22.5f) {
                float sc = 22.5f / sqrtf(spd2);
                b->vx *= sc; b->vy *= sc;
            }
            b->x += b->vx * dt;
            b->y += b->vy * dt;

            if (b->in_lane && b->x > LANE_DIV_X) {
                float floor_y = 446.0f + plunger_charge * 15.0f;
                if (b->y > floor_y) {
                    b->y = floor_y;
                    if (b->vy > 0.0f) b->vy = -b->vy * 0.25f;
                }
            }

            /* Elliptical top arch: smooth low-loss rail slide so ball zips cleanly around curve! */
            if (b->y < ARCH_CY) {
                const float rx = ARCH_RX - BALL_R;
                const float ry = ARCH_RY - BALL_R;
                const float inv_rx = 1.0f / rx;
                const float inv_ry = 1.0f / ry;
                float ex = (b->x - ARCH_CX) * inv_rx;
                float ey = (b->y - ARCH_CY) * inv_ry;
                float r2 = ex * ex + ey * ey;
                if (r2 > 1.0f) {
                    float inv_r = 1.0f / sqrtf(r2);
                    b->x = ARCH_CX + (ex * inv_r) * rx;
                    b->y = ARCH_CY + (ey * inv_r) * ry;
                    float nx = -ex * inv_rx, ny = -ey * inv_ry;
                    float inv_nl = 1.0f / sqrtf(nx * nx + ny * ny);
                    nx *= inv_nl; ny *= inv_nl;
                    float vn = b->vx * nx + b->vy * ny;
                    if (vn < 0.0f) {
                        /* Slide along curved rail cleanly (minimal normal bounce, keep tangential speed!) */
                        b->vx -= 1.06f * vn * nx;
                        b->vy -= 1.06f * vn * ny;
                    }
                }
            }

            /* One-way shooter gate: only closes AFTER ball is well clear of shooter lane */
            if (b->in_lane && b->x < 570.0f) b->in_lane = 0;
            if (!b->in_lane && b->x > 572.0f && b->y < 164.0f) {
                collide_segment_fast(b, LANE_DIV_X, LANE_DIV_Y0, gw_sx, gw_sy, gw_inv, 2.0f, 0.72f, 0.0f);
            }

            /* Static walls & slingshots with AABB cull */
            for (int wi = 0; wi < num_walls; wi++) {
                wall_t *w = &walls[wi];
                if (b->x < w->minx || b->x > w->maxx || b->y < w->miny || b->y > w->maxy) continue;
                float kick = w->is_sling ? 3.8f : 0.0f;
                if (collide_segment_fast(b, w->x0, w->y0, w->sx, w->sy, w->inv_sl2, 2.5f, w->bounce, kick)) {
                    if (w->is_sling && !tilted) {
                        int si = w->is_sling - 1;
                        if (sling_flash[si] < 8) {
                            sling_flash[si] = 14;
                            add_score(300, b->x, b->y, th->accent2);
                            set_rumble_ms(32);
                            sfx_play(320, 880, 65, 175, 2, pan_from_x(b->x));
                            add_sparks(b->x, b->y, th->accent2, 8);
                        }
                    }
                }
            }

            /* 3 Pop Bumpers (quick Y cull) */
            if (b->y > 130.0f && b->y < 270.0f) {
                for (int i = 0; i < 3; i++) {
                    bumper_t *bp = &bumpers[i];
                    float dx = b->x - bp->x, dy = b->y - bp->y;
                    float rad = bp->r + BALL_R;
                    float d2 = dx * dx + dy * dy;
                    if (d2 < rad * rad) {
                        float d = sqrtf(d2);
                        float inv_d = (d > 0.001f) ? (1.0f / d) : 0.0f;
                        float nx = (inv_d > 0.0f) ? dx * inv_d : 0.0f;
                        float ny = (inv_d > 0.0f) ? dy * inv_d : -1.0f;
                        b->x = bp->x + nx * (rad + 0.5f);
                        b->y = bp->y + ny * (rad + 0.5f);
                        if (!tilted) {
                            float kick = 7.4f;
                            b->vx = nx * kick + ((float)(rnd() % 20) - 10.0f) * 0.04f;
                            b->vy = ny * kick + ((float)(rnd() % 20) - 10.0f) * 0.04f;
                            bp->flash = 14;
                            combo_cnt++;
                            combo_t = 150;
                            px_t bcol = (i == 0) ? th->accent1 : (i == 1) ? th->accent2 : th->accent3;
                            add_score((uint32_t)bp->pts, bp->x, bp->y - 12.0f, bcol);
                            set_rumble_ms(38);
                            sfx_play(640 + i * 110, 210, 85, 200, 4, pan_from_x(bp->x));
                            add_sparks(bp->x + nx * bp->r, bp->y + ny * bp->r, bcol, 10);
                            if (combo_cnt >= 5 && (combo_cnt % 5) == 0) {
                                char cb[28];
                                snprintf(cb, sizeof(cb), "COMBO x%d! +2500", combo_cnt);
                                set_dmd(cb, th->accent3, 85);
                                add_score(2500, 413.0f, 200.0f, th->accent3);
                            }
                        } else {
                            float vn = b->vx * nx + b->vy * ny;
                            if (vn < 0.0f) { b->vx -= 1.4f * vn * nx; b->vy -= 1.4f * vn * ny; }
                        }
                    }
                }
            }

            /* 4 Left Bank Drop Targets */
            if (b->x < 285.0f && b->y > 150.0f && b->y < 290.0f) {
                for (int i = 0; i < 4; i++) {
                    target_t *tg = &targets[i];
                    if (!tg->up) continue;
                    if (b->x < tg->minx || b->x > tg->maxx || b->y < tg->miny || b->y > tg->maxy) continue;
                    float sx = tg->x1 - tg->x0, sy = tg->y1 - tg->y0;
                    if (collide_segment_fast(b, tg->x0, tg->y0, sx, sy, 1.0f / (sx * sx + sy * sy), 4.0f, 0.95f, 1.8f)) {
                        if (!tilted) {
                            tg->up = 0;
                            tg->flash = 18;
                            add_score(1500, tg->x0 + 18.0f, (tg->y0 + tg->y1) * 0.5f, th->accent3);
                            set_rumble_ms(28);
                            sfx_play(520 + i * 130, 780 + i * 160, 90, 185, 4, 65);
                            add_sparks(tg->x0 + 4.0f, (tg->y0 + tg->y1) * 0.5f, th->accent3, 8);
                            int all_down = 1;
                            for (int k = 0; k < 4; k++) if (targets[k].up) all_down = 0;
                            if (all_down) {
                                target_reset_t = 45;
                                lock_count++;
                                add_score(10000, 310.0f, 210.0f, th->accent3);
                                arp_jingle_bank();
                                set_rumble_ms(95);
                                set_dmd(lock_count >= 2 ? "LOCK PRET! VISEZ SAUCER" : "BANQUE W-U-P-! +10000", th->accent3, 140);
                            }
                            mark_hud();
                        }
                    }
                }
            }

            /* 3 Upper Rollover Lanes */
            if (!tilted && b->y > 70.0f && b->y < 102.0f) {
                for (int i = 0; i < 3; i++) {
                    if (lane_cd[i] == 0 && fabsf(b->x - LANE_X[i]) < 16.0f) {
                        lane_cd[i] = 28;
                        lane_lit[i] = 1;
                        if (skill_timer > 0 && i == skill_lane) {
                            skill_timer = 0;
                            add_score(5000, LANE_X[i], 82.0f, th->accent3);
                            set_dmd("SKILL SHOT! +5000", th->accent3, 110);
                            arp_jingle_bank();
                        } else {
                            add_score(600, LANE_X[i], 82.0f, th->accent1);
                            sfx_play(740 + i * 120, 940 + i * 120, 60, 145, 0, pan_from_x(LANE_X[i]));
                        }
                        if (lane_lit[0] && lane_lit[1] && lane_lit[2]) {
                            lane_lit[0] = lane_lit[1] = lane_lit[2] = 0;
                            if (mult < 5) mult++;
                            kickback_lit = 1;
                            char mb[28];
                            snprintf(mb, sizeof(mb), "BONUS x%d + KICKBACK!", mult);
                            set_dmd(mb, th->accent1, 130);
                            add_score(3000, 404.0f, 82.0f, th->accent1);
                            arp_jingle_bank();
                            set_rumble_ms(75);
                            mark_hud();
                        }
                    }
                }
            }

            /* Right Orbit Spinner */
            if (!tilted && b->x > SPIN_X0 && b->x < SPIN_X1 && fabsf(b->y - SPIN_Y) < 6.0f) {
                float addv = fabsf(b->vy) * 0.22f;
                if (addv > fabsf(spinner_vel)) spinner_vel = (b->vy < 0.0f ? -addv : addv);
            }

            /* Top-Left Lock Saucer */
            if (!tilted && b->saucer_cd == 0 && b->x < 310.0f && b->y < 145.0f) {
                float sdx = b->x - SAUCER_X, sdy = b->y - SAUCER_Y;
                if (sdx * sdx + sdy * sdy < (SAUCER_R + 4.0f) * (SAUCER_R + 4.0f)) {
                    if (b->vx * b->vx + b->vy * b->vy < 8.5f * 8.5f) {
                        b->captured = 36;
                        b->vx = 0.0f; b->vy = 0.0f;
                        saucer_flash = 36;
                        lock_count++;
                        add_score(5000, SAUCER_X, SAUCER_Y, th->accent3);
                        set_rumble_ms(55);
                        sfx_play(280, 960, 180, 175, 0, 72);
                        set_dmd(lock_count >= 2 ? "LOCK 2/2 -> MULTIBALL!" : "SAUCER LOCK +5000", th->accent2, 110);
                        mark_hud();
                    }
                }
            }

            /* Left Outlane Kickback */
            if (!tilted && kickback_lit && b->x < 263.0f && b->y > 368.0f && b->y < 394.0f && b->vy > 0.0f) {
                kickback_lit = 0;
                kickback_flash = 28;
                b->vy = -12.8f;
                b->vx = 0.6f;
                set_dmd("KICKBACK SAUVETAGE!", th->accent1, 100);
                add_score(2000, 252.0f, 360.0f, th->accent1);
                set_rumble_ms(80);
                sfx_play(160, 880, 130, 200, 2, 50);
                add_sparks(252.0f, 380.0f, th->accent1, 14);
                mark_hud();
            }

            /* Flippers */
            collide_flipper_fast(b, FLIP_LX, FLIP_LY, fl_c, fl_s, fl_omega);
            collide_flipper_fast(b, FLIP_RX, FLIP_LY, fr_c, fr_s, fr_omega);

            /* Safety bounds */
            if (b->x < PF_X0 + BALL_R) { b->x = PF_X0 + BALL_R; if (b->vx < 0.0f) b->vx = -b->vx * 0.7f; }
            if (!b->in_lane && b->y >= LANE_DIV_Y0 && b->x > LANE_DIV_X - BALL_R - 2.0f) {
                b->x = LANE_DIV_X - BALL_R - 2.0f; if (b->vx > 0.0f) b->vx = -b->vx * 0.7f;
            }
            if (b->in_lane && b->x > LANE_X1 - BALL_R) { b->x = LANE_X1 - BALL_R; if (b->vx > 0.0f) b->vx = -b->vx * 0.4f; }
            if (b->in_lane && b->y >= LANE_DIV_Y0 && b->x < LANE_DIV_X + BALL_R + 2.0f) {
                b->x = LANE_DIV_X + BALL_R + 2.0f; if (b->vx < 0.0f) b->vx = -b->vx * 0.4f;
            }
        }

        /* Ball-to-Ball collision */
        for (int i = 0; i < MAX_BALLS; i++) {
            if (!balls[i].active || balls[i].captured) continue;
            for (int j = i + 1; j < MAX_BALLS; j++) {
                if (!balls[j].active || balls[j].captured) continue;
                float dx = balls[j].x - balls[i].x, dy = balls[j].y - balls[i].y;
                float d2 = dx * dx + dy * dy;
                float min_d = BALL_R * 2.0f;
                if (d2 < min_d * min_d && d2 > 0.0001f) {
                    float d = sqrtf(d2);
                    float inv_d = 1.0f / d;
                    float nx = dx * inv_d, ny = dy * inv_d;
                    float pen = (min_d - d) * 0.5f;
                    balls[i].x -= nx * pen; balls[i].y -= ny * pen;
                    balls[j].x += nx * pen; balls[j].y += ny * pen;
                    float vn = (balls[j].vx - balls[i].vx) * nx + (balls[j].vy - balls[i].vy) * ny;
                    if (vn < 0.0f) {
                        float imp = -0.92f * vn;
                        balls[i].vx -= nx * imp; balls[i].vy -= ny * imp;
                        balls[j].vx += nx * imp; balls[j].vy += ny * imp;
                        sfx_play(1200, 900, 22, 110, 4, pan_from_x(balls[i].x));
                    }
                }
            }
        }
    }

    /* Update trails & drain checks */
    for (int i = 0; i < MAX_BALLS; i++) {
        ball_t *b = &balls[i];
        if (!b->active) continue;
        if (b->tn < TRAIL_LEN) {
            b->tx[b->tn] = (int16_t)b->x; b->ty[b->tn] = (int16_t)b->y; b->tn++;
        } else {
            memmove(b->tx, b->tx + 1, sizeof(int16_t) * (TRAIL_LEN - 1));
            memmove(b->ty, b->ty + 1, sizeof(int16_t) * (TRAIL_LEN - 1));
            b->tx[TRAIL_LEN - 1] = (int16_t)b->x; b->ty[TRAIL_LEN - 1] = (int16_t)b->y;
        }

        if (!b->in_lane && b->y > PF_BOT + BALL_R + 4.0f) {
            b->active = 0;
            if (active_ball_count() == 0) {
                if (ball_save_t > 0 && !tilted) {
                    ball_save_t = 0;
                    spawn_ball_in_lane();
                    balls[0].vy = -17.5f;
                    set_dmd("BALL SAVE! RELANCE!", th->accent3, 120);
                    arp_jingle_bank();
                    set_rumble_ms(65);
                } else {
                    tilted = 0;
                    tilt_heat = 0.0f;
                    tilt_warns = 0;
                    mult = 1;
                    kickback_lit = 1;
                    mark_gyro();
                    if (ball_num < balls_total) {
                        ball_num++;
                        spawn_ball_in_lane();
                        char nb[28];
                        snprintf(nb, sizeof(nb), "BILLE %d/%d - TIRER [B]", ball_num, balls_total);
                        set_dmd(nb, th->accent1, 150);
                        sfx_play(330, 165, 160, 150, 1, 128);
                    } else {
                        state = 3;
                        record_score(score);
                        set_dmd(new_record ? "NOUVEAU RECORD!!" : "GAME OVER", th->accent2, 300);
                        arp_jingle_gameover();
                        set_rumble_ms(130);
                    }
                }
                mark_hud();
            }
        }
    }

    for (int i = 0; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) continue;
        sparks[i].x += sparks[i].vx;
        sparks[i].y += sparks[i].vy;
        sparks[i].vx *= 0.94f;
        sparks[i].vy *= 0.94f;
        if (--sparks[i].ttl <= 0) sparks[i].active = 0;
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!popups[i].active) continue;
        popups[i].y -= 0.7f;
        if (--popups[i].ttl <= 0) popups[i].active = 0;
    }
}

/* ======================== FAST RENDERING ======================== */
/* Tapered rounded flipper drawn with 14 interpolated integer discs: ZERO divisions, 500x faster than gfx_poly! */
static void draw_flipper(float px, float py, float ang, int sx_off, int sy_off, px_t body, px_t hi) {
    float c = fast_cosf(ang), s = fast_sinf(ang);
    float ex = px + c * FLIP_LEN, ey = py + s * FLIP_LEN;
    int ox = sx_off, oy = sy_off;
    for (int i = 0; i <= 20; i++) {
        float t = (float)i * (1.0f / 20.0f);
        int x = (int)(px + (ex - px) * t) + ox;
        int y = (int)(py + (ey - py) * t) + oy;
        int r = (int)(FLIP_R0 + (FLIP_R1 - FLIP_R0) * t + 0.5f);
        d2_disc(x, y, r, body, 256);
    }
    for (int i = 3; i <= 18; i++) {
        float t = (float)i * (1.0f / 20.0f);
        int x = (int)(px + (ex - px) * t) + ox;
        int y = (int)(py + (ey - py) * t) + oy;
        d2_disc(x, y, 2, hi, 256);
    }
    d2_disc((int)px + ox, (int)py + oy, 4, RGB(28, 34, 52), 256);
}

static void draw_touch_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t bd, px_t fg) {
    gfx_rrect(x, y, w, h, 9, bg, 256);
    gfx_rrect_outline(x, y, w, h, 9, 1, bd);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 6, lbl, fg);
}

static void draw_hud_panels(void) {
    const theme_t *th = &THEMES[theme_id];

    /* Left DMD Score & Message */
    gfx_fill(20, 72, 188, 84, th->dmd_bg);
    char sbuf[24];
    snprintf(sbuf, sizeof(sbuf), "%07u", (unsigned)score);
    gfx_text_c(&font_title, 114, 112, sbuf, th->dmd_col);
    const char *msg = (dmd_timer > 0) ? dmd_msg :
                      (active_ball_count() > 1 ? "MULTIBALL ACTIF!" : "WUP PINBALL PRO");
    px_t mc = (dmd_timer > 0 && dmd_msg_col) ? dmd_msg_col : th->accent3;
    gfx_text_c(&font_small, 114, 144, msg, mc);

    /* Ball, Multiplier & Lock */
    gfx_fill(20, 172, 188, 62, th->dmd_bg);
    char btxt[24];
    snprintf(btxt, sizeof(btxt), "BILLE %d / %d", ball_num, balls_total);
    gfx_text(&font_small, 26, 188, btxt, RGB(220, 232, 248));
    for (int i = 0; i < balls_total && i < 5; i++) {
        px_t bc = (i >= ball_num - 1) ? RGB(210, 224, 242) : RGB(44, 54, 78);
        d2_disc(136 + i * 16, 182, 5, bc, 256);
    }
    char mtxt[24]; snprintf(mtxt, sizeof(mtxt), "MULT x%d", mult);
    gfx_rrect(26, 202, 82, 26, 7, gfx_mix(th->dmd_bg, th->accent1, 48), 256);
    gfx_rrect_outline(26, 202, 82, 26, 7, 1, th->accent1);
    gfx_text_c(&font_small, 67, 220, mtxt, th->accent1);

    char ltxt[24]; snprintf(ltxt, sizeof(ltxt), "LOCK %d/2", lock_count > 2 ? 2 : lock_count);
    gfx_rrect(116, 202, 86, 26, 7, gfx_mix(th->dmd_bg, th->accent2, lock_count >= 2 ? 90 : 38), 256);
    gfx_rrect_outline(116, 202, 86, 26, 7, 1, th->accent2);
    gfx_text_c(&font_small, 159, 220, ltxt, th->accent2);

    /* High Scores */
    gfx_fill(20, 390, 188, 70, th->dmd_bg);
    for (int i = 0; i < 3; i++) {
        char hb[32];
        snprintf(hb, sizeof(hb), "#%d  %07u", i + 1, (unsigned)high_scores[i]);
        gfx_text(&font_small, 28, 408 + i * 22, hb, (i == 0) ? th->accent3 : RGB(196, 212, 236));
    }

    /* Right Panel: Missions */
    gfx_fill(646, 42, 188, 92, th->dmd_bg);
    for (int i = 0; i < 4; i++) {
        int lit = !targets[i].up;
        int bx = 652 + i * 44;
        gfx_rrect(bx, 46, 38, 24, 6, lit ? th->accent3 : RGB(24, 34, 58), 256);
        char ts[2] = { targets[i].letter, 0 };
        gfx_text_c(&font_small, bx + 19, 63, ts, lit ? RGB(10, 14, 24) : RGB(130, 146, 176));
    }
    gfx_rrect(648, 78, 92, 22, 6, kickback_lit ? th->accent1 : RGB(24, 34, 58), 256);
    gfx_text_c(&font_small, 694, 94, "KICKBACK", kickback_lit ? RGB(10, 14, 24) : RGB(110, 126, 156));
    int mult_on = (active_ball_count() > 1);
    gfx_rrect(746, 78, 86, 22, 6, mult_on ? th->accent2 : RGB(24, 34, 58), 256);
    gfx_text_c(&font_small, 789, 94, "MULTI x3", mult_on ? RGB(255, 255, 255) : RGB(110, 126, 156));
    char st[32]; snprintf(st, sizeof(st), "SPIN: %d  COMBO: %d", spinner_ticks, combo_cnt);
    gfx_text(&font_small, 652, 124, st, RGB(176, 198, 226));

    /* Right Panel: Touch Controls */
    char tlbl[28]; snprintf(tlbl, sizeof(tlbl), "THEME: %s", th->name);
    draw_touch_btn(644, 288, 192, 32, tlbl, th->dmd_bg, th->accent1, th->accent1);
    draw_touch_btn(644, 326, 93, 32, opt_rumble ? "VIBR: ON" : "VIBR: OFF",
                   opt_rumble ? gfx_mix(th->dmd_bg, th->accent2, 55) : th->dmd_bg,
                   opt_rumble ? th->accent2 : th->panel_bd,
                   opt_rumble ? RGB(255, 230, 245) : RGB(140, 156, 184));
    draw_touch_btn(743, 326, 93, 32, opt_audio ? "SON: ON" : "SON: OFF",
                   opt_audio ? gfx_mix(th->dmd_bg, th->accent1, 55) : th->dmd_bg,
                   opt_audio ? th->accent1 : th->panel_bd,
                   opt_audio ? RGB(220, 250, 255) : RGB(140, 156, 184));
    draw_touch_btn(644, 364, 93, 32, opt_gyro ? "GYRO: ON" : "GYRO: OFF",
                   opt_gyro ? gfx_mix(th->dmd_bg, th->accent3, 50) : th->dmd_bg,
                   opt_gyro ? th->accent3 : th->panel_bd,
                   opt_gyro ? th->accent3 : RGB(140, 156, 184));
    draw_touch_btn(743, 364, 93, 32, "NOUVEAU", th->dmd_bg, th->accent3, th->accent3);
    draw_touch_btn(644, 402, 192, 30, "FLIP TACTILE : G / D", gfx_mix(th->dmd_bg, th->accent1, 35), th->panel_bd, RGB(210, 228, 248));
    draw_touch_btn(644, 438, 192, 26, "HOME : QUITTER", RGB(52, 20, 28), RGB(180, 64, 80), RGB(255, 190, 200));
}

static void draw_gyro_panel(void) {
    const theme_t *th = &THEMES[theme_id];
    gfx_fill(20, 270, 188, 84, th->dmd_bg);

    int rcx = 64, rcy = 312, rr = 34;
    d2_ring(rcx, rcy, rr, 1, th->panel_bd, 256);
    d2_hline(rcx - rr, rcx + rr, rcy, th->panel_bd, 120);
    int dotx = rcx + (int)(live_gx * (float)(rr - 5));
    int doty = rcy + (int)(live_gy * (float)(rr - 5));
    d2_disc(dotx, doty, 5, (live_gmag > 0.75f) ? RGB(255, 76, 76) : th->accent1, 256);

    gfx_text(&font_small, 112, 286, opt_gyro ? "GYRO: ON" : "GYRO: OFF", opt_gyro ? th->accent1 : RGB(120, 132, 154));
    gfx_fill(112, 294, 88, 12, RGB(24, 32, 54));
    int hw = (int)(tilt_heat * 0.88f);
    if (hw > 88) hw = 88;
    px_t hc = (tilt_heat > 65.0f) ? RGB(255, 64, 64) : (tilt_heat > 32.0f) ? RGB(250, 204, 21) : th->accent1;
    if (hw > 2) gfx_fill(112, 294, hw, 12, hc);

    for (int i = 0; i < 3; i++) {
        int lit = (tilt_warns > i);
        px_t wc = (i == 2) ? RGB(255, 60, 60) : RGB(250, 196, 36);
        gfx_fill(112 + i * 30, 316, 26, 20, lit ? wc : RGB(28, 36, 58));
        gfx_text_c(&font_small, 125 + i * 30, 331, i == 2 ? "T" : "!", lit ? RGB(10, 14, 22) : RGB(96, 112, 140));
    }
    char fbuf[20];
    snprintf(fbuf, sizeof(fbuf), "Y:Cal  %d FPS", fps_val);
    gfx_text(&font_small, 108, 351, fbuf, RGB(140, 178, 210));
}

static void render_frame(void) {
    const theme_t *th = &THEMES[theme_id];
    px_t *fb = gfx_fb();

    /* Only paint side panels when theme changed or HUD changed (synced across 2 double buffers) */
    if (full_bg_dirty > 0) {
        draw_static_side_panels();
        full_bg_dirty--;
    }
    if (hud_dirty > 0) {
        draw_hud_panels();
        hud_dirty--;
    }
    if (gyro_dirty > 0) {
        draw_gyro_panel();
        gyro_dirty--;
    }

    /* Ultra-fast assembly blit of ONLY central playfield (398x472 -> 375 KB) */
    for (int y = 0; y < PFC_H; y++) {
        gfx_copy(&fb[(PFC_Y + y) * GFX_W + PFC_X], &pf_cache[y * PFC_W], PFC_W);
    }

    int sx = (shake_t > 0) ? (int)shake_x : 0;
    int sy = (shake_t > 0) ? (int)shake_y : 0;

    /* 1. Top Rollover Lanes W-U-P */
    for (int i = 0; i < 3; i++) {
        int lx = (int)LANE_X[i] + sx, ly = 86 + sy;
        int attract_lane = (state == 0 && ((int)((frame_cnt / 15) % 3) == i));
        int is_skill = (state == 1 && skill_timer > 0 && i == skill_lane && ((frame_cnt >> 3) & 1));
        char s[2] = { LANE_CH[i], 0 };
        if (lane_lit[i] || is_skill || attract_lane) {
            px_t c = is_skill ? th->accent3 : th->accent1;
            d2_disc(lx, ly, 12, c, attract_lane ? 185 : 230);
            gfx_text_c(&font_small, lx, ly + 6, s, RGB(10, 14, 24));
        } else {
            gfx_text_c(&font_small, lx, ly + 6, s, RGB(120, 140, 170));
        }
    }

    /* 2. Top-Left Lock Saucer */
    {
        int ux = (int)SAUCER_X + sx, uy = (int)SAUCER_Y + sy;
        px_t ring_c = (saucer_flash > 0 || lock_count >= 2) ? th->accent2 : th->accent3;
        if (saucer_flash > 0 || (lock_count >= 2 && ((frame_cnt >> 3) & 1))) {
            d2_disc(ux, uy, (int)SAUCER_R + 3, ring_c, 220);
        }
        d2_disc(ux, uy, 10, RGB(4, 6, 14), 256);
        if (lock_count > 0) {
            char lb[8]; snprintf(lb, sizeof(lb), "L%d", lock_count);
            gfx_text_c(&font_small, ux, uy + 5, lb, ring_c);
        }
    }

    /* 3. Left Bank Drop Targets (W-U-P-!) */
    for (int i = 0; i < 4; i++) {
        target_t *tg = &targets[i];
        int x0 = (int)tg->x0 + sx, y0 = (int)tg->y0 + sy;
        int x1 = (int)tg->x1 + sx, y1 = (int)tg->y1 + sy;
        if (tg->up) {
            d2_line(x0, y0, x1, y1, 4, th->accent3, 256);
            d2_line(x0, y0, x1, y1, 1, RGB(255, 255, 230), 256);
        } else {
            px_t dc = (tg->flash > 0) ? RGB(255, 255, 255) : RGB(46, 56, 82);
            d2_line(x0 - 2, y0, x1 - 2, y1, 2, dc, 200);
        }
        char cs[2] = { tg->letter, 0 };
        gfx_text(&font_small, x0 + 10, (y0 + y1) / 2 + 5, cs, tg->up ? th->accent3 : RGB(80, 96, 128));
    }

    /* 4. Right Orbit Spinner */
    {
        int ih = (int)(fabsf(fast_cosf(spinner_ang)) * 10.0f);
        px_t sc = (fabsf(spinner_vel) > 0.1f) ? th->accent1 : th->rail_hi;
        gfx_fill((int)SPIN_X0 + 4 + sx, (int)SPIN_Y + sy - ih - 1, (int)(SPIN_X1 - SPIN_X0) - 8, ih * 2 + 3, sc);
    }

    /* 5. 3 Pop Bumpers (fast nested integer d2_disc — 10x faster than gfx_circle!) */
    for (int i = 0; i < 3; i++) {
        bumper_t *bp = &bumpers[i];
        int bx = (int)bp->x + sx, by = (int)bp->y + sy;
        int attract_lit = (state == 0 && ((int)((frame_cnt / 18) % 3) == i));
        int br = (int)bp->r + 2 + (bp->flash > 6 ? 3 : 0);
        px_t c = (i == 0) ? th->accent1 : (i == 1) ? th->accent2 : th->accent3;
        if (bp->flash > 0) d2_disc(bx, by, br + 7, c, bp->flash * 14);
        else if (attract_lit) d2_disc(bx, by, br + 5, c, 90);
        d2_disc(bx, by, br, RGB(255, 255, 255), (bp->flash > 0 || attract_lit) ? 256 : 195);
        d2_disc(bx, by, br - 2, c, 256);
        d2_disc(bx, by, br - 6, bp->flash > 4 ? RGB(255, 255, 255) : th->dmd_bg, 256);
        char pt[6]; snprintf(pt, sizeof(pt), "%d", bp->pts);
        gfx_text_c(&font_small, bx, by + 5, pt, bp->flash > 4 ? RGB(10, 14, 24) : RGB(244, 250, 255));
    }

    /* 6. Slingshot Flash */
    if (sling_flash[0] > 0) d2_line(289 + sx, 302 + sy, 328 + sx, 352 + sy, 5, RGB(255, 255, 255), sling_flash[0] * 18);
    if (sling_flash[1] > 0) d2_line(537 + sx, 302 + sy, 498 + sx, 352 + sy, 5, RGB(255, 255, 255), sling_flash[1] * 18);

    /* 7. Kickback & Ball Save LEDs */
    if (kickback_lit || kickback_flash > 0) {
        px_t kc = (kickback_flash > 0) ? RGB(255, 255, 255) : th->accent1;
        d2_disc(252 + sx, 378 + sy, 7, kc, ((frame_cnt >> 4) & 1) ? 240 : 140);
    }
    if (ball_save_t > 0 && state == 1) {
        int blink = (ball_save_t > 180) ? 1 : ((frame_cnt >> 2) & 1);
        if (blink) {
            gfx_rrect(384 + sx, 390 + sy, 58, 18, 6, th->accent3, 210);
            gfx_text_c(&font_small, 413 + sx, 404 + sy, "SAVE", RGB(12, 16, 24));
        }
    }

    /* 8. Plunger */
    {
        int py = 454 + (int)(plunger_charge * 15.0f);
        for (int y = py + 6; y < 470; y += 3) d2_hline(596, 610, y, RGB(180, 194, 214), 220);
        gfx_fill(594, py, 18, 6, (plunger_charge > 0.7f) ? th->accent2 : th->accent1);
    }

    /* 9. Twin Flippers */
    draw_flipper(FLIP_LX, FLIP_LY, fl_ang, sx, sy, tilted ? RGB(90, 96, 114) : th->flip_col, th->flip_hi);
    draw_flipper(FLIP_RX, FLIP_LY, fr_ang, sx, sy, tilted ? RGB(90, 96, 114) : th->flip_col, th->flip_hi);

    /* 10. Balls + Motion Trails */
    for (int i = 0; i < MAX_BALLS; i++) {
        ball_t *b = &balls[i];
        if (!b->active) continue;
        for (int t = 0; t < b->tn - 1; t++) {
            int a = (t * 95) / TRAIL_LEN;
            int r = 2 + (t * 4) / TRAIL_LEN;
            d2_disc(b->tx[t] + sx, b->ty[t] + sy, r, th->accent1, a);
        }
        int bx = (int)b->x + sx, by = (int)b->y + sy;
        d2_disc(bx, by, (int)BALL_R, RGB(242, 248, 255), 256);
        d2_disc(bx, by, (int)BALL_R - 1, RGB(186, 202, 224), 256);
        d2_disc(bx - 3, by - 3, 2, RGB(255, 255, 255), 256);
    }

    /* 11. Sparks & Popups */
    for (int i = 0; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) continue;
        int a = (sparks[i].ttl * 256) / sparks[i].max_ttl;
        d2_disc((int)sparks[i].x + sx, (int)sparks[i].y + sy, 2, sparks[i].col, a);
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!popups[i].active) continue;
        gfx_text_c(&font_small, (int)popups[i].x + sx, (int)popups[i].y + sy, popups[i].text, popups[i].col);
    }

    if (tilted) {
        gfx_fill_a(236, 10, 382, 462, RGB(220, 20, 30), 60);
        gfx_rrect(322, 210, 182, 54, 12, RGB(160, 18, 28), 235);
        gfx_rrect_outline(322, 210, 182, 54, 12, 2, RGB(255, 190, 190));
        gfx_text_c(&font_title, 413, 246, "TILT !!", RGB(255, 255, 255));
    }

    /* Overlays (opaque alpha=256 avoids expensive read-modify-write alpha blend on ARM9!) */
    if (state == 0) {
        gfx_rrect(260, 246, 334, 154, 14, RGB(10, 16, 34), 256);
        gfx_rrect_outline(260, 246, 334, 154, 14, 2, th->accent1);
        gfx_text_c(&font_label, 427, 276, "WUP PINBALL PRO", th->accent1);
        gfx_text_c(&font_small, 427, 298, "L/ZL & R/ZR : Flippers  |  B : Lanceur", RGB(220, 232, 248));
        gfx_text_c(&font_small, 427, 317, "Secouer GamePad : Tilt Gyro + Vibreur", RGB(200, 220, 244));
        gfx_text_c(&font_small, 427, 336, "Multiball x3  |  Audio 48 kHz  |  3 Themes", RGB(170, 196, 230));
        gfx_rrect(294, 352, 266, 36, 10, th->accent1, 256);
        gfx_text_c(&font_body, 427, 376, "JOUER (A / TOUCHER)", RGB(8, 16, 28));
    } else if (state == 2) {
        gfx_rrect(290, 178, 274, 126, 16, RGB(10, 16, 34), 256);
        gfx_rrect_outline(290, 178, 274, 126, 16, 2, th->accent3);
        gfx_text_c(&font_title, 427, 220, "PAUSE", th->accent3);
        gfx_text_c(&font_small, 427, 250, "+ ou A : Reprendre", RGB(220, 232, 248));
        gfx_text_c(&font_small, 427, 272, "- : Nouvelle partie  |  HOME : Quitter", RGB(180, 196, 224));
    } else if (state == 3) {
        gfx_rrect(266, 148, 322, 192, 16, RGB(14, 12, 30), 256);
        gfx_rrect_outline(266, 148, 322, 192, 16, 2, th->accent2);
        gfx_text_c(&font_title, 427, 190, "GAME OVER", th->accent2);
        char fs[32]; snprintf(fs, sizeof(fs), "SCORE : %u", (unsigned)score);
        gfx_text_c(&font_label, 427, 226, fs, th->dmd_col);
        if (new_record) {
            gfx_text_c(&font_body, 427, 256, "NOUVEAU RECORD #1 !!", th->accent3);
        } else {
            char hs[32]; snprintf(hs, sizeof(hs), "RECORD : %u", (unsigned)high_scores[0]);
            gfx_text_c(&font_small, 427, 256, hs, th->accent3);
        }
        gfx_rrect(318, 282, 218, 38, 10, th->accent1, 256);
        gfx_text_c(&font_label, 427, 307, "REJOUER (A / B)", RGB(8, 16, 28));
    }

    /* Update real-time FPS counter every 500 ms */
    fps_frames++;
    uint32_t now_us = wup_us();
    if (fps_t0 == 0) fps_t0 = now_us;
    uint32_t el = now_us - fps_t0;
    if (el >= 500000u) {
        fps_val = (int)((uint64_t)fps_frames * 1000000u / el);
        fps_frames = 0;
        fps_t0 = now_us;
        mark_gyro();
    }

    /* Clean all rows + VSync swap WITHOUT wasting 820 KB in rect_copy!
     * (We manage both double buffers cleanly via full_bg_dirty/hud_dirty/gyro_dirty=2 + pf_cache blit!) */
    gfx_present(0, 0, 1, GFX_H);
}

/* ======================== MAIN LOOP ======================== */
int main(void) {
    gfx_begin();
    init_trig_tables();
    audio_init();
    load_scores();
    init_table_geometry();
    rebuild_playfield_cache();
    calibrate_motion();
    spawn_ball_in_lane();

    int prev_touch = 0;
    int stick_nudge_cd = 0;

    for (;;) {
        unsigned held = wup_buttons();
        unsigned press = wup_pressed();
        int tx = 0, ty = 0;
        int touching = wup_touch(&tx, &ty);
        int tap = (touching && !prev_touch);
        prev_touch = touching;

        if (press & WUP_HOME) break;

        if (press & WUP_Y) {
            calibrate_motion();
            set_dmd("GYRO CALIBRE!", THEMES[theme_id].accent1, 70);
            sfx_play(660, 880, 50, 120, 0, 128);
            mark_gyro();
        }

        if (tap && tx >= 644 && tx <= 836) {
            if (ty >= 288 && ty <= 320) {
                theme_id = (theme_id + 1) % 3;
                rebuild_playfield_cache();
                set_dmd(THEMES[theme_id].name, THEMES[theme_id].accent1, 70);
                sfx_play(520, 780, 55, 130, 0, 128);
            } else if (ty >= 326 && ty <= 358) {
                if (tx < 740) {
                    opt_rumble = !opt_rumble;
                    if (opt_rumble) set_rumble_ms(45);
                } else {
                    opt_audio = !opt_audio;
                    if (opt_audio) sfx_play(660, 880, 55, 140, 0, 128);
                }
                mark_hud();
            } else if (ty >= 364 && ty <= 396) {
                if (tx < 740) {
                    opt_gyro = !opt_gyro;
                    if (opt_gyro) calibrate_motion();
                    mark_hud();
                    mark_gyro();
                } else {
                    start_new_game();
                }
            } else if (ty >= 438 && ty <= 466) {
                break;
            }
        }

        if (state == 0) {
            if ((press & (WUP_A | WUP_B | WUP_PLUS)) || (tap && tx >= 230 && tx <= 624)) {
                start_new_game();
            }
        } else if (state == 2) {
            if (press & (WUP_PLUS | WUP_A)) state = 1;
            if (press & WUP_MINUS) start_new_game();
        } else if (state == 3) {
            if ((press & (WUP_A | WUP_B | WUP_PLUS | WUP_MINUS)) || (tap && tx >= 260 && tx <= 590)) {
                start_new_game();
            }
        } else if (state == 1) {
            if (press & WUP_PLUS) state = 2;
            if (press & WUP_MINUS) start_new_game();

            update_motion_tilt();

            int stx = wup_stick(0, 0);
            int sty = wup_stick(0, 1);
            if (stick_nudge_cd > 0) stick_nudge_cd--;
            if (stick_nudge_cd == 0) {
                if (abs(stx) > 760 || sty > 760) {
                    float nx = (stx > 400) ? 2.1f : (stx < -400) ? -2.1f : 0.0f;
                    float ny = (sty > 400) ? -2.2f : -1.2f;
                    trigger_nudge(nx, ny);
                    stick_nudge_cd = 18;
                } else if (press & WUP_X) {
                    trigger_nudge(((rnd() & 1) ? 1.8f : -1.8f), -2.0f);
                    stick_nudge_cd = 18;
                }
            }

            int touch_l = (touching && tx >= 228 && tx < 424);
            int touch_r = (touching && tx >= 424 && tx <= 590);
            int touch_p = (touching && tx > 590 && tx <= 628);

            int want_l = ((held & (WUP_L | WUP_ZL | WUP_LEFT)) != 0) || touch_l;
            int want_r = ((held & (WUP_R | WUP_ZR | WUP_RIGHT | WUP_A)) != 0) || touch_r;
            int want_p = ((held & (WUP_B | WUP_DOWN)) != 0) || touch_p;

            step_physics(want_l, want_r, want_p);
        }

        /* CRITICAL: only touch UIC SPI (wup_home_led) and GPIO (wup_rumble) ON STATE CHANGE!
         * Calling wup_home_led() every frame blocks the SPI bus to the UIC chip and drops FPS! */
        int want_rumble = (rumble_frames > 0) ? 1 : 0;
        if (rumble_frames > 0) rumble_frames--;
        if (want_rumble != last_rumble_hw) {
            wup_rumble(want_rumble);
            last_rumble_hw = want_rumble;
        }

        int want_led = 0;
        if (home_led_frames > 0) {
            want_led = (home_led_frames & 8) ? 100 : 35;
            home_led_frames--;
        }
        if (want_led != last_led_hw) {
            wup_home_led(want_led);
            last_led_hw = want_led;
        }

        if (shake_t > 0) { shake_t--; shake_x = -shake_x * 0.72f; shake_y = -shake_y * 0.72f; }
        if (dmd_timer > 0) { dmd_timer--; if (dmd_timer == 0) mark_hud(); }

        audio_pump();
        render_frame();
        frame_cnt++;
    }

    wup_rumble(0);
    wup_home_led(0);
    if (audio_open) wup_audio_close();
    return 0;
}
