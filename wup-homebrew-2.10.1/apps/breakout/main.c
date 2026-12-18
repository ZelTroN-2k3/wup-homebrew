/* Casse-Briques (Breakout / Arkanoid) pour Wii U GamePad (854x480 RGB565).
 * Jouable au stylet (glisser), au stick/croix OU en inclinant le GamePad (X).
 * Briques simples/doubles, bonus (raquette large, multi-billes, vie +1), niveaux, sons 48 kHz. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Casse-Briques");

#define AX 20
#define AY 20
#define AW 650
#define AH 440
#define COLS 10
#define ROWS 6
#define BW 60
#define BH 22
#define MAX_BALLS 4
#define MAX_PU 4

typedef struct { float x, y, vx, vy; int alive; } ball_t;
typedef struct { float x, y; int kind, alive; } pu_t; /* kind: 0 wide, 1 multi, 2 life */

static uint8_t bricks[ROWS][COLS];
static ball_t balls[MAX_BALLS];
static pu_t pus[MAX_PU];
static float pad_x, pad_w, tilt_zero;
static int score, best_score, lives, level, state; /* 0 ready, 1 play, 2 over */
static int tilt_on = 0, wide_ticks = 0;
static uint32_t rng_s;

static const px_t ROW_COL[ROWS] = {
    RGB(235, 68, 60), RGB(245, 145, 38), RGB(245, 205, 42),
    RGB(46, 204, 113), RGB(0, 180, 230), RGB(165, 85, 230)
};

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/casse_briques/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save"); lfs_mkdir(&fs_lfs, "/save/casse_briques");
    fs_write("/save/casse_briques/best.dat", &best_score, sizeof best_score);
}

static void reset_ball(void) {
    memset(balls, 0, sizeof balls);
    balls[0].x = pad_x + pad_w * 0.5f;
    balls[0].y = (float)(AY + AH - 36);
    float spd = 4.6f + (float)(level - 1) * 0.45f;
    if (spd > 7.5f) spd = 7.5f;
    balls[0].vx = spd * 0.65f;
    balls[0].vy = -spd;
    balls[0].alive = 1;
    state = 0;
}

static void build_level(void) {
    memset(pus, 0, sizeof pus);
    wide_ticks = 0; pad_w = 104.0f; pad_x = (float)(AX + (AW - 104) / 2);
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
        if ((level & 1) == 0 && ((r + c) & 1) == 0 && r > 0 && r < ROWS - 1) bricks[r][c] = 0;
        else bricks[r][c] = (r == 0 && level >= 2) ? 2 : 1;
    }
    reset_ball();
}

static void new_game(void) {
    score = 0; lives = 3; level = 1;
    build_level();
}

static void spawn_pu(float x, float y) {
    if ((rnd() % 5) != 0) return;
    for (int i = 0; i < MAX_PU; i++) if (!pus[i].alive) {
        pus[i].x = x; pus[i].y = y;
        pus[i].kind = (int)(rnd() % 3u);
        pus[i].alive = 1;
        return;
    }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 18, 30), C24(8, 10, 18));
    gfx_rrect_outline(AX - 3, AY - 3, AW + 6, AH + 6, 10, 3, RGB(42, 56, 82));
    gfx_fill(AX, AY, AW, AH, RGB(14, 18, 28));

    /* Bricks */
    for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (bricks[r][c]) {
        int x = AX + 25 + c * BW, y = AY + 36 + r * (BH + 6);
        px_t col = bricks[r][c] == 2 ? RGB(175, 190, 210) : ROW_COL[r];
        gfx_rrect(x + 2, y + 1, BW - 4, BH - 2, 5, col, 256);
        gfx_fill(x + 5, y + 3, BW - 10, 3, RGB(255, 255, 255));
    }

    /* Power-ups */
    for (int i = 0; i < MAX_PU; i++) if (pus[i].alive) {
        px_t pc = pus[i].kind == 0 ? RGB(0, 185, 240) : pus[i].kind == 1 ? RGB(245, 200, 42) : RGB(46, 215, 120);
        const char *pl = pus[i].kind == 0 ? "L+" : pus[i].kind == 1 ? "x3" : "+1";
        gfx_rrect((int)pus[i].x - 16, (int)pus[i].y - 10, 32, 20, 6, pc, 256);
        gfx_text_c(&font_small, (int)pus[i].x, (int)pus[i].y + 5, pl, RGB(16, 20, 28));
    }

    /* Paddle */
    gfx_rrect((int)pad_x, AY + AH - 26, (int)pad_w, 14, 7, wide_ticks ? RGB(46, 220, 140) : RGB(0, 175, 235), 256);
    gfx_fill((int)pad_x + 8, AY + AH - 24, (int)pad_w - 16, 3, RGB(220, 245, 255));

    /* Balls */
    for (int i = 0; i < MAX_BALLS; i++) if (balls[i].alive) {
        gfx_circle((int)balls[i].x, (int)balls[i].y, 7, RGB(255, 255, 255), 256);
    }

    /* Right panel (x = 686..838) */
    const int rx = 686, rw = 152;
    gfx_text_c(&font_body, rx + rw / 2, 42, "BREAKOUT", RGB(0, 195, 245));
    char buf[24];
    gfx_rrect(rx, 60, rw, 52, 10, RGB(24, 30, 44), 256);
    gfx_text_c(&font_small, rx + rw / 2, 79, "SCORE", RGB(150, 165, 185));
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_body, rx + rw / 2, 102, buf, RGB(255, 255, 255));

    gfx_rrect(rx, 120, rw, 52, 10, RGB(24, 30, 44), 256);
    gfx_text_c(&font_small, rx + rw / 2, 139, "MEILLEUR", RGB(150, 165, 185));
    snprintf(buf, sizeof buf, "%d", best_score);
    gfx_text_c(&font_body, rx + rw / 2, 162, buf, RGB(250, 205, 42));

    gfx_rrect(rx, 180, rw, 52, 10, RGB(24, 30, 44), 256);
    snprintf(buf, sizeof buf, "Niv %d  |  Vies %d", level, lives);
    gfx_text_c(&font_small, rx + rw / 2, 212, buf, RGB(46, 220, 130));

    gfx_rrect(rx, 246, rw, 44, 10, tilt_on ? RGB(0, 150, 200) : RGB(44, 52, 68), 256);
    gfx_text_c(&font_small, rx + rw / 2, 273, tilt_on ? "[X] Gyro: ON" : "[X] Gyro: OFF", RGB(255, 255, 255));

    gfx_rrect(rx, 300, rw, 44, 10, RGB(46, 155, 92), 256);
    gfx_text_c(&font_small, rx + rw / 2, 327, "[+] Nouveau", RGB(255, 255, 255));

    gfx_rrect(rx, 354, rw, 44, 10, RGB(185, 55, 50), 256);
    gfx_text_c(&font_small, rx + rw / 2, 381, "[HOME] Quitter", RGB(255, 255, 255));

    gfx_text_c(&font_small, rx + rw / 2, 428, "Stylet, Stick", RGB(135, 150, 170));
    gfx_text_c(&font_small, rx + rw / 2, 448, "ou Gyro [X]", RGB(135, 150, 170));

    if (state == 0) {
        gfx_text_c(&font_body, AX + AW / 2, AY + AH - 90, "Touchez ou appuyez sur A pour lancer", RGB(210, 225, 240));
    } else if (state == 2) {
        gfx_rrect(AX + 150, AY + 165, 350, 108, 16, RGB(18, 22, 32), 238);
        gfx_rrect_outline(AX + 150, AY + 165, 350, 108, 16, 2, RGB(235, 68, 60));
        gfx_text_c(&font_big, AX + AW / 2, AY + 208, "GAME OVER", RGB(255, 255, 255));
        gfx_text_c(&font_body, AX + AW / 2, AY + 250, "[A / +] Rejouer", RGB(195, 210, 225));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x736f6d65u; if (!rng_s) rng_s = 1;
    load_best();
    new_game();
    render();

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;

        if (pr & WUP_PLUS) { new_game(); sfx_tone(440, 660, 40, 7500, 0); }
        if (pr & WUP_X) {
            tilt_on = !tilt_on;
            wup_motion_t m; wup_motion(&m); tilt_zero = (float)m.accel[0];
            sfx_tone(520, 680, 26, 6500, 0);
        }
        if (pr & WUP_A) {
            if (state == 0) { state = 1; sfx_tone(500, 720, 30, 7000, 0); }
            else if (state == 2) { new_game(); }
        }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td) {
            if (!t_was && tx >= 686 && tx <= 838) {
                if (ty >= 246 && ty < 290) { tilt_on = !tilt_on; wup_motion_t m; wup_motion(&m); tilt_zero = (float)m.accel[0]; }
                else if (ty >= 300 && ty < 344) new_game();
                else if (ty >= 354 && ty < 398) break;
            } else if (tx < AX + AW) {
                if (!t_was && state == 0) { state = 1; sfx_tone(500, 720, 30, 7000, 0); }
                else if (!t_was && state == 2) new_game();
                pad_x = (float)tx - pad_w * 0.5f;
            }
        }
        t_was = td;

        /* Stick, D-pad, or Tilt paddle movement */
        if (tilt_on) {
            wup_motion_t m; wup_motion(&m);
            float dx = ((float)m.accel[0] - tilt_zero) / 260.0f;
            if (dx > 1.0f || dx < -1.0f) pad_x += dx;
        }
        int sx = wup_stick(0, 0);
        if (sx > 180 || sx < -180) pad_x += (float)sx / 120.0f;
        if (b & WUP_LEFT)  pad_x -= 8.0f;
        if (b & WUP_RIGHT) pad_x += 8.0f;

        if (pad_x < (float)AX) pad_x = (float)AX;
        if (pad_x + pad_w > (float)(AX + AW)) pad_x = (float)(AX + AW) - pad_w;

        if (wide_ticks > 0 && --wide_ticks == 0) { pad_w = 104.0f; }

        if (state == 0) {
            balls[0].x = pad_x + pad_w * 0.5f;
        } else if (state == 1) {
            int alive_balls = 0;
            for (int i = 0; i < MAX_BALLS; i++) if (balls[i].alive) {
                ball_t *bl = &balls[i];
                bl->x += bl->vx; bl->y += bl->vy;
                if (bl->x - 7 < AX) { bl->x = AX + 7; bl->vx = -bl->vx; sfx_tone(340, 340, 14, 5000, 0); }
                if (bl->x + 7 > AX + AW) { bl->x = AX + AW - 7; bl->vx = -bl->vx; sfx_tone(340, 340, 14, 5000, 0); }
                if (bl->y - 7 < AY) { bl->y = AY + 7; bl->vy = -bl->vy; sfx_tone(340, 340, 14, 5000, 0); }
                if (bl->y > AY + AH + 10) { bl->alive = 0; continue; }

                /* Paddle bounce */
                if (bl->vy > 0 && bl->y + 7 >= AY + AH - 26 && bl->y - 7 <= AY + AH - 12 &&
                    bl->x + 7 >= pad_x && bl->x - 7 <= pad_x + pad_w) {
                    float rel = ((bl->x - pad_x) / pad_w) * 2.0f - 1.0f;
                    bl->vx = rel * 6.2f;
                    bl->vy = -bl->vy;
                    bl->y = (float)(AY + AH - 33);
                    sfx_tone(460, 580, 24, 7500, 0);
                }

                /* Brick collision */
                for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (bricks[r][c]) {
                    float rx0 = (float)(AX + 25 + c * BW + 2), ry0 = (float)(AY + 36 + r * (BH + 6) + 1);
                    float rx1 = rx0 + BW - 4, ry1 = ry0 + BH - 2;
                    if (bl->x + 7 >= rx0 && bl->x - 7 <= rx1 && bl->y + 7 >= ry0 && bl->y - 7 <= ry1) {
                        float ox = (bl->x < (rx0 + rx1) * 0.5f) ? (bl->x + 7 - rx0) : (rx1 - (bl->x - 7));
                        float oy = (bl->y < (ry0 + ry1) * 0.5f) ? (bl->y + 7 - ry0) : (ry1 - (bl->y - 7));
                        if (ox < oy) bl->vx = -bl->vx; else bl->vy = -bl->vy;
                        bricks[r][c]--;
                        score += bricks[r][c] ? 10 : 25;
                        if (score > best_score) { best_score = score; save_best(); }
                        sfx_tone(540 + (ROWS - r) * 65, 700 + (ROWS - r) * 65, 28, 8500, 1);
                        if (!bricks[r][c]) spawn_pu((rx0 + rx1) * 0.5f, (ry0 + ry1) * 0.5f);
                        goto hit_done;
                    }
                }
            hit_done:
                alive_balls++;
            }

            /* Power-ups */
            for (int i = 0; i < MAX_PU; i++) if (pus[i].alive) {
                pus[i].y += 2.8f;
                if (pus[i].y > AY + AH) { pus[i].alive = 0; continue; }
                if (pus[i].y + 10 >= AY + AH - 26 && pus[i].y - 10 <= AY + AH - 12 &&
                    pus[i].x + 16 >= pad_x && pus[i].x - 16 <= pad_x + pad_w) {
                    pus[i].alive = 0;
                    static const int pf[3] = { 659, 880, 1047 }; sfx_arp(pf, 3, 35, 9000, 0);
                    if (pus[i].kind == 0) { pad_w = 152.0f; wide_ticks = 600; }
                    else if (pus[i].kind == 2) { if (lives < 5) lives++; }
                    else {
                        for (int b0 = 0; b0 < MAX_BALLS; b0++) if (balls[b0].alive) {
                            for (int k = 0; k < MAX_BALLS; k++) if (!balls[k].alive) {
                                balls[k] = balls[b0];
                                balls[k].vx = (k & 1) ? -balls[b0].vx : balls[b0].vx * 0.7f + 1.5f;
                                balls[k].alive = 1;
                            }
                            break;
                        }
                    }
                }
            }

            if (!alive_balls) {
                lives--;
                if (lives <= 0) {
                    state = 2;
                    static const int g[3] = { 330, 262, 196 }; sfx_arp(g, 3, 55, 9500, 1);
                } else {
                    sfx_tone(280, 120, 120, 9000, 1);
                    reset_ball();
                }
            } else {
                int rem = 0;
                for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) rem += bricks[r][c];
                if (!rem) {
                    level++;
                    static const int w[4] = { 523, 659, 784, 1047 }; sfx_arp(w, 4, 45, 10000, 0);
                    build_level();
                }
            }
        }
        render();
        wup_sleep(14);
    }

    sfx_close();
    return 0;
}
