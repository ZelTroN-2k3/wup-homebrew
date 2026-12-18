/* Tilt Maze: labyrinthe a bille pilote par l'accelerometre du Wii U GamePad (wup_motion)
 * avec calibration instantanee (Y) et secours stick/croix (pratique aussi en emulateur).
 * 5 niveaux progressifs avec murs, trous pieges, chronometre et effets sonores 48 kHz. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "wup_hw.h"
#include "../common/sfx.h"

WUP_APP("Tilt Maze");

#define MW 17
#define MH 11
#define CS 38
#define BX 24
#define BY 31
#define BALL_R 12

/* '#' wall, '.' floor, 'S' start, 'G' goal, 'O' hole */
static const char *const LEVELS[5][MH] = {
    {
        "#################",
        "#S..#.......#...#",
        "###.#.#####.#.#.#",
        "#...#.#...#...#.#",
        "#.###.#.#.#####.#",
        "#.#...#.#.....#.#",
        "#.#.###.#####.#.#",
        "#.#...O.#...#...#",
        "#.#####.#.#.###.#",
        "#.......#.#...OG#",
        "#################",
    },
    {
        "#################",
        "#S....O.....#...#",
        "#.#########.#.#.#",
        "#.#.......#...#.#",
        "#.#.#####.#####.#",
        "#...#..O#.....#.#",
        "#####.#.#####.#.#",
        "#...#.#...O.#...#",
        "#.#.#.#####.###.#",
        "#.#.....#....O.G#",
        "#################",
    },
    {
        "#################",
        "#S..#...O...#..G#",
        "#.#.#.#####.#.#.#",
        "#.#...#...#.#.#.#",
        "#.#####.#.#.#.#.#",
        "#...O...#...#...#",
        "###.#########.#.#",
        "#...#...O...#.#.#",
        "#.###.#####.#.#.#",
        "#.....#.....O...#",
        "#################",
    },
    {
        "#################",
        "#S..O...#...O...#",
        "#.#####.#.#####.#",
        "#.#...#...#...#.#",
        "#.#.#.#####.#.#.#",
        "#...#...O...#...#",
        "#.#####.#.#####.#",
        "#.#..O..#..O..#.#",
        "#.#.#########.#.#",
        "#.......#....O.G#",
        "#################",
    },
    {
        "#################",
        "#S..#..O..#..O..#",
        "#.#.#.###.#.###.#",
        "#.#...#...#...#.#",
        "#.#####.#####.#.#",
        "#..O..#..O..#...#",
        "#####.#.###.###.#",
        "#...#.#...#...#.#",
        "#.#.#.###.###.#.#",
        "#.#..O....#..O.G#",
        "#################",
    },
};

static int lvl = 0, falls = 0, state = 0; /* 0 play, 1 lvl clear, 2 all clear */
static float bx, by, vx, vy;
static float cal_x, cal_y;
static int use_tilt = 1;
static uint32_t start_ms, lvl_ms;

static void calibrate(void) {
    wup_motion_t m; wup_motion(&m);
    cal_x = (float)m.accel[0];
    cal_y = (float)m.accel[1];
}

static void load_level(int idx) {
    lvl = idx % 5;
    state = 0; vx = vy = 0;
    for (int r = 0; r < MH; r++) for (int c = 0; c < MW; c++) {
        if (LEVELS[lvl][r][c] == 'S') {
            bx = (float)(c * CS + CS / 2);
            by = (float)(r * CS + CS / 2);
        }
    }
    start_ms = wup_us() / 1000u;
    lvl_ms = 0;
}

static int wall_at(int c, int r) {
    if (c < 0 || c >= MW || r < 0 || r >= MH) return 1;
    return LEVELS[lvl][r][c] == '#';
}

static void resolve_walls(void) {
    int c0 = (int)((bx - BALL_R) / CS), c1 = (int)((bx + BALL_R) / CS);
    int r0 = (int)((by - BALL_R) / CS), r1 = (int)((by + BALL_R) / CS);
    int bounced = 0;
    for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) {
        if (!wall_at(c, r)) continue;
        float rx0 = (float)(c * CS), ry0 = (float)(r * CS);
        float rx1 = rx0 + CS, ry1 = ry0 + CS;
        float cx = bx < rx0 ? rx0 : bx > rx1 ? rx1 : bx;
        float cy = by < ry0 ? ry0 : by > ry1 ? ry1 : by;
        float dx = bx - cx, dy = by - cy;
        float d2 = dx * dx + dy * dy;
        if (d2 < (float)(BALL_R * BALL_R)) {
            float d = __builtin_sqrtf(d2);
            if (d < 0.001f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
            float nx = dx / d, ny = dy / d;
            float pen = (float)BALL_R - d;
            bx += nx * pen; by += ny * pen;
            float vn = vx * nx + vy * ny;
            if (vn < 0) {
                vx -= 1.45f * vn * nx;
                vy -= 1.45f * vn * ny;
                if (vn < -2.2f) bounced = 1;
            }
        }
    }
    if (bounced) sfx_tone(190, 120, 22, 5500, 0);
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(26, 20, 16), C24(16, 12, 10));

    /* Wooden maze frame */
    gfx_rrect(BX - 8, BY - 8, MW * CS + 16, MH * CS + 16, 14, RGB(96, 66, 42), 256);
    gfx_fill(BX, BY, MW * CS, MH * CS, RGB(218, 196, 158));

    for (int r = 0; r < MH; r++) for (int c = 0; c < MW; c++) {
        int x = BX + c * CS, y = BY + r * CS;
        char ch = LEVELS[lvl][r][c];
        if (ch == '#') {
            gfx_rrect(x + 1, y + 1, CS - 2, CS - 2, 5, RGB(128, 86, 52), 256);
            gfx_fill(x + 3, y + 3, CS - 6, 4, RGB(158, 112, 72));
        } else if (ch == 'O') {
            gfx_circle(x + CS / 2, y + CS / 2, 14, RGB(18, 16, 16), 256);
            gfx_rrect_outline(x + 5, y + 5, CS - 10, CS - 10, 14, 2, RGB(88, 68, 48));
        } else if (ch == 'G') {
            gfx_rrect(x + 3, y + 3, CS - 6, CS - 6, 7, RGB(46, 185, 96), 256);
            gfx_circle(x + CS / 2, y + CS / 2, 8, RGB(240, 255, 245), 256);
        }
    }

    /* Metallic steel ball with specular highlight */
    int px = BX + (int)bx, py = BY + (int)by;
    gfx_circle(px + 2, py + 3, BALL_R, RGB(60, 50, 38), 120);
    gfx_circle(px, py, BALL_R, RGB(175, 188, 204), 256);
    gfx_circle(px - 4, py - 4, 4, RGB(245, 250, 255), 256);

    /* Right panel (x = 688..838) */
    const int rx = 688, rw = 152;
    gfx_text_c(&font_body, rx + rw / 2, 44, "TILT MAZE", RGB(245, 190, 82));

    char buf[24];
    gfx_rrect(rx, 64, rw, 54, 10, RGB(44, 34, 26), 256);
    gfx_text_c(&font_small, rx + rw / 2, 84, "NIVEAU", RGB(190, 170, 145));
    snprintf(buf, sizeof buf, "%d / 5", lvl + 1);
    gfx_text_c(&font_body, rx + rw / 2, 108, buf, RGB(255, 255, 255));

    gfx_rrect(rx, 128, rw, 54, 10, RGB(44, 34, 26), 256);
    gfx_text_c(&font_small, rx + rw / 2, 148, "TEMPS", RGB(190, 170, 145));
    snprintf(buf, sizeof buf, "%u.%us", (unsigned)(lvl_ms / 1000u), (unsigned)((lvl_ms / 100u) % 10u));
    gfx_text_c(&font_body, rx + rw / 2, 172, buf, RGB(0, 195, 245));

    gfx_rrect(rx, 192, rw, 44, 10, use_tilt ? RGB(0, 150, 200) : RGB(82, 72, 62), 256);
    gfx_text_c(&font_small, rx + rw / 2, 219, use_tilt ? "[X] Capteur: ON" : "[X] Stick/Croix", RGB(255, 255, 255));

    gfx_rrect(rx, 246, rw, 44, 10, RGB(72, 56, 42), 256);
    gfx_text_c(&font_small, rx + rw / 2, 273, "[Y] Calibrer", RGB(245, 235, 220));

    gfx_rrect(rx, 300, rw, 44, 10, RGB(46, 155, 92), 256);
    gfx_text_c(&font_small, rx + rw / 2, 327, "[+] Rejouer", RGB(255, 255, 255));

    gfx_rrect(rx, 354, rw, 44, 10, RGB(185, 55, 50), 256);
    gfx_text_c(&font_small, rx + rw / 2, 381, "[HOME] Quitter", RGB(255, 255, 255));

    snprintf(buf, sizeof buf, "Chutes : %d", falls);
    gfx_text_c(&font_small, rx + rw / 2, 434, buf, RGB(180, 160, 138));

    if (state != 0) {
        gfx_rrect(BX + 120, BY + 150, MW * CS - 240, 118, 16, RGB(28, 36, 30), 238);
        gfx_rrect_outline(BX + 120, BY + 150, MW * CS - 240, 118, 16, 2, RGB(46, 204, 113));
        gfx_text_c(&font_big, BX + MW * CS / 2, BY + 196, state == 2 ? "BRAVO !" : "NIVEAU REUSSI", RGB(46, 230, 130));
        gfx_text_c(&font_body, BX + MW * CS / 2, BY + 240,
                   state == 2 ? "[A] Recommencer" : "[A] Niveau suivant", RGB(240, 248, 244));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    calibrate();
    load_level(0);
    render();

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;

        if (pr & WUP_X) { use_tilt = !use_tilt; sfx_tone(520, 660, 28, 6500, 0); }
        if (pr & WUP_Y) { calibrate(); sfx_tone(640, 820, 35, 7000, 0); }
        if (pr & WUP_PLUS) { load_level(lvl); sfx_tone(420, 580, 35, 6500, 0); }
        if (state && (pr & WUP_A)) { load_level(state == 2 ? 0 : lvl + 1); sfx_tone(480, 740, 45, 7500, 0); }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was) {
            if (tx >= 688 && tx <= 840) {
                if (ty >= 192 && ty < 236) { use_tilt = !use_tilt; sfx_tone(520, 660, 28, 6500, 0); }
                else if (ty >= 246 && ty < 290) { calibrate(); sfx_tone(640, 820, 35, 7000, 0); }
                else if (ty >= 300 && ty < 344) { load_level(lvl); }
                else if (ty >= 354 && ty < 398) break;
            } else if (state) {
                load_level(state == 2 ? 0 : lvl + 1);
            }
        }
        t_was = td;

        if (state == 0) {
            float ax = 0, ay = 0;
            if (use_tilt) {
                wup_motion_t m; wup_motion(&m);
                ax = ((float)m.accel[0] - cal_x) / 3800.0f;
                ay = -((float)m.accel[1] - cal_y) / 3800.0f;
                if (ax > -0.04f && ax < 0.04f) ax = 0;
                if (ay > -0.04f && ay < 0.04f) ay = 0;
            }
            /* Stick and D-pad always work too (great for fine control or wup-emu) */
            int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
            if (sx > 180 || sx < -180) ax += (float)sx / 1400.0f;
            if (sy > 180 || sy < -180) ay -= (float)sy / 1400.0f;
            if (b & WUP_LEFT)  ax -= 0.55f;
            if (b & WUP_RIGHT) ax += 0.55f;
            if (b & WUP_UP)    ay -= 0.55f;
            if (b & WUP_DOWN)  ay += 0.55f;

            vx = (vx + ax * 0.65f) * 0.94f;
            vy = (vy + ay * 0.65f) * 0.94f;
            if (vx > 6.5f) vx = 6.5f; if (vx < -6.5f) vx = -6.5f;
            if (vy > 6.5f) vy = 6.5f; if (vy < -6.5f) vy = -6.5f;

            bx += vx; by += vy;
            resolve_walls();
            lvl_ms = wup_us() / 1000u - start_ms;

            /* Check holes and goal */
            int cc = (int)(bx / CS), cr = (int)(by / CS);
            if (cc >= 0 && cc < MW && cr >= 0 && cr < MH) {
                float cx = (float)(cc * CS + CS / 2), cy = (float)(cr * CS + CS / 2);
                float d2 = (bx - cx) * (bx - cx) + (by - cy) * (by - cy);
                if (LEVELS[lvl][cr][cc] == 'O' && d2 < 12.0f * 12.0f) {
                    falls++;
                    sfx_tone(340, 80, 140, 10000, 1);
                    hw_rumble(1); wup_sleep(60); hw_rumble(0);
                    load_level(lvl);
                } else if (LEVELS[lvl][cr][cc] == 'G' && d2 < 15.0f * 15.0f) {
                    state = (lvl == 4) ? 2 : 1;
                    static const int fan[4] = { 523, 659, 784, 1047 };
                    sfx_arp(fan, 4, 45, 10000, 0);
                }
            }
        }
        render();
        wup_sleep(14);
    }

    sfx_close();
    return 0;
}
