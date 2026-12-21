/* Echecs & Dames Pro — Suite tactique 60 FPS pour Nintendo Wii U GamePad (854x480 RGB565).
 *  - Echecs complets FIDE (roque O-O/O-O-O, prise en passant, promotion au choix, echec/mat/pat)
 *  - Dames classiques 8x8 (prise obligatoire, rafles multiples en chaine, dames volantes couronnees)
 *  - IA Alpha-Beta reglable sur 3 niveaux (Debutant / Club / Maitre) avec PST & Quiescence
 *  - Mode 2 Joueurs face-a-face sur le meme GamePad avec rotation automatique 180 degres
 *  - Tactile au stylet + Croix/Stick + Annuler (Undo) + Sauvegarde/Reprise automatique sur Flash
 *  - 3 themes de plateau, audio 48 kHz 0-division, vibreur leger & sprites Staunton 44x44. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "wup.h"
#include "wup_hw.h"
#include "../common/draw2d.h"
#include "pieces.h"

WUP_APP("Echecs & Dames Pro");

/* ======================== BOARD LAYOUT ======================== */
#define BX      24
#define BY      12
#define SQ      56          /* 8 * 56 = 448 px */
#define BSIZE   (8 * SQ)
#define RX      496         /* Right control panel start */
#define RW      348         /* 496..844 */

/* ======================== THEMES ======================== */
typedef struct {
    const char *name;
    rgb24_t bg_top, bg_bot;
    px_t frame_col, frame_hi;
    px_t sq_light, sq_dark;
    px_t panel_bg, panel_bd, box_bg;
    px_t accent, accent2, text_sub;
} btheme_t;

static const btheme_t THEMES[3] = {
    {
        "BOIS ROYAL",
        C24(24, 16, 12), C24(14, 9, 7),
        RGB(78, 46, 26), RGB(196, 146, 86),
        RGB(238, 214, 174), RGB(144, 92, 54),
        RGB(32, 22, 17), RGB(104, 72, 46), RGB(20, 14, 11),
        RGB(234, 179, 8), RGB(56, 189, 248), RGB(186, 164, 142)
    },
    {
        "MARBRE BLEU",
        C24(10, 18, 32), C24(6, 11, 22),
        RGB(28, 46, 74), RGB(56, 189, 248),
        RGB(226, 236, 246), RGB(76, 112, 152),
        RGB(18, 28, 48), RGB(48, 78, 118), RGB(11, 18, 34),
        RGB(34, 211, 238), RGB(250, 204, 21), RGB(152, 178, 208)
    },
    {
        "EMERAUDE",
        C24(10, 24, 18), C24(6, 14, 11),
        RGB(26, 62, 44), RGB(110, 231, 183),
        RGB(238, 238, 212), RGB(98, 148, 86),
        RGB(18, 34, 26), RGB(48, 96, 70), RGB(11, 22, 17),
        RGB(52, 211, 153), RGB(250, 204, 21), RGB(156, 194, 172)
    }
};

/* ======================== LIGHTWEIGHT 48 KHZ SFX (0-DIV) ======================== */
static int16_t sin_tab[256];
static int16_t sfx_buf[480 * 2];
static int audio_open = 0;
static int opt_audio = 1;
static int rumble_frames = 0, last_rumble = 0;

static void init_audio(void) {
    for (int i = 0; i < 256; i++) {
        int q = i & 127;
        int32_t num = 4 * q * (128 - q);
        int32_t den = 5 * 16384 - num;
        int32_t val = (int32_t)((int64_t)num * 32767 * 4 / den);
        if (val > 32767) val = 32767;
        sin_tab[i] = (i < 128) ? (int16_t)val : (int16_t)(-val);
    }
    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) opt_audio = 0;
    if (wup_audio_open() == 0) audio_open = 1;
}

static void play_sfx(int f0, int f1, int ms, int vol, int wave) {
    if (!opt_audio || !audio_open || ms <= 0) return;
    int total = ms * 48;
    int room = wup_audio_room();
    if (room < 120) return;
    if (total > room) total = room;
    if (total < 48) total = 48;
    uint32_t step = (uint32_t)(((uint64_t)(uint32_t)f0 << 32) / 48000u);
    uint32_t s1   = (uint32_t)(((uint64_t)(uint32_t)f1 << 32) / 48000u);
    int32_t  ds   = (int32_t)(((int64_t)s1 - (int64_t)step) / total);
    int32_t  env  = 65536, dec = 65536 / total;
    if (dec < 1) dec = 1;
    uint32_t phase = 0, lfsr = 0xACE1u;
    int done = 0;
    while (done < total) {
        int n = total - done;
        if (n > 480) n = 480;
        for (int i = 0; i < n; i++) {
            phase += step; step += (uint32_t)ds;
            int32_t e = env >> 8; env -= dec; if (env < 0) env = 0;
            int32_t e2 = (e * e) >> 8;
            int32_t s;
            if (wave == 0) s = sin_tab[phase >> 24];
            else if (wave == 1) {
                uint32_t p = phase >> 16;
                s = (p < 32768u) ? (int32_t)(p << 1) - 32768 : 32767 - (int32_t)((p - 32768u) << 1);
            } else {
                if ((i & 3) == 0) {
                    uint32_t b = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
                    lfsr = (lfsr >> 1) | (b << 15);
                }
                s = (int32_t)(lfsr & 0xFFFFu) - 32768;
            }
            int32_t out = (s * e2 * vol) >> 16;
            if (out > 28000) out = 28000; else if (out < -28000) out = -28000;
            sfx_buf[i * 2] = sfx_buf[i * 2 + 1] = (int16_t)out;
        }
        wup_audio_queue(sfx_buf, n);
        done += n;
    }
}

static void pulse_rumble(int frames) {
    if (frames > rumble_frames) rumble_frames = frames;
}

/* ======================== SHARED APP STATE ======================== */
static int game_type   = 0; /* 0 = Chess, 1 = Checkers */
static int two_players = 0; /* 0 = 1J vs IA, 1 = 2J Face-a-Face */
static int ai_level    = 2; /* 1, 2, 3 */
static int auto_flip   = 1; /* Auto-rotate 180 deg in 2P mode */
static int flipped     = 0; /* 0 = White bottom, 1 = Black bottom */
static int theme_id    = 0;

static int sel_sq      = -1;
static int cur_r = 6, cur_c = 4; /* D-pad cursor */
static int dirty       = 2;
static int ai_thinking = 0;
static int ai_delay    = 0;
static int flip_delay  = 0;

static char status_banner[48] = "";
static int  banner_timer = 0;

static uint32_t rng_s = 0x71E2C9A3u;
static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

/* ======================== CHESS ENGINE ======================== */
enum { CP_NONE = 0, CP_P = 1, CP_N = 2, CP_B = 3, CP_R = 4, CP_Q = 5, CP_K = 6 };

typedef struct {
    uint8_t from, to, promo, flags; /* flags: 1=ep, 2=castle, 4=capture */
} cmove_t;

typedef struct {
    int8_t  b[64];
    int8_t  turn;       /* +1 white, -1 black */
    uint8_t castle;     /* 1 WK, 2 WQ, 4 BK, 8 BQ */
    int8_t  ep;         /* -1 or 0..63 */
    uint8_t halfmove;
    int8_t  last_from, last_to;
} chess_pos_t;

#define MAX_HIST 128
static chess_pos_t cpos;
static chess_pos_t chist[MAX_HIST];
static int chist_n = 0;
static char clog[MAX_HIST][12];
static int clog_n = 0;
static int chess_over = 0; /* 0 playing, 1 white win, 2 black win, 3 draw */
static int promo_pending = 0;
static cmove_t promo_base;

static cmove_t legal_cmoves[256];
static int legal_cn = 0;

/* Piece values & compact Piece-Square Tables (from White's perspective, row 0 = rank 8) */
static const int PVAL[7] = { 0, 100, 320, 330, 500, 900, 20000 };

static const int8_t PST_P[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    50, 50, 50, 50, 50, 50, 50, 50,
    10, 10, 20, 30, 30, 20, 10, 10,
     5,  5, 10, 27, 27, 10,  5,  5,
     0,  0,  0, 24, 24,  0,  0,  0,
     5, -5,-10,  0,  0,-10, -5,  5,
     5, 10, 10,-20,-20, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0
};
static const int8_t PST_N[64] = {
   -50,-40,-30,-30,-30,-30,-40,-50,
   -40,-20,  0,  0,  0,  0,-20,-40,
   -30,  0, 10, 15, 15, 10,  0,-30,
   -30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,
   -30,  5, 10, 15, 15, 10,  5,-30,
   -40,-20,  0,  5,  5,  0,-20,-40,
   -50,-40,-30,-30,-30,-30,-40,-50
};
static const int8_t PST_B[64] = {
   -20,-10,-10,-10,-10,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5, 10, 10,  5,  0,-10,
   -10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,
   -10, 10, 10, 10, 10, 10, 10,-10,
   -10,  5,  0,  0,  0,  0,  5,-10,
   -20,-10,-10,-10,-10,-10,-10,-20
};
static const int8_t PST_R[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
     5, 10, 10, 10, 10, 10, 10,  5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5,
     0,  0,  0,  5,  5,  0,  0,  0
};
static const int8_t PST_Q[64] = {
   -20,-10,-10, -5, -5,-10,-10,-20,
   -10,  0,  0,  0,  0,  0,  0,-10,
   -10,  0,  5,  5,  5,  5,  0,-10,
    -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,
   -10,  5,  5,  5,  5,  5,  0,-10,
   -10,  0,  5,  0,  0,  0,  0,-10,
   -20,-10,-10, -5, -5,-10,-10,-20
};
static const int8_t PST_K[64] = {
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,
   -10,-20,-20,-20,-20,-20,-20,-10,
    20, 20,  0,  0,  0,  0, 20, 20,
    20, 30, 10,  0,  0, 10, 30, 20
};

static int sq_attacked(const chess_pos_t *p, int sq, int by_side) {
    int r = sq >> 3, c = sq & 7;
    /* Pawns */
    int pr = r + by_side; /* white (+1) attacks upward (r-1), so look at r+1 */
    if ((unsigned)pr < 8u) {
        if (c > 0 && p->b[pr * 8 + c - 1] == by_side * CP_P) return 1;
        if (c < 7 && p->b[pr * 8 + c + 1] == by_side * CP_P) return 1;
    }
    /* Knights */
    static const int8_t KN[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
    for (int i = 0; i < 8; i++) {
        int nr = r + KN[i][0], nc = c + KN[i][1];
        if ((unsigned)nr < 8u && (unsigned)nc < 8u && p->b[nr * 8 + nc] == by_side * CP_N) return 1;
    }
    /* Kings */
    for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
        if (!dr && !dc) continue;
        int nr = r + dr, nc = c + dc;
        if ((unsigned)nr < 8u && (unsigned)nc < 8u && p->b[nr * 8 + nc] == by_side * CP_K) return 1;
    }
    /* Orthogonals (R/Q) */
    static const int8_t ORT[4][2] = {{-1,0},{1,0},{0,-1},{0,1}};
    for (int d = 0; d < 4; d++) {
        int nr = r + ORT[d][0], nc = c + ORT[d][1];
        while ((unsigned)nr < 8u && (unsigned)nc < 8u) {
            int8_t v = p->b[nr * 8 + nc];
            if (v) { if (v == by_side * CP_R || v == by_side * CP_Q) return 1; break; }
            nr += ORT[d][0]; nc += ORT[d][1];
        }
    }
    /* Diagonals (B/Q) */
    static const int8_t DIA[4][2] = {{-1,-1},{-1,1},{1,-1},{1,1}};
    for (int d = 0; d < 4; d++) {
        int nr = r + DIA[d][0], nc = c + DIA[d][1];
        while ((unsigned)nr < 8u && (unsigned)nc < 8u) {
            int8_t v = p->b[nr * 8 + nc];
            if (v) { if (v == by_side * CP_B || v == by_side * CP_Q) return 1; break; }
            nr += DIA[d][0]; nc += DIA[d][1];
        }
    }
    return 0;
}

static int chess_in_check(const chess_pos_t *p, int side) {
    int ksq = -1;
    for (int i = 0; i < 64; i++) if (p->b[i] == side * CP_K) { ksq = i; break; }
    if (ksq < 0) return 1;
    return sq_attacked(p, ksq, -side);
}

static void chess_apply(chess_pos_t *p, cmove_t m) {
    int8_t pc = p->b[m.from];
    int abs_pc = pc < 0 ? -pc : pc;
    int8_t cap = p->b[m.to];
    p->b[m.to] = m.promo ? (int8_t)(p->turn * (int)m.promo) : pc;
    p->b[m.from] = 0;

    if (m.flags & 1) { /* En passant capture */
        int cap_sq = (m.from & ~7) | (m.to & 7);
        p->b[cap_sq] = 0;
    }
    if (m.flags & 2) { /* Castling rook move */
        if (m.to == 62) { p->b[61] = p->b[63]; p->b[63] = 0; }
        else if (m.to == 58) { p->b[59] = p->b[56]; p->b[56] = 0; }
        else if (m.to == 6) { p->b[5] = p->b[7]; p->b[7] = 0; }
        else if (m.to == 2) { p->b[3] = p->b[0]; p->b[0] = 0; }
    }

    /* Update castling rights */
    if (m.from == 60 || m.to == 60) p->castle &= ~3u;
    if (m.from == 63 || m.to == 63) p->castle &= ~1u;
    if (m.from == 56 || m.to == 56) p->castle &= ~2u;
    if (m.from == 4  || m.to == 4)  p->castle &= ~12u;
    if (m.from == 7  || m.to == 7)  p->castle &= ~4u;
    if (m.from == 0  || m.to == 0)  p->castle &= ~8u;

    /* En passant target */
    if (abs_pc == CP_P && abs((int)m.to - (int)m.from) == 16) {
        p->ep = (int8_t)((m.from + m.to) / 2);
    } else {
        p->ep = -1;
    }

    if (abs_pc == CP_P || cap != 0 || (m.flags & 1)) p->halfmove = 0;
    else if (p->halfmove < 200) p->halfmove++;

    p->last_from = (int8_t)m.from;
    p->last_to   = (int8_t)m.to;
    p->turn      = (int8_t)(-p->turn);
}

static int chess_gen_legal(const chess_pos_t *p, cmove_t *out, int captures_only) {
    cmove_t pseudo[256];
    int pn = 0;
    int side = p->turn;

    for (int sq = 0; sq < 64; sq++) {
        int8_t pc = p->b[sq];
        if (!pc || (pc > 0 ? 1 : -1) != side) continue;
        int ap = pc < 0 ? -pc : pc;
        int r = sq >> 3, c = sq & 7;

        if (ap == CP_P) {
            int dir = -side; /* white moves row-1, black moves row+1 */
            int nr = r + dir;
            int promo_r = (side == 1) ? 0 : 7;
            if (!captures_only && (unsigned)nr < 8u && p->b[nr * 8 + c] == 0) {
                int to = nr * 8 + c;
                if (nr == promo_r) {
                    static const uint8_t prs[4] = { CP_Q, CP_R, CP_B, CP_N };
                    for (int k = 0; k < 4; k++) pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, prs[k], 0 };
                } else {
                    pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, 0 };
                    int start_r = (side == 1) ? 6 : 1;
                    int nr2 = r + dir * 2;
                    if (r == start_r && p->b[nr2 * 8 + c] == 0) {
                        pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)(nr2 * 8 + c), 0, 0 };
                    }
                }
            }
            for (int dc = -1; dc <= 1; dc += 2) {
                int nc = c + dc;
                if ((unsigned)nr >= 8u || (unsigned)nc >= 8u) continue;
                int to = nr * 8 + nc;
                int8_t tv = p->b[to];
                if (tv && (tv > 0 ? 1 : -1) == -side) {
                    if (nr == promo_r) {
                        static const uint8_t prs[4] = { CP_Q, CP_R, CP_B, CP_N };
                        for (int k = 0; k < 4; k++) pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, prs[k], 4 };
                    } else {
                        pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, 4 };
                    }
                } else if (to == p->ep) {
                    pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, 5 };
                }
            }
        } else if (ap == CP_N) {
            static const int8_t KN[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
            for (int i = 0; i < 8; i++) {
                int nr = r + KN[i][0], nc = c + KN[i][1];
                if ((unsigned)nr >= 8u || (unsigned)nc >= 8u) continue;
                int to = nr * 8 + nc;
                int8_t tv = p->b[to];
                if (tv && (tv > 0 ? 1 : -1) == side) continue;
                if (captures_only && !tv) continue;
                pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, tv ? 4 : 0 };
            }
        } else if (ap == CP_K) {
            for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
                if (!dr && !dc) continue;
                int nr = r + dr, nc = c + dc;
                if ((unsigned)nr >= 8u || (unsigned)nc >= 8u) continue;
                int to = nr * 8 + nc;
                int8_t tv = p->b[to];
                if (tv && (tv > 0 ? 1 : -1) == side) continue;
                if (captures_only && !tv) continue;
                pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, tv ? 4 : 0 };
            }
            if (!captures_only) {
                if (side == 1 && sq == 60 && !sq_attacked(p, 60, -1)) {
                    if ((p->castle & 1) && !p->b[61] && !p->b[62] && !sq_attacked(p, 61, -1) && !sq_attacked(p, 62, -1))
                        pseudo[pn++] = (cmove_t){ 60, 62, 0, 2 };
                    if ((p->castle & 2) && !p->b[59] && !p->b[58] && !p->b[57] && !sq_attacked(p, 59, -1) && !sq_attacked(p, 58, -1))
                        pseudo[pn++] = (cmove_t){ 60, 58, 0, 2 };
                } else if (side == -1 && sq == 4 && !sq_attacked(p, 4, 1)) {
                    if ((p->castle & 4) && !p->b[5] && !p->b[6] && !sq_attacked(p, 5, 1) && !sq_attacked(p, 6, 1))
                        pseudo[pn++] = (cmove_t){ 4, 6, 0, 2 };
                    if ((p->castle & 8) && !p->b[3] && !p->b[2] && !p->b[1] && !sq_attacked(p, 3, 1) && !sq_attacked(p, 2, 1))
                        pseudo[pn++] = (cmove_t){ 4, 2, 0, 2 };
                }
            }
        } else {
            static const int8_t DIRS[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{-1,1},{1,-1},{1,1}};
            int d0 = (ap == CP_B) ? 4 : 0;
            int d1 = (ap == CP_R) ? 4 : 8;
            for (int d = d0; d < d1; d++) {
                int nr = r + DIRS[d][0], nc = c + DIRS[d][1];
                while ((unsigned)nr < 8u && (unsigned)nc < 8u) {
                    int to = nr * 8 + nc;
                    int8_t tv = p->b[to];
                    if (tv) {
                        if ((tv > 0 ? 1 : -1) == -side) pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, 4 };
                        break;
                    }
                    if (!captures_only) pseudo[pn++] = (cmove_t){ (uint8_t)sq, (uint8_t)to, 0, 0 };
                    nr += DIRS[d][0]; nc += DIRS[d][1];
                }
            }
        }
    }

    int n = 0;
    for (int i = 0; i < pn; i++) {
        chess_pos_t tmp = *p;
        chess_apply(&tmp, pseudo[i]);
        if (!chess_in_check(&tmp, side)) out[n++] = pseudo[i];
    }
    return n;
}

static int chess_eval(const chess_pos_t *p) {
    int s = 0;
    for (int i = 0; i < 64; i++) {
        int8_t pc = p->b[i];
        if (!pc) continue;
        int ap = pc < 0 ? -pc : pc;
        int idx = (pc > 0) ? i : ((7 - (i >> 3)) * 8 + (i & 7));
        int pst = 0;
        if (ap == CP_P) pst = PST_P[idx];
        else if (ap == CP_N) pst = PST_N[idx];
        else if (ap == CP_B) pst = PST_B[idx];
        else if (ap == CP_R) pst = PST_R[idx];
        else if (ap == CP_Q) pst = PST_Q[idx];
        else if (ap == CP_K) pst = PST_K[idx];
        int v = PVAL[ap] + pst;
        s += (pc > 0) ? v : -v;
    }
    return s * p->turn;
}

static int ai_nodes = 0;
static int ai_node_limit = 12000;

static void sort_cmoves(const chess_pos_t *p, cmove_t *mv, int n) {
    int sc[256];
    for (int i = 0; i < n; i++) {
        int s = 0;
        if (mv[i].flags & 4) {
            int vic = abs((int)p->b[mv[i].to]);
            int att = abs((int)p->b[mv[i].from]);
            s = 1000 + PVAL[vic] - PVAL[att] / 10;
        }
        if (mv[i].promo) s += 800 + PVAL[mv[i].promo];
        if (mv[i].flags & 2) s += 120;
        sc[i] = s;
    }
    for (int i = 1; i < n; i++) {
        cmove_t km = mv[i]; int ks = sc[i], j = i - 1;
        while (j >= 0 && sc[j] < ks) { mv[j + 1] = mv[j]; sc[j + 1] = sc[j]; j--; }
        mv[j + 1] = km; sc[j + 1] = ks;
    }
}

static int chess_quiesce(const chess_pos_t *p, int alpha, int beta, int qd) {
    ai_nodes++;
    int stand = chess_eval(p);
    if (stand >= beta) return beta;
    if (stand > alpha) alpha = stand;
    if (qd <= 0 || ai_nodes >= ai_node_limit) return alpha;

    cmove_t mv[128];
    int n = chess_gen_legal(p, mv, 1);
    sort_cmoves(p, mv, n);
    for (int i = 0; i < n; i++) {
        chess_pos_t nxt = *p;
        chess_apply(&nxt, mv[i]);
        int score = -chess_quiesce(&nxt, -beta, -alpha, qd - 1);
        if (score >= beta) return beta;
        if (score > alpha) alpha = score;
        if (ai_nodes >= ai_node_limit) break;
    }
    return alpha;
}

static int chess_ab(const chess_pos_t *p, int depth, int alpha, int beta) {
    ai_nodes++;
    if (depth <= 0 || ai_nodes >= ai_node_limit) {
        return (ai_level >= 3) ? chess_quiesce(p, alpha, beta, 2) : chess_eval(p);
    }
    cmove_t mv[256];
    int n = chess_gen_legal(p, mv, 0);
    if (n == 0) {
        return chess_in_check(p, p->turn) ? (-18000 - depth * 100) : 0;
    }
    sort_cmoves(p, mv, n);
    for (int i = 0; i < n; i++) {
        chess_pos_t nxt = *p;
        chess_apply(&nxt, mv[i]);
        int score = -chess_ab(&nxt, depth - 1, -beta, -alpha);
        if (score >= beta) return beta;
        if (score > alpha) alpha = score;
        if (ai_nodes >= ai_node_limit) break;
    }
    return alpha;
}

static int chess_pick_ai(cmove_t *best_out) {
    cmove_t mv[256];
    int n = chess_gen_legal(&cpos, mv, 0);
    if (n == 0) return 0;
    sort_cmoves(&cpos, mv, n);
    ai_nodes = 0;
    ai_node_limit = (ai_level == 1) ? 1500 : (ai_level == 2) ? 6000 : 18000;
    int depth = (ai_level == 1) ? 1 : (ai_level == 2) ? 2 : 3;

    int best_sc = -999999;
    int best_i = 0;
    for (int i = 0; i < n; i++) {
        chess_pos_t nxt = cpos;
        chess_apply(&nxt, mv[i]);
        int sc = -chess_ab(&nxt, depth - 1, -999999, 999999);
        if (ai_level == 1) sc += (int)(rnd() % 110) - 55;
        else if (ai_level == 2) sc += (int)(rnd() % 16) - 8;
        else sc += (int)(rnd() % 6) - 3;
        if (sc > best_sc) { best_sc = sc; best_i = i; }
    }
    *best_out = mv[best_i];
    return 1;
}

static void chess_format_move(const chess_pos_t *before, const chess_pos_t *after, cmove_t m, char out[12]) {
    if (m.flags & 2) {
        strcpy(out, (m.to > m.from) ? "O-O" : "O-O-O");
        return;
    }
    static const char PLET[7] = { ' ', ' ', 'C', 'F', 'T', 'D', 'R' };
    int ap = abs((int)before->b[m.from]);
    int p = 0;
    if (ap > CP_P) out[p++] = PLET[ap];
    else if (m.flags & 4) out[p++] = (char)('a' + (m.from & 7));
    if (m.flags & 4) out[p++] = 'x';
    out[p++] = (char)('a' + (m.to & 7));
    out[p++] = (char)('8' - (m.to >> 3));
    if (m.promo) { out[p++] = '='; out[p++] = PLET[m.promo]; }
    if (chess_in_check(after, after->turn)) out[p++] = '+';
    out[p] = '\0';
}

static void chess_refresh_status(void) {
    legal_cn = chess_gen_legal(&cpos, legal_cmoves, 0);
    if (legal_cn == 0) {
        if (chess_in_check(&cpos, cpos.turn)) {
            chess_over = (cpos.turn == 1) ? 2 : 1;
            play_sfx(440, 220, 220, 180, 1);
            pulse_rumble(5);
        } else {
            chess_over = 3;
            play_sfx(380, 380, 180, 140, 0);
        }
    } else if (cpos.halfmove >= 100) {
        chess_over = 3;
    } else {
        /* Insufficient material check (K vs K, K+N vs K, K+B vs K) */
        int minors = 0, others = 0;
        for (int i = 0; i < 64; i++) {
            int ap = abs((int)cpos.b[i]);
            if (ap == CP_N || ap == CP_B) minors++;
            else if (ap == CP_P || ap == CP_R || ap == CP_Q) others++;
        }
        chess_over = (others == 0 && minors <= 1) ? 3 : 0;
    }
}

static void chess_reset(void) {
    static const int8_t BACK[8] = { CP_R, CP_N, CP_B, CP_Q, CP_K, CP_B, CP_N, CP_R };
    memset(&cpos, 0, sizeof(cpos));
    for (int c = 0; c < 8; c++) {
        cpos.b[c]      = -BACK[c];
        cpos.b[8 + c]  = -CP_P;
        cpos.b[48 + c] =  CP_P;
        cpos.b[56 + c] =  BACK[c];
    }
    cpos.turn = 1;
    cpos.castle = 15;
    cpos.ep = -1;
    cpos.last_from = cpos.last_to = -1;
    chist_n = 0;
    clog_n = 0;
    chess_over = 0;
    promo_pending = 0;
    sel_sq = -1;
    flipped = 0;
    chess_refresh_status();
    dirty = 2;
}

/* ======================== CHECKERS ENGINE (8x8 FLYING KINGS) ======================== */
typedef struct {
    uint8_t from, to, cap; /* cap = 255 if no capture, else captured square 0..63 */
} dmove_t;

typedef struct {
    int8_t b[64];          /* 0 empty, +1 W man, +2 W king, -1 B man, -2 B king */
    int8_t turn;           /* +1 white, -1 black */
    int8_t chain_sq;       /* -1 or sq of piece continuing a multi-capture chain */
    int8_t last_from, last_to;
} chk_pos_t;

static chk_pos_t dpos;
static chk_pos_t dhist[MAX_HIST];
static int dhist_n = 0;
static char dlog[MAX_HIST][12];
static int dlog_n = 0;
static int chk_over = 0; /* 0 playing, 1 white win, 2 black win */
static dmove_t legal_dmoves[128];
static int legal_dn = 0;

static int chk_gen_moves(const chk_pos_t *p, dmove_t *out) {
    dmove_t caps[128], norms[128];
    int cn = 0, nn = 0;
    int side = p->turn;
    static const int8_t DIA[4][2] = {{-1,-1},{-1,1},{1,-1},{1,1}};

    int sq0 = (p->chain_sq >= 0) ? p->chain_sq : 0;
    int sq1 = (p->chain_sq >= 0) ? p->chain_sq : 63;

    for (int sq = sq0; sq <= sq1; sq++) {
        int8_t pc = p->b[sq];
        if (!pc || (pc > 0 ? 1 : -1) != side) continue;
        int king = (pc == 2 || pc == -2);
        int r = sq >> 3, c = sq & 7;

        if (!king) {
            /* Captures in all 4 diagonal directions (classic international/French rules) */
            for (int d = 0; d < 4; d++) {
                int mr = r + DIA[d][0], mc = c + DIA[d][1];
                int lr = r + DIA[d][0] * 2, lc = c + DIA[d][1] * 2;
                if ((unsigned)lr >= 8u || (unsigned)lc >= 8u) continue;
                int msq = mr * 8 + mc, lsq = lr * 8 + lc;
                if (p->b[msq] && (p->b[msq] > 0 ? 1 : -1) == -side && p->b[lsq] == 0) {
                    caps[cn++] = (dmove_t){ (uint8_t)sq, (uint8_t)lsq, (uint8_t)msq };
                }
            }
            /* Quiet forward diagonal steps (only if not in chain and no captures found yet) */
            if (p->chain_sq < 0 && cn == 0) {
                int fwd = -side;
                for (int dc = -1; dc <= 1; dc += 2) {
                    int nr = r + fwd, nc = c + dc;
                    if ((unsigned)nr < 8u && (unsigned)nc < 8u && p->b[nr * 8 + nc] == 0) {
                        norms[nn++] = (dmove_t){ (uint8_t)sq, (uint8_t)(nr * 8 + nc), 255 };
                    }
                }
            }
        } else {
            /* Flying King: slides along diagonals, captures enemy at distance & lands behind it */
            for (int d = 0; d < 4; d++) {
                int nr = r + DIA[d][0], nc = c + DIA[d][1];
                int enemy_sq = -1;
                while ((unsigned)nr < 8u && (unsigned)nc < 8u) {
                    int nsq = nr * 8 + nc;
                    int8_t v = p->b[nsq];
                    if (v == 0) {
                        if (enemy_sq >= 0) {
                            caps[cn++] = (dmove_t){ (uint8_t)sq, (uint8_t)nsq, (uint8_t)enemy_sq };
                        } else if (p->chain_sq < 0 && cn == 0) {
                            norms[nn++] = (dmove_t){ (uint8_t)sq, (uint8_t)nsq, 255 };
                        }
                    } else if ((v > 0 ? 1 : -1) == -side && enemy_sq < 0) {
                        enemy_sq = nsq;
                    } else {
                        break;
                    }
                    nr += DIA[d][0]; nc += DIA[d][1];
                }
            }
        }
    }

    if (cn > 0) { memcpy(out, caps, (size_t)cn * sizeof(dmove_t)); return cn; }
    memcpy(out, norms, (size_t)nn * sizeof(dmove_t));
    return nn;
}

static int chk_has_capture_from(const chk_pos_t *p, int sq) {
    chk_pos_t tmp = *p;
    tmp.chain_sq = (int8_t)sq;
    dmove_t mv[64];
    int n = chk_gen_moves(&tmp, mv);
    return (n > 0 && mv[0].cap != 255);
}

static int chk_apply(chk_pos_t *p, dmove_t m) {
    int8_t pc = p->b[m.from];
    p->b[m.to] = pc;
    p->b[m.from] = 0;
    p->last_from = (int8_t)m.from;
    p->last_to   = (int8_t)m.to;
    int chained = 0;

    if (m.cap != 255) {
        p->b[m.cap] = 0;
        /* Check if further capture is possible from landing square (multi-capture chain) */
        if (chk_has_capture_from(p, m.to)) {
            p->chain_sq = (int8_t)m.to;
            chained = 1;
        }
    }
    if (!chained) {
        /* Crown man if it ends its turn on promotion rank */
        int r = m.to >> 3;
        if (pc == 1 && r == 0) p->b[m.to] = 2;
        else if (pc == -1 && r == 7) p->b[m.to] = -2;
        p->chain_sq = -1;
        p->turn = (int8_t)(-p->turn);
    }
    return chained;
}

static int chk_eval(const chk_pos_t *p) {
    int s = 0;
    for (int i = 0; i < 64; i++) {
        int8_t pc = p->b[i];
        if (!pc) continue;
        int r = i >> 3, c = i & 7;
        int center = (c >= 2 && c <= 5 && r >= 2 && r <= 5) ? 14 : 0;
        int edge = (c == 0 || c == 7) ? 8 : 0;
        if (pc == 1)       s += 100 + (7 - r) * 6 + center + edge;
        else if (pc == 2)  s += 280 + center * 2;
        else if (pc == -1) s -= 100 + r * 6 + center + edge;
        else if (pc == -2) s -= 280 + center * 2;
    }
    return s * p->turn;
}

static int chk_ab(const chk_pos_t *p, int depth, int alpha, int beta) {
    ai_nodes++;
    dmove_t mv[128];
    int n = chk_gen_moves(p, mv);
    if (n == 0) return -10000 - depth * 50;
    if (depth <= 0 || ai_nodes >= ai_node_limit) return chk_eval(p);

    for (int i = 0; i < n; i++) {
        chk_pos_t nxt = *p;
        int chained = chk_apply(&nxt, mv[i]);
        int sc = chained ? chk_ab(&nxt, depth, alpha, beta)
                         : -chk_ab(&nxt, depth - 1, -beta, -alpha);
        if (sc >= beta) return beta;
        if (sc > alpha) alpha = sc;
        if (ai_nodes >= ai_node_limit) break;
    }
    return alpha;
}

static int chk_pick_ai(dmove_t *best_out) {
    dmove_t mv[128];
    int n = chk_gen_moves(&dpos, mv);
    if (n == 0) return 0;
    if (n == 1) { *best_out = mv[0]; return 1; }
    ai_nodes = 0;
    ai_node_limit = (ai_level == 1) ? 2000 : (ai_level == 2) ? 9000 : 24000;
    int depth = (ai_level == 1) ? 2 : (ai_level == 2) ? 4 : 6;

    int best_sc = -999999, best_i = 0;
    for (int i = 0; i < n; i++) {
        chk_pos_t nxt = dpos;
        int chained = chk_apply(&nxt, mv[i]);
        int sc = chained ? chk_ab(&nxt, depth, -999999, 999999)
                         : -chk_ab(&nxt, depth - 1, -999999, 999999);
        if (ai_level == 1) sc += (int)(rnd() % 90) - 45;
        else if (ai_level == 2) sc += (int)(rnd() % 14) - 7;
        else sc += (int)(rnd() % 5) - 2;
        if (sc > best_sc) { best_sc = sc; best_i = i; }
    }
    *best_out = mv[best_i];
    return 1;
}

static void chk_refresh_status(void) {
    legal_dn = chk_gen_moves(&dpos, legal_dmoves);
    if (legal_dn == 0) {
        chk_over = (dpos.turn == 1) ? 2 : 1;
        play_sfx(440, 220, 220, 180, 1);
        pulse_rumble(5);
    } else {
        chk_over = 0;
    }
}

static void chk_reset(void) {
    memset(&dpos, 0, sizeof(dpos));
    for (int r = 0; r < 3; r++) for (int c = 0; c < 8; c++)
        if ((r + c) & 1) dpos.b[r * 8 + c] = -1;
    for (int r = 5; r < 8; r++) for (int c = 0; c < 8; c++)
        if ((r + c) & 1) dpos.b[r * 8 + c] = 1;
    dpos.turn = 1;
    dpos.chain_sq = -1;
    dpos.last_from = dpos.last_to = -1;
    dhist_n = 0;
    dlog_n = 0;
    chk_over = 0;
    sel_sq = -1;
    flipped = 0;
    chk_refresh_status();
    dirty = 2;
}

/* ======================== SAVE / LOAD FLASH ======================== */
typedef struct {
    uint32_t magic;
    uint8_t  two_p, ai_lvl, auto_fl, th_id;
    chess_pos_t pos;
    int32_t  log_n;
    char     log[MAX_HIST][12];
} chess_save_t;

typedef struct {
    uint32_t magic;
    uint8_t  two_p, ai_lvl, auto_fl, th_id;
    chk_pos_t pos;
    int32_t  log_n;
    char     log[MAX_HIST][12];
} chk_save_t;

static void save_path(int is_chk, char *out, size_t n) {
    const char *dir = wup_app_dir();
    if (dir && dir[0]) snprintf(out, n, "%s/%s", dir, is_chk ? "save_dames.dat" : "save_echecs.dat");
    else snprintf(out, n, "/config/%s", is_chk ? "wup_dames.dat" : "wup_echecs.dat");
}

static void set_banner(const char *s, int frames) {
    strncpy(status_banner, s, sizeof(status_banner) - 1);
    status_banner[sizeof(status_banner) - 1] = '\0';
    banner_timer = frames;
    dirty = 2;
}

static int save_current_game(int silent) {
    if (!wup_fs_ok()) return 0;
    char p[128]; save_path(game_type, p, sizeof(p));
    FILE *f = fopen(p, "wb");
    if (!f) return 0;
    if (game_type == 0) {
        chess_save_t sv;
        memset(&sv, 0, sizeof(sv));
        sv.magic = 0x43485331u;
        sv.two_p = (uint8_t)two_players; sv.ai_lvl = (uint8_t)ai_level;
        sv.auto_fl = (uint8_t)auto_flip; sv.th_id = (uint8_t)theme_id;
        sv.pos = cpos;
        sv.log_n = clog_n;
        memcpy(sv.log, clog, sizeof(sv.log));
        fwrite(&sv, sizeof(sv), 1, f);
    } else {
        chk_save_t sv;
        memset(&sv, 0, sizeof(sv));
        sv.magic = 0x43484B31u;
        sv.two_p = (uint8_t)two_players; sv.ai_lvl = (uint8_t)ai_level;
        sv.auto_fl = (uint8_t)auto_flip; sv.th_id = (uint8_t)theme_id;
        sv.pos = dpos;
        sv.log_n = dlog_n;
        memcpy(sv.log, dlog, sizeof(sv.log));
        fwrite(&sv, sizeof(sv), 1, f);
    }
    fclose(f);
    if (!silent) {
        set_banner("Partie sauvegardee !", 90);
        play_sfx(660, 880, 60, 120, 0);
    }
    return 1;
}

static int load_current_game(int silent) {
    if (!wup_fs_ok()) return 0;
    char p[128]; save_path(game_type, p, sizeof(p));
    FILE *f = fopen(p, "rb");
    if (!f) {
        if (!silent) set_banner("Aucune sauvegarde trouvee", 80);
        return 0;
    }
    int ok = 0;
    if (game_type == 0) {
        chess_save_t sv;
        if (fread(&sv, sizeof(sv), 1, f) == 1 && sv.magic == 0x43485331u) {
            cpos = sv.pos;
            clog_n = sv.log_n < MAX_HIST ? sv.log_n : MAX_HIST;
            memcpy(clog, sv.log, sizeof(clog));
            two_players = sv.two_p ? 1 : 0;
            if (sv.ai_lvl >= 1 && sv.ai_lvl <= 3) ai_level = sv.ai_lvl;
            auto_flip = sv.auto_fl ? 1 : 0;
            if (sv.th_id < 3) theme_id = sv.th_id;
            chist_n = 0; sel_sq = -1; promo_pending = 0;
            flipped = (two_players && auto_flip && cpos.turn == -1) ? 1 : 0;
            chess_refresh_status();
            ok = 1;
        }
    } else {
        chk_save_t sv;
        if (fread(&sv, sizeof(sv), 1, f) == 1 && sv.magic == 0x43484B31u) {
            dpos = sv.pos;
            dlog_n = sv.log_n < MAX_HIST ? sv.log_n : MAX_HIST;
            memcpy(dlog, sv.log, sizeof(dlog));
            two_players = sv.two_p ? 1 : 0;
            if (sv.ai_lvl >= 1 && sv.ai_lvl <= 3) ai_level = sv.ai_lvl;
            auto_flip = sv.auto_fl ? 1 : 0;
            if (sv.th_id < 3) theme_id = sv.th_id;
            dhist_n = 0; sel_sq = dpos.chain_sq;
            flipped = (two_players && auto_flip && dpos.turn == -1) ? 1 : 0;
            chk_refresh_status();
            ok = 1;
        }
    }
    fclose(f);
    if (ok) {
        dirty = 2;
        if (!silent) {
            set_banner("Partie chargee !", 90);
            play_sfx(520, 780, 60, 120, 0);
        }
    }
    return ok;
}

/* ======================== MOVE EXECUTION ======================== */
static void exec_chess_move(cmove_t m) {
    if (chist_n < MAX_HIST) chist[chist_n++] = cpos;
    chess_pos_t before = cpos;
    chess_apply(&cpos, m);

    if (clog_n < MAX_HIST) {
        chess_format_move(&before, &cpos, m, clog[clog_n++]);
    }
    int in_chk = chess_in_check(&cpos, cpos.turn);
    if (m.flags & 4) {
        play_sfx(280, 110, 65, 170, 2);
        pulse_rumble(2);
    } else if (m.flags & 2) {
        play_sfx(420, 640, 80, 140, 0);
    } else {
        play_sfx(340, 220, 42, 120, 1);
    }
    if (m.promo) play_sfx(580, 1040, 110, 160, 0);
    if (in_chk) { play_sfx(780, 520, 120, 175, 1); pulse_rumble(4); }

    sel_sq = -1;
    promo_pending = 0;
    chess_refresh_status();
    save_current_game(1);

    if (!chess_over) {
        if (two_players && auto_flip) flip_delay = 22;
        else if (!two_players && cpos.turn == -1) ai_delay = 14;
    }
    dirty = 2;
}

static void exec_chk_move(dmove_t m) {
    if (dpos.chain_sq < 0 && dhist_n < MAX_HIST) dhist[dhist_n++] = dpos;
    int was_cap = (m.cap != 255);
    int chained = chk_apply(&dpos, m);

    if (dlog_n < MAX_HIST) {
        snprintf(dlog[dlog_n++], 12, "%c%d%c%c%d",
                 'a' + (m.from & 7), 8 - (m.from >> 3),
                 was_cap ? 'x' : '-',
                 'a' + (m.to & 7), 8 - (m.to >> 3));
    }
    if (was_cap) {
        play_sfx(260, 120, 65, 170, 2);
        pulse_rumble(2);
    } else {
        play_sfx(360, 240, 40, 120, 1);
    }

    chk_refresh_status();
    if (chained) {
        sel_sq = dpos.chain_sq;
        set_banner("RAFLE ! CONTINUEZ", 60);
        if (!two_players && dpos.turn == -1) ai_delay = 18;
    } else {
        sel_sq = -1;
        save_current_game(1);
        if (!chk_over) {
            if (two_players && auto_flip) flip_delay = 22;
            else if (!two_players && dpos.turn == -1) ai_delay = 14;
        }
    }
    dirty = 2;
}

static void undo_move(void) {
    if (game_type == 0) {
        if (chist_n <= 0) return;
        /* In 1P mode undo both AI + Player moves if it's White's turn */
        int steps = (!two_players && cpos.turn == 1 && chist_n >= 2) ? 2 : 1;
        for (int i = 0; i < steps && chist_n > 0; i++) {
            cpos = chist[--chist_n];
            if (clog_n > 0) clog_n--;
        }
        sel_sq = -1; promo_pending = 0; ai_delay = 0; flip_delay = 0;
        flipped = (two_players && auto_flip && cpos.turn == -1) ? 1 : 0;
        chess_refresh_status();
    } else {
        if (dhist_n <= 0) return;
        int steps = (!two_players && dpos.turn == 1 && dhist_n >= 2) ? 2 : 1;
        for (int i = 0; i < steps && dhist_n > 0; i++) {
            dpos = dhist[--dhist_n];
            if (dlog_n > 0) dlog_n--;
        }
        sel_sq = dpos.chain_sq; ai_delay = 0; flip_delay = 0;
        flipped = (two_players && auto_flip && dpos.turn == -1) ? 1 : 0;
        chk_refresh_status();
    }
    play_sfx(420, 300, 50, 120, 1);
    set_banner("Coup annule", 55);
    dirty = 2;
}

/* ======================== DRAWING SPRITES & BOARD ======================== */
static void draw_chess_piece(int sx, int sy, int8_t pc) {
    int ap = (pc < 0 ? -pc : pc) - 1;
    if (ap < 0 || ap > 5) return;
    px_t pal[4];
    if (pc > 0) {
        pal[1] = RGB(24, 18, 14);
        pal[2] = RGB(244, 238, 224);
        pal[3] = RGB(255, 255, 252);
    } else {
        pal[1] = RGB(224, 214, 190);
        pal[2] = RGB(28, 34, 48);
        pal[3] = RGB(96, 112, 144);
    }
    const uint8_t *sp = CHESS_SPRITES[ap];
    int ox = sx + (SQ - PIECE_SZ) / 2;
    int oy = sy + (SQ - PIECE_SZ) / 2;
    px_t *fb = gfx_fb();
    for (int y = 0; y < PIECE_SZ; y++) {
        px_t *row = &fb[(oy + y) * GFX_W + ox];
        const uint8_t *sr = &sp[y * PIECE_SZ];
        for (int x = 0; x < PIECE_SZ; x++) {
            uint8_t v = sr[x];
            if (v) row[x] = pal[v];
        }
    }
}

static void draw_checker_piece(int sx, int sy, int8_t pc) {
    int cx = sx + SQ / 2, cy = sy + SQ / 2;
    int is_white = (pc > 0);
    int is_king  = (pc == 2 || pc == -2);

    px_t rim  = is_white ? RGB(176, 152, 112) : RGB(112, 18, 30);
    px_t top  = is_white ? RGB(248, 240, 222) : RGB(214, 38, 60);
    px_t hi   = is_white ? RGB(255, 252, 245) : RGB(250, 116, 134);
    px_t ring = is_white ? RGB(204, 182, 142) : RGB(156, 22, 38);

    /* 3D depth shadow & base */
    d2_disc(cx, cy + 4, 21, RGB(14, 10, 8), 110);
    d2_disc(cx, cy + 2, 20, rim, 256);
    d2_disc(cx, cy - 1, 20, top, 256);
    d2_disc(cx, cy - 1, 14, ring, 256);
    d2_disc(cx, cy - 1, 11, top, 256);
    d2_disc(cx - 5, cy - 7, 3, hi, 200);

    if (is_king) {
        /* Golden crown emblem */
        px_t gold = RGB(250, 204, 21);
        gfx_fill(cx - 9, cy + 2, 18, 4, gold);
        gfx_fill(cx - 8, cy - 4, 3, 7, gold);
        gfx_fill(cx - 1, cy - 7, 3, 10, gold);
        gfx_fill(cx + 6, cy - 4, 3, 7, gold);
        d2_disc(cx - 7, cy - 5, 2, RGB(255, 245, 180), 256);
        d2_disc(cx,     cy - 8, 2, RGB(255, 245, 180), 256);
        d2_disc(cx + 7, cy - 5, 2, RGB(255, 245, 180), 256);
    }
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t bd, px_t fg) {
    gfx_rrect(x, y, w, h, 9, bg, 256);
    gfx_rrect_outline(x, y, w, h, 9, 1, bd);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 6, lbl, fg);
}

static int board_to_screen_r(int r) { return flipped ? (7 - r) : r; }
static int board_to_screen_c(int c) { return flipped ? (7 - c) : c; }

static void render(void) {
    const btheme_t *th = &THEMES[theme_id];
    gfx_vgrad24(0, 0, GFX_W, GFX_H, th->bg_top, th->bg_bot);

    /* ---- BOARD FRAME ---- */
    gfx_rrect(BX - 12, BY - 10, BSIZE + 24, BSIZE + 26, 14, th->frame_col, 256);
    gfx_rrect_outline(BX - 12, BY - 10, BSIZE + 24, BSIZE + 26, 14, 2, th->frame_hi);

    /* Determine king-in-check square for Chess */
    int check_sq = -1;
    if (game_type == 0 && chess_in_check(&cpos, cpos.turn)) {
        for (int i = 0; i < 64; i++) if (cpos.b[i] == cpos.turn * CP_K) { check_sq = i; break; }
    }

    int last_f = (game_type == 0) ? cpos.last_from : dpos.last_from;
    int last_t = (game_type == 0) ? cpos.last_to   : dpos.last_to;

    /* ---- 8x8 SQUARES ---- */
    for (int sr = 0; sr < 8; sr++) {
        for (int sc = 0; sc < 8; sc++) {
            int r = flipped ? (7 - sr) : sr;
            int c = flipped ? (7 - sc) : sc;
            int sq = r * 8 + c;
            int x = BX + sc * SQ, y = BY + sr * SQ;

            px_t col = ((r + c) & 1) ? th->sq_dark : th->sq_light;
            if (sq == last_f || sq == last_t) col = gfx_mix(col, RGB(250, 204, 21), 105);
            if (sq == sel_sq) col = gfx_mix(col, RGB(34, 211, 238), 145);
            if (sq == check_sq) col = gfx_mix(col, RGB(239, 68, 68), 170);
            gfx_fill(x, y, SQ, SQ, col);

            /* D-pad cursor outline */
            if (r == cur_r && c == cur_c) {
                gfx_rrect_outline(x + 2, y + 2, SQ - 4, SQ - 4, 4, 2, th->accent);
            }

            /* Piece */
            if (game_type == 0) {
                if (cpos.b[sq]) draw_chess_piece(x, y, cpos.b[sq]);
            } else {
                if (dpos.b[sq]) draw_checker_piece(x, y, dpos.b[sq]);
            }
        }
    }

    /* ---- LEGAL MOVE HINTS FOR SELECTED PIECE ---- */
    if (sel_sq >= 0) {
        if (game_type == 0) {
            for (int i = 0; i < legal_cn; i++) {
                if (legal_cmoves[i].from != sel_sq) continue;
                int to = legal_cmoves[i].to;
                int sr = board_to_screen_r(to >> 3), sc = board_to_screen_c(to & 7);
                int cx = BX + sc * SQ + SQ / 2, cy = BY + sr * SQ + SQ / 2;
                if (legal_cmoves[i].flags & 4) {
                    d2_ring(cx, cy, 24, 4, RGB(239, 68, 68), 220);
                } else {
                    d2_disc(cx, cy, 8, RGB(14, 165, 233), 210);
                }
            }
        } else {
            for (int i = 0; i < legal_dn; i++) {
                if (legal_dmoves[i].from != sel_sq) continue;
                int to = legal_dmoves[i].to;
                int sr = board_to_screen_r(to >> 3), sc = board_to_screen_c(to & 7);
                int cx = BX + sc * SQ + SQ / 2, cy = BY + sr * SQ + SQ / 2;
                if (legal_dmoves[i].cap != 255) {
                    d2_ring(cx, cy, 22, 4, RGB(250, 204, 21), 235);
                    d2_disc(cx, cy, 8, RGB(239, 68, 68), 220);
                } else {
                    d2_disc(cx, cy, 9, RGB(34, 211, 238), 215);
                }
            }
        }
    } else if (game_type == 1 && legal_dn > 0 && legal_dmoves[0].cap != 255 && !chk_over) {
        /* Subtle highlight on Checkers pieces with mandatory capture */
        for (int i = 0; i < legal_dn; i++) {
            int f = legal_dmoves[i].from;
            int sr = board_to_screen_r(f >> 3), sc = board_to_screen_c(f & 7);
            gfx_rrect_outline(BX + sc * SQ + 3, BY + sr * SQ + 3, SQ - 6, SQ - 6, 6, 2, RGB(250, 204, 21));
        }
    }

    /* Coordinates a..h & 1..8 on board border */
    for (int i = 0; i < 8; i++) {
        char fc[2] = { (char)('a' + (flipped ? 7 - i : i)), 0 };
        char rc[2] = { (char)('8' - (flipped ? 7 - i : i)), 0 };
        gfx_text_c(&font_small, BX + i * SQ + SQ / 2, BY + BSIZE + 12, fc, th->frame_hi);
        gfx_text_c(&font_small, BX - 6, BY + i * SQ + SQ / 2 + 5, rc, th->frame_hi);
    }

    /* ---- RIGHT PANEL ---- */
    /* 1. Game Switcher Tabs (ECHECS / DAMES) */
    draw_btn(RX, 8, 170, 40, "ECHECS PRO",
             game_type == 0 ? th->accent : th->panel_bg,
             game_type == 0 ? th->accent : th->panel_bd,
             game_type == 0 ? RGB(14, 16, 24) : RGB(210, 220, 236));
    draw_btn(RX + 178, 8, 170, 40, "DAMES PRO",
             game_type == 1 ? th->accent : th->panel_bg,
             game_type == 1 ? th->accent : th->panel_bd,
             game_type == 1 ? RGB(14, 16, 24) : RGB(210, 220, 236));

    /* 2. Turn & Status Card */
    gfx_rrect(RX, 56, RW, 78, 12, th->panel_bg, 256);
    gfx_rrect_outline(RX, 56, RW, 78, 12, 1, th->panel_bd);
    {
        int turn = (game_type == 0) ? cpos.turn : dpos.turn;
        int over = (game_type == 0) ? chess_over : chk_over;
        d2_disc(RX + 26, 82, 12, turn == 1 ? RGB(248, 244, 234) : RGB(34, 40, 56), 256);
        d2_ring(RX + 26, 82, 12, 2, th->accent, 256);

        const char *st_txt;
        px_t st_col = RGB(240, 246, 255);
        if (ai_thinking) {
            st_txt = "IA REFLECHIT..."; st_col = th->accent2;
        } else if (over == 1) {
            st_txt = (game_type == 0) ? "ECHEC ET MAT ! BLANCS" : "VICTOIRE DES BLANCS !";
            st_col = th->accent;
        } else if (over == 2) {
            st_txt = (game_type == 0) ? "ECHEC ET MAT ! NOIRS" : "VICTOIRE DES NOIRS !";
            st_col = th->accent;
        } else if (over == 3) {
            st_txt = "MATCH NUL (PAT)"; st_col = th->accent2;
        } else if (check_sq >= 0) {
            st_txt = (turn == 1) ? "ECHEC ! TOUR BLANCS" : "ECHEC ! TOUR NOIRS";
            st_col = RGB(255, 108, 108);
        } else {
            st_txt = (turn == 1) ? "TOUR DES BLANCS" : "TOUR DES NOIRS";
        }
        gfx_text(&font_body, RX + 48, 88, st_txt, st_col);

        /* Material balance / checker count line */
        char mbuf[56];
        if (game_type == 0) {
            int wm = 0, bm = 0;
            static const int MV[7] = { 0, 1, 3, 3, 5, 9, 0 };
            for (int i = 0; i < 64; i++) {
                if (cpos.b[i] > 0) wm += MV[cpos.b[i]];
                else if (cpos.b[i] < 0) bm += MV[-cpos.b[i]];
            }
            int diff = wm - bm;
            if (diff > 0) snprintf(mbuf, sizeof(mbuf), "Avantage Blancs +%d  |  Coups: %d", diff, clog_n);
            else if (diff < 0) snprintf(mbuf, sizeof(mbuf), "Avantage Noirs +%d  |  Coups: %d", -diff, clog_n);
            else snprintf(mbuf, sizeof(mbuf), "Materiel egal  |  Coups: %d", clog_n);
        } else {
            int wp = 0, bp = 0, wk = 0, bk = 0;
            for (int i = 0; i < 64; i++) {
                if (dpos.b[i] == 1) wp++; else if (dpos.b[i] == 2) { wp++; wk++; }
                else if (dpos.b[i] == -1) bp++; else if (dpos.b[i] == -2) { bp++; bk++; }
            }
            snprintf(mbuf, sizeof(mbuf), "Blancs: %d (%dD)  |  Noirs: %d (%dD)", wp, wk, bp, bk);
        }
        gfx_text(&font_small, RX + 14, 120, mbuf, th->text_sub);
    }

    /* 3. Mode, AI Level / Rotation & Theme Buttons */
    {
        draw_btn(RX, 142, 180, 34, two_players ? "MODE: 2J FACE" : "MODE: 1J vs IA",
                 th->panel_bg, th->accent, RGB(236, 242, 250));
        if (!two_players) {
            static const char *LV[4] = { "", "IA: DEBUTANT", "IA: CLUB", "IA: MAITRE" };
            draw_btn(RX + 188, 142, 160, 34, LV[ai_level],
                     th->panel_bg, th->accent2, th->accent2);
        } else {
            draw_btn(RX + 188, 142, 160, 34, auto_flip ? "ROTATION: AUTO" : "ROTATION: FIXE",
                     th->panel_bg, auto_flip ? th->accent2 : th->panel_bd,
                     auto_flip ? th->accent2 : th->text_sub);
        }

        char thb[28]; snprintf(thb, sizeof(thb), "THEME: %s", th->name);
        draw_btn(RX, 184, 180, 34, thb, th->panel_bg, th->panel_bd, RGB(224, 232, 244));
        draw_btn(RX + 188, 184, 160, 34, "PIVOTER 180 (R)", th->panel_bg, th->panel_bd, RGB(224, 232, 244));
    }

    /* 4. Move History Box */
    gfx_rrect(RX, 226, RW, 134, 12, th->box_bg, 256);
    gfx_rrect_outline(RX, 226, RW, 134, 12, 1, th->panel_bd);
    gfx_text(&font_small, RX + 14, 246, "HISTORIQUE DES COUPS", th->accent);
    if (banner_timer > 0) {
        gfx_text(&font_small, RX + 190, 246, status_banner, th->accent2);
    }
    {
        int n = (game_type == 0) ? clog_n : dlog_n;
        char (*lg)[12] = (game_type == 0) ? clog : dlog;
        int pairs = (n + 1) / 2;
        int start = pairs > 5 ? pairs - 5 : 0;
        if (n == 0) {
            gfx_text(&font_small, RX + 14, 278, "Touchez une piece au stylet pour jouer.", th->text_sub);
            gfx_text(&font_small, RX + 14, 300, game_type == 0 ?
                     "Roque, en passant & promotion actifs." :
                     "Prise obligatoire & rafles actives.", th->text_sub);
        } else {
            for (int p = start; p < pairs; p++) {
                int row = p - start;
                char line[44];
                const char *m1 = lg[p * 2];
                const char *m2 = (p * 2 + 1 < n) ? lg[p * 2 + 1] : "";
                snprintf(line, sizeof(line), "%2d.  %-9s  %s", p + 1, m1, m2);
                gfx_text(&font_small, RX + 16, 270 + row * 19, line,
                         (p == pairs - 1) ? RGB(245, 250, 255) : th->text_sub);
            }
        }
    }

    /* 5. Action Buttons */
    draw_btn(RX,       368, 110, 36, "ANNULER", th->panel_bg, th->panel_bd, RGB(230, 238, 250));
    draw_btn(RX + 119, 368, 110, 36, "SAUVER",  th->panel_bg, th->accent,   th->accent);
    draw_btn(RX + 238, 368, 110, 36, "CHARGER", th->panel_bg, th->accent2,  th->accent2);

    draw_btn(RX,       412, 229, 36, "NOUVELLE PARTIE (+)", gfx_mix(th->panel_bg, th->accent, 40), th->accent, RGB(248, 250, 255));
    draw_btn(RX + 238, 412, 110, 36, opt_audio ? "SON: ON" : "SON: OFF",
             th->panel_bg, opt_audio ? th->accent2 : th->panel_bd,
             opt_audio ? th->accent2 : th->text_sub);

    gfx_text_c(&font_small, RX + RW / 2, 468, "L: Annuler  |  R: Pivoter  |  HOME: Menu", th->text_sub);

    /* ---- CHESS PROMOTION POPUP ---- */
    if (promo_pending) {
        gfx_rrect(96, 176, 304, 128, 14, RGB(14, 18, 30), 256);
        gfx_rrect_outline(96, 176, 304, 128, 14, 2, th->accent);
        gfx_text_c(&font_body, 248, 206, "PROMOTION DU PION", th->accent);
        static const int8_t PR[4] = { CP_Q, CP_R, CP_B, CP_N };
        for (int i = 0; i < 4; i++) {
            int px = 112 + i * 70;
            gfx_rrect(px, 222, 62, 66, 10, th->panel_bg, 256);
            gfx_rrect_outline(px, 222, 62, 66, 10, 1, th->accent2);
            draw_chess_piece(px + 3, 227, (int8_t)(cpos.turn * PR[i]));
        }
    }

    gfx_present(0, 0, 1, GFX_H);
}

/* ======================== INPUT HANDLING ======================== */
static void handle_square_click(int r, int c) {
    int sq = r * 8 + c;
    if (game_type == 0) {
        if (chess_over || (!two_players && cpos.turn == -1)) return;
        if (sel_sq >= 0) {
            /* Check if clicking a legal destination */
            for (int i = 0; i < legal_cn; i++) {
                if (legal_cmoves[i].from == sel_sq && legal_cmoves[i].to == sq) {
                    if (legal_cmoves[i].promo) {
                        promo_base = legal_cmoves[i];
                        promo_pending = 1;
                        dirty = 2;
                        return;
                    }
                    exec_chess_move(legal_cmoves[i]);
                    return;
                }
            }
        }
        if (cpos.b[sq] && (cpos.b[sq] > 0 ? 1 : -1) == cpos.turn) {
            sel_sq = (sel_sq == sq) ? -1 : sq;
            play_sfx(520, 620, 22, 85, 0);
            dirty = 2;
        } else {
            sel_sq = -1;
            dirty = 2;
        }
    } else {
        if (chk_over || (!two_players && dpos.turn == -1)) return;
        if (sel_sq >= 0) {
            for (int i = 0; i < legal_dn; i++) {
                if (legal_dmoves[i].from == sel_sq && legal_dmoves[i].to == sq) {
                    exec_chk_move(legal_dmoves[i]);
                    return;
                }
            }
        }
        /* During a multi-capture chain, lock selection to chain_sq */
        if (dpos.chain_sq >= 0) {
            sel_sq = dpos.chain_sq;
            dirty = 2;
            return;
        }
        if (dpos.b[sq] && (dpos.b[sq] > 0 ? 1 : -1) == dpos.turn) {
            /* Only select piece if it has at least one legal move */
            int has = 0;
            for (int i = 0; i < legal_dn; i++) if (legal_dmoves[i].from == sq) { has = 1; break; }
            if (has) {
                sel_sq = (sel_sq == sq) ? -1 : sq;
                play_sfx(520, 620, 22, 85, 0);
            } else {
                set_banner("Prise obligatoire !", 60);
                play_sfx(180, 140, 50, 120, 1);
            }
            dirty = 2;
        } else {
            sel_sq = -1;
            dirty = 2;
        }
    }
}

/* ======================== MAIN LOOP ======================== */
int main(void) {
    gfx_begin();
    init_audio();
    chess_reset();
    chk_reset();
    /* Try auto-loading saved Chess session if present */
    load_current_game(1);

    int prev_touch = 0;

    for (;;) {
        unsigned press = wup_repeat();
        int tx = 0, ty = 0;
        int touching = wup_touch(&tx, &ty);
        int tap = (touching && !prev_touch);
        prev_touch = touching;

        if (press & WUP_HOME) {
            save_current_game(1);
            break;
        }

        /* Rumble edge-triggered only */
        int want_r = (rumble_frames > 0) ? 1 : 0;
        if (rumble_frames > 0) rumble_frames--;
        if (want_r != last_rumble) { wup_rumble(want_r); last_rumble = want_r; }

        if (banner_timer > 0) { banner_timer--; if (banner_timer == 0) dirty = 2; }

        /* Delayed auto-flip in 2P Face-to-Face mode so players clearly see the move first */
        if (flip_delay > 0) {
            if (--flip_delay == 0 && two_players && auto_flip) {
                int turn = (game_type == 0) ? cpos.turn : dpos.turn;
                flipped = (turn == -1) ? 1 : 0;
                play_sfx(380, 540, 45, 90, 0);
                dirty = 2;
            }
        }

        /* Delayed AI move (displays "IA REFLECHIT..." cleanly before thinking!) */
        if (ai_delay > 0) {
            if (ai_delay == 10 && !ai_thinking) {
                ai_thinking = 1;
                dirty = 2;
            }
            if (--ai_delay == 0) {
                if (game_type == 0 && !chess_over && !two_players && cpos.turn == -1) {
                    cmove_t m;
                    if (chess_pick_ai(&m)) exec_chess_move(m);
                } else if (game_type == 1 && !chk_over && !two_players && dpos.turn == -1) {
                    dmove_t m;
                    if (chk_pick_ai(&m)) exec_chk_move(m);
                }
                ai_thinking = 0;
                dirty = 2;
            }
        }

        /* Promotion popup input */
        if (promo_pending) {
            static const uint8_t PR[4] = { CP_Q, CP_R, CP_B, CP_N };
            if (tap && ty >= 220 && ty <= 290 && tx >= 110 && tx <= 390) {
                int idx = (tx - 112) / 70;
                if (idx >= 0 && idx < 4) {
                    promo_base.promo = PR[idx];
                    exec_chess_move(promo_base);
                }
            } else if (press & WUP_A) {
                promo_base.promo = CP_Q;
                exec_chess_move(promo_base);
            } else if (press & WUP_B) {
                promo_pending = 0; dirty = 2;
            }
        } else {
            /* D-Pad cursor & physical shortcuts */
            int dmul = flipped ? -1 : 1;
            if (press & WUP_UP)    { cur_r = (cur_r - dmul + 8) & 7; dirty = 2; }
            if (press & WUP_DOWN)  { cur_r = (cur_r + dmul + 8) & 7; dirty = 2; }
            if (press & WUP_LEFT)  { cur_c = (cur_c - dmul + 8) & 7; dirty = 2; }
            if (press & WUP_RIGHT) { cur_c = (cur_c + dmul + 8) & 7; dirty = 2; }
            if (press & WUP_A)     handle_square_click(cur_r, cur_c);
            if (press & WUP_B)     { if (game_type == 0 || dpos.chain_sq < 0) { sel_sq = -1; dirty = 2; } }
            if (press & WUP_L)     undo_move();
            if (press & WUP_R)     { flipped = !flipped; play_sfx(400, 520, 35, 90, 0); dirty = 2; }
            if (press & WUP_Y)     save_current_game(0);
            if (press & WUP_PLUS)  {
                if (game_type == 0) chess_reset(); else chk_reset();
                set_banner("Nouvelle partie !", 70);
                play_sfx(440, 660, 70, 120, 0);
            }

            /* Stylus / Touch input */
            if (tap) {
                if (tx >= BX && tx < BX + BSIZE && ty >= BY && ty < BY + BSIZE) {
                    int sc = (tx - BX) / SQ, sr = (ty - BY) / SQ;
                    int r = flipped ? (7 - sr) : sr;
                    int c = flipped ? (7 - sc) : sc;
                    cur_r = r; cur_c = c;
                    handle_square_click(r, c);
                } else if (tx >= RX && tx <= RX + RW) {
                    if (ty >= 8 && ty <= 48) {
                        int want_g = (tx >= RX + 174) ? 1 : 0;
                        if (want_g != game_type) {
                            save_current_game(1);
                            game_type = want_g;
                            sel_sq = (game_type == 1) ? dpos.chain_sq : -1;
                            ai_delay = 0; flip_delay = 0;
                            load_current_game(1);
                            play_sfx(500, 700, 45, 110, 0);
                            dirty = 2;
                        }
                    } else if (ty >= 142 && ty <= 176) {
                        if (tx < RX + 184) {
                            two_players = !two_players;
                            ai_delay = 0; flip_delay = 0;
                            if (!two_players) {
                                flipped = 0;
                                int turn = (game_type == 0) ? cpos.turn : dpos.turn;
                                if (turn == -1) ai_delay = 14;
                            }
                            play_sfx(480, 640, 40, 100, 0);
                            dirty = 2;
                        } else {
                            if (!two_players) {
                                ai_level = (ai_level % 3) + 1;
                            } else {
                                auto_flip = !auto_flip;
                            }
                            play_sfx(540, 720, 40, 100, 0);
                            dirty = 2;
                        }
                    } else if (ty >= 184 && ty <= 218) {
                        if (tx < RX + 184) {
                            theme_id = (theme_id + 1) % 3;
                        } else {
                            flipped = !flipped;
                        }
                        play_sfx(460, 620, 40, 100, 0);
                        dirty = 2;
                    } else if (ty >= 368 && ty <= 404) {
                        if (tx < RX + 114) undo_move();
                        else if (tx < RX + 233) save_current_game(0);
                        else load_current_game(0);
                    } else if (ty >= 412 && ty <= 448) {
                        if (tx < RX + 233) {
                            if (game_type == 0) chess_reset(); else chk_reset();
                            set_banner("Nouvelle partie !", 70);
                            play_sfx(440, 660, 70, 120, 0);
                        } else {
                            opt_audio = !opt_audio;
                            if (opt_audio) play_sfx(660, 880, 50, 120, 0);
                            dirty = 2;
                        }
                    }
                }
            }
        }

        if (dirty > 0) {
            render();
            dirty--;
        } else {
            wup_sleep(16);
        }
    }

    wup_rumble(0);
    if (audio_open) wup_audio_close();
    return 0;
}
