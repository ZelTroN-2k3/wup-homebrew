/* Demineur au stylet pour Wii U GamePad (854x480 RGB565).
 * 3 difficultes (Facile 9x9, Moyen 15x10, Difficile 18x11), premier clic toujours sur,
 * propagation automatique des zeros, mode Drapeau tactile ou en maintenant L/R. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Demineur");

#define MAX_W 18
#define MAX_H 11

static const struct { const char *name; int w, h, mines; } DIFF[3] = {
    { "Facile",    9,  9, 10 },
    { "Moyen",    15, 10, 28 },
    { "Difficile",18, 11, 45 },
};

static uint8_t mine[MAX_H][MAX_W], rev[MAX_H][MAX_W], flg[MAX_H][MAX_W], adj[MAX_H][MAX_W];
static int diff_idx = 0, gw, gh, gmines, placed, state; /* state: 0 play, 1 win, -1 lose */
static int flag_mode = 0, flags_left = 0;
static uint32_t start_ms, elapsed_s, rng_s;
static int bx0, by0, cell_sz;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void new_board(void) {
    gw = DIFF[diff_idx].w; gh = DIFF[diff_idx].h; gmines = DIFF[diff_idx].mines;
    memset(mine, 0, sizeof mine); memset(rev, 0, sizeof rev); memset(flg, 0, sizeof flg); memset(adj, 0, sizeof adj);
    placed = 0; state = 0; flags_left = gmines; elapsed_s = 0; start_ms = 0;
    int max_w = 640 / gw, max_h = 440 / gh;
    cell_sz = max_w < max_h ? max_w : max_h;
    if (cell_sz > 46) cell_sz = 46;
    bx0 = 20 + (640 - gw * cell_sz) / 2;
    by0 = 20 + (440 - gh * cell_sz) / 2;
}

static void place_mines(int safe_r, int safe_c) {
    int n = 0;
    while (n < gmines) {
        int r = (int)(rnd() % (uint32_t)gh), c = (int)(rnd() % (uint32_t)gw);
        if (mine[r][c]) continue;
        if (r >= safe_r - 1 && r <= safe_r + 1 && c >= safe_c - 1 && c <= safe_c + 1) continue;
        mine[r][c] = 1; n++;
    }
    for (int r = 0; r < gh; r++) for (int c = 0; c < gw; c++) {
        int k = 0;
        for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < gh && nc >= 0 && nc < gw && mine[nr][nc]) k++;
        }
        adj[r][c] = (uint8_t)k;
    }
    placed = 1;
    start_ms = wup_us() / 1000u;
}

static void reveal_cell(int sr, int sc) {
    if (state || sr < 0 || sr >= gh || sc < 0 || sc >= gw || rev[sr][sc] || flg[sr][sc]) return;
    if (!placed) place_mines(sr, sc);
    if (mine[sr][sc]) {
        state = -1;
        for (int r = 0; r < gh; r++) for (int c = 0; c < gw; c++) if (mine[r][c]) rev[r][c] = 1;
        sfx_tone(180, 45, 180, 14000, 2);
        return;
    }
    /* Iterative flood-fill */
    int q[MAX_W * MAX_H][2], qh = 0, qt = 0;
    rev[sr][sc] = 1; q[qt][0] = sr; q[qt][1] = sc; qt++;
    while (qh < qt) {
        int r = q[qh][0], c = q[qh][1]; qh++;
        if (adj[r][c] != 0) continue;
        for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < gh && nc >= 0 && nc < gw && !rev[nr][nc] && !flg[nr][nc] && !mine[nr][nc]) {
                rev[nr][nc] = 1; q[qt][0] = nr; q[qt][1] = nc; qt++;
            }
        }
    }
    /* Win check */
    int safe_left = 0;
    for (int r = 0; r < gh; r++) for (int c = 0; c < gw; c++) if (!mine[r][c] && !rev[r][c]) safe_left++;
    if (!safe_left) {
        state = 1; flags_left = 0;
        for (int r = 0; r < gh; r++) for (int c = 0; c < gw; c++) if (mine[r][c]) flg[r][c] = 1;
        static const int w[4] = { 523, 659, 784, 1047 }; sfx_arp(w, 4, 45, 9500, 0);
    } else if (qt > 1) {
        sfx_tone(420, 860, 70, 8500, 0);
    } else {
        sfx_tone(520, 620, 24, 7000, 0);
    }
}

static void toggle_flag(int r, int c) {
    if (state || r < 0 || r >= gh || c < 0 || c >= gw || rev[r][c]) return;
    flg[r][c] = !flg[r][c];
    flags_left += flg[r][c] ? -1 : 1;
    sfx_tone(flg[r][c] ? 640 : 620, flg[r][c] ? 840 : 420, 22, 6500, 1);
}

static px_t num_col(int n) {
    static const px_t C[9] = {
        0, RGB(33, 150, 243), RGB(46, 160, 67), RGB(229, 57, 53), RGB(63, 81, 181),
        RGB(156, 39, 176), RGB(0, 151, 167), RGB(33, 33, 33), RGB(117, 117, 117)
    };
    return (n >= 1 && n <= 8) ? C[n] : RGB(240, 240, 240);
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(22, 26, 34), C24(14, 17, 22));

    /* Board frame */
    gfx_rrect(bx0 - 6, by0 - 6, gw * cell_sz + 12, gh * cell_sz + 12, 12, RGB(36, 44, 58), 256);
    for (int r = 0; r < gh; r++) {
        for (int c = 0; c < gw; c++) {
            int x = bx0 + c * cell_sz + 1, y = by0 + r * cell_sz + 1, s = cell_sz - 2;
            if (rev[r][c]) {
                if (mine[r][c]) {
                    gfx_rrect(x, y, s, s, 5, RGB(210, 48, 48), 256);
                    gfx_circle(x + s / 2, y + s / 2, s / 4, RGB(20, 20, 24), 256);
                } else {
                    gfx_rrect(x, y, s, s, 5, RGB(228, 232, 238), 256);
                    if (adj[r][c]) {
                        char t[2] = { (char)('0' + adj[r][c]), 0 };
                        gfx_text_c(&font_body, x + s / 2, y + s / 2 + 7, t, num_col(adj[r][c]));
                    }
                }
            } else {
                gfx_rrect(x, y, s, s, 6, RGB(74, 88, 112), 256);
                gfx_rrect(x + 2, y + 2, s - 4, s - 4, 5, RGB(92, 108, 134), 256);
                if (flg[r][c]) {
                    /* Crisp red flag */
                    gfx_fill(x + s / 2 - 1, y + s / 4, 2, s / 2 + 2, RGB(245, 245, 250));
                    gfx_rrect(x + s / 2, y + s / 4, s / 3, s / 4, 2, RGB(235, 58, 52), 256);
                }
            }
        }
    }

    /* Right panel (x = 676..836) */
    const int px = 676, pw = 162;
    gfx_text_c(&font_body, px + pw / 2, 42, "DEMINEUR", RGB(0, 175, 230));
    char buf[24];
    gfx_rrect(px, 60, pw, 54, 10, RGB(34, 40, 52), 256);
    gfx_text_c(&font_small, px + pw / 2, 80, "MINES", RGB(150, 165, 185));
    snprintf(buf, sizeof buf, "%d", flags_left);
    gfx_text_c(&font_body, px + pw / 2, 104, buf, RGB(250, 195, 65));

    gfx_rrect(px, 124, pw, 54, 10, RGB(34, 40, 52), 256);
    gfx_text_c(&font_small, px + pw / 2, 144, "TEMPS", RGB(150, 165, 185));
    snprintf(buf, sizeof buf, "%us", (unsigned)elapsed_s);
    gfx_text_c(&font_body, px + pw / 2, 168, buf, RGB(240, 244, 248));

    /* Mode toggle: Creuser / Drapeau */
    gfx_rrect(px, 194, pw, 46, 10, flag_mode ? RGB(225, 68, 56) : RGB(0, 150, 200), 256);
    gfx_text_c(&font_small, px + pw / 2, 222, flag_mode ? "Mode: DRAPEAU" : "Mode: CREUSER", RGB(255, 255, 255));

    /* Difficulty cycle */
    gfx_rrect(px, 252, pw, 44, 10, RGB(48, 58, 76), 256);
    gfx_text_c(&font_small, px + pw / 2, 279, DIFF[diff_idx].name, RGB(235, 240, 248));

    /* New game */
    gfx_rrect(px, 308, pw, 44, 10, RGB(46, 155, 92), 256);
    gfx_text_c(&font_small, px + pw / 2, 335, "[+] Nouveau", RGB(255, 255, 255));

    /* Quit */
    gfx_rrect(px, 364, pw, 44, 10, RGB(178, 52, 52), 256);
    gfx_text_c(&font_small, px + pw / 2, 391, "[HOME] Quitter", RGB(255, 255, 255));

    gfx_text_c(&font_small, px + pw / 2, 434, "L/R + clic =", RGB(135, 150, 170));
    gfx_text_c(&font_small, px + pw / 2, 454, "Drapeau rapide", RGB(135, 150, 170));

    if (state != 0) {
        gfx_rrect(bx0 + 40, by0 + (gh * cell_sz) / 2 - 44, gw * cell_sz - 80, 88, 14,
                  state > 0 ? RGB(36, 150, 84) : RGB(195, 48, 48), 235);
        gfx_text_c(&font_big, bx0 + (gw * cell_sz) / 2, by0 + (gh * cell_sz) / 2 - 2,
                   state > 0 ? "GAGNE !" : "BOUM !", RGB(255, 255, 255));
        gfx_text_c(&font_small, bx0 + (gw * cell_sz) / 2, by0 + (gh * cell_sz) / 2 + 28,
                   "Touchez Nouveau ou + pour rejouer", RGB(240, 245, 250));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0xa5a55a5au; if (!rng_s) rng_s = 1;
    new_board();
    render();

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;
        int dirty = 0;

        if (pr & WUP_PLUS) { new_board(); dirty = 1; }
        if (pr & WUP_X) { flag_mode = !flag_mode; dirty = 1; }
        if (pr & WUP_Y) { diff_idx = (diff_idx + 1) % 3; new_board(); dirty = 1; }

        if (placed && state == 0) {
            uint32_t s = (wup_us() / 1000u - start_ms) / 1000u;
            if (s != elapsed_s) { elapsed_s = s; dirty = 1; }
        }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was) {
            if (tx >= 676 && tx <= 838) {
                if (ty >= 194 && ty < 240) { flag_mode = !flag_mode; dirty = 1; }
                else if (ty >= 252 && ty < 296) { diff_idx = (diff_idx + 1) % 3; new_board(); dirty = 1; }
                else if (ty >= 308 && ty < 352) { new_board(); dirty = 1; }
                else if (ty >= 364 && ty < 408) break;
            } else if (tx >= bx0 && ty >= by0 && tx < bx0 + gw * cell_sz && ty < by0 + gh * cell_sz) {
                int c = (tx - bx0) / cell_sz, r = (ty - by0) / cell_sz;
                int do_flag = flag_mode ^ ((b & (WUP_L | WUP_R)) != 0);
                if (do_flag) toggle_flag(r, c);
                else reveal_cell(r, c);
                dirty = 1;
            }
        }
        t_was = td;

        if (dirty) render();
        else wup_sleep(16);
    }
    sfx_close();
    return 0;
}
