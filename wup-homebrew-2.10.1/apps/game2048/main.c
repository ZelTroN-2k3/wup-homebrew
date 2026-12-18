/* 2048 GamePad: jeu 2048 pour Wii U GamePad (854x480 RGB565).
 * Jouable a la croix directionnelle, au stick gauche OU en glissant le stylet/doigt !
 * Meilleur score sauvegarde dans /save/game_2048/best.dat, annulation 1 coup (X). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("2048 GamePad");

static int grid[4][4], prev_grid[4][4];
static int score, best_score, prev_score, can_undo, won, won_ack, over;
static uint32_t rng_state;

static uint32_t rnd(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/game_2048/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/game_2048");
    fs_write("/save/game_2048/best.dat", &best_score, sizeof best_score);
}

static void spawn_tile(void) {
    int empty[16][2], n = 0;
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++)
        if (!grid[r][c]) { empty[n][0] = r; empty[n][1] = c; n++; }
    if (!n) return;
    int k = (int)(rnd() % (uint32_t)n);
    grid[empty[k][0]][empty[k][1]] = (rnd() % 10 == 0) ? 4 : 2;
}

static int has_moves(void) {
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
        if (!grid[r][c]) return 1;
        if (r < 3 && grid[r][c] == grid[r + 1][c]) return 1;
        if (c < 3 && grid[r][c] == grid[r][c + 1]) return 1;
    }
    return 0;
}

static void new_game(void) {
    memset(grid, 0, sizeof grid);
    score = 0; can_undo = 0; won = 0; won_ack = 0; over = 0;
    spawn_tile(); spawn_tile();
}

/* dir: 0=left, 1=right, 2=up, 3=down */
static int do_move(int dir) {
    int bak[4][4];
    memcpy(bak, grid, sizeof bak);
    int bak_score = score;
    int moved = 0, max_merge = 0;

    for (int i = 0; i < 4; i++) {
        int line[4];
        for (int j = 0; j < 4; j++) {
            int r = dir < 2 ? i : (dir == 2 ? j : 3 - j);
            int c = dir < 2 ? (dir == 0 ? j : 3 - j) : i;
            line[j] = grid[r][c];
        }
        int out[4] = { 0, 0, 0, 0 }, o = 0;
        for (int j = 0; j < 4; j++) if (line[j]) {
            if (o > 0 && out[o - 1] == line[j]) {
                out[o - 1] *= 2;
                score += out[o - 1];
                if (out[o - 1] > max_merge) max_merge = out[o - 1];
                if (out[o - 1] >= 2048) won = 1;
                out[o - 1] = -out[o - 1];   /* mark merged this turn */
            } else {
                out[o++] = line[j];
            }
        }
        for (int j = 0; j < 4; j++) if (out[j] < 0) out[j] = -out[j];
        for (int j = 0; j < 4; j++) {
            int r = dir < 2 ? i : (dir == 2 ? j : 3 - j);
            int c = dir < 2 ? (dir == 0 ? j : 3 - j) : i;
            if (grid[r][c] != out[j]) moved = 1;
            grid[r][c] = out[j];
        }
    }

    if (!moved) return 0;
    memcpy(prev_grid, bak, sizeof prev_grid);
    prev_score = bak_score;
    can_undo = 1;
    if (score > best_score) { best_score = score; save_best(); }
    spawn_tile();
    if (!has_moves()) over = 1;
    if (over) { static const int g[3] = { 392, 330, 262 }; sfx_arp(g, 3, 55, 9000, 0); }
    else if (won && !won_ack) { static const int w[4] = { 523, 659, 784, 1047 }; sfx_arp(w, 4, 45, 9500, 0); }
    else if (max_merge > 0) {
        int lvl = 0; for (int v = max_merge; v > 4 && lvl < 9; v >>= 1) lvl++;
        static const int f[10] = { 440, 494, 554, 587, 659, 740, 831, 880, 988, 1047 };
        sfx_tone(f[lvl], f[lvl] + 120, 55, 9500, 0);
    } else {
        sfx_tone(230, 310, 26, 6500, 0);
    }
    return 1;
}

static px_t tile_bg(int v) {
    switch (v) {
    case 0:    return RGB(205, 193, 180);
    case 2:    return RGB(238, 228, 218);
    case 4:    return RGB(237, 224, 200);
    case 8:    return RGB(242, 177, 121);
    case 16:   return RGB(245, 149, 99);
    case 32:   return RGB(246, 124, 95);
    case 64:   return RGB(246, 94, 59);
    case 128:  return RGB(237, 207, 114);
    case 256:  return RGB(237, 204, 97);
    case 512:  return RGB(237, 200, 80);
    case 1024: return RGB(237, 197, 63);
    case 2048: return RGB(237, 194, 46);
    default:   return RGB(60, 58, 50);
    }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(250, 248, 239), C24(238, 233, 218));

    /* Board on the left: 432x432 at (28, 24) */
    const int bx = 28, by = 24, bsz = 432, gap = 12, tsz = (bsz - gap * 5) / 4; /* 93 px */
    gfx_rrect(bx, by, bsz, bsz, 16, RGB(187, 173, 160), 256);
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            int v = grid[r][c];
            int x = bx + gap + c * (tsz + gap), y = by + gap + r * (tsz + gap);
            gfx_rrect(x, y, tsz, tsz, 10, tile_bg(v), 256);
            if (v) {
                char s[12]; snprintf(s, sizeof s, "%d", v);
                px_t fg = v <= 4 ? RGB(119, 110, 101) : RGB(249, 246, 242);
                const font_t *f = v < 1000 ? &font_big : &font_body;
                int dy = v < 1000 ? 59 : 54;
                gfx_text_c(f, x + tsz / 2, y + dy, s, fg);
            }
        }
    }

    /* Right panel at x = 492..826 */
    const int px = 492, pw = 334;
    gfx_text(&font_big, px, 68, "2048", RGB(119, 110, 101));
    gfx_text(&font_small, px, 96, "Croix, Stick ou Glisser au stylet", RGB(145, 134, 122));

    /* Score & Best boxes */
    char buf[24];
    gfx_rrect(px, 118, 160, 74, 12, RGB(187, 173, 160), 256);
    gfx_text_c(&font_small, px + 80, 144, "SCORE", RGB(238, 228, 218));
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_big, px + 80, 180, buf, RGB(255, 255, 255));

    gfx_rrect(px + 174, 118, 160, 74, 12, RGB(187, 173, 160), 256);
    gfx_text_c(&font_small, px + 254, 144, "MEILLEUR", RGB(238, 228, 218));
    snprintf(buf, sizeof buf, "%d", best_score);
    gfx_text_c(&font_big, px + 254, 180, buf, RGB(255, 255, 255));

    /* Action buttons (touchable + hardware keys) */
    gfx_rrect(px, 222, pw, 52, 12, RGB(143, 122, 102), 256);
    gfx_text_c(&font_body, px + pw / 2, 255, "[+]  Nouvelle partie", RGB(255, 255, 255));

    gfx_rrect(px, 288, pw, 52, 12, can_undo ? RGB(0, 150, 200) : RGB(195, 187, 178), 256);
    gfx_text_c(&font_body, px + pw / 2, 321, "[X]  Annuler le coup", RGB(255, 255, 255));

    gfx_rrect(px, 354, pw, 52, 12, RGB(196, 68, 60), 256);
    gfx_text_c(&font_body, px + pw / 2, 387, "[HOME]  Quitter", RGB(255, 255, 255));

    if ((won && !won_ack) || over) {
        gfx_rrect(bx, by, bsz, bsz, 16, over ? RGB(240, 232, 220) : RGB(237, 194, 46), 205);
        gfx_text_c(&font_big, bx + bsz / 2, by + 190, over ? "Perdu !" : "2048 !", over ? RGB(119, 110, 101) : RGB(255, 255, 255));
        gfx_text_c(&font_body, bx + bsz / 2, by + 245,
                   over ? "Appuyez sur + pour rejouer" : "A pour continuer  /  + rejouer",
                   over ? RGB(119, 110, 101) : RGB(255, 255, 255));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_state = wup_us() ^ 0x9e3779b9u;
    if (!rng_state) rng_state = 0x12345678u;
    load_best();
    new_game();
    render();

    unsigned prev_b = wup_buttons();
    int stick_armed = 1, swiping = 0, sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0, t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;
        int dirty = 0, dir = -1;

        if (pr & WUP_PLUS) { new_game(); sfx_tone(420, 620, 45, 7500, 0); dirty = 1; }
        if ((pr & WUP_A) && won && !won_ack) { won_ack = 1; dirty = 1; }
        if ((pr & WUP_X) && can_undo) {
            memcpy(grid, prev_grid, sizeof grid);
            score = prev_score; can_undo = 0; over = 0; sfx_tone(480, 290, 45, 7500, 0); dirty = 1;
        }

        if (!over && !(won && !won_ack)) {
            if (pr & WUP_LEFT) dir = 0;
            else if (pr & WUP_RIGHT) dir = 1;
            else if (pr & WUP_UP) dir = 2;
            else if (pr & WUP_DOWN) dir = 3;
            else {
                int ax = wup_stick(0, 0), ay = wup_stick(0, 1);
                if (stick_armed) {
                    if (ax < -650) { dir = 0; stick_armed = 0; }
                    else if (ax > 650) { dir = 1; stick_armed = 0; }
                    else if (ay > 650) { dir = 2; stick_armed = 0; }
                    else if (ay < -650) { dir = 3; stick_armed = 0; }
                } else if (ax > -300 && ax < 300 && ay > -300 && ay < 300) {
                    stick_armed = 1;
                }
            }
        }

        /* Touch: swipe on board OR tap buttons on right panel */
        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was) {
            if (tx >= 492 && tx <= 826) {
                if (ty >= 222 && ty < 274) { new_game(); sfx_tone(420, 620, 45, 7500, 0); dirty = 1; }
                else if (ty >= 288 && ty < 340 && can_undo) {
                    memcpy(grid, prev_grid, sizeof grid);
                    score = prev_score; can_undo = 0; over = 0; sfx_tone(480, 290, 45, 7500, 0); dirty = 1;
                } else if (ty >= 354 && ty < 406) break;
            } else if (won && !won_ack) {
                won_ack = 1; dirty = 1;
            } else {
                swiping = 1; sx0 = sx1 = tx; sy0 = sy1 = ty;
            }
        } else if (td && swiping) {
            sx1 = tx; sy1 = ty;
        } else if (!td && swiping) {
            swiping = 0;
            int dx = sx1 - sx0, dy = sy1 - sy0;
            int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            if (!over && (adx > 36 || ady > 36)) {
                if (adx > ady) dir = dx < 0 ? 0 : 1;
                else dir = dy < 0 ? 2 : 3;
            }
        }
        t_was = td;

        if (dir >= 0 && do_move(dir)) dirty = 1;
        if (dirty) render();
        else wup_sleep(16);
    }
    sfx_close();
    return 0;
}
