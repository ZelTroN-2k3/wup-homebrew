/* Air Hockey 2J & Pong Arcade pour Wii U GamePad (854x480 RGB565).
 * 2 Joueurs sur le meme GamePad :
 *   J1 (Cyan) : Stick gauche / Croix / Tactile gauche (+ L/ZL boost)
 *   J2 (Rose) : Stick droit  / Y-X-A-B / Tactile droit (+ R/ZR boost)
 * + Mode 1J vs IA (Facile / Normal / Pro), variantes Air Hockey 2D et Pong Arcade. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "wup.h"
#include "../common/sfx.h"
#include "../common/draw2d.h"

WUP_APP("Air Hockey 2J");

#define AX0 27
#define AY0 58
#define AW  800
#define AH  400
#define AX1 (AX0 + AW)
#define AY1 (AY0 + AH)
#define MID_X (AX0 + AW / 2)
#define MID_Y (AY0 + AH / 2)
#define GOAL_HALF 78
#define WIN_SCORE 7

#define MALLET_R 26.0f
#define PUCK_R   14.0f
#define PADDLE_W 16.0f
#define PADDLE_H 86.0f

#define MAX_TRAIL  12
#define MAX_SPARKS 40

typedef struct { float x, y; } pt_t;
typedef struct { int active, ttl; float x, y, vx, vy; px_t col; } spark_t;

static int state = 0;      /* 0 menu, 1 playing, 2 victory */
static int game_style = 0; /* 0 Air Hockey, 1 Pong */
static int two_p = 1;      /* 0 vs IA, 1 2P local */
static int ai_lvl = 1;     /* 0 Facile, 1 Normal, 2 Pro */

static float p1x, p1y, p1vx, p1vy;
static float p2x, p2y, p2vx, p2vy;
static float bx, by, bvx, bvy;
static int s1 = 0, s2 = 0, winner = 0;
static int serve_t = 0, goal_flash = 0, goal_side = 0;
static int rumble_t = 0, led_t = 0;

static pt_t btrail[MAX_TRAIL];
static int btrail_n = 0;
static spark_t sparks[MAX_SPARKS];
static uint32_t rng_s = 0xA1B2C3D4u;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void add_sparks(float x, float y, px_t col, int n) {
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < MAX_SPARKS; i++) {
            if (!sparks[i].active) {
                float ang = (float)(rnd() % 628) * 0.01f;
                float sp = 2.0f + (float)(rnd() % 50) * 0.12f;
                sparks[i].active = 1;
                sparks[i].x = x; sparks[i].y = y;
                sparks[i].vx = cosf(ang) * sp;
                sparks[i].vy = sinf(ang) * sp;
                sparks[i].col = col;
                sparks[i].ttl = 16 + (int)(rnd() % 14);
                break;
            }
        }
    }
}

static void reset_positions(int serve_dir) {
    p1x = (game_style == 0) ? (float)(AX0 + 110) : (float)(AX0 + 38);
    p1y = (float)MID_Y; p1vx = p1vy = 0;
    p2x = (game_style == 0) ? (float)(AX1 - 110) : (float)(AX1 - 38);
    p2y = (float)MID_Y; p2vx = p2vy = 0;
    bx = (float)MID_X; by = (float)MID_Y;
    btrail_n = 0;
    if (game_style == 1) {
        float ang = ((float)((int)(rnd() % 60) - 30)) * 0.014f;
        bvx = (serve_dir >= 0 ? 1.0f : -1.0f) * 6.8f * cosf(ang);
        bvy = 6.8f * sinf(ang);
        serve_t = 35;
    } else {
        bx = (float)(MID_X + serve_dir * 45);
        bvx = 0.0f; bvy = 0.0f;
        serve_t = 22;
    }
}

static void start_match(void) {
    s1 = s2 = winner = 0;
    state = 1;
    goal_flash = 0;
    memset(sparks, 0, sizeof sparks);
    reset_positions((rnd() & 1) ? 1 : -1);
    sfx_tone(440, 740, 65, 7800, 0);
}

static void score_goal(int side) {
    /* side: 1 = P1 scored (right goal), 2 = P2 scored (left goal) */
    if (side == 1) s1++; else s2++;
    goal_flash = 24;
    goal_side = side;
    wup_rumble(1); rumble_t = 12;
    wup_home_led(100); led_t = 25;
    add_sparks(side == 1 ? (float)(AX1 - 6) : (float)(AX0 + 6), by,
               side == 1 ? RGB(0, 224, 255) : RGB(255, 72, 168), 26);

    if (s1 >= WIN_SCORE || s2 >= WIN_SCORE) {
        winner = (s1 >= WIN_SCORE) ? 1 : 2;
        state = 2;
        static const int win_f[4] = { 523, 659, 784, 1047 };
        sfx_arp(win_f, 4, 48, 9000, 0);
    } else {
        static const int gf[3] = { 440, 660, 880 };
        sfx_arp(gf, 3, 40, 8500, 0);
        reset_positions(side == 1 ? 1 : -1);
    }
}

static void collide_mallet(float mx, float my, float mvx, float mvy, px_t col) {
    float dx = bx - mx, dy = by - my;
    float min_d = MALLET_R + PUCK_R;
    float d2 = dx * dx + dy * dy;
    if (d2 < min_d * min_d) {
        float d = sqrtf(d2);
        if (d < 0.01f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
        float nx = dx / d, ny = dy / d;
        bx = mx + nx * (min_d + 0.8f);
        by = my + ny * (min_d + 0.8f);

        float rvx = bvx - mvx, rvy = bvy - mvy;
        float vn = rvx * nx + rvy * ny;
        if (vn < 0.0f) {
            bvx -= 1.85f * vn * nx;
            bvy -= 1.85f * vn * ny;
        }
        bvx += mvx * 0.45f;
        bvy += mvy * 0.45f;
        float sp = sqrtf(bvx * bvx + bvy * bvy);
        if (sp < 4.5f) { bvx = nx * 4.5f; bvy = ny * 4.5f; sp = 4.5f; }
        if (sp > 15.5f) { bvx = bvx * 15.5f / sp; bvy = bvy * 15.5f / sp; }
        sfx_tone(360 + (int)(sp * 28), 640 + (int)(sp * 20), 26, 7000, 0);
        add_sparks(mx + nx * MALLET_R, my + ny * MALLET_R, col, 8);
        if (sp > 10.5f) { wup_rumble(1); rumble_t = 3; }
    }
}

static void step_game(unsigned b, int td, int tx, int ty) {
    float ox1 = p1x, oy1 = p1y, ox2 = p2x, oy2 = p2y;

    /* Player 1 controls: Left stick + D-pad + Left touchscreen half */
    float s1_spd = (b & (WUP_L | WUP_ZL)) ? 11.5f : 7.8f;
    float i1x = 0, i1y = 0;
    int lsx = wup_stick(0, 0), lsy = wup_stick(0, 1);
    if (lsx > 160 || lsx < -160) i1x = (float)lsx / 1050.0f;
    if (lsy > 160 || lsy < -160) i1y = -(float)lsy / 1050.0f;
    if (b & WUP_LEFT)  i1x = -1.0f;
    if (b & WUP_RIGHT) i1x = 1.0f;
    if (b & WUP_UP)    i1y = -1.0f;
    if (b & WUP_DOWN)  i1y = 1.0f;

    if (td && tx < MID_X && ty >= AY0) {
        float tdx = (float)tx - p1x, tdy = (float)ty - p1y;
        float d = sqrtf(tdx * tdx + tdy * tdy);
        float maxs = 15.0f;
        if (d > maxs) { tdx = tdx * maxs / d; tdy = tdy * maxs / d; }
        if (game_style == 0) p1x += tdx;
        p1y += tdy;
    } else {
        if (game_style == 0) p1x += i1x * s1_spd;
        p1y += i1y * s1_spd;
    }

    /* Player 2 or AI */
    if (two_p) {
        float s2_spd = (b & (WUP_R | WUP_ZR)) ? 11.5f : 7.8f;
        float i2x = 0, i2y = 0;
        int rsx = wup_stick(1, 0), rsy = wup_stick(1, 1);
        if (rsx > 160 || rsx < -160) i2x = (float)rsx / 1050.0f;
        if (rsy > 160 || rsy < -160) i2y = -(float)rsy / 1050.0f;
        if (b & WUP_Y) i2x = -1.0f;
        if (b & WUP_A) i2x = 1.0f;
        if (b & WUP_X) i2y = -1.0f;
        if (b & WUP_B) i2y = 1.0f;

        if (td && tx >= MID_X && ty >= AY0) {
            float tdx = (float)tx - p2x, tdy = (float)ty - p2y;
            float d = sqrtf(tdx * tdx + tdy * tdy);
            float maxs = 15.0f;
            if (d > maxs) { tdx = tdx * maxs / d; tdy = tdy * maxs / d; }
            if (game_style == 0) p2x += tdx;
            p2y += tdy;
        } else {
            if (game_style == 0) p2x += i2x * s2_spd;
            p2y += i2y * s2_spd;
        }
    } else {
        /* Smart AI */
        float spd = (ai_lvl == 0) ? 4.4f : (ai_lvl == 1 ? 6.8f : 9.4f);
        float tx_ai = (float)(AX1 - 85), ty_ai = (float)MID_Y;
        if (game_style == 0) {
            if (bx > MID_X - 30) {
                tx_ai = bx + 14.0f;
                ty_ai = by;
                if (bx > p2x + 10) { tx_ai = (float)(AX1 - 50); ty_ai = (by < MID_Y) ? by + 55.0f : by - 55.0f; }
            } else {
                tx_ai = (float)(AX1 - 80);
                ty_ai = (float)MID_Y + (by - (float)MID_Y) * 0.55f;
            }
            float dx = tx_ai - p2x, dy = ty_ai - p2y;
            float d = sqrtf(dx * dx + dy * dy);
            if (d > spd) { dx = dx * spd / d; dy = dy * spd / d; }
            p2x += dx; p2y += dy;
        } else {
            ty_ai = (bvx > 0) ? by : (float)MID_Y;
            float dy = ty_ai - p2y;
            if (dy > spd) dy = spd; else if (dy < -spd) dy = -spd;
            p2y += dy;
        }
    }

    /* Clamp players */
    if (game_style == 0) {
        if (p1x < AX0 + MALLET_R) p1x = AX0 + MALLET_R;
        if (p1x > MID_X - MALLET_R) p1x = MID_X - MALLET_R;
        if (p1y < AY0 + MALLET_R) p1y = AY0 + MALLET_R;
        if (p1y > AY1 - MALLET_R) p1y = AY1 - MALLET_R;

        if (p2x < MID_X + MALLET_R) p2x = MID_X + MALLET_R;
        if (p2x > AX1 - MALLET_R) p2x = AX1 - MALLET_R;
        if (p2y < AY0 + MALLET_R) p2y = AY0 + MALLET_R;
        if (p2y > AY1 - MALLET_R) p2y = AY1 - MALLET_R;
    } else {
        float hh = PADDLE_H * 0.5f;
        if (p1y < AY0 + hh) p1y = AY0 + hh;
        if (p1y > AY1 - hh) p1y = AY1 - hh;
        if (p2y < AY0 + hh) p2y = AY0 + hh;
        if (p2y > AY1 - hh) p2y = AY1 - hh;
    }

    p1vx = p1x - ox1; p1vy = p1y - oy1;
    p2vx = p2x - ox2; p2vy = p2y - oy2;

    if (serve_t > 0) { serve_t--; return; }

    /* Puck/Ball physics with 2 sub-steps */
    for (int sub = 0; sub < 2; sub++) {
        bx += bvx * 0.5f;
        by += bvy * 0.5f;

        if (by < AY0 + PUCK_R) {
            by = AY0 + PUCK_R; bvy = -bvy;
            sfx_tone(280, 220, 18, 4800, 0);
        }
        if (by > AY1 - PUCK_R) {
            by = AY1 - PUCK_R; bvy = -bvy;
            sfx_tone(280, 220, 18, 4800, 0);
        }

        if (game_style == 0) {
            collide_mallet(p1x, p1y, p1vx, p1vy, RGB(0, 224, 255));
            collide_mallet(p2x, p2y, p2vx, p2vy, RGB(255, 72, 168));

            int in_goal_y = (by > MID_Y - GOAL_HALF && by < MID_Y + GOAL_HALF);
            if (bx < AX0 + PUCK_R) {
                if (in_goal_y) { score_goal(2); return; }
                bx = AX0 + PUCK_R; bvx = -bvx * 0.94f;
                sfx_tone(260, 190, 18, 4800, 0);
            }
            if (bx > AX1 - PUCK_R) {
                if (in_goal_y) { score_goal(1); return; }
                bx = AX1 - PUCK_R; bvx = -bvx * 0.94f;
                sfx_tone(260, 190, 18, 4800, 0);
            }
        } else {
            /* Pong paddle collisions */
            float hh = PADDLE_H * 0.5f, hw = PADDLE_W * 0.5f;
            if (bvx < 0 && bx - PUCK_R <= p1x + hw && bx + PUCK_R >= p1x - hw &&
                by >= p1y - hh - PUCK_R && by <= p1y + hh + PUCK_R) {
                bx = p1x + hw + PUCK_R + 1.0f;
                float rel = (by - p1y) / hh;
                if (rel < -1.0f) rel = -1.0f; if (rel > 1.0f) rel = 1.0f;
                float sp = sqrtf(bvx * bvx + bvy * bvy) * 1.05f;
                if (sp > 14.5f) sp = 14.5f;
                float ang = rel * 0.95f;
                bvx = sp * cosf(ang);
                bvy = sp * sinf(ang);
                sfx_tone(460, 680, 26, 6800, 0);
                add_sparks(p1x + hw, by, RGB(0, 224, 255), 8);
            }
            if (bvx > 0 && bx + PUCK_R >= p2x - hw && bx - PUCK_R <= p2x + hw &&
                by >= p2y - hh - PUCK_R && by <= p2y + hh + PUCK_R) {
                bx = p2x - hw - PUCK_R - 1.0f;
                float rel = (by - p2y) / hh;
                if (rel < -1.0f) rel = -1.0f; if (rel > 1.0f) rel = 1.0f;
                float sp = sqrtf(bvx * bvx + bvy * bvy) * 1.05f;
                if (sp > 14.5f) sp = 14.5f;
                float ang = rel * 0.95f;
                bvx = -sp * cosf(ang);
                bvy = sp * sinf(ang);
                sfx_tone(520, 740, 26, 6800, 0);
                add_sparks(p2x - hw, by, RGB(255, 72, 168), 8);
            }
            if (bx < AX0) { score_goal(2); return; }
            if (bx > AX1) { score_goal(1); return; }
        }
    }

    if (game_style == 0) {
        bvx *= 0.994f;
        bvy *= 0.994f;
    }

    if (btrail_n < MAX_TRAIL) btrail[btrail_n++] = (pt_t){ bx, by };
    else { memmove(btrail, btrail + 1, (MAX_TRAIL - 1) * sizeof(pt_t)); btrail[MAX_TRAIL - 1] = (pt_t){ bx, by }; }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(10, 14, 26), C24(6, 8, 18));

    /* Top scoreboard */
    gfx_fill(0, 0, GFX_W, 50, RGB(14, 18, 34));
    gfx_fill(0, 49, GFX_W, 2, RGB(42, 58, 96));

    char buf[48];
    snprintf(buf, sizeof buf, "J1 : %d", s1);
    gfx_text(&font_label, 28, 34, buf, RGB(0, 224, 255));

    gfx_text_c(&font_body, 427, 32, game_style == 0 ? "AIR HOCKEY" : "PONG ARCADE", RGB(225, 234, 248));

    snprintf(buf, sizeof buf, "%s : %d", two_p ? "J2" : "IA", s2);
    int w2 = gfx_text_w(&font_label, buf);
    gfx_text(&font_label, GFX_W - 118 - w2, 34, buf, RGB(255, 86, 174));

    gfx_rrect(GFX_W - 100, 9, 86, 32, 8, RGB(60, 70, 98), 256);
    gfx_text_c(&font_small, GFX_W - 57, 30, "MENU", RGB(255, 255, 255));

    /* Arena */
    gfx_rrect(AX0 - 4, AY0 - 4, AW + 8, AH + 8, 16, RGB(18, 26, 46), 256);
    gfx_rrect_outline(AX0 - 4, AY0 - 4, AW + 8, AH + 8, 16, 3, RGB(64, 130, 220));

    /* Center markings */
    gfx_fill_a(MID_X - 1, AY0 + 2, 3, AH - 4, RGB(58, 96, 162), 170);
    d2_ring(MID_X, MID_Y, 64, 2, RGB(58, 96, 162), 170);
    d2_disc(MID_X, MID_Y, 6, RGB(88, 146, 220), 200);

    if (game_style == 0) {
        /* Glowing goal slots */
        gfx_fill(AX0 - 6, MID_Y - GOAL_HALF, 8, GOAL_HALF * 2, RGB(0, 210, 255));
        gfx_fill(AX1 - 2, MID_Y - GOAL_HALF, 8, GOAL_HALF * 2, RGB(255, 72, 168));
        d2_ring(AX0, MID_Y, GOAL_HALF, 2, RGB(0, 150, 210), 120);
        d2_ring(AX1, MID_Y, GOAL_HALF, 2, RGB(210, 60, 140), 120);
    }

    /* Puck trail */
    for (int i = 0; i < btrail_n; i++) {
        int a = (i + 1) * 140 / MAX_TRAIL;
        int r = 4 + (i * 8) / MAX_TRAIL;
        d2_disc((int)btrail[i].x, (int)btrail[i].y, r, RGB(255, 225, 90), a);
    }

    /* Sparks */
    for (int i = 0; i < MAX_SPARKS; i++) {
        if (!sparks[i].active) continue;
        d2_disc((int)sparks[i].x, (int)sparks[i].y, 3, sparks[i].col, sparks[i].ttl * 8);
    }

    /* Players */
    if (game_style == 0) {
        d2_disc((int)p1x, (int)p1y, (int)MALLET_R, RGB(0, 178, 224), 256);
        d2_ring((int)p1x, (int)p1y, (int)MALLET_R, 4, RGB(150, 245, 255), 256);
        d2_disc((int)p1x, (int)p1y, 10, RGB(220, 252, 255), 256);

        d2_disc((int)p2x, (int)p2y, (int)MALLET_R, RGB(220, 48, 138), 256);
        d2_ring((int)p2x, (int)p2y, (int)MALLET_R, 4, RGB(255, 168, 218), 256);
        d2_disc((int)p2x, (int)p2y, 10, RGB(255, 228, 244), 256);
    } else {
        int hw = (int)(PADDLE_W * 0.5f), hh = (int)(PADDLE_H * 0.5f);
        gfx_rrect((int)p1x - hw, (int)p1y - hh, (int)PADDLE_W, (int)PADDLE_H, 7, RGB(0, 215, 255), 256);
        gfx_rrect((int)p2x - hw, (int)p2y - hh, (int)PADDLE_W, (int)PADDLE_H, 7, RGB(255, 76, 168), 256);
    }

    /* Puck */
    d2_disc((int)bx, (int)by, (int)PUCK_R, RGB(255, 232, 92), 256);
    d2_ring((int)bx, (int)by, (int)PUCK_R, 3, RGB(255, 255, 220), 256);

    if (goal_flash > 0) {
        px_t gc = (goal_side == 1) ? RGB(0, 215, 255) : RGB(255, 76, 168);
        gfx_rrect_outline(AX0 - 4, AY0 - 4, AW + 8, AH + 8, 16, 6, gc);
        gfx_text_c(&font_title, MID_X, MID_Y - 24, "BUT !!", gc);
    }

    /* Menu overlay */
    if (state == 0) {
        gfx_rrect(132, 66, 590, 368, 20, RGB(14, 20, 36), 242);
        gfx_rrect_outline(132, 66, 590, 368, 20, 3, RGB(0, 200, 255));
        gfx_text_c(&font_title, 427, 114, "AIR HOCKEY 2J / PONG", RGB(0, 228, 255));
        gfx_text_c(&font_small, 427, 142, "J1: Stick G / Croix / Tactile G   |   J2: Stick D / YXAB / Tactile D", RGB(188, 206, 232));

        /* Row 1: Style */
        gfx_rrect(176, 164, 236, 52, 12, game_style == 0 ? RGB(0, 150, 210) : RGB(36, 46, 72), 256);
        gfx_text_c(&font_body, 294, 197, "AIR HOCKEY 2D", RGB(255, 255, 255));
        gfx_rrect(442, 164, 236, 52, 12, game_style == 1 ? RGB(0, 150, 210) : RGB(36, 46, 72), 256);
        gfx_text_c(&font_body, 560, 197, "PONG ARCADE", RGB(255, 255, 255));

        /* Row 2: Players */
        gfx_rrect(176, 228, 236, 52, 12, two_p == 1 ? RGB(210, 52, 138) : RGB(36, 46, 72), 256);
        gfx_text_c(&font_body, 294, 261, "2 JOUEURS LOCAL", RGB(255, 255, 255));
        gfx_rrect(442, 228, 236, 52, 12, two_p == 0 ? RGB(210, 52, 138) : RGB(36, 46, 72), 256);
        static const char *AI_N[3] = { "1J vs IA (Facile)", "1J vs IA (Normal)", "1J vs IA (Pro)" };
        gfx_text_c(&font_body, 560, 261, AI_N[ai_lvl], RGB(255, 255, 255));

        /* Play + Quit */
        gfx_rrect(210, 304, 256, 58, 14, RGB(44, 178, 96), 256);
        gfx_text_c(&font_label, 338, 342, "JOUER ! [A]", RGB(255, 255, 255));
        gfx_rrect(486, 304, 158, 58, 14, RGB(176, 52, 52), 256);
        gfx_text_c(&font_body, 565, 340, "QUITTER", RGB(255, 255, 255));

        gfx_text_c(&font_small, 427, 404, "Premier a 7 points gagne !  [L/R] Boost vitesse", RGB(160, 182, 215));
    }

    if (state == 2) {
        gfx_rrect(212, 134, 430, 220, 18, RGB(14, 20, 36), 242);
        px_t wc = (winner == 1) ? RGB(0, 228, 255) : RGB(255, 86, 174);
        gfx_rrect_outline(212, 134, 430, 220, 18, 3, wc);
        gfx_text_c(&font_title, 427, 188, winner == 1 ? "VICTOIRE JOUEUR 1 !" : (two_p ? "VICTOIRE JOUEUR 2 !" : "VICTOIRE DE L'IA !"), wc);
        snprintf(buf, sizeof buf, "Score final : %d - %d", s1, s2);
        gfx_text_c(&font_body, 427, 232, buf, RGB(240, 245, 255));
        gfx_rrect(246, 268, 170, 50, 12, RGB(44, 176, 94), 256);
        gfx_text_c(&font_body, 331, 300, "REVANCHE [A]", RGB(255, 255, 255));
        gfx_rrect(438, 268, 170, 50, 12, RGB(70, 82, 112), 256);
        gfx_text_c(&font_body, 523, 300, "MENU [B]", RGB(255, 255, 255));
    }

    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s ^= wup_us();
    reset_positions(1);

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        if (rumble_t > 0 && --rumble_t == 0) wup_rumble(0);
        if (led_t > 0 && --led_t == 0) wup_home_led(0);
        if (goal_flash > 0) goal_flash--;

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        if (state == 0) {
            if (pr & WUP_A) start_match();
            else if (pr & WUP_B) break;
            else if (pr & WUP_X) { game_style = !game_style; sfx_tone(500, 680, 26, 6500, 0); }
            else if (pr & WUP_Y) {
                if (two_p) { two_p = 0; ai_lvl = 0; }
                else if (ai_lvl < 2) ai_lvl++;
                else two_p = 1;
                sfx_tone(520, 720, 26, 6500, 0);
            }
            if (tapped) {
                if (ty >= 164 && ty <= 216) {
                    if (tx >= 176 && tx <= 412) { game_style = 0; sfx_tone(500, 680, 24, 6500, 0); }
                    else if (tx >= 442 && tx <= 678) { game_style = 1; sfx_tone(500, 680, 24, 6500, 0); }
                } else if (ty >= 228 && ty <= 280) {
                    if (tx >= 176 && tx <= 412) { two_p = 1; sfx_tone(540, 740, 24, 6500, 0); }
                    else if (tx >= 442 && tx <= 678) {
                        if (two_p) two_p = 0; else ai_lvl = (ai_lvl + 1) % 3;
                        sfx_tone(540, 740, 24, 6500, 0);
                    }
                } else if (ty >= 304 && ty <= 362) {
                    if (tx >= 210 && tx <= 466) start_match();
                    else if (tx >= 486 && tx <= 644) break;
                }
            }
        } else if (state == 2) {
            if (pr & WUP_A) start_match();
            else if (pr & WUP_B) state = 0;
            if (tapped) {
                if (tx >= 246 && tx <= 416 && ty >= 268 && ty <= 318) start_match();
                else if (tx >= 438 && tx <= 608 && ty >= 268 && ty <= 318) state = 0;
            }
        } else {
            if ((pr & WUP_PLUS) || (tapped && tx >= GFX_W - 104 && ty <= 46)) {
                state = 0; wup_rumble(0);
            } else {
                step_game(b, td, tx, ty);
            }
        }

        for (int i = 0; i < MAX_SPARKS; i++) {
            if (!sparks[i].active) continue;
            sparks[i].x += sparks[i].vx; sparks[i].y += sparks[i].vy;
            sparks[i].vx *= 0.93f; sparks[i].vy *= 0.93f;
            if (--sparks[i].ttl <= 0) sparks[i].active = 0;
        }

        t_was = td;
        render();
        wup_sleep(14);
    }

    wup_rumble(0);
    wup_home_led(0);
    sfx_close();
    return 0;
}
