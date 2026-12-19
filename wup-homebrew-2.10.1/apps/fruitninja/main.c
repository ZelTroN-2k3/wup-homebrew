/* Fruit Ninja pour Wii U GamePad (854x480 RGB565).
 * Tranchage tactile fluide au stylet/doigt avec trainee katana, 6 fruits + fruit d'or + bombes,
 * eclaboussures de jus, combos, mode Classique (3 vies) & Zen (60s),
 * ralenti Bullet Time par secousse gyroscope (ou L/R), vibrations et record persistant. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "wup.h"
#include "../common/sfx.h"
#include "../common/draw2d.h"

WUP_APP("Fruit Ninja");

#define MAX_FRUITS  18
#define MAX_HALVES  28
#define MAX_PARTS   96
#define MAX_SPLATS  24
#define MAX_TRAIL   14
#define MAX_POPUPS  12

enum {
    FT_WATERMELON = 0,
    FT_ORANGE,
    FT_APPLE,
    FT_LEMON,
    FT_KIWI,
    FT_PLUM,
    FT_GOLD,
    FT_BOMB
};

typedef struct {
    int active, type;
    float x, y, vx, vy, r;
    int entered; /* reached visible screen */
} fruit_t;

typedef struct {
    int active, type, side;
    float x, y, vx, vy, r;
    int ttl;
} half_t;

typedef struct {
    int active;
    float x, y, vx, vy;
    px_t col;
    int r, ttl;
} part_t;

typedef struct {
    int active;
    int x, y, r, ttl;
    px_t col;
} splat_t;

typedef struct {
    int x, y, ttl;
} trail_t;

typedef struct {
    int active;
    float x, y;
    char text[24];
    px_t col;
    int ttl;
} popup_t;

static fruit_t fruits[MAX_FRUITS];
static half_t  halves[MAX_HALVES];
static part_t  parts[MAX_PARTS];
static splat_t splats[MAX_SPLATS];
static trail_t trail[MAX_TRAIL];
static popup_t popups[MAX_POPUPS];
static int trail_n = 0;

static int state = 0;      /* 0 title, 1 playing, 2 gameover */
static int mode = 0;       /* 0 Classic (3 lives), 1 Zen (60s) */
static int score = 0, best[2] = { 0, 0 };
static int lives = 3;
static int zen_ms = 60000;
static int spawn_cd = 30;
static int wave_count = 0;
static int rumble_t = 0;
static int bomb_flash = 0;
static int focus_charge = 100; /* 0..100 */
static int slowmo_t = 0;       /* ticks remaining */
static int combo_cnt = 0, combo_timer = 0, combo_x = 427, combo_y = 240;
static int stick_cx = 427, stick_cy = 240, stick_active = 0;
static uint32_t rng_s = 0x51A7F31Du;

static uint32_t rnd(void) {
    rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5;
    return rng_s;
}
static float rndf(float a, float b) {
    return a + (b - a) * ((float)(rnd() & 0xFFFFu) / 65535.0f);
}

static void load_best(void) {
    best[0] = best[1] = 0;
    if (!wup_fs_ok()) return;
    int b[2] = { 0, 0 };
    if (fs_read("/save/fruit_ninja/best.dat", 0, b, sizeof b) == (int)sizeof b) {
        if (b[0] > 0) best[0] = b[0];
        if (b[1] > 0) best[1] = b[1];
    }
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/fruit_ninja");
    fs_write("/save/fruit_ninja/best.dat", best, sizeof best);
}

static px_t fruit_outer(int t) {
    switch (t) {
        case FT_WATERMELON: return RGB(34, 148, 56);
        case FT_ORANGE:     return RGB(246, 142, 22);
        case FT_APPLE:      return RGB(220, 36, 44);
        case FT_LEMON:      return RGB(246, 220, 38);
        case FT_KIWI:       return RGB(132, 92, 54);
        case FT_PLUM:       return RGB(148, 52, 188);
        case FT_GOLD:       return RGB(255, 212, 48);
        default:            return RGB(36, 38, 44);
    }
}
static px_t fruit_inner(int t) {
    switch (t) {
        case FT_WATERMELON: return RGB(238, 54, 72);
        case FT_ORANGE:     return RGB(255, 186, 62);
        case FT_APPLE:      return RGB(248, 240, 206);
        case FT_LEMON:      return RGB(255, 246, 132);
        case FT_KIWI:       return RGB(126, 214, 58);
        case FT_PLUM:       return RGB(214, 128, 244);
        case FT_GOLD:       return RGB(255, 248, 170);
        default:            return RGB(255, 70, 40);
    }
}

static void add_popup(float x, float y, const char *txt, px_t col) {
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!popups[i].active) {
            popups[i].active = 1;
            popups[i].x = x; popups[i].y = y;
            snprintf(popups[i].text, sizeof popups[i].text, "%s", txt);
            popups[i].col = col;
            popups[i].ttl = 44;
            return;
        }
    }
}

static void add_splat(int x, int y, int r, px_t col) {
    static int idx = 0;
    splat_t *s = &splats[idx];
    idx = (idx + 1) % MAX_SPLATS;
    s->active = 1; s->x = x; s->y = y; s->r = r; s->col = col; s->ttl = 180;
}

static void add_burst(float x, float y, px_t col, int count, float spd) {
    for (int k = 0; k < count; k++) {
        for (int i = 0; i < MAX_PARTS; i++) {
            if (!parts[i].active) {
                float ang = rndf(0.0f, 6.28318f);
                float sp = rndf(spd * 0.35f, spd);
                parts[i].active = 1;
                parts[i].x = x; parts[i].y = y;
                parts[i].vx = cosf(ang) * sp;
                parts[i].vy = sinf(ang) * sp - 1.5f;
                parts[i].col = col;
                parts[i].r = 3 + (int)(rnd() % 5);
                parts[i].ttl = 22 + (int)(rnd() % 22);
                break;
            }
        }
    }
}

static void spawn_wave(void) {
    wave_count++;
    int n = 1 + (int)(rnd() % (wave_count < 4 ? 3 : 5));
    if (n > 5) n = 5;
    int bomb_allowed = (mode == 0 && wave_count >= 2);
    int bombs_in_wave = 0;
    for (int k = 0; k < n; k++) {
        int slot = -1;
        for (int i = 0; i < MAX_FRUITS; i++) if (!fruits[i].active) { slot = i; break; }
        if (slot < 0) break;
        fruit_t *f = &fruits[slot];
        f->active = 1;
        f->entered = 0;
        int roll = (int)(rnd() % 100);
        if (bomb_allowed && bombs_in_wave == 0 && roll < (wave_count > 10 ? 22 : 14)) {
            f->type = FT_BOMB;
            bombs_in_wave++;
        } else if (roll >= 94) {
            f->type = FT_GOLD;
        } else {
            f->type = (int)(rnd() % 6);
        }
        f->r = (f->type == FT_WATERMELON) ? 34.0f :
               (f->type == FT_BOMB) ? 28.0f :
               (f->type == FT_GOLD) ? 25.0f : 27.0f;
        f->x = rndf(110.0f, GFX_W - 110.0f);
        f->y = GFX_H + f->r + rndf(0.0f, 40.0f);
        /* Aim toward center band */
        float target_x = rndf(180.0f, GFX_W - 180.0f);
        f->vx = (target_x - f->x) * rndf(0.011f, 0.017f);
        f->vy = -rndf(11.8f, 14.4f);
    }
    int base_cd = 82 - wave_count * 2;
    if (base_cd < 38) base_cd = 38;
    spawn_cd = base_cd + (int)(rnd() % 24);
}

static void start_game(int m) {
    mode = m;
    state = 1;
    score = 0;
    lives = 3;
    zen_ms = 60000;
    spawn_cd = 18;
    wave_count = 0;
    focus_charge = 100;
    slowmo_t = 0;
    combo_cnt = 0; combo_timer = 0;
    bomb_flash = 0;
    trail_n = 0;
    memset(fruits, 0, sizeof fruits);
    memset(halves, 0, sizeof halves);
    memset(parts, 0, sizeof parts);
    memset(splats, 0, sizeof splats);
    memset(popups, 0, sizeof popups);
    sfx_tone(440, 740, 70, 7500, 0);
}

static void end_game(void) {
    state = 2;
    if (score > best[mode]) { best[mode] = score; save_best(); }
    wup_rumble(1); rumble_t = 14;
    static const int over_f[3] = { 392, 311, 220 };
    sfx_arp(over_f, 3, 60, 8500, 1);
}

/* Distance squared from point (px,py) to segment (x0,y0)-(x1,y1) */
static float seg_dist2(float px, float py, float x0, float y0, float x1, float y1) {
    float dx = x1 - x0, dy = y1 - y0;
    float l2 = dx * dx + dy * dy;
    if (l2 < 1.0f) return (px - x0) * (px - x0) + (py - y0) * (py - y0);
    float t = ((px - x0) * dx + (py - y0) * dy) / l2;
    if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
    float cx = x0 + t * dx, cy = y0 + t * dy;
    return (px - cx) * (px - cx) + (py - cy) * (py - cy);
}

static void slice_segment(int x0, int y0, int x1, int y1) {
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
    if (dx * dx + dy * dy < 36.0f) return; /* need a real swipe */

    for (int i = 0; i < MAX_FRUITS; i++) {
        fruit_t *f = &fruits[i];
        if (!f->active) continue;
        float hit_r = f->r + 8.0f;
        if (seg_dist2(f->x, f->y, (float)x0, (float)y0, (float)x1, (float)y1) <= hit_r * hit_r) {
            f->active = 0;
            if (f->type == FT_BOMB) {
                bomb_flash = 16;
                add_burst(f->x, f->y, RGB(255, 160, 40), 24, 9.5f);
                add_burst(f->x, f->y, RGB(255, 60, 30), 16, 6.0f);
                sfx_tone(180, 45, 180, 11000, 2);
                end_game();
                return;
            }
            /* Slice fruit! */
            int pts = (f->type == FT_GOLD) ? 5 : 1;
            score += pts;
            if (f->type == FT_GOLD) {
                focus_charge = 100;
                add_popup(f->x, f->y - 10, "FRUIT D'OR +5!", RGB(255, 224, 64));
                static const int gf[3] = { 660, 880, 1175 };
                sfx_arp(gf, 3, 35, 8500, 0);
            } else {
                if (focus_charge < 100) { focus_charge += 7; if (focus_charge > 100) focus_charge = 100; }
                sfx_tone(520 + combo_cnt * 70, 880 + combo_cnt * 90, 42, 7200, 0);
            }

            combo_cnt++;
            combo_timer = 14;
            combo_x = (int)f->x; combo_y = (int)f->y;

            px_t juice = fruit_inner(f->type);
            add_splat((int)f->x, (int)f->y, (int)f->r + 10, juice);
            add_burst(f->x, f->y, juice, 14, 7.2f);
            wup_rumble(1); rumble_t = 3;

            /* Spawn 2 halves */
            for (int side = -1; side <= 1; side += 2) {
                for (int h = 0; h < MAX_HALVES; h++) {
                    if (!halves[h].active) {
                        halves[h].active = 1;
                        halves[h].type = f->type;
                        halves[h].side = side;
                        halves[h].x = f->x + side * 6.0f;
                        halves[h].y = f->y;
                        halves[h].vx = f->vx + side * rndf(2.2f, 4.0f);
                        halves[h].vy = f->vy - rndf(0.8f, 2.5f);
                        halves[h].r = f->r;
                        halves[h].ttl = 90;
                        break;
                    }
                }
            }
        }
    }
}

static void draw_fruit(int cx, int cy, int r, int type, int tick) {
    if (type == FT_BOMB) {
        gfx_circle(cx + 3, cy + 4, r, RGB(12, 8, 6), 110);
        gfx_circle(cx, cy, r, RGB(34, 36, 42), 256);
        gfx_circle(cx - r / 3, cy - r / 3, r / 3, RGB(78, 82, 94), 200);
        d2_ring(cx, cy, r, 3, RGB(180, 40, 36), 256);
        /* Red warning X */
        d2_line(cx - 8, cy - 8, cx + 8, cy + 8, 2, RGB(245, 56, 46), 256);
        d2_line(cx + 8, cy - 8, cx - 8, cy + 8, 2, RGB(245, 56, 46), 256);
        /* Fuse + spark */
        d2_line(cx + 6, cy - r + 2, cx + 16, cy - r - 12, 2, RGB(180, 145, 95), 256);
        px_t spc = ((tick >> 1) & 1) ? RGB(255, 235, 90) : RGB(255, 95, 30);
        d2_disc(cx + 16, cy - r - 12, 5 + (tick & 2), spc, 256);
        return;
    }
    px_t out = fruit_outer(type);
    px_t inn = fruit_inner(type);
    gfx_circle(cx + 3, cy + 4, r, RGB(18, 12, 8), 100);
    gfx_circle(cx, cy, r, out, 256);
    if (type == FT_WATERMELON) {
        gfx_circle(cx, cy, r - 5, RGB(230, 245, 220), 256);
        gfx_circle(cx, cy, r - 8, inn, 256);
        d2_disc(cx - 8, cy - 6, 2, RGB(26, 22, 22), 256);
        d2_disc(cx + 9, cy - 4, 2, RGB(26, 22, 22), 256);
        d2_disc(cx, cy + 9, 2, RGB(26, 22, 22), 256);
        d2_disc(cx - 10, cy + 7, 2, RGB(26, 22, 22), 256);
        d2_disc(cx + 8, cy + 8, 2, RGB(26, 22, 22), 256);
    } else if (type == FT_KIWI) {
        gfx_circle(cx, cy, r - 4, inn, 256);
        gfx_circle(cx, cy, r / 3, RGB(236, 248, 198), 256);
    } else if (type == FT_ORANGE || type == FT_LEMON) {
        gfx_circle(cx, cy, r - 4, inn, 256);
        d2_line(cx - r + 6, cy, cx + r - 6, cy, 1, out, 180);
        d2_line(cx, cy - r + 6, cx, cy + r - 6, 1, out, 180);
    } else if (type == FT_GOLD) {
        d2_ring(cx, cy, r + 4, 2, RGB(255, 244, 130), 190);
        gfx_circle(cx, cy, r - 5, inn, 256);
    }
    /* Specular highlight + small leaf */
    gfx_circle(cx - r / 3, cy - r / 3, r / 4, RGB(255, 255, 255), 140);
    if (type == FT_APPLE || type == FT_ORANGE || type == FT_PLUM) {
        d2_line(cx, cy - r + 2, cx + 4, cy - r - 8, 2, RGB(110, 72, 36), 256);
        d2_disc(cx + 8, cy - r - 5, 5, RGB(64, 196, 78), 256);
    }
}

static void render(int tick) {
    /* Warm wooden dojo background */
    gfx_vgrad24(0, 0, GFX_W, GFX_H,
                slowmo_t > 0 ? C24(30, 44, 72) : C24(68, 44, 28),
                slowmo_t > 0 ? C24(16, 24, 46) : C24(42, 26, 16));
    for (int y = 60; y < GFX_H; y += 60) {
        gfx_fill_a(0, y, GFX_W, 2, RGB(24, 14, 8), 120);
        gfx_fill_a(0, y + 2, GFX_W, 1, RGB(120, 84, 54), 60);
    }

    /* Juice splats on wood wall */
    for (int i = 0; i < MAX_SPLATS; i++) {
        if (!splats[i].active) continue;
        int a = splats[i].ttl < 60 ? splats[i].ttl * 2 : 115;
        d2_disc(splats[i].x, splats[i].y, splats[i].r, splats[i].col, a);
        d2_disc(splats[i].x + splats[i].r / 2, splats[i].y - splats[i].r / 2, splats[i].r / 3, splats[i].col, a);
        d2_disc(splats[i].x - splats[i].r / 2, splats[i].y + splats[i].r / 3, splats[i].r / 4, splats[i].col, a);
    }

    /* Sliced halves */
    for (int i = 0; i < MAX_HALVES; i++) {
        if (!halves[i].active) continue;
        int cx = (int)halves[i].x, cy = (int)halves[i].y, r = (int)halves[i].r;
        int ox = halves[i].side * 3;
        d2_disc(cx, cy, r - 4, fruit_outer(halves[i].type), 240);
        d2_disc(cx - ox, cy, r - 8, fruit_inner(halves[i].type), 250);
    }

    /* Whole fruits */
    for (int i = 0; i < MAX_FRUITS; i++) {
        if (!fruits[i].active) continue;
        draw_fruit((int)fruits[i].x, (int)fruits[i].y, (int)fruits[i].r, fruits[i].type, tick);
    }

    /* Juice droplets */
    for (int i = 0; i < MAX_PARTS; i++) {
        if (!parts[i].active) continue;
        int a = parts[i].ttl < 12 ? parts[i].ttl * 20 : 256;
        d2_disc((int)parts[i].x, (int)parts[i].y, parts[i].r, parts[i].col, a);
    }

    /* Katana blade trail */
    px_t glow_c = slowmo_t > 0 ? RGB(255, 220, 72) : RGB(80, 224, 255);
    for (int i = 1; i < trail_n; i++) {
        if (trail[i].ttl <= 0 || trail[i - 1].ttl <= 0) continue;
        int w = (trail[i].ttl * 7) / 10;
        if (w < 1) w = 1;
        d2_line(trail[i - 1].x, trail[i - 1].y, trail[i].x, trail[i].y, w + 2, glow_c, 150);
        d2_line(trail[i - 1].x, trail[i - 1].y, trail[i].x, trail[i].y, w, RGB(255, 255, 255), 256);
    }

    if (stick_active && state == 1) {
        d2_ring(stick_cx, stick_cy, 12, 2, RGB(255, 240, 120), 220);
        d2_disc(stick_cx, stick_cy, 3, RGB(255, 255, 255), 256);
    }

    /* Floating combo popups */
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!popups[i].active) continue;
        gfx_text_c(&font_label, (int)popups[i].x, (int)popups[i].y, popups[i].text, popups[i].col);
    }

    /* Top HUD */
    if (state != 0) {
        gfx_fill_a(0, 0, GFX_W, 52, RGB(18, 12, 8), 185);
        char buf[48];
        snprintf(buf, sizeof buf, "SCORE %d", score);
        gfx_text(&font_label, 18, 34, buf, RGB(255, 224, 88));

        snprintf(buf, sizeof buf, "RECORD %d", best[mode]);
        gfx_text(&font_small, 195, 32, buf, RGB(205, 192, 175));

        /* Focus / Slow-mo bar */
        gfx_text(&font_small, 350, 20, slowmo_t > 0 ? "RALENTI ACTIF !" : "FOCUS [Secoue / L]", RGB(140, 225, 255));
        gfx_rrect(350, 26, 160, 14, 6, RGB(34, 42, 56), 256);
        int fw = (slowmo_t > 0 ? (slowmo_t * 156 / 180) : (focus_charge * 156 / 100));
        if (fw > 156) fw = 156;
        if (fw > 0) gfx_rrect(352, 28, fw, 10, 4, slowmo_t > 0 ? RGB(255, 210, 60) : (focus_charge >= 100 ? RGB(64, 232, 168) : RGB(60, 170, 245)), 256);

        if (mode == 0) {
            /* 3 lives crosses */
            for (int i = 0; i < 3; i++) {
                int lx = 635 + i * 34, ly = 26;
                px_t c = (i < lives) ? RGB(242, 62, 62) : RGB(68, 56, 50);
                d2_disc(lx, ly, 12, c, 256);
                if (i >= lives) {
                    d2_line(lx - 6, ly - 6, lx + 6, ly + 6, 2, RGB(180, 70, 70), 256);
                    d2_line(lx + 6, ly - 6, lx - 6, ly + 6, 2, RGB(180, 70, 70), 256);
                }
            }
        } else {
            int sec = (zen_ms + 999) / 1000;
            snprintf(buf, sizeof buf, "TEMPS %02ds", sec);
            gfx_text_c(&font_label, 675, 34, buf, sec <= 10 ? RGB(255, 90, 70) : RGB(120, 240, 160));
        }

        /* Quit button */
        gfx_rrect(756, 10, 84, 32, 8, RGB(170, 48, 44), 256);
        gfx_text_c(&font_small, 798, 31, "MENU", RGB(255, 255, 255));
    }

    if (slowmo_t > 0) {
        gfx_rrect_outline(2, 2, GFX_W - 4, GFX_H - 4, 6, 4, RGB(255, 214, 72));
    }
    if (bomb_flash > 0) {
        gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(255, 245, 220), bomb_flash * 14);
    }

    /* Title screen */
    if (state == 0) {
        gfx_rrect(127, 46, 600, 388, 22, RGB(24, 16, 12), 232);
        gfx_rrect_outline(127, 46, 600, 388, 22, 3, RGB(242, 168, 52));
        draw_fruit(200, 114, 30, FT_WATERMELON, tick);
        draw_fruit(654, 114, 28, FT_ORANGE, tick);
        gfx_text_c(&font_title, 427, 112, "FRUIT NINJA", RGB(255, 212, 68));
        gfx_text_c(&font_body, 427, 146, "Tranchez les fruits au stylet ou au doigt !", RGB(230, 215, 195));
        gfx_text_c(&font_small, 427, 174, "Secouez le GamePad (ou L/R) pour le Ralenti Focus", RGB(128, 218, 255));

        /* Mode buttons */
        gfx_rrect(175, 206, 234, 96, 14, RGB(42, 148, 76), 256);
        gfx_rrect_outline(175, 206, 234, 96, 14, 2, RGB(120, 240, 150));
        gfx_text_c(&font_label, 292, 244, "CLASSIQUE", RGB(255, 255, 255));
        gfx_text_c(&font_small, 292, 268, "3 vies - Evitez bombes", RGB(220, 250, 225));
        char rb[32];
        snprintf(rb, sizeof rb, "Record : %d", best[0]);
        gfx_text_c(&font_small, 292, 290, rb, RGB(255, 235, 130));

        gfx_rrect(445, 206, 234, 96, 14, RGB(46, 116, 198), 256);
        gfx_rrect_outline(445, 206, 234, 96, 14, 2, RGB(120, 205, 255));
        gfx_text_c(&font_label, 562, 244, "ZEN (60s)", RGB(255, 255, 255));
        gfx_text_c(&font_small, 562, 268, "Sans bombes - Combos", RGB(220, 240, 255));
        snprintf(rb, sizeof rb, "Record : %d", best[1]);
        gfx_text_c(&font_small, 562, 290, rb, RGB(255, 235, 130));

        gfx_text_c(&font_small, 427, 344, "[A] Classique   [X] Zen   [HOME] Quitter", RGB(205, 192, 175));
        gfx_rrect(352, 366, 150, 44, 10, RGB(175, 52, 48), 256);
        gfx_text_c(&font_body, 427, 395, "QUITTER", RGB(255, 255, 255));
    }

    /* Game Over overlay */
    if (state == 2) {
        gfx_rrect(202, 118, 450, 244, 20, RGB(22, 16, 14), 240);
        gfx_rrect_outline(202, 118, 450, 244, 20, 3, RGB(242, 82, 62));
        gfx_text_c(&font_title, 427, 172, mode == 0 ? "PARTIE TERMINEE" : "TEMPS ECOULE !", RGB(255, 118, 88));
        char sb[48];
        snprintf(sb, sizeof sb, "SCORE : %d    (RECORD : %d)", score, best[mode]);
        gfx_text_c(&font_body, 427, 218, sb, RGB(255, 230, 120));

        gfx_rrect(236, 258, 176, 52, 12, RGB(46, 165, 86), 256);
        gfx_text_c(&font_body, 324, 291, "REJOUER [A]", RGB(255, 255, 255));
        gfx_rrect(442, 258, 176, 52, 12, RGB(78, 86, 104), 256);
        gfx_text_c(&font_body, 530, 291, "MENU [B]", RGB(255, 255, 255));
    }

    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s ^= wup_us() ^ 0x9E3779B9u;
    load_best();

    unsigned prev_b = wup_buttons();
    int t_was = 0, last_tx = 0, last_ty = 0;
    int tick = 0;
    wup_motion_t mprev;
    wup_motion(&mprev);

    for (;;) {
        tick++;
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;

        if (rumble_t > 0) {
            rumble_t--;
            if (rumble_t == 0) wup_rumble(0);
        }
        if (bomb_flash > 0) bomb_flash--;

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        if (state == 0) {
            if (pr & WUP_A) start_game(0);
            else if (pr & WUP_X) start_game(1);
            else if (pr & WUP_B) break;
            if (tapped) {
                if (tx >= 175 && tx <= 409 && ty >= 206 && ty <= 302) start_game(0);
                else if (tx >= 445 && tx <= 679 && ty >= 206 && ty <= 302) start_game(1);
                else if (tx >= 352 && tx <= 502 && ty >= 366 && ty <= 410) break;
            }
        } else if (state == 2) {
            if (pr & WUP_A) start_game(mode);
            else if (pr & WUP_B) state = 0;
            if (tapped) {
                if (tx >= 236 && tx <= 412 && ty >= 258 && ty <= 310) start_game(mode);
                else if (tx >= 442 && tx <= 618 && ty >= 258 && ty <= 310) state = 0;
            }
        } else {
            /* Playing */
            if ((pr & WUP_B) || (tapped && tx >= 756 && ty <= 46)) {
                state = 0; wup_rumble(0);
            }

            /* Gyroscope shake or L/R activates Focus Slow-Mo */
            wup_motion_t m; wup_motion(&m);
            int32_t dgx = m.gyro[0] - mprev.gyro[0];
            int32_t dgy = m.gyro[1] - mprev.gyro[1];
            int32_t dax = m.accel[0] - mprev.accel[0];
            int32_t day = m.accel[1] - mprev.accel[1];
            mprev = m;
            int shaken = (dgx > 90000 || dgx < -90000 || dgy > 90000 || dgy < -90000 ||
                          dax > 3400 || dax < -3400 || day > 3400 || day < -3400);
            if ((shaken || (pr & (WUP_L | WUP_R | WUP_ZL | WUP_ZR))) && focus_charge >= 100 && slowmo_t == 0) {
                slowmo_t = 180;
                focus_charge = 0;
                sfx_tone(880, 320, 140, 8500, 0);
                add_popup(427, 220, "RALENTI FOCUS !", RGB(255, 224, 72));
            }

            /* Stick cursor fallback */
            int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
            if (sx > 180 || sx < -180 || sy > 180 || sy < -180) {
                stick_active = 1;
                int ox = stick_cx, oy = stick_cy;
                stick_cx += sx / 75;
                stick_cy -= sy / 75;
                if (stick_cx < 10) stick_cx = 10; if (stick_cx > GFX_W - 10) stick_cx = GFX_W - 10;
                if (stick_cy < 56) stick_cy = 56; if (stick_cy > GFX_H - 10) stick_cy = GFX_H - 10;
                if (b & WUP_A) {
                    if (trail_n < MAX_TRAIL) { trail[trail_n].x = stick_cx; trail[trail_n].y = stick_cy; trail[trail_n].ttl = 10; trail_n++; }
                    else { memmove(trail, trail + 1, (MAX_TRAIL - 1) * sizeof(trail_t)); trail[MAX_TRAIL - 1] = (trail_t){ stick_cx, stick_cy, 10 }; }
                    slice_segment(ox, oy, stick_cx, stick_cy);
                }
            }

            /* Touchscreen slicing */
            if (td) {
                stick_active = 0;
                if (trail_n < MAX_TRAIL) {
                    trail[trail_n++] = (trail_t){ tx, ty, 10 };
                } else {
                    memmove(trail, trail + 1, (MAX_TRAIL - 1) * sizeof(trail_t));
                    trail[MAX_TRAIL - 1] = (trail_t){ tx, ty, 10 };
                }
                if (t_was) slice_segment(last_tx, last_ty, tx, ty);
                last_tx = tx; last_ty = ty;
            } else {
                trail_n = 0;
            }

            for (int i = 0; i < trail_n; i++) if (trail[i].ttl > 0) trail[i].ttl--;

            /* Combo evaluation */
            if (combo_timer > 0) {
                combo_timer--;
                if (combo_timer == 0) {
                    if (combo_cnt >= 3) {
                        int bonus = combo_cnt * 2;
                        score += bonus;
                        char cb[24];
                        snprintf(cb, sizeof cb, "COMBO x%d! +%d", combo_cnt, bonus);
                        add_popup((float)combo_x, (float)(combo_y - 18), cb, RGB(255, 232, 72));
                        static const int cf[3] = { 587, 784, 1047 };
                        sfx_arp(cf, 3, 35, 8500, 0);
                    }
                    combo_cnt = 0;
                }
            }

            /* Time scale */
            float ts = (slowmo_t > 0) ? 0.42f : 1.0f;
            if (slowmo_t > 0) slowmo_t--;

            if (mode == 1) {
                zen_ms -= 16;
                if (zen_ms <= 0) { zen_ms = 0; end_game(); }
            }

            if (state == 1) {
                spawn_cd--;
                if (spawn_cd <= 0) spawn_wave();

                /* Update fruits */
                for (int i = 0; i < MAX_FRUITS; i++) {
                    fruit_t *f = &fruits[i];
                    if (!f->active) continue;
                    f->x += f->vx * ts;
                    f->y += f->vy * ts;
                    f->vy += 0.24f * ts;
                    if (f->y < GFX_H - 20) f->entered = 1;
                    if (f->x < f->r) { f->x = f->r; f->vx = -f->vx; }
                    if (f->x > GFX_W - f->r) { f->x = GFX_W - f->r; f->vx = -f->vx; }
                    if (f->y > GFX_H + f->r + 50 && f->vy > 0) {
                        f->active = 0;
                        if (mode == 0 && f->entered && f->type != FT_BOMB && f->type != FT_GOLD) {
                            lives--;
                            sfx_tone(260, 140, 90, 7500, 1);
                            add_popup(f->x, GFX_H - 36, "RATE !", RGB(255, 92, 82));
                            if (lives <= 0) end_game();
                        }
                    }
                }
            }
        }

        /* Always animate halves, particles, splats, popups */
        float pts = (slowmo_t > 0 && state == 1) ? 0.45f : 1.0f;
        for (int i = 0; i < MAX_HALVES; i++) {
            if (!halves[i].active) continue;
            halves[i].x += halves[i].vx * pts;
            halves[i].y += halves[i].vy * pts;
            halves[i].vy += 0.28f * pts;
            if (--halves[i].ttl <= 0 || halves[i].y > GFX_H + 60) halves[i].active = 0;
        }
        for (int i = 0; i < MAX_PARTS; i++) {
            if (!parts[i].active) continue;
            parts[i].x += parts[i].vx * pts;
            parts[i].y += parts[i].vy * pts;
            parts[i].vy += 0.22f * pts;
            if (--parts[i].ttl <= 0) parts[i].active = 0;
        }
        for (int i = 0; i < MAX_SPLATS; i++) {
            if (splats[i].active && --splats[i].ttl <= 0) splats[i].active = 0;
        }
        for (int i = 0; i < MAX_POPUPS; i++) {
            if (!popups[i].active) continue;
            popups[i].y -= 0.9f;
            if (--popups[i].ttl <= 0) popups[i].active = 0;
        }

        t_was = td;
        render(tick);
        wup_sleep(14);
    }

    wup_rumble(0);
    sfx_close();
    return 0;
}
