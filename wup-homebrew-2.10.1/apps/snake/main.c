/* Snake GamePad pour Wii U GamePad (854x480 RGB565).
 * Jouable a la croix directionnelle, au stick gauche OU au tactile (glisser / boutons),
 * pommes normales + pommes dorees bonus, vitesse progressive, pause (+), meilleur score. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Snake GamePad");

#define GW 26
#define GH 18
#define CS 24
#define BX 24
#define BY 24

static int sx[GW * GH], sy[GW * GH], slen;
static int dir_x, dir_y, next_dx, next_dy;
static int ax, ay, gx, gy, gold_ttl;
static int score, best_score, paused, over;
static uint32_t rng_s;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/snake_gamepad/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save"); lfs_mkdir(&fs_lfs, "/save/snake_gamepad");
    fs_write("/save/snake_gamepad/best.dat", &best_score, sizeof best_score);
}

static int on_snake(int x, int y) {
    for (int i = 0; i < slen; i++) if (sx[i] == x && sy[i] == y) return 1;
    return 0;
}
static void place_food(int *fx, int *fy) {
    for (int tries = 0; tries < 200; tries++) {
        int x = (int)(rnd() % GW), y = (int)(rnd() % GH);
        if (!on_snake(x, y) && !(x == ax && y == ay)) { *fx = x; *fy = y; return; }
    }
}

static void new_game(void) {
    slen = 4;
    for (int i = 0; i < slen; i++) { sx[i] = 10 - i; sy[i] = 9; }
    dir_x = next_dx = 1; dir_y = next_dy = 0;
    score = 0; paused = 0; over = 0; gold_ttl = 0; gx = -1; gy = -1;
    place_food(&ax, &ay);
}

static void set_dir(int dx, int dy) {
    if (dx == -dir_x && dy == -dir_y) return;
    if (dx == next_dx && dy == next_dy) return;
    next_dx = dx; next_dy = dy;
    sfx_tone(280, 320, 12, 3800, 0);
}

static void step_snake(void) {
    dir_x = next_dx; dir_y = next_dy;
    int nx = sx[0] + dir_x, ny = sy[0] + dir_y;
    if (nx < 0 || nx >= GW || ny < 0 || ny >= GH) { over = 1; sfx_tone(280, 90, 160, 10000, 1); return; }
    for (int i = 0; i < slen - 1; i++) if (sx[i] == nx && sy[i] == ny) { over = 1; sfx_tone(280, 90, 160, 10000, 1); return; }

    int ate = (nx == ax && ny == ay);
    int ate_gold = (gold_ttl > 0 && nx == gx && ny == gy);
    if ((ate || ate_gold) && slen < GW * GH) slen++;
    for (int i = slen - 1; i > 0; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
    sx[0] = nx; sy[0] = ny;

    if (ate) {
        score += 10;
        if (score > best_score) { best_score = score; save_best(); }
        sfx_tone(520, 880, 50, 9500, 0);
        place_food(&ax, &ay);
        if (gold_ttl == 0 && (rnd() % 5) == 0) { place_food(&gx, &gy); gold_ttl = 38; }
    } else if (ate_gold) {
        score += 30;
        if (score > best_score) { best_score = score; save_best(); }
        static const int ga[4] = { 659, 784, 988, 1319 };
        sfx_arp(ga, 4, 40, 10000, 0);
        gold_ttl = 0; gx = gy = -1;
    }
    if (gold_ttl > 0 && --gold_ttl == 0) { gx = gy = -1; }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(12, 20, 18), C24(8, 12, 12));

    /* Arena: 26x18 cells of 24px = 624x432 at (24, 24) */
    gfx_rrect(BX - 6, BY - 6, GW * CS + 12, GH * CS + 12, 12, RGB(34, 62, 50), 256);
    for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
        px_t bg = ((r + c) & 1) ? RGB(18, 28, 24) : RGB(22, 34, 29);
        gfx_fill(BX + c * CS, BY + r * CS, CS, CS, bg);
    }

    /* Apple + Golden apple */
    gfx_circle(BX + ax * CS + CS / 2, BY + ay * CS + CS / 2, CS / 2 - 3, RGB(235, 62, 58), 256);
    gfx_circle(BX + ax * CS + CS / 2 - 3, BY + ay * CS + CS / 2 - 3, 3, RGB(255, 190, 185), 256);
    if (gold_ttl > 0 && gx >= 0) {
        gfx_circle(BX + gx * CS + CS / 2, BY + gy * CS + CS / 2, CS / 2 - 2, RGB(250, 205, 42), 256);
    }

    /* Snake */
    for (int i = slen - 1; i >= 0; i--) {
        int x = BX + sx[i] * CS + 2, y = BY + sy[i] * CS + 2, s = CS - 4;
        px_t c = (i == 0) ? RGB(64, 235, 138) : (i & 1) ? RGB(38, 190, 104) : RGB(30, 165, 90);
        gfx_rrect(x, y, s, s, 6, c, 256);
    }
    /* Eyes on head */
    gfx_circle(BX + sx[0] * CS + CS / 2 + dir_x * 4 - dir_y * 4, BY + sy[0] * CS + CS / 2 + dir_y * 4 - dir_x * 4, 2, RGB(10, 18, 14), 256);
    gfx_circle(BX + sx[0] * CS + CS / 2 + dir_x * 4 + dir_y * 4, BY + sy[0] * CS + CS / 2 + dir_y * 4 + dir_x * 4, 2, RGB(10, 18, 14), 256);

    /* Right panel (x = 668..834) */
    const int rx = 668, rw = 166;
    gfx_text_c(&font_big, rx + rw / 2, 54, "SNAKE", RGB(64, 235, 138));
    char buf[24];
    gfx_rrect(rx, 76, rw, 66, 12, RGB(22, 34, 30), 256);
    gfx_text_c(&font_small, rx + rw / 2, 98, "SCORE", RGB(145, 175, 160));
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_big, rx + rw / 2, 132, buf, RGB(255, 255, 255));

    gfx_rrect(rx, 154, rw, 66, 12, RGB(22, 34, 30), 256);
    gfx_text_c(&font_small, rx + rw / 2, 176, "MEILLEUR", RGB(145, 175, 160));
    snprintf(buf, sizeof buf, "%d", best_score);
    gfx_text_c(&font_big, rx + rw / 2, 210, buf, RGB(250, 205, 42));

    gfx_rrect(rx, 244, rw, 46, 10, RGB(0, 150, 200), 256);
    gfx_text_c(&font_small, rx + rw / 2, 272, paused ? "[+] Reprendre" : "[+] Pause", RGB(255, 255, 255));

    gfx_rrect(rx, 302, rw, 46, 10, RGB(46, 155, 92), 256);
    gfx_text_c(&font_small, rx + rw / 2, 330, "[Y] Nouveau", RGB(255, 255, 255));

    gfx_rrect(rx, 360, rw, 46, 10, RGB(185, 55, 50), 256);
    gfx_text_c(&font_small, rx + rw / 2, 388, "[HOME] Quitter", RGB(255, 255, 255));

    gfx_text_c(&font_small, rx + rw / 2, 434, "Croix, Stick ou", RGB(130, 160, 145));
    gfx_text_c(&font_small, rx + rw / 2, 454, "glisser au stylet", RGB(130, 160, 145));

    if (paused || over) {
        gfx_rrect(BX + 140, BY + 150, 344, 120, 16, RGB(16, 24, 20), 235);
        gfx_rrect_outline(BX + 140, BY + 150, 344, 120, 16, 2, over ? RGB(235, 62, 58) : RGB(64, 235, 138));
        gfx_text_c(&font_big, BX + GW * CS / 2, BY + 198, over ? "GAME OVER" : "PAUSE", RGB(255, 255, 255));
        gfx_text_c(&font_body, BX + GW * CS / 2, BY + 244, over ? "[+] Rejouer" : "[+] Reprendre", RGB(180, 210, 195));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x517cc1b7u; if (!rng_s) rng_s = 1;
    load_best();
    new_game();
    render();

    unsigned prev_b = wup_buttons();
    uint32_t last_step = wup_us() / 1000u;
    int t_was = 0, swiping = 0, sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;
        int dirty = 0;
        uint32_t now = wup_us() / 1000u;

        if (pr & WUP_PLUS) { if (over) new_game(); else paused = !paused; last_step = now; dirty = 1; }
        if (pr & WUP_Y) { new_game(); last_step = now; dirty = 1; }

        if (!paused && !over) {
            if (pr & WUP_LEFT) set_dir(-1, 0);
            else if (pr & WUP_RIGHT) set_dir(1, 0);
            else if (pr & WUP_UP) set_dir(0, -1);
            else if (pr & WUP_DOWN) set_dir(0, 1);
            else {
                int ax_s = wup_stick(0, 0), ay_s = wup_stick(0, 1);
                if (ax_s < -650) set_dir(-1, 0);
                else if (ax_s > 650) set_dir(1, 0);
                else if (ay_s > 650) set_dir(0, -1);
                else if (ay_s < -650) set_dir(0, 1);
            }
        }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was) {
            if (tx >= 668 && tx <= 834) {
                if (ty >= 244 && ty < 290) { if (over) new_game(); else paused = !paused; last_step = now; dirty = 1; }
                else if (ty >= 302 && ty < 348) { new_game(); last_step = now; dirty = 1; }
                else if (ty >= 360 && ty < 406) break;
            } else { swiping = 1; sx0 = sx1 = tx; sy0 = sy1 = ty; }
        } else if (td && swiping) {
            sx1 = tx; sy1 = ty;
            int dx = sx1 - sx0, dy = sy1 - sy0;
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            if (adx > 26 || ady > 26) {
                if (adx > ady) set_dir(dx < 0 ? -1 : 1, 0);
                else set_dir(0, dy < 0 ? -1 : 1);
                sx0 = sx1; sy0 = sy1;
            }
        } else if (!td) swiping = 0;
        t_was = td;

        if (!paused && !over) {
            uint32_t spd = 145u;
            if (score >= 50) spd = 125u;
            if (score >= 120) spd = 105u;
            if (score >= 220) spd = 88u;
            if (now - last_step >= spd) { last_step = now; step_snake(); dirty = 1; }
        }
        if (dirty) render();
        else wup_sleep(12);
    }
    sfx_close();
    return 0;
}
