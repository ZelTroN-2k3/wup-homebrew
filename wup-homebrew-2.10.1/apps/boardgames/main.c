/* Puissance 4 & Morpion pour Wii U GamePad (854x480 RGB565).
 * 2 jeux de plateau dans une seule app : 1J contre IA ou 2 Joueurs au stylet / boutons. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Puissance 4 et Morpion");

/* Puissance 4: 7 cols x 6 rows */
#define C4_COLS 7
#define C4_ROWS 6
#define C4_BX   24
#define C4_BY   44
#define C4_CW   80
#define C4_CH   68
#define C4_BW   (C4_COLS * C4_CW) /* 560 */
#define C4_BH   (C4_ROWS * C4_CH) /* 408 */

/* Morpion: 3x3 */
#define TT_BX   106
#define TT_BY   42
#define TT_CS   132
#define TT_BS   (3 * TT_CS) /* 396 */

/* Right panel */
#define PX 616
#define PW 218

static int game_id = 0;   /* 0 = Puissance 4, 1 = Morpion */
static int vs_ai   = 1;   /* 1 = 1J vs IA, 0 = 2 Joueurs */
static int turn    = 1;   /* 1 = J1, 2 = J2/IA */
static int winner  = 0;   /* 0 = playing, 1 = J1, 2 = J2/IA, 3 = draw */
static int score1, score2, draws;

/* C4 state */
static uint8_t c4[C4_ROWS][C4_COLS];
static uint8_t c4_win[C4_ROWS][C4_COLS];
static int c4_sel = 3;
static int drop_active, drop_col, drop_row, drop_who;
static float drop_y, drop_vy;

/* Morpion state */
static uint8_t tt[3][3];
static uint8_t tt_win[3][3];
static int tt_sx = 1, tt_sy = 1;

static int ai_delay = 0;
static uint32_t rng_s;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void reset_board(void) {
    memset(c4, 0, sizeof c4);
    memset(c4_win, 0, sizeof c4_win);
    memset(tt, 0, sizeof tt);
    memset(tt_win, 0, sizeof tt_win);
    turn = 1; winner = 0; drop_active = 0; ai_delay = 0;
    c4_sel = 3; tt_sx = 1; tt_sy = 1;
}

/* ---- Puissance 4 logic ---- */
static int c4_lowest(int col) {
    if (col < 0 || col >= C4_COLS) return -1;
    for (int r = C4_ROWS - 1; r >= 0; r--) if (c4[r][col] == 0) return r;
    return -1;
}

static int c4_check_win(uint8_t b[C4_ROWS][C4_COLS], int who, int mark) {
    static const int DR[4] = {0, 1, 1, 1};
    static const int DC[4] = {1, 0, 1, -1};
    for (int r = 0; r < C4_ROWS; r++) {
        for (int c = 0; c < C4_COLS; c++) {
            if (b[r][c] != who) continue;
            for (int d = 0; d < 4; d++) {
                int r3 = r + DR[d] * 3, c3 = c + DC[d] * 3;
                if (r3 < 0 || r3 >= C4_ROWS || c3 < 0 || c3 >= C4_COLS) continue;
                int ok = 1;
                for (int k = 1; k < 4; k++)
                    if (b[r + DR[d] * k][c + DC[d] * k] != who) { ok = 0; break; }
                if (ok) {
                    if (mark) {
                        for (int k = 0; k < 4; k++) c4_win[r + DR[d] * k][c + DC[d] * k] = 1;
                    }
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int c4_is_full(void) {
    for (int c = 0; c < C4_COLS; c++) if (c4[0][c] == 0) return 0;
    return 1;
}

static int c4_eval_window(int a, int b, int c, int d, int who) {
    int opp = 3 - who, cnt = 0, oc = 0, z = 0;
    int v[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++) {
        if (v[i] == who) cnt++;
        else if (v[i] == opp) oc++;
        else z++;
    }
    if (cnt == 4) return 10000;
    if (cnt == 3 && z == 1) return 45;
    if (cnt == 2 && z == 2) return 10;
    if (oc == 3 && z == 1) return -65;
    if (oc == 2 && z == 2) return -8;
    return 0;
}

static int c4_score_board(uint8_t b[C4_ROWS][C4_COLS], int who) {
    int s = 0;
    for (int r = 0; r < C4_ROWS; r++) if (b[r][3] == who) s += 14;
    for (int r = 0; r < C4_ROWS; r++)
        for (int c = 0; c <= C4_COLS - 4; c++)
            s += c4_eval_window(b[r][c], b[r][c+1], b[r][c+2], b[r][c+3], who);
    for (int c = 0; c < C4_COLS; c++)
        for (int r = 0; r <= C4_ROWS - 4; r++)
            s += c4_eval_window(b[r][c], b[r+1][c], b[r+2][c], b[r+3][c], who);
    for (int r = 0; r <= C4_ROWS - 4; r++)
        for (int c = 0; c <= C4_COLS - 4; c++)
            s += c4_eval_window(b[r][c], b[r+1][c+1], b[r+2][c+2], b[r+3][c+3], who);
    for (int r = 3; r < C4_ROWS; r++)
        for (int c = 0; c <= C4_COLS - 4; c++)
            s += c4_eval_window(b[r][c], b[r-1][c+1], b[r-2][c+2], b[r-3][c+3], who);
    return s;
}

static int c4_ai_pick(void) {
    /* 1. Immediate win */
    for (int c = 0; c < C4_COLS; c++) {
        int r = c4_lowest(c);
        if (r < 0) continue;
        c4[r][c] = 2;
        int w = c4_check_win(c4, 2, 0);
        c4[r][c] = 0;
        if (w) return c;
    }
    /* 2. Immediate block */
    for (int c = 0; c < C4_COLS; c++) {
        int r = c4_lowest(c);
        if (r < 0) continue;
        c4[r][c] = 1;
        int w = c4_check_win(c4, 1, 0);
        c4[r][c] = 0;
        if (w) return c;
    }
    /* 3. 2-ply heuristic search */
    static const int ORDER[C4_COLS] = {3, 2, 4, 1, 5, 0, 6};
    int best_c = -1, best_s = -999999;
    for (int i = 0; i < C4_COLS; i++) {
        int c = ORDER[i];
        int r = c4_lowest(c);
        if (r < 0) continue;
        c4[r][c] = 2;
        /* Check worst reply by human */
        int worst = 999999;
        int any_reply = 0;
        for (int j = 0; j < C4_COLS; j++) {
            int c2 = ORDER[j];
            int r2 = c4_lowest(c2);
            if (r2 < 0) continue;
            any_reply = 1;
            c4[r2][c2] = 1;
            int sc = c4_check_win(c4, 1, 0) ? -50000 : c4_score_board(c4, 2);
            c4[r2][c2] = 0;
            if (sc < worst) worst = sc;
        }
        c4[r][c] = 0;
        int val = any_reply ? worst : c4_score_board(c4, 2);
        val += (int)(rnd() % 5);
        if (val > best_s) { best_s = val; best_c = c; }
    }
    return best_c;
}

static void finish_turn(int who) {
    if (game_id == 0) {
        if (c4_check_win(c4, who, 1)) {
            winner = who;
            if (who == 1) score1++; else score2++;
            if (vs_ai && who == 2) { static const int f[] = {392, 330, 262}; sfx_arp(f, 3, 60, 120, 1); }
            else { static const int f[] = {523, 659, 784, 1047}; sfx_arp(f, 4, 48, 125, 0); }
        } else if (c4_is_full()) {
            winner = 3; draws++;
            sfx_tone(340, 260, 120, 100, 0);
        } else {
            turn = 3 - who;
            if (vs_ai && turn == 2) ai_delay = 18;
        }
    }
}

static void c4_start_drop(int col) {
    if (drop_active || winner) return;
    int r = c4_lowest(col);
    if (r < 0) { sfx_tone(180, 140, 40, 80, 1); return; }
    drop_active = 1;
    drop_col = col;
    drop_row = r;
    drop_who = turn;
    drop_y = (float)(C4_BY - 26);
    drop_vy = 2.0f;
    sfx_tone(420, 520, 32, 85, 0);
}

/* ---- Morpion logic ---- */
static int tt_check_win(uint8_t b[3][3], int who, int mark) {
    for (int i = 0; i < 3; i++) {
        if (b[i][0] == who && b[i][1] == who && b[i][2] == who) {
            if (mark) tt_win[i][0] = tt_win[i][1] = tt_win[i][2] = 1;
            return 1;
        }
        if (b[0][i] == who && b[1][i] == who && b[2][i] == who) {
            if (mark) tt_win[0][i] = tt_win[1][i] = tt_win[2][i] = 1;
            return 1;
        }
    }
    if (b[0][0] == who && b[1][1] == who && b[2][2] == who) {
        if (mark) tt_win[0][0] = tt_win[1][1] = tt_win[2][2] = 1;
        return 1;
    }
    if (b[0][2] == who && b[1][1] == who && b[2][0] == who) {
        if (mark) tt_win[0][2] = tt_win[1][1] = tt_win[2][0] = 1;
        return 1;
    }
    return 0;
}

static int tt_is_full(uint8_t b[3][3]) {
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) if (b[r][c] == 0) return 0;
    return 1;
}

static int tt_minimax(uint8_t b[3][3], int depth, int is_ai) {
    if (tt_check_win(b, 2, 0)) return 10 - depth;
    if (tt_check_win(b, 1, 0)) return depth - 10;
    if (tt_is_full(b)) return 0;
    int best = is_ai ? -100 : 100;
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
        if (b[r][c]) continue;
        b[r][c] = is_ai ? 2 : 1;
        int sc = tt_minimax(b, depth + 1, !is_ai);
        b[r][c] = 0;
        if (is_ai ? (sc > best) : (sc < best)) best = sc;
    }
    return best;
}

static void tt_place(int r, int c) {
    if (winner || r < 0 || r >= 3 || c < 0 || c >= 3 || tt[r][c]) return;
    int who = turn;
    tt[r][c] = (uint8_t)who;
    sfx_tone(who == 1 ? 520 : 410, who == 1 ? 660 : 510, 42, 100, 0);
    if (tt_check_win(tt, who, 1)) {
        winner = who;
        if (who == 1) score1++; else score2++;
        if (vs_ai && who == 2) { static const int f[] = {392, 330, 262}; sfx_arp(f, 3, 60, 120, 1); }
        else { static const int f[] = {523, 659, 784, 1047}; sfx_arp(f, 4, 48, 125, 0); }
    } else if (tt_is_full(tt)) {
        winner = 3; draws++;
        sfx_tone(340, 260, 120, 100, 0);
    } else {
        turn = 3 - who;
        if (vs_ai && turn == 2) ai_delay = 18;
    }
}

static void tt_ai_move(void) {
    int best_s = -100, br = -1, bc = -1;
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
        if (tt[r][c]) continue;
        tt[r][c] = 2;
        int sc = tt_minimax(tt, 0, 0);
        tt[r][c] = 0;
        if (sc > best_s || (sc == best_s && (rnd() & 1))) { best_s = sc; br = r; bc = c; }
    }
    if (br >= 0) tt_place(br, bc);
}

/* ---- Drawing helpers ---- */
static void draw_thick_line(int x0, int y0, int x1, int y1, int r, px_t col) {
    int dx = x1 - x0, dy = y1 - y0;
    int steps = (dx < 0 ? -dx : dx);
    int ady = (dy < 0 ? -dy : dy);
    if (ady > steps) steps = ady;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i += 2) {
        int x = x0 + dx * i / steps;
        int y = y0 + dy * i / steps;
        gfx_circle(x, y, r, col, 256);
    }
}

static void draw_btn(int x, int y, int w, int h, const char *label, int active, px_t acc) {
    px_t bg = active ? acc : RGB(30, 42, 66);
    px_t fg = active ? RGB(255, 255, 255) : RGB(215, 228, 248);
    gfx_rrect(x, y, w, h, 10, bg, 256);
    if (!active) gfx_rrect_outline(x, y, w, h, 10, 1, RGB(58, 78, 114));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, label, fg);
}

static void draw_c4(uint32_t tick) {
    /* Column hover/cursor disc above board */
    if (!winner && !drop_active && !(vs_ai && turn == 2)) {
        int cx = C4_BX + c4_sel * C4_CW + C4_CW / 2;
        px_t dc = (turn == 1) ? RGB(238, 66, 66) : RGB(250, 206, 48);
        gfx_circle(cx, 22, 16, dc, 256);
        gfx_circle(cx - 4, 18, 5, RGB(255, 255, 255), 110);
    }

    /* Falling disc behind board frame */
    gfx_rrect(C4_BX - 8, C4_BY - 6, C4_BW + 16, C4_BH + 12, 18, RGB(26, 86, 194), 256);
    gfx_rrect_outline(C4_BX - 8, C4_BY - 6, C4_BW + 16, C4_BH + 12, 18, 2, RGB(70, 140, 245));

    for (int r = 0; r < C4_ROWS; r++) {
        for (int c = 0; c < C4_COLS; c++) {
            int cx = C4_BX + c * C4_CW + C4_CW / 2;
            int cy = C4_BY + r * C4_CH + C4_CH / 2;
            /* Empty hole cutout */
            gfx_circle(cx, cy, 27, RGB(14, 24, 44), 256);
            gfx_circle(cx, cy, 25, RGB(18, 30, 56), 256);

            uint8_t v = c4[r][c];
            if (v) {
                px_t outer = (v == 1) ? RGB(196, 36, 42) : RGB(212, 164, 18);
                px_t inner = (v == 1) ? RGB(244, 76, 76) : RGB(255, 218, 66);
                gfx_circle(cx, cy, 25, outer, 256);
                gfx_circle(cx, cy, 20, inner, 256);
                gfx_circle(cx - 6, cy - 6, 5, RGB(255, 255, 255), 95);
                if (c4_win[r][c] && ((tick >> 3) & 1)) {
                    gfx_circle(cx, cy, 27, RGB(255, 255, 255), 170);
                    gfx_circle(cx, cy, 21, inner, 256);
                }
            }
        }
    }

    if (drop_active) {
        int cx = C4_BX + drop_col * C4_CW + C4_CW / 2;
        int cy = (int)drop_y;
        px_t outer = (drop_who == 1) ? RGB(196, 36, 42) : RGB(212, 164, 18);
        px_t inner = (drop_who == 1) ? RGB(244, 76, 76) : RGB(255, 218, 66);
        gfx_circle(cx, cy, 25, outer, 256);
        gfx_circle(cx, cy, 20, inner, 256);
    }
}

static void draw_tt(uint32_t tick) {
    gfx_rrect(TT_BX - 12, TT_BY - 12, TT_BS + 24, TT_BS + 24, 18, RGB(20, 30, 52), 256);
    gfx_rrect_outline(TT_BX - 12, TT_BY - 12, TT_BS + 24, TT_BS + 24, 18, 2, RGB(52, 74, 114));

    /* Grid lines */
    for (int i = 1; i < 3; i++) {
        gfx_rrect(TT_BX + i * TT_CS - 3, TT_BY + 8, 6, TT_BS - 16, 3, RGB(70, 96, 142), 256);
        gfx_rrect(TT_BX + 8, TT_BY + i * TT_CS - 3, TT_BS - 16, 6, 3, RGB(70, 96, 142), 256);
    }

    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            int x = TT_BX + c * TT_CS, y = TT_BY + r * TT_CS;
            int cx = x + TT_CS / 2, cy = y + TT_CS / 2;

            if (tt_win[r][c] && ((tick >> 3) & 1)) {
                gfx_rrect(x + 8, y + 8, TT_CS - 16, TT_CS - 16, 12, RGB(46, 194, 118), 90);
            } else if (!winner && r == tt_sy && c == tt_sx && !(vs_ai && turn == 2)) {
                gfx_rrect_outline(x + 10, y + 10, TT_CS - 20, TT_CS - 20, 10, 2, RGB(0, 175, 240));
            }

            if (tt[r][c] == 1) {
                px_t col = RGB(0, 198, 255);
                draw_thick_line(cx - 34, cy - 34, cx + 34, cy + 34, 7, col);
                draw_thick_line(cx + 34, cy - 34, cx - 34, cy + 34, 7, col);
            } else if (tt[r][c] == 2) {
                px_t col = RGB(255, 112, 88);
                gfx_circle(cx, cy, 40, col, 256);
                gfx_circle(cx, cy, 27, RGB(20, 30, 52), 256);
            }
        }
    }
}

static void render(uint32_t tick) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(12, 18, 34), C24(20, 30, 54));

    if (game_id == 0) draw_c4(tick);
    else draw_tt(tick);

    /* Right control panel */
    gfx_rrect(PX - 10, 14, PW + 20, 452, 16, RGB(18, 26, 46), 235);
    gfx_rrect_outline(PX - 10, 14, PW + 20, 452, 16, 1, RGB(46, 64, 98));

    gfx_text_c(&font_body, PX + PW / 2, 46,
               game_id == 0 ? "PUISSANCE 4" : "MORPION", RGB(0, 200, 255));

    /* Turn / Winner status card */
    px_t st_bg = RGB(28, 40, 68), st_fg = RGB(240, 245, 255);
    const char *st_txt = "";
    if (winner == 1) {
        st_bg = RGB(36, 138, 86);
        st_txt = vs_ai ? "VICTOIRE !" : "JOUEUR 1 GAGNE !";
    } else if (winner == 2) {
        st_bg = RGB(188, 56, 56);
        st_txt = vs_ai ? "L'IA GAGNE !" : "JOUEUR 2 GAGNE !";
    } else if (winner == 3) {
        st_bg = RGB(130, 108, 42);
        st_txt = "MATCH NUL !";
    } else if (turn == 1) {
        st_bg = (game_id == 0) ? RGB(178, 44, 48) : RGB(0, 126, 188);
        st_txt = vs_ai ? "A votre tour (J1)" : "Tour : Joueur 1";
    } else {
        st_bg = (game_id == 0) ? RGB(178, 136, 20) : RGB(192, 78, 56);
        st_txt = vs_ai ? "L'IA reflechit..." : "Tour : Joueur 2";
    }
    gfx_rrect(PX, 60, PW, 40, 10, st_bg, 256);
    gfx_text_c(&font_small, PX + PW / 2, 85, st_txt, st_fg);

    /* Scoreboard */
    char sb[40];
    gfx_rrect(PX, 110, PW, 66, 10, RGB(24, 34, 58), 256);
    snprintf(sb, sizeof sb, "J1: %d   %s: %d", score1, vs_ai ? "IA" : "J2", score2);
    gfx_text_c(&font_body, PX + PW / 2, 139, sb, RGB(255, 255, 255));
    snprintf(sb, sizeof sb, "Matchs nuls : %d", draws);
    gfx_text_c(&font_small, PX + PW / 2, 164, sb, RGB(155, 175, 210));

    /* Game selector */
    gfx_text(&font_small, PX + 4, 198, "Jeu (L / R) :", RGB(150, 170, 205));
    draw_btn(PX, 206, 105, 42, "Puiss. 4", game_id == 0, RGB(0, 148, 224));
    draw_btn(PX + 113, 206, 105, 42, "Morpion", game_id == 1, RGB(0, 148, 224));

    /* Mode selector */
    gfx_text(&font_small, PX + 4, 270, "Mode (X) :", RGB(150, 170, 205));
    draw_btn(PX, 278, 105, 42, "1J vs IA", vs_ai == 1, RGB(42, 168, 108));
    draw_btn(PX + 113, 278, 105, 42, "2 Joueurs", vs_ai == 0, RGB(42, 168, 108));

    /* Action buttons */
    draw_btn(PX, 340, PW, 46, "Nouvelle partie (Y)", 0, RGB(0, 148, 224));
    draw_btn(PX, 398, PW, 42, "Quitter (HOME)", 0, RGB(190, 60, 60));

    gfx_text_c(&font_small, PX + PW / 2, 458, "Stylet ou Croix + A", RGB(125, 145, 180));
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x42D19A5Bu;
    reset_board();

    uint32_t tick = 0;
    int prev_t = 0;

    for (;;) {
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;

        if (trig & WUP_HOME) break;

        if (trig & (WUP_L | WUP_R)) {
            game_id ^= 1; score1 = score2 = draws = 0;
            reset_board();
            sfx_tone(540, 680, 35, 90, 0);
        }
        if (trig & WUP_X) {
            vs_ai ^= 1; score1 = score2 = draws = 0;
            reset_board();
            sfx_tone(480, 620, 35, 90, 0);
        }
        if (trig & WUP_Y) {
            reset_board();
            sfx_tone(500, 640, 40, 90, 0);
        }

        /* Touch handling */
        if (t_down) {
            if (in_rect(tx, ty, PX, 206, 105, 42) && game_id != 0) {
                game_id = 0; score1 = score2 = draws = 0; reset_board();
                sfx_tone(540, 680, 35, 90, 0);
            } else if (in_rect(tx, ty, PX + 113, 206, 105, 42) && game_id != 1) {
                game_id = 1; score1 = score2 = draws = 0; reset_board();
                sfx_tone(540, 680, 35, 90, 0);
            } else if (in_rect(tx, ty, PX, 278, 105, 42) && !vs_ai) {
                vs_ai = 1; score1 = score2 = draws = 0; reset_board();
                sfx_tone(480, 620, 35, 90, 0);
            } else if (in_rect(tx, ty, PX + 113, 278, 105, 42) && vs_ai) {
                vs_ai = 0; score1 = score2 = draws = 0; reset_board();
                sfx_tone(480, 620, 35, 90, 0);
            } else if (in_rect(tx, ty, PX, 340, PW, 46)) {
                reset_board(); sfx_tone(500, 640, 40, 90, 0);
            } else if (in_rect(tx, ty, PX, 398, PW, 42)) {
                break;
            } else if (!winner && !(vs_ai && turn == 2)) {
                if (game_id == 0 && !drop_active && in_rect(tx, ty, C4_BX, C4_BY - 30, C4_BW, C4_BH + 35)) {
                    int col = (tx - C4_BX) / C4_CW;
                    if (col >= 0 && col < C4_COLS) { c4_sel = col; c4_start_drop(col); }
                } else if (game_id == 1 && in_rect(tx, ty, TT_BX, TT_BY, TT_BS, TT_BS)) {
                    int col = (tx - TT_BX) / TT_CS;
                    int row = (ty - TT_BY) / TT_CS;
                    tt_sx = col; tt_sy = row;
                    tt_place(row, col);
                }
            } else if (winner && tx < PX - 10) {
                reset_board(); sfx_tone(500, 640, 40, 90, 0);
            }
        }

        /* D-pad + A controls */
        if (!winner && !(vs_ai && turn == 2)) {
            if (game_id == 0 && !drop_active) {
                if ((trig & WUP_LEFT) && c4_sel > 0) { c4_sel--; sfx_tone(440, 480, 18, 60, 0); }
                if ((trig & WUP_RIGHT) && c4_sel < C4_COLS - 1) { c4_sel++; sfx_tone(440, 480, 18, 60, 0); }
                if (trig & WUP_A) c4_start_drop(c4_sel);
            } else if (game_id == 1) {
                if ((trig & WUP_LEFT) && tt_sx > 0) tt_sx--;
                if ((trig & WUP_RIGHT) && tt_sx < 2) tt_sx++;
                if ((trig & WUP_UP) && tt_sy > 0) tt_sy--;
                if ((trig & WUP_DOWN) && tt_sy < 2) tt_sy++;
                if (trig & WUP_A) tt_place(tt_sy, tt_sx);
            }
        } else if (winner && (trig & WUP_A)) {
            reset_board(); sfx_tone(500, 640, 40, 90, 0);
        }

        /* C4 drop animation */
        if (drop_active) {
            float target = (float)(C4_BY + drop_row * C4_CH + C4_CH / 2);
            drop_vy += 1.85f;
            drop_y += drop_vy;
            if (drop_y >= target) {
                c4[drop_row][drop_col] = (uint8_t)drop_who;
                drop_active = 0;
                sfx_tone(220, 140, 40, 105, 0);
                finish_turn(drop_who);
            }
        }

        /* AI turn */
        if (!winner && vs_ai && turn == 2 && !drop_active) {
            if (ai_delay > 0) ai_delay--;
            else {
                if (game_id == 0) {
                    int c = c4_ai_pick();
                    if (c >= 0) { c4_sel = c; c4_start_drop(c); }
                } else {
                    tt_ai_move();
                }
            }
        }

        render(tick);
        gfx_present_all();
        wup_vblank();
        tick++;
    }

    sfx_close();
    return 0;
}
