/* Sudoku au stylet pour Wii U GamePad (854x480 RGB565).
 * Grilles generees valides, 3 niveaux (Facile/Moyen/Difficile),
 * mode Notes au crayon (mini-chiffres 3x3), detection auto des conflits, Indice, chrono, sons. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Sudoku");

#define GX 20
#define GY 18
#define CS 48   /* 9 * 48 = 432 + 12px borders = 444px square */
#define PX 486
#define PW 348

static uint8_t sol[9][9];     /* solved 1..9 */
static uint8_t grid[9][9];    /* current 0..9 */
static uint8_t fixed[9][9];   /* 1 = given clue */
static uint16_t notes[9][9];  /* bit (1 << d) for d=1..9 */

static int sel_r = 4, sel_c = 4;
static int diff = 0;          /* 0 Facile, 1 Moyen, 2 Difficile */
static int note_mode = 0;
static int won = 0;
static int hints_used = 0;
static uint32_t start_ms = 0, finish_sec = 0;
static uint32_t rng_s;

static const char *DIFF_NAME[3] = { "Facile", "Moyen", "Difficile" };
static const int DIFF_HOLES[3]  = { 34, 45, 53 };

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

/* 3x5 bitmap font for tiny pencil notes (each row 3 bits, 5 rows -> 15 bits) */
static const uint16_t MINI_FONT[10] = {
    0,
    0b010110010010111, /* 1 */
    0b111001111100111, /* 2 */
    0b111001111001111, /* 3 */
    0b101101111001001, /* 4 */
    0b111100111001111, /* 5 */
    0b111100111101111, /* 6 */
    0b111001001001001, /* 7 */
    0b111101111101111, /* 8 */
    0b111101111001111  /* 9 */
};

static void draw_mini_digit(int x, int y, int d, px_t col) {
    if (d < 1 || d > 9) return;
    uint16_t bits = MINI_FONT[d];
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 3; c++) {
            int bit = (bits >> (14 - (r * 3 + c))) & 1;
            if (bit) gfx_fill(x + c * 2, y + r * 2, 2, 2, col);
        }
    }
}

static void generate_puzzle(void) {
    /* Canonical valid Sudoku base grid */
    uint8_t base[9][9];
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            base[r][c] = (uint8_t)((r * 3 + r / 3 + c) % 9 + 1);

    /* Random digit permutation */
    uint8_t perm[10] = {0,1,2,3,4,5,6,7,8,9};
    for (int i = 9; i > 1; i--) {
        int j = 1 + (int)(rnd() % (uint32_t)i);
        uint8_t t = perm[i]; perm[i] = perm[j]; perm[j] = t;
    }

    /* Random row/col order preserving 3x3 bands/stacks */
    int rmap[9], cmap[9], rb[3] = {0,1,2}, cb[3] = {0,1,2};
    for (int i = 2; i > 0; i--) {
        int j = (int)(rnd() % (uint32_t)(i + 1));
        int t = rb[i]; rb[i] = rb[j]; rb[j] = t;
        j = (int)(rnd() % (uint32_t)(i + 1));
        t = cb[i]; cb[i] = cb[j]; cb[j] = t;
    }
    for (int b = 0; b < 3; b++) {
        int ro[3] = {0,1,2}, co[3] = {0,1,2};
        for (int i = 2; i > 0; i--) {
            int j = (int)(rnd() % (uint32_t)(i + 1));
            int t = ro[i]; ro[i] = ro[j]; ro[j] = t;
            j = (int)(rnd() % (uint32_t)(i + 1));
            t = co[i]; co[i] = co[j]; co[j] = t;
        }
        for (int k = 0; k < 3; k++) {
            rmap[b * 3 + k] = rb[b] * 3 + ro[k];
            cmap[b * 3 + k] = cb[b] * 3 + co[k];
        }
    }
    int transp = (int)(rnd() & 1);
    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) {
            int sr = rmap[r], sc = cmap[c];
            uint8_t v = perm[transp ? base[sc][sr] : base[sr][sc]];
            sol[r][c] = v;
            grid[r][c] = v;
            fixed[r][c] = 1;
        }
    }

    /* Dig holes symmetrically/randomly */
    int idx[81];
    for (int i = 0; i < 81; i++) idx[i] = i;
    for (int i = 80; i > 0; i--) {
        int j = (int)(rnd() % (uint32_t)(i + 1));
        int t = idx[i]; idx[i] = idx[j]; idx[j] = t;
    }
    int holes = DIFF_HOLES[diff];
    for (int i = 0; i < holes; i++) {
        int r = idx[i] / 9, c = idx[i] % 9;
        grid[r][c] = 0;
        fixed[r][c] = 0;
    }

    memset(notes, 0, sizeof notes);
    won = 0;
    hints_used = 0;
    start_ms = wup_us() / 1000u;
    finish_sec = 0;

    /* Select first empty cell */
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            if (!fixed[r][c]) { sel_r = r; sel_c = c; return; }
}

static int has_conflict(int r, int c) {
    uint8_t v = grid[r][c];
    if (!v) return 0;
    for (int i = 0; i < 9; i++) {
        if (i != c && grid[r][i] == v) return 1;
        if (i != r && grid[i][c] == v) return 1;
    }
    int br = (r / 3) * 3, bc = (c / 3) * 3;
    for (int dr = 0; dr < 3; dr++)
        for (int dc = 0; dc < 3; dc++)
            if ((br + dr != r || bc + dc != c) && grid[br + dr][bc + dc] == v) return 1;
    return 0;
}

static void check_victory(void) {
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            if (grid[r][c] == 0 || has_conflict(r, c)) return;
    won = 1;
    finish_sec = (wup_us() / 1000u - start_ms) / 1000u;
    static const int f[] = {523, 659, 784, 1047};
    sfx_arp(f, 4, 52, 130, 0);
}

static void enter_digit(int d) {
    if (won || fixed[sel_r][sel_c]) { sfx_tone(180, 150, 30, 70, 1); return; }
    if (d == 0) {
        grid[sel_r][sel_c] = 0;
        notes[sel_r][sel_c] = 0;
        sfx_tone(280, 220, 28, 80, 0);
        return;
    }
    if (note_mode) {
        if (grid[sel_r][sel_c] != 0) grid[sel_r][sel_c] = 0;
        notes[sel_r][sel_c] ^= (uint16_t)(1u << d);
        sfx_tone(620, 680, 20, 65, 0);
    } else {
        grid[sel_r][sel_c] = (uint8_t)d;
        notes[sel_r][sel_c] = 0;
        if (has_conflict(sel_r, sel_c)) {
            sfx_tone(220, 150, 80, 110, 1);
        } else {
            /* Clear matching pencil notes in peers */
            uint16_t mask = (uint16_t)~(1u << d);
            for (int i = 0; i < 9; i++) {
                notes[sel_r][i] &= mask;
                notes[i][sel_c] &= mask;
            }
            int br = (sel_r / 3) * 3, bc = (sel_c / 3) * 3;
            for (int dr = 0; dr < 3; dr++)
                for (int dc = 0; dc < 3; dc++)
                    notes[br + dr][bc + dc] &= mask;
            sfx_tone(500 + d * 25, 620 + d * 25, 32, 95, 0);
            check_victory();
        }
    }
}

static void use_hint(void) {
    if (won) return;
    int hr = sel_r, hc = sel_c;
    if (fixed[hr][hc] || grid[hr][hc] == sol[hr][hc]) {
        hr = -1;
        for (int r = 0; r < 9 && hr < 0; r++)
            for (int c = 0; c < 9; c++)
                if (grid[r][c] != sol[r][c]) { hr = r; hc = c; break; }
    }
    if (hr < 0) return;
    sel_r = hr; sel_c = hc;
    grid[hr][hc] = sol[hr][hc];
    notes[hr][hc] = 0;
    hints_used++;
    sfx_tone(660, 880, 60, 100, 0);
    check_victory();
}

static int cell_x(int c) { return GX + 3 + c * CS + (c / 3) * 3; }
static int cell_y(int r) { return GY + 3 + r * CS + (r / 3) * 3; }

static void draw_btn(int x, int y, int w, int h, const char *s, int active, px_t acc) {
    px_t bg = active ? acc : RGB(28, 40, 66);
    gfx_rrect(x, y, w, h, 10, bg, 256);
    if (!active) gfx_rrect_outline(x, y, w, h, 10, 1, RGB(58, 78, 114));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, s, RGB(240, 246, 255));
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(12, 18, 34), C24(18, 28, 50));

    int board_w = 9 * CS + 12; /* 444 */
    gfx_rrect(GX - 4, GY - 4, board_w + 8, board_w + 8, 12, RGB(78, 104, 152), 256);
    gfx_fill(GX, GY, board_w, board_w, RGB(24, 34, 56));

    uint8_t sel_val = grid[sel_r][sel_c];
    int rem = 0;

    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) {
            int x = cell_x(c), y = cell_y(r);
            uint8_t v = grid[r][c];
            if (v == 0) rem++;
            int conf = has_conflict(r, c);
            int is_sel = (r == sel_r && c == sel_c);
            int same_peer = (r == sel_r || c == sel_c || (r / 3 == sel_r / 3 && c / 3 == sel_c / 3));
            int same_val = (sel_val != 0 && v == sel_val);

            px_t bg = fixed[r][c] ? RGB(26, 38, 64) : RGB(18, 26, 46);
            if (same_peer) bg = fixed[r][c] ? RGB(34, 48, 80) : RGB(26, 38, 66);
            if (same_val) bg = RGB(36, 72, 114);
            if (conf) bg = RGB(142, 34, 42);
            if (is_sel) bg = conf ? RGB(176, 44, 52) : RGB(22, 102, 166);

            gfx_fill(x + 1, y + 1, CS - 2, CS - 2, bg);
            if (is_sel) gfx_rrect_outline(x + 1, y + 1, CS - 2, CS - 2, 4, 2, RGB(80, 220, 255));

            if (v) {
                char ds[2] = { (char)('0' + v), 0 };
                px_t fg = fixed[r][c] ? RGB(245, 248, 255) : RGB(66, 224, 255);
                if (conf) fg = RGB(255, 220, 220);
                gfx_text_c(&font_big, x + CS / 2, y + 36, ds, fg);
            } else if (notes[r][c]) {
                for (int d = 1; d <= 9; d++) {
                    if (notes[r][c] & (1u << d)) {
                        int nr = (d - 1) / 3, nc = (d - 1) % 3;
                        draw_mini_digit(x + 6 + nc * 14, y + 5 + nr * 14, d, RGB(150, 198, 238));
                    }
                }
            }
        }
    }

    /* Bold 3x3 box separators */
    for (int i = 1; i <= 2; i++) {
        int p = 3 + i * 3 * CS + (i - 1) * 3;
        gfx_fill(GX + p, GY, 3, board_w, RGB(96, 134, 196));
        gfx_fill(GX, GY + p, board_w, 3, RGB(96, 134, 196));
    }

    /* Right panel */
    gfx_rrect(PX - 8, 14, PW + 16, 452, 16, RGB(18, 26, 46), 235);
    gfx_rrect_outline(PX - 8, 14, PW + 16, 452, 16, 1, RGB(46, 64, 98));

    gfx_text(&font_body, PX + 6, 44, "SUDOKU", RGB(0, 200, 255));
    uint32_t sec = won ? finish_sec : (wup_us() / 1000u - start_ms) / 1000u;
    char hdr[48];
    snprintf(hdr, sizeof hdr, "%s  %02u:%02u", DIFF_NAME[diff], (unsigned)(sec / 60), (unsigned)(sec % 60));
    gfx_text(&font_small, PX + 160, 42, hdr, RGB(215, 228, 248));

    snprintf(hdr, sizeof hdr, "Cases restantes: %d   Indices: %d", rem, hints_used);
    gfx_text(&font_small, PX + 6, 68, hdr, RGB(145, 168, 204));

    /* 3x3 Number pad */
    int num_counts[10] = {0};
    for (int r = 0; r < 9; r++) for (int c = 0; c < 9; c++) if (grid[r][c]) num_counts[grid[r][c]]++;

    for (int d = 1; d <= 9; d++) {
        int nr = (d - 1) / 3, nc = (d - 1) % 3;
        int bx = PX + 6 + nc * 114;
        int by = 82 + nr * 62;
        int done9 = (num_counts[d] >= 9);
        px_t bg = note_mode ? RGB(54, 46, 92) : (done9 ? RGB(22, 32, 52) : RGB(30, 46, 78));
        gfx_rrect(bx, by, 106, 54, 10, bg, 256);
        gfx_rrect_outline(bx, by, 106, 54, 10, 1, note_mode ? RGB(150, 120, 235) : RGB(62, 86, 128));
        char ds[4];
        snprintf(ds, sizeof ds, "%d", d);
        gfx_text_c(&font_big, bx + 53, by + 39, ds, done9 ? RGB(95, 115, 145) : RGB(248, 252, 255));
    }

    /* Tools row 1: Notes + Effacer + Indice */
    draw_btn(PX + 6,   276, 106, 44, note_mode ? "Notes: ON" : "Notes: OFF", note_mode, RGB(126, 78, 224));
    draw_btn(PX + 120, 276, 106, 44, "Effacer (B)", 0, RGB(180, 60, 60));
    draw_btn(PX + 234, 276, 106, 44, "Indice (Y)", 0, RGB(210, 148, 30));

    /* Difficulty selector */
    gfx_text(&font_small, PX + 8, 342, "Difficulte (L/R) :", RGB(145, 168, 204));
    for (int i = 0; i < 3; i++) {
        draw_btn(PX + 6 + i * 114, 350, 106, 38, DIFF_NAME[i], diff == i, RGB(0, 148, 224));
    }

    /* Bottom actions */
    draw_btn(PX + 6,   402, 162, 44, "Nouvelle grille", 0, RGB(42, 168, 108));
    draw_btn(PX + 178, 402, 162, 44, "Quitter (HOME)", 0, RGB(188, 56, 56));

    if (won) {
        gfx_rrect(GX + 52, GY + 162, 340, 120, 16, RGB(20, 112, 72), 245);
        gfx_rrect_outline(GX + 52, GY + 162, 340, 120, 16, 2, RGB(110, 245, 175));
        gfx_text_c(&font_big, GX + 222, GY + 210, "BRAVO !", RGB(255, 255, 255));
        snprintf(hdr, sizeof hdr, "Grille resolue en %02u:%02u", (unsigned)(finish_sec / 60), (unsigned)(finish_sec % 60));
        gfx_text_c(&font_small, GX + 222, GY + 244, hdr, RGB(220, 255, 235));
        gfx_text_c(&font_small, GX + 222, GY + 266, "Touchez Nouvelle grille pour rejouer", RGB(195, 245, 215));
    }
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x9C72F411u;
    generate_puzzle();

    int prev_t = 0;

    for (;;) {
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;

        if (trig & WUP_HOME) break;

        if ((trig & WUP_LEFT) && sel_c > 0) sel_c--;
        if ((trig & WUP_RIGHT) && sel_c < 8) sel_c++;
        if ((trig & WUP_UP) && sel_r > 0) sel_r--;
        if ((trig & WUP_DOWN) && sel_r < 8) sel_r++;
        if (trig & WUP_X) { note_mode ^= 1; sfx_tone(520, 620, 25, 80, 0); }
        if (trig & WUP_B) enter_digit(0);
        if (trig & WUP_Y) use_hint();
        if (trig & WUP_L) { diff = (diff + 2) % 3; generate_puzzle(); sfx_tone(480, 620, 35, 90, 0); }
        if (trig & WUP_R) { diff = (diff + 1) % 3; generate_puzzle(); sfx_tone(480, 620, 35, 90, 0); }

        if (t_down) {
            /* Board tap */
            for (int r = 0; r < 9; r++) {
                for (int c = 0; c < 9; c++) {
                    if (in_rect(tx, ty, cell_x(c), cell_y(r), CS, CS)) {
                        sel_r = r; sel_c = c;
                        sfx_tone(420, 460, 16, 55, 0);
                    }
                }
            }
            /* Number pad 1..9 */
            for (int d = 1; d <= 9; d++) {
                int nr = (d - 1) / 3, nc = (d - 1) % 3;
                if (in_rect(tx, ty, PX + 6 + nc * 114, 82 + nr * 62, 106, 54)) {
                    enter_digit(d);
                }
            }
            /* Tool buttons */
            if (in_rect(tx, ty, PX + 6, 276, 106, 44)) {
                note_mode ^= 1; sfx_tone(520, 620, 25, 80, 0);
            } else if (in_rect(tx, ty, PX + 120, 276, 106, 44)) {
                enter_digit(0);
            } else if (in_rect(tx, ty, PX + 234, 276, 106, 44)) {
                use_hint();
            }
            /* Difficulty */
            for (int i = 0; i < 3; i++) {
                if (in_rect(tx, ty, PX + 6 + i * 114, 350, 106, 38) && diff != i) {
                    diff = i; generate_puzzle(); sfx_tone(480, 620, 35, 90, 0);
                }
            }
            /* Bottom */
            if (in_rect(tx, ty, PX + 6, 402, 162, 44)) {
                generate_puzzle(); sfx_tone(500, 660, 40, 90, 0);
            } else if (in_rect(tx, ty, PX + 178, 402, 162, 44)) {
                break;
            }
        }

        render();
        gfx_present_all();
        wup_vblank();
    }

    sfx_close();
    return 0;
}
