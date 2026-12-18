/* Tetris GamePad pour Wii U GamePad (854x480 RGB565).
 * 7 tetriminos (sac aleatoire 7-bag), piece fantome, piece suivante, reserve (L/R),
 * chute rapide (Haut/A), rotation (X/Y/B), pause (+), meilleur score sauvegarde. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Tetris GamePad");

#define BW 10
#define BH 20
#define CS 22
#define BX 317
#define BY 20

/* 7 pieces x 4 rotations x 4 cells (dx, dy) */
static const int8_t SHAPES[7][4][4][2] = {
    /* I */ { {{0,1},{1,1},{2,1},{3,1}}, {{2,0},{2,1},{2,2},{2,3}}, {{0,2},{1,2},{2,2},{3,2}}, {{1,0},{1,1},{1,2},{1,3}} },
    /* O */ { {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}} },
    /* T */ { {{1,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{2,1},{1,2}}, {{0,1},{1,1},{2,1},{1,2}}, {{1,0},{0,1},{1,1},{1,2}} },
    /* S */ { {{1,0},{2,0},{0,1},{1,1}}, {{1,0},{1,1},{2,1},{2,2}}, {{1,1},{2,1},{0,2},{1,2}}, {{0,0},{0,1},{1,1},{1,2}} },
    /* Z */ { {{0,0},{1,0},{1,1},{2,1}}, {{2,0},{1,1},{2,1},{1,2}}, {{0,1},{1,1},{1,2},{2,2}}, {{1,0},{0,1},{1,1},{0,2}} },
    /* J */ { {{0,0},{0,1},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{1,2}}, {{0,1},{1,1},{2,1},{2,2}}, {{1,0},{1,1},{0,2},{1,2}} },
    /* L */ { {{2,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{1,2},{2,2}}, {{0,1},{1,1},{2,1},{0,2}}, {{0,0},{1,0},{1,1},{1,2}} },
};
static const px_t PCOL[8] = {
    RGB(24, 28, 38),
    RGB(0, 210, 235),   /* I cyan */
    RGB(245, 205, 35),  /* O yellow */
    RGB(170, 75, 225),  /* T purple */
    RGB(46, 204, 113),  /* S green */
    RGB(235, 68, 60),   /* Z red */
    RGB(48, 120, 240),  /* J blue */
    RGB(245, 145, 38),  /* L orange */
};

static uint8_t board[BH][BW];
static int cur_p, cur_r, cur_x, cur_y, next_p, hold_p, hold_used;
static int score, best_score, lines, level, paused, over;
static int bag[7], bag_pos = 7;
static uint32_t rng_s;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }
static int pull_bag(void) {
    if (bag_pos >= 7) {
        for (int i = 0; i < 7; i++) bag[i] = i;
        for (int i = 6; i > 0; i--) { int j = (int)(rnd() % (uint32_t)(i + 1)); int t = bag[i]; bag[i] = bag[j]; bag[j] = t; }
        bag_pos = 0;
    }
    return bag[bag_pos++];
}

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/tetris_gamepad/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save"); lfs_mkdir(&fs_lfs, "/save/tetris_gamepad");
    fs_write("/save/tetris_gamepad/best.dat", &best_score, sizeof best_score);
}

static int fits(int p, int r, int x, int y) {
    for (int i = 0; i < 4; i++) {
        int cx = x + SHAPES[p][r][i][0], cy = y + SHAPES[p][r][i][1];
        if (cx < 0 || cx >= BW || cy >= BH) return 0;
        if (cy >= 0 && board[cy][cx]) return 0;
    }
    return 1;
}

static void spawn(int p) {
    cur_p = p; cur_r = 0; cur_x = 3; cur_y = 0;
    if (!fits(cur_p, cur_r, cur_x, cur_y)) over = 1;
}

static void new_game(void) {
    memset(board, 0, sizeof board);
    score = 0; lines = 0; level = 1; paused = 0; over = 0; hold_p = -1; hold_used = 0; bag_pos = 7;
    next_p = pull_bag();
    spawn(pull_bag());
}

static void lock_piece(void) {
    for (int i = 0; i < 4; i++) {
        int cx = cur_x + SHAPES[cur_p][cur_r][i][0], cy = cur_y + SHAPES[cur_p][cur_r][i][1];
        if (cy >= 0 && cy < BH && cx >= 0 && cx < BW) board[cy][cx] = (uint8_t)(cur_p + 1);
    }
    int cleared = 0;
    for (int r = BH - 1; r >= 0; r--) {
        int full = 1;
        for (int c = 0; c < BW; c++) if (!board[r][c]) { full = 0; break; }
        if (full) {
            for (int rr = r; rr > 0; rr--) memcpy(board[rr], board[rr - 1], BW);
            memset(board[0], 0, BW);
            cleared++; r++;
        }
    }
    if (cleared) {
        static const int PTS[5] = { 0, 100, 300, 500, 800 };
        score += PTS[cleared] * level;
        lines += cleared;
        level = 1 + lines / 10;
        if (score > best_score) { best_score = score; save_best(); }
        if (cleared >= 4) { static const int t4[4] = { 523, 659, 784, 1047 }; sfx_arp(t4, 4, 45, 10500, 1); }
        else { static const int t1[3] = { 523, 659, 784 }; sfx_arp(t1, cleared > 2 ? 3 : 2, 42, 9000, 0); }
    } else {
        sfx_tone(180, 85, 34, 7500, 2);
    }
    hold_used = 0;
    int np = next_p; next_p = pull_bag();
    spawn(np);
    if (over) { static const int g[3] = { 330, 262, 196 }; sfx_arp(g, 3, 55, 9500, 1); }
}

static void try_rotate(int delta) {
    int nr = (cur_r + delta + 4) & 3;
    static const int KICKS[5] = { 0, -1, 1, -2, 2 };
    for (int i = 0; i < 5; i++) {
        if (fits(cur_p, nr, cur_x + KICKS[i], cur_y)) { cur_r = nr; cur_x += KICKS[i]; sfx_tone(460, 680, 22, 6500, 0); return; }
    }
}

static void draw_block(int x, int y, int sz, px_t c, int ghost) {
    if (ghost) {
        gfx_rrect_outline(x + 2, y + 2, sz - 4, sz - 4, 4, 2, c);
    } else {
        gfx_rrect(x + 1, y + 1, sz - 2, sz - 2, 4, c, 256);
        gfx_fill(x + 3, y + 3, sz - 6, 3, RGB(255, 255, 255));
    }
}

static void draw_mini(int cx, int cy, int p) {
    if (p < 0) return;
    for (int i = 0; i < 4; i++) {
        int x = cx + SHAPES[p][0][i][0] * 22 - 44;
        int y = cy + SHAPES[p][0][i][1] * 22 - 22;
        draw_block(x, y, 22, PCOL[p + 1], 0);
    }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 18, 28), C24(8, 10, 16));

    /* Left panel: Hold + Controls */
    gfx_text_c(&font_big, 155, 58, "TETRIS", RGB(0, 185, 240));
    gfx_rrect(55, 86, 200, 114, 14, RGB(24, 30, 44), 256);
    gfx_text_c(&font_small, 155, 112, "RESERVE [L/R]", RGB(150, 165, 185));
    draw_mini(155, 158, hold_p);

    gfx_rrect(55, 220, 200, 232, 14, RGB(24, 30, 44), 256);
    gfx_text_c(&font_small, 155, 252, "COMMANDES", RGB(0, 185, 240));
    gfx_text_c(&font_small, 155, 284, "Gauche/Droite : Bouger", RGB(210, 220, 232));
    gfx_text_c(&font_small, 155, 312, "X / B / Y : Tourner", RGB(210, 220, 232));
    gfx_text_c(&font_small, 155, 340, "Haut / A : Chute", RGB(210, 220, 232));
    gfx_text_c(&font_small, 155, 368, "Bas : Accelerer", RGB(210, 220, 232));
    gfx_text_c(&font_small, 155, 396, "+ : Pause", RGB(210, 220, 232));
    gfx_text_c(&font_small, 155, 424, "HOME : Quitter", RGB(230, 120, 120));

    /* Center playfield: 10x20 cells of 22px = 220x440 */
    gfx_rrect(BX - 6, BY - 6, BW * CS + 12, BH * CS + 12, 10, RGB(44, 54, 74), 256);
    gfx_fill(BX, BY, BW * CS, BH * CS, RGB(16, 20, 28));
    for (int r = 0; r < BH; r++) for (int c = 0; c < BW; c++) {
        if (board[r][c]) draw_block(BX + c * CS, BY + r * CS, CS, PCOL[board[r][c]], 0);
        else gfx_fill(BX + c * CS + CS / 2, BY + r * CS + CS / 2, 1, 1, RGB(34, 42, 56));
    }
    if (!over) {
        /* Ghost piece */
        int gy = cur_y;
        while (fits(cur_p, cur_r, cur_x, gy + 1)) gy++;
        if (gy > cur_y) {
            for (int i = 0; i < 4; i++) {
                int cx = cur_x + SHAPES[cur_p][cur_r][i][0], cy = gy + SHAPES[cur_p][cur_r][i][1];
                if (cy >= 0) draw_block(BX + cx * CS, BY + cy * CS, CS, PCOL[cur_p + 1], 1);
            }
        }
        /* Active piece */
        for (int i = 0; i < 4; i++) {
            int cx = cur_x + SHAPES[cur_p][cur_r][i][0], cy = cur_y + SHAPES[cur_p][cur_r][i][1];
            if (cy >= 0) draw_block(BX + cx * CS, BY + cy * CS, CS, PCOL[cur_p + 1], 0);
        }
    }

    /* Right panel: Next + Score/Level/Lines/Best */
    const int rx = 590;
    gfx_rrect(rx, 24, 210, 114, 14, RGB(24, 30, 44), 256);
    gfx_text_c(&font_small, rx + 105, 50, "SUIVANTE", RGB(150, 165, 185));
    draw_mini(rx + 105, 96, next_p);

    char buf[24];
    const struct { const char *lbl; int val; px_t col; } STATS[4] = {
        { "SCORE", score, RGB(255, 255, 255) },
        { "MEILLEUR", best_score, RGB(250, 200, 60) },
        { "NIVEAU", level, RGB(0, 195, 245) },
        { "LIGNES", lines, RGB(46, 204, 113) },
    };
    for (int i = 0; i < 4; i++) {
        int y = 154 + i * 74;
        gfx_rrect(rx, y, 210, 64, 12, RGB(24, 30, 44), 256);
        gfx_text_c(&font_small, rx + 105, y + 22, STATS[i].lbl, RGB(150, 165, 185));
        snprintf(buf, sizeof buf, "%d", STATS[i].val);
        gfx_text_c(&font_body, rx + 105, y + 50, buf, STATS[i].col);
    }

    if (paused || over) {
        gfx_rrect(BX + 10, BY + 165, BW * CS - 20, 108, 14, RGB(18, 22, 32), 235);
        gfx_rrect_outline(BX + 10, BY + 165, BW * CS - 20, 108, 14, 2, over ? RGB(235, 68, 60) : RGB(0, 185, 240));
        gfx_text_c(&font_body, BX + BW * CS / 2, BY + 206, over ? "GAME OVER" : "PAUSE", RGB(255, 255, 255));
        gfx_text_c(&font_small, BX + BW * CS / 2, BY + 242, over ? "[+] Rejouer" : "[+] Reprendre", RGB(180, 195, 210));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x243f6a88u; if (!rng_s) rng_s = 1;
    load_best();
    new_game();
    render();

    unsigned prev_b = wup_buttons();
    uint32_t last_drop = wup_us() / 1000u, last_rep = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        int dirty = 0;
        uint32_t now = wup_us() / 1000u;

        if (pr & WUP_PLUS) {
            if (over) new_game(); else paused = !paused;
            last_drop = now; dirty = 1;
        }
        if (!paused && !over) {
            if (pr & WUP_LEFT) { if (fits(cur_p, cur_r, cur_x - 1, cur_y)) { cur_x--; sfx_tone(320, 320, 14, 4800, 1); dirty = 1; } last_rep = now + 140; }
            else if (pr & WUP_RIGHT) { if (fits(cur_p, cur_r, cur_x + 1, cur_y)) { cur_x++; sfx_tone(320, 320, 14, 4800, 1); dirty = 1; } last_rep = now + 140; }
            else if ((b & WUP_LEFT) && (int32_t)(now - last_rep) >= 0) { if (fits(cur_p, cur_r, cur_x - 1, cur_y)) { cur_x--; sfx_tone(320, 320, 12, 4000, 1); dirty = 1; } last_rep = now + 65; }
            else if ((b & WUP_RIGHT) && (int32_t)(now - last_rep) >= 0) { if (fits(cur_p, cur_r, cur_x + 1, cur_y)) { cur_x++; sfx_tone(320, 320, 12, 4000, 1); dirty = 1; } last_rep = now + 65; }

            if (pr & (WUP_X | WUP_B)) { try_rotate(1); dirty = 1; }
            if (pr & WUP_Y) { try_rotate(-1); dirty = 1; }
            if ((pr & (WUP_L | WUP_R)) && !hold_used) {
                int prev = hold_p; hold_p = cur_p; hold_used = 1;
                if (prev >= 0) spawn(prev); else { int np = next_p; next_p = pull_bag(); spawn(np); }
                sfx_tone(520, 390, 32, 6500, 0);
                dirty = 1;
            }
            if (pr & (WUP_UP | WUP_A)) {
                int d = 0;
                while (fits(cur_p, cur_r, cur_x, cur_y + 1)) { cur_y++; d++; }
                score += d * 2;
                if (score > best_score) { best_score = score; save_best(); }
                sfx_tone(240, 70, 38, 10500, 2);
                lock_piece(); last_drop = now; dirty = 1;
            }

            uint32_t interval = (level >= 10) ? 100u : (uint32_t)(650 - (level - 1) * 60);
            if (b & WUP_DOWN) interval = 55u;
            if (now - last_drop >= interval) {
                last_drop = now;
                if (fits(cur_p, cur_r, cur_x, cur_y + 1)) {
                    cur_y++;
                    if (b & WUP_DOWN) score++;
                } else {
                    lock_piece();
                }
                dirty = 1;
            }
        }
        if (dirty) render();
        else wup_sleep(16);
    }
    sfx_close();
    return 0;
}
