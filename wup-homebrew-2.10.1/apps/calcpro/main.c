/* Calc Pro: Calculatrice Scientifique, Programmeur (HEX/DEC/OCT/BIN 32-bit) & Electronique
 * (Code couleur resistances 4 bandes, Loi d'Ohm & Calculateur LED) pour Wii U GamePad. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "wup.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("Calc Pro");

#define C_BG      RGB(11, 15, 25)
#define C_PANEL   RGB(20, 27, 45)
#define C_CARD    RGB(28, 37, 60)
#define C_CARD2   RGB(38, 49, 78)
#define C_BDR     RGB(56, 70, 108)
#define C_INDIGO  RGB(99, 102, 241)
#define C_INDIGO2 RGB(129, 140, 248)
#define C_CYAN    RGB(14, 165, 233)
#define C_ORANGE  RGB(249, 115, 22)
#define C_GREEN   RGB(16, 185, 129)
#define C_RED     RGB(239, 68, 68)
#define C_AMBER   RGB(245, 158, 11)
#define C_TXT     RGB(241, 245, 249)
#define C_SUB     RGB(148, 163, 184)

typedef struct { int x, y, w, h; } rect_t;
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

static void click_snd(int hi) { sfx_tone(hi ? 980 : 660, hi ? 1120 : 580, 18, 110, 0); }
static void err_snd(void)     { sfx_tone(220, 150, 90, 140, 1); }

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int pressed, const font_t *f) {
    px_t c = pressed ? gfx_mix(bg, RGB(255, 255, 255), 80) : bg;
    gfx_rrect(x, y, w, h, 10, c, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, gfx_mix(c, RGB(255, 255, 255), 45));
    gfx_text_c(f ? f : &font_body, x + w / 2, y + h / 2 + (f == &font_small ? 5 : 7), lbl, fg);
}

/* ========================= TAB 0: SCIENTIFIC ========================= */
static char sci_in[32] = "0";
static char sci_expr[64] = "";
static char sci_hist[3][48];
static double sci_acc = 0.0, sci_mem = 0.0, sci_ans = 0.0;
static char sci_op = 0;
static int sci_new = 1, sci_err = 0, sci_deg = 1;

static void fmt_dbl(char *out, int cap, double v) {
    if (isnan(v) || isinf(v)) { snprintf(out, (size_t)cap, "Erreur"); return; }
    if (fabs(v) < 1e-12) v = 0.0;
    snprintf(out, (size_t)cap, "%.10g", v);
}
static void sci_push_hist(const char *s) {
    memcpy(sci_hist[2], sci_hist[1], sizeof sci_hist[0]);
    memcpy(sci_hist[1], sci_hist[0], sizeof sci_hist[0]);
    snprintf(sci_hist[0], sizeof sci_hist[0], "%s", s);
}
static double sci_cur(void) { return strtod(sci_in, NULL); }
static void sci_set(double v) {
    if (isnan(v) || isinf(v)) { sci_err = 1; strcpy(sci_in, "Erreur"); err_snd(); return; }
    sci_err = 0;
    fmt_dbl(sci_in, sizeof sci_in, v);
}
static void sci_eval_pending(void) {
    if (!sci_op) { sci_acc = sci_cur(); return; }
    double b = sci_cur(), r = sci_acc;
    if (sci_op == '+') r = sci_acc + b;
    else if (sci_op == '-') r = sci_acc - b;
    else if (sci_op == '*') r = sci_acc * b;
    else if (sci_op == '/') { if (fabs(b) < 1e-15) { sci_err = 1; strcpy(sci_in, "Div / 0"); err_snd(); sci_op = 0; return; } r = sci_acc / b; }
    else if (sci_op == '^') r = pow(sci_acc, b);
    sci_acc = r;
    sci_ans = r;
    sci_set(r);
}
static void sci_key(const char *k) {
    if (!strcmp(k, "AC")) {
        strcpy(sci_in, "0"); sci_expr[0] = 0; sci_acc = 0; sci_op = 0; sci_new = 1; sci_err = 0; click_snd(1); return;
    }
    if (sci_err) { strcpy(sci_in, "0"); sci_err = 0; sci_new = 1; }
    if (k[0] >= '0' && k[0] <= '9' && !k[1]) {
        if (sci_new || !strcmp(sci_in, "0")) { sci_in[0] = k[0]; sci_in[1] = 0; sci_new = 0; }
        else if (strlen(sci_in) < 18) { size_t n = strlen(sci_in); sci_in[n] = k[0]; sci_in[n + 1] = 0; }
        click_snd(0); return;
    }
    if (!strcmp(k, ".")) {
        if (sci_new) { strcpy(sci_in, "0."); sci_new = 0; }
        else if (!strchr(sci_in, '.') && strlen(sci_in) < 18) strcat(sci_in, ".");
        click_snd(0); return;
    }
    if (!strcmp(k, "DEL")) {
        size_t n = strlen(sci_in);
        if (sci_new || n <= 1) { strcpy(sci_in, "0"); sci_new = 1; }
        else { sci_in[n - 1] = 0; if (!strcmp(sci_in, "-")) strcpy(sci_in, "0"); }
        click_snd(0); return;
    }
    if (!strcmp(k, "+/-")) { sci_set(-sci_cur()); click_snd(0); return; }
    if (!strcmp(k, "DEG")) { sci_deg = !sci_deg; click_snd(1); return; }
    if (!strcmp(k, "MC"))  { sci_mem = 0.0; click_snd(1); return; }
    if (!strcmp(k, "MR"))  { sci_set(sci_mem); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "M+"))  { sci_mem += sci_cur(); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "M-"))  { sci_mem -= sci_cur(); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "ANS")) { sci_set(sci_ans); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "pi"))  { sci_set(3.14159265358979323846); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "e"))   { sci_set(2.71828182845904523536); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "%"))   { sci_set(sci_cur() / 100.0); sci_new = 1; click_snd(1); return; }

    /* Unary scientific ops */
    double v = sci_cur(), rad = sci_deg ? v * (3.14159265358979323846 / 180.0) : v;
    if (!strcmp(k, "sin"))  { sci_set(sin(rad)); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "cos"))  { sci_set(cos(rad)); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "tan"))  { sci_set(tan(rad)); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "sqrt")) { if (v < 0) { sci_err = 1; strcpy(sci_in, "Domaine"); err_snd(); } else { sci_set(sqrt(v)); sci_new = 1; click_snd(1); } return; }
    if (!strcmp(k, "x^2"))  { sci_set(v * v); sci_new = 1; click_snd(1); return; }
    if (!strcmp(k, "1/x"))  { if (fabs(v) < 1e-15) { sci_err = 1; strcpy(sci_in, "Div / 0"); err_snd(); } else { sci_set(1.0 / v); sci_new = 1; click_snd(1); } return; }
    if (!strcmp(k, "log"))  { if (v <= 0) { sci_err = 1; strcpy(sci_in, "Domaine"); err_snd(); } else { sci_set(log10(v)); sci_new = 1; click_snd(1); } return; }
    if (!strcmp(k, "ln"))   { if (v <= 0) { sci_err = 1; strcpy(sci_in, "Domaine"); err_snd(); } else { sci_set(log(v)); sci_new = 1; click_snd(1); } return; }

    /* Binary ops & equals */
    if (!strcmp(k, "+") || !strcmp(k, "-") || !strcmp(k, "*") || !strcmp(k, "/") || !strcmp(k, "^")) {
        if (!sci_new) sci_eval_pending();
        else sci_acc = sci_cur();
        sci_op = k[0];
        char a[24]; fmt_dbl(a, sizeof a, sci_acc);
        snprintf(sci_expr, sizeof sci_expr, "%s %c", a, sci_op);
        sci_new = 1; click_snd(1); return;
    }
    if (!strcmp(k, "=")) {
        if (sci_op) {
            char a[20], b[20], res[24], hl[48];
            fmt_dbl(a, sizeof a, sci_acc); fmt_dbl(b, sizeof b, sci_cur());
            char op = sci_op;
            sci_eval_pending();
            if (!sci_err) {
                fmt_dbl(res, sizeof res, sci_cur());
                snprintf(sci_expr, sizeof sci_expr, "%s %c %s =", a, op, b);
                snprintf(hl, sizeof hl, "%s %c %s = %s", a, op, b, res);
                sci_push_hist(hl);
            }
            sci_op = 0; sci_new = 1;
        } else { sci_ans = sci_cur(); sci_new = 1; }
        click_snd(1);
    }
}

static const char *const sci_keys[5][7] = {
    { "DEG",  "MC",  "MR",  "M+",  "M-",  "DEL", "AC" },
    { "sin",  "cos", "tan", "7",   "8",   "9",   "/"  },
    { "sqrt", "x^2", "1/x", "4",   "5",   "6",   "*"  },
    { "log",  "ln",  "^",   "1",   "2",   "3",   "-"  },
    { "pi",   "e",   "ANS", "+/-", "0",   ".",   "+"  },
};

/* ========================= TAB 1: PROGRAMMER ========================= */
static uint32_t prg_val = 0x000000FFu, prg_acc = 0;
static int prg_bits = 32; /* 8, 16, 32 */
static int prg_op = 0;    /* 1:+ 2:- 3:* 4:/ 5:AND 6:OR 7:XOR */
static int prg_new = 1;

static uint32_t prg_mask(void) { return prg_bits == 8 ? 0xFFu : prg_bits == 16 ? 0xFFFFu : 0xFFFFFFFFu; }
static void prg_apply_op(void) {
    uint32_t m = prg_mask(), a = prg_acc & m, b = prg_val & m, r = b;
    if (prg_op == 1) r = a + b;
    else if (prg_op == 2) r = a - b;
    else if (prg_op == 3) r = a * b;
    else if (prg_op == 4) r = b ? (a / b) : 0;
    else if (prg_op == 5) r = a & b;
    else if (prg_op == 6) r = a | b;
    else if (prg_op == 7) r = a ^ b;
    prg_val = r & m;
    prg_acc = prg_val;
}
static void prg_key(const char *k) {
    uint32_t m = prg_mask();
    if (!strcmp(k, "CLR")) { prg_val = 0; prg_acc = 0; prg_op = 0; prg_new = 1; click_snd(1); return; }
    if (!strcmp(k, "DEL")) { prg_val = (prg_val >> 4) & m; click_snd(0); return; }
    if (!strcmp(k, "NOT")) { prg_val = (~prg_val) & m; prg_new = 1; click_snd(1); return; }
    if (!strcmp(k, "<<"))  { prg_val = (prg_val << 1) & m; click_snd(1); return; }
    if (!strcmp(k, ">>"))  { prg_val = (prg_val >> 1) & m; click_snd(1); return; }
    if (!strcmp(k, "BITS")){ prg_bits = prg_bits == 32 ? 16 : prg_bits == 16 ? 8 : 32; prg_val &= prg_mask(); click_snd(1); return; }
    if (strlen(k) == 1 && ((k[0] >= '0' && k[0] <= '9') || (k[0] >= 'A' && k[0] <= 'F'))) {
        uint32_t d = (k[0] <= '9') ? (uint32_t)(k[0] - '0') : (uint32_t)(k[0] - 'A' + 10);
        prg_val = prg_new ? (d & m) : (((prg_val << 4) | d) & m);
        prg_new = 0; click_snd(0); return;
    }
    int op = !strcmp(k, "+") ? 1 : !strcmp(k, "-") ? 2 : !strcmp(k, "*") ? 3 : !strcmp(k, "/") ? 4 :
             !strcmp(k, "AND") ? 5 : !strcmp(k, "OR") ? 6 : !strcmp(k, "XOR") ? 7 : 0;
    if (op) {
        if (!prg_new && prg_op) prg_apply_op();
        else prg_acc = prg_val;
        prg_op = op; prg_new = 1; click_snd(1); return;
    }
    if (!strcmp(k, "=")) {
        if (prg_op) { prg_apply_op(); prg_op = 0; prg_new = 1; }
        click_snd(1);
    }
}

static const char *const prg_keys[4][7] = {
    { "A", "B", "C", "7", "8", "9", "AND" },
    { "D", "E", "F", "4", "5", "6", "OR"  },
    { "<<", ">>", "NOT", "1", "2", "3", "XOR" },
    { "BITS", "DEL", "CLR", "0", "+", "-", "=" },
};

/* ========================= TAB 2: ELECTRONICS ========================= */
typedef struct { const char *name; px_t col; px_t fg; int val; double mult; const char *tol; } rcol_t;
static const rcol_t k_rcol[12] = {
    { "Noir",   RGB(24, 24, 28),    RGB(240,240,245), 0, 1.0,       NULL     },
    { "Marron", RGB(120, 62, 24),   RGB(255,255,255), 1, 10.0,      "+/-1%"  },
    { "Rouge",  RGB(220, 38, 38),   RGB(255,255,255), 2, 100.0,     "+/-2%"  },
    { "Orange", RGB(249, 115, 22),  RGB(15, 15, 20),  3, 1000.0,    NULL     },
    { "Jaune",  RGB(250, 204, 21),  RGB(15, 15, 20),  4, 10000.0,   NULL     },
    { "Vert",   RGB(22, 163, 74),   RGB(255,255,255), 5, 100000.0,  "+/-0.5%"},
    { "Bleu",   RGB(37, 99, 235),   RGB(255,255,255), 6, 1000000.0, "+/-0.25%"},
    { "Violet", RGB(147, 51, 234),  RGB(255,255,255), 7, 10000000.0,"+/-0.1%"},
    { "Gris",   RGB(107, 114, 128), RGB(255,255,255), 8, 0.0,       NULL     },
    { "Blanc",  RGB(241, 245, 249), RGB(15, 15, 20),  9, 0.0,       NULL     },
    { "Or",     RGB(212, 175, 55),  RGB(15, 15, 20), -1, 0.1,       "+/-5%"  },
    { "Argent", RGB(180, 190, 204), RGB(15, 15, 20), -1, 0.01,      "+/-10%" },
};
static int r_b1 = 4, r_b2 = 7, r_mul = 2, r_tol = 10; /* Default 4.7 kOhm +/-5% */
static int r_sel_band = 0; /* 0..3 */

/* Ohm's law & LED resistor calculator */
static double ohm_u = 5.0;      /* Volts */
static double ohm_i = 20.0;     /* mA */
static double led_vf = 2.0;     /* LED forward voltage */
static int led_preset = 0;      /* 0:Rouge 1.8V, 1:Verte 2.2V, 2:Bleue 3.2V, 3:Blanche 3.3V */

static const int k_e24[] = {
    10, 12, 15, 18, 22, 27, 33, 39, 47, 56, 68, 82,
    100, 120, 150, 180, 220, 270, 330, 390, 470, 560, 680, 820,
    1000, 1200, 1500, 1800, 2200, 2700, 3300, 3900, 4700, 5600, 6800, 8200, 10000
};
static int nearest_e24(double r) {
    if (r <= 10.0) return 10;
    for (unsigned i = 0; i < sizeof k_e24 / sizeof k_e24[0]; i++)
        if ((double)k_e24[i] >= r) return k_e24[i];
    return 10000;
}
static void fmt_ohm(char *out, int cap, double r) {
    if (r >= 1e6) snprintf(out, (size_t)cap, "%.2f MOhm", r / 1e6);
    else if (r >= 1e3) snprintf(out, (size_t)cap, "%.2f kOhm", r / 1e3);
    else snprintf(out, (size_t)cap, "%.1f Ohm", r);
}

/* ========================= RENDER & INPUT ========================= */
static int tab = 0;
static int tap_x = -1, tap_y = -1;

static void draw_header(void) {
    gfx_fill(0, 0, GFX_W, 54, C_PANEL);
    gfx_fill(0, 53, GFX_W, 1, C_BDR);
    gfx_rrect(14, 10, 34, 34, 9, C_INDIGO, 256);
    gfx_text_c(&font_body, 31, 34, "=", RGB(255, 255, 255));
    gfx_text(&font_label, 58, 35, "Calc Pro", C_TXT);

    static const char *const tnames[3] = { "Scientifique", "Programmeur", "Electronique" };
    for (int i = 0; i < 3; i++) {
        int tx = 240 + i * 168;
        int on = (tab == i);
        gfx_rrect(tx, 9, 158, 36, 10, on ? C_INDIGO : C_CARD, 256);
        if (!on) gfx_rrect_outline(tx, 9, 158, 36, 10, 1, C_BDR);
        gfx_text_c(&font_small, tx + 79, 32, tnames[i], on ? RGB(255, 255, 255) : C_SUB);
    }
    gfx_text(&font_small, GFX_W - 102, 32, "L/R  HOME", C_SUB);
}

static void render_sci(void) {
    /* Display panel (y = 62..160) */
    gfx_rrect(16, 62, GFX_W - 32, 98, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 62, GFX_W - 32, 98, 14, 1, C_BDR);

    /* History on left side of display */
    gfx_text(&font_small, 28, 82, sci_deg ? "DEG" : "RAD", C_CYAN);
    if (fabs(sci_mem) > 1e-12) gfx_text(&font_small, 76, 82, "MEM", C_AMBER);
    for (int i = 0; i < 3; i++)
        if (sci_hist[i][0]) gfx_text(&font_small, 28, 105 + i * 19, sci_hist[i], C_SUB);

    /* Expression & big value on right */
    int ew = gfx_text_w(&font_body, sci_expr);
    gfx_text(&font_body, GFX_W - 32 - ew, 94, sci_expr, C_SUB);
    int vw = gfx_text_w(&font_big, sci_in);
    const font_t *vf = vw > 520 ? &font_title : &font_big;
    vw = gfx_text_w(vf, sci_in);
    gfx_text(vf, GFX_W - 32 - vw, 148, sci_in, sci_err ? C_RED : C_TXT);

    /* Keypad 5x7 (y = 168..422, 5 rows x 46px + 4 gaps x 6px = 254px) */
    int x0 = 16, y0 = 168, bw = 110, bh = 46, gx = 8, gy = 6;
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 7; c++) {
            const char *k = sci_keys[r][c];
            int bx = x0 + c * (bw + gx), by = y0 + r * (bh + gy);
            px_t bg = C_CARD;
            px_t fg = C_TXT;
            if (!strcmp(k, "AC")) bg = C_RED;
            else if (!strcmp(k, "DEL")) bg = RGB(140, 48, 56);
            else if (!strcmp(k, "+") || !strcmp(k, "-") || !strcmp(k, "*") || !strcmp(k, "/") || !strcmp(k, "^")) bg = C_ORANGE;
            else if (c < 3 || r == 0) bg = C_CARD2;
            const char *disp = !strcmp(k, "DEG") ? (sci_deg ? "DEG" : "RAD") : k;
            draw_btn(bx, by, bw, bh, disp, bg, fg, in_r(tap_x, tap_y, bx, by, bw, bh), &font_body);
        }
    }
    /* Bottom equals & % bar (y = 430..468, zero overlap!) */
    draw_btn(16, 430, 110, 38, "%", C_CARD2, C_TXT, in_r(tap_x, tap_y, 16, 430, 110, 38), &font_body);
    draw_btn(134, 430, GFX_W - 150, 38, "=  CALCULER", C_INDIGO, RGB(255, 255, 255), in_r(tap_x, tap_y, 134, 430, GFX_W - 150, 38), &font_body);
}

static void render_prg(void) {
    /* Multi-base display panel */
    gfx_rrect(16, 64, GFX_W - 32, 114, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 64, GFX_W - 32, 114, 14, 1, C_BDR);

    char s_hex[32], s_dec[32], s_oct[32], s_signed[32];
    int32_t sv = prg_bits == 8 ? (int8_t)prg_val : prg_bits == 16 ? (int16_t)prg_val : (int32_t)prg_val;
    snprintf(s_hex, sizeof s_hex, "0x%0*X", prg_bits / 4, (unsigned)prg_val);
    snprintf(s_dec, sizeof s_dec, "%u", (unsigned)prg_val);
    snprintf(s_signed, sizeof s_signed, "(signe: %d)", (int)sv);
    snprintf(s_oct, sizeof s_oct, "0%o", (unsigned)prg_val);

    gfx_text(&font_small, 30, 92,  "HEX", C_INDIGO2); gfx_text(&font_title, 86, 98,  s_hex, C_TXT);
    gfx_text(&font_small, 30, 128, "DEC", C_CYAN);    gfx_text(&font_body,  86, 130, s_dec, C_TXT);
    gfx_text(&font_small, 260, 130, s_signed, C_SUB);
    gfx_text(&font_small, 30, 160, "OCT", C_GREEN);   gfx_text(&font_body,  86, 162, s_oct, C_TXT);

    char binfo[32]; snprintf(binfo, sizeof binfo, "%d-BIT", prg_bits);
    gfx_rrect(GFX_W - 114, 76, 84, 30, 8, C_INDIGO, 256);
    gfx_text_c(&font_small, GFX_W - 72, 96, binfo, RGB(255, 255, 255));

    /* Interactive 32-bit binary toggle strip (2 rows of 16 bits) */
    gfx_rrect(16, 186, GFX_W - 32, 76, 12, C_PANEL, 256);
    gfx_rrect_outline(16, 186, GFX_W - 32, 76, 12, 1, C_BDR);
    for (int bit = 31; bit >= 0; bit--) {
        int row = (bit >= 16) ? 0 : 1;
        int col = 15 - (bit & 15);
        int grp = col / 4;
        int bx = 28 + col * 48 + grp * 10;
        int by = 194 + row * 32;
        int enabled = (bit < prg_bits);
        int on = enabled && ((prg_val >> bit) & 1u);
        px_t bg = !enabled ? RGB(18, 22, 34) : on ? C_GREEN : C_CARD2;
        gfx_rrect(bx, by, 42, 26, 6, bg, 256);
        char bl[6]; snprintf(bl, sizeof bl, "%d", on ? 1 : 0);
        gfx_text_c(&font_small, bx + 21, by + 18, enabled ? bl : "-", on ? RGB(255, 255, 255) : C_SUB);
    }

    /* Hex & Bitwise keypad (4x7) */
    int x0 = 16, y0 = 272, bw = 110, bh = 44, gx = 8, gy = 7;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 7; c++) {
            const char *k = prg_keys[r][c];
            int bx = x0 + c * (bw + gx), by = y0 + r * (bh + gy);
            px_t bg = C_CARD;
            if (!strcmp(k, "=")) bg = C_INDIGO;
            else if (!strcmp(k, "CLR")) bg = C_RED;
            else if (c == 6 || !strcmp(k, "+") || !strcmp(k, "-") || !strcmp(k, "<<") || !strcmp(k, ">>") || !strcmp(k, "NOT")) bg = C_ORANGE;
            else if (c < 3 && r < 2) bg = RGB(45, 58, 96);
            draw_btn(bx, by, bw, bh, k, bg, C_TXT, in_r(tap_x, tap_y, bx, by, bw, bh), &font_body);
        }
    }
}

static void render_elec(void) {
    /* LEFT CARD: 4-band Resistor Color Code */
    gfx_rrect(16, 66, 420, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, 420, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 30, 94, "Code Couleur Resistance (4 bandes)", C_INDIGO2);

    /* Draw realistic resistor body */
    int rx = 68, ry = 116, rw = 316, rh = 56;
    gfx_fill(34, ry + rh / 2 - 3, 384, 6, RGB(180, 190, 204)); /* leads */
    gfx_rrect(rx, ry, rw, rh, 16, RGB(214, 185, 138), 256);
    gfx_rrect_outline(rx, ry, rw, rh, 16, 2, RGB(150, 120, 80));
    int bpos[4] = { rx + 42, rx + 102, rx + 162, rx + 250 };
    int bidx[4] = { r_b1, r_b2, r_mul, r_tol };
    for (int i = 0; i < 4; i++) {
        gfx_fill(bpos[i], ry + 2, 22, rh - 4, k_rcol[bidx[i]].col);
        if (r_sel_band == i) gfx_rrect_outline(bpos[i] - 3, ry - 4, 28, rh + 8, 5, 2, C_CYAN);
    }

    /* Computed resistance value */
    double ohms = (double)(k_rcol[r_b1].val * 10 + k_rcol[r_b2].val) * k_rcol[r_mul].mult;
    char rtxt[48]; fmt_ohm(rtxt, sizeof rtxt, ohms);
    char rfull[64]; snprintf(rfull, sizeof rfull, "%s  %s", rtxt, k_rcol[r_tol].tol ? k_rcol[r_tol].tol : "");
    gfx_text_c(&font_title, 226, 210, rfull, C_GREEN);

    /* Band selector buttons */
    static const char *const blbl[4] = { "Bande 1", "Bande 2", "Multip.", "Toler." };
    for (int i = 0; i < 4; i++) {
        int bx = 28 + i * 99;
        draw_btn(bx, 224, 92, 34, blbl[i], r_sel_band == i ? C_CYAN : C_CARD2,
                 RGB(255, 255, 255), 0, &font_small);
    }

    /* 12 color swatches (4x3 grid) */
    for (int i = 0; i < 12; i++) {
        int bx = 28 + (i % 4) * 99, by = 270 + (i / 4) * 62;
        int valid = (r_sel_band <= 1) ? (k_rcol[i].val >= 0) :
                    (r_sel_band == 2) ? (k_rcol[i].mult > 0.0) :
                    (k_rcol[i].tol != NULL);
        px_t bg = valid ? k_rcol[i].col : RGB(24, 28, 40);
        gfx_rrect(bx, by, 92, 52, 9, bg, 256);
        int is_cur = (bidx[r_sel_band] == i);
        gfx_rrect_outline(bx, by, 92, 52, 9, is_cur ? 3 : 1, is_cur ? RGB(255, 255, 255) : C_BDR);
        gfx_text_c(&font_small, bx + 46, by + 31, k_rcol[i].name, valid ? k_rcol[i].fg : RGB(70, 80, 100));
    }

    /* RIGHT CARD: Ohm's Law & LED Resistor */
    gfx_rrect(448, 66, 390, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(448, 66, 390, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 464, 94, "Loi d'Ohm & Resistance LED", C_AMBER);

    /* Voltage presets */
    gfx_text(&font_small, 464, 122, "Alimentation U (Volts) :", C_SUB);
    static const char *const vlbl[4] = { "3.3V", "5V", "12V", "24V" };
    static const double vval[4] = { 3.3, 5.0, 12.0, 24.0 };
    for (int i = 0; i < 4; i++) {
        int bx = 464 + i * 90;
        int on = fabs(ohm_u - vval[i]) < 0.05;
        draw_btn(bx, 130, 82, 34, vlbl[i], on ? C_INDIGO : C_CARD2, C_TXT, 0, &font_small);
    }
    char ustr[32]; snprintf(ustr, sizeof ustr, "U = %.1f V", ohm_u);
    draw_btn(464, 172, 60, 34, "-0.5", C_CARD2, C_TXT, 0, &font_small);
    gfx_text_c(&font_body, 642, 196, ustr, C_TXT);
    draw_btn(762, 172, 60, 34, "+0.5", C_CARD2, C_TXT, 0, &font_small);

    /* Current I (mA) */
    gfx_text(&font_small, 464, 228, "Courant cible I (mA) :", C_SUB);
    char istr[32]; snprintf(istr, sizeof istr, "I = %.0f mA", ohm_i);
    draw_btn(464, 236, 60, 34, "-5", C_CARD2, C_TXT, 0, &font_small);
    gfx_text_c(&font_body, 642, 260, istr, C_TXT);
    draw_btn(762, 236, 60, 34, "+5", C_CARD2, C_TXT, 0, &font_small);

    /* LED type presets */
    gfx_text(&font_small, 464, 290, "Type de LED (Vf) :", C_SUB);
    static const char *const llbl[4] = { "Rouge 1.8V", "Vert 2.2V", "Bleu 3.2V", "Blanc 3.3V" };
    for (int i = 0; i < 4; i++) {
        int bx = 464 + i * 90;
        draw_btn(bx, 298, 84, 34, llbl[i], led_preset == i ? C_GREEN : C_CARD2, C_TXT, 0, &font_small);
    }

    /* Results card */
    gfx_rrect(464, 344, 358, 110, 12, C_CARD, 256);
    gfx_rrect_outline(464, 344, 358, 110, 12, 1, C_BDR);
    double i_amp = ohm_i / 1000.0;
    double r_ohm = (i_amp > 0.0) ? (ohm_u / i_amp) : 0.0;
    double p_mw = ohm_u * ohm_i;
    double u_drop = ohm_u - led_vf;
    char l1[64], l2[64], l3[64];
    char rbuf[24]; fmt_ohm(rbuf, sizeof rbuf, r_ohm);
    snprintf(l1, sizeof l1, "Ohm : R = %s  |  P = %.0f mW", rbuf, p_mw);
    if (u_drop > 0.05 && i_amp > 0.0) {
        double r_led = u_drop / i_amp;
        int e24 = nearest_e24(r_led);
        double p_led = u_drop * ohm_i;
        snprintf(l2, sizeof l2, "LED : R exact = %.0f Ohm  (E24: %d Ohm)", r_led, e24);
        snprintf(l3, sizeof l3, "Puissance dissipee R : %.0f mW", p_led);
    } else {
        snprintf(l2, sizeof l2, "LED : U alim doit depasser Vf (%.1fV)", led_vf);
        snprintf(l3, sizeof l3, "Augmentez la tension U");
    }
    gfx_text(&font_small, 478, 372, l1, C_CYAN);
    gfx_text(&font_small, 478, 404, l2, C_GREEN);
    gfx_text(&font_small, 478, 434, l3, C_SUB);
}

static void handle_touch(int tx, int ty) {
    /* Tabs */
    for (int i = 0; i < 3; i++) {
        if (in_r(tx, ty, 240 + i * 168, 9, 158, 36)) { tab = i; click_snd(1); return; }
    }
    if (tab == 0) {
        int x0 = 16, y0 = 168, bw = 110, bh = 46, gx = 8, gy = 6;
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 7; c++)
                if (in_r(tx, ty, x0 + c * (bw + gx), y0 + r * (bh + gy), bw, bh)) { sci_key(sci_keys[r][c]); return; }
        if (in_r(tx, ty, 16, 430, 110, 38)) { sci_key("%"); return; }
        if (in_r(tx, ty, 134, 430, GFX_W - 150, 38)) { sci_key("="); return; }
    } else if (tab == 1) {
        /* 32-bit direct toggle */
        for (int bit = 31; bit >= 0; bit--) {
            if (bit >= prg_bits) continue;
            int row = (bit >= 16) ? 0 : 1, col = 15 - (bit & 15), grp = col / 4;
            int bx = 28 + col * 48 + grp * 10, by = 194 + row * 32;
            if (in_r(tx, ty, bx, by, 42, 26)) { prg_val ^= (1u << bit); prg_val &= prg_mask(); click_snd(0); return; }
        }
        int x0 = 16, y0 = 272, bw = 110, bh = 44, gx = 8, gy = 7;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 7; c++)
                if (in_r(tx, ty, x0 + c * (bw + gx), y0 + r * (bh + gy), bw, bh)) { prg_key(prg_keys[r][c]); return; }
    } else {
        /* Resistor band select */
        for (int i = 0; i < 4; i++)
            if (in_r(tx, ty, 28 + i * 99, 224, 92, 34)) { r_sel_band = i; click_snd(0); return; }
        for (int i = 0; i < 12; i++) {
            int bx = 28 + (i % 4) * 99, by = 270 + (i / 4) * 62;
            if (in_r(tx, ty, bx, by, 92, 52)) {
                if (r_sel_band == 0 && k_rcol[i].val >= 0) r_b1 = i;
                else if (r_sel_band == 1 && k_rcol[i].val >= 0) r_b2 = i;
                else if (r_sel_band == 2 && k_rcol[i].mult > 0.0) r_mul = i;
                else if (r_sel_band == 3 && k_rcol[i].tol) r_tol = i;
                click_snd(1); return;
            }
        }
        /* Voltage presets */
        static const double vval[4] = { 3.3, 5.0, 12.0, 24.0 };
        for (int i = 0; i < 4; i++)
            if (in_r(tx, ty, 464 + i * 90, 130, 82, 34)) { ohm_u = vval[i]; click_snd(1); return; }
        if (in_r(tx, ty, 464, 172, 60, 34)) { ohm_u = ohm_u > 1.0 ? ohm_u - 0.5 : 0.5; click_snd(0); return; }
        if (in_r(tx, ty, 762, 172, 60, 34)) { ohm_u = ohm_u < 48.0 ? ohm_u + 0.5 : 48.0; click_snd(0); return; }
        if (in_r(tx, ty, 464, 236, 60, 34)) { ohm_i = ohm_i > 5.0 ? ohm_i - 5.0 : 1.0; click_snd(0); return; }
        if (in_r(tx, ty, 762, 236, 60, 34)) { ohm_i = ohm_i < 1000.0 ? ohm_i + 5.0 : 1000.0; click_snd(0); return; }
        static const double lvf[4] = { 1.8, 2.2, 3.2, 3.3 };
        for (int i = 0; i < 4; i++)
            if (in_r(tx, ty, 464 + i * 90, 298, 84, 34)) { led_preset = i; led_vf = lvf[i]; click_snd(1); return; }
    }
}

int main(void) {
    wup_screen();
    sfx_init();
    int was_touch = 0;

    for (;;) {
        unsigned p = wup_pressed();
        if (p & WUP_HOME) break;
        if (p & WUP_L) { tab = (tab + 2) % 3; click_snd(1); }
        if (p & WUP_R) { tab = (tab + 1) % 3; click_snd(1); }

        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        if (down && !was_touch) {
            tap_x = tx; tap_y = ty;
            handle_touch(tx, ty);
        } else if (!down) {
            tap_x = -1; tap_y = -1;
        }
        was_touch = down;

        gfx_fill(0, 0, GFX_W, GFX_H, C_BG);
        draw_header();
        if (tab == 0) render_sci();
        else if (tab == 1) render_prg();
        else render_elec();

        gfx_present_all();
        wup_sleep(16);
    }

    sfx_close();
    return 0;
}
