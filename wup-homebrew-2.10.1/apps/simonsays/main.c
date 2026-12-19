/* Simon Says pour Wii U GamePad (854x480 RGB565).
 * 4 grands pads colores lumineux (tactile + Y/X/B/A ou Croix), 4 notes harmoniques,
 * 4 modes : Classique, Rapide, Inverse, et Defi GamePad (Micro "SOUFFLE!" + Secousse "SECOUE!"),
 * LED HOME, vibrations, et records persistants par mode. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"
#include "../common/draw2d.h"

WUP_APP("Simon Says");

#define MAX_SEQ 64
#define NUM_MODES 4

/* Symbols: 0 Green(TL), 1 Red(TR), 2 Yellow(BL), 3 Blue(BR), 4 BLOW(Mic), 5 SHAKE(Motion) */
static const int SYM_FREQ[6] = { 330, 554, 440, 659, 784, 247 };
static const char *MODE_NAMES[NUM_MODES] = { "CLASSIQUE", "RAPIDE", "INVERSE", "DEFI GAMEPAD" };
static const char *MODE_DESC[NUM_MODES]  = {
    "Repetez la sequence lumineuse",
    "Rythme accelere + chrono",
    "Repetez la sequence a l'envers !",
    "Couleurs + SOUFFLE (micro) & SECOUE"
};

static int mode = 0;
static int state = 0; /* 0 ready, 1 demoing, 2 waiting player, 3 gameover */
static uint8_t seq[MAX_SEQ];
static int seq_len = 0, demo_idx = 0, demo_timer = 0, demo_lit = -1;
static int input_idx = 0, lit_pad = -1, lit_timer = 0;
static int turn_timer = 0;
static int score = 0, best[NUM_MODES];
static int rumble_t = 0;

/* Sensor state for Defi GamePad */
static int mic_ok = 0;
static int mic_level = 0; /* 0..100 */
static int shake_level = 0; /* 0..100 */
static int sensor_cd = 0;
static wup_motion_t m_prev;
static uint32_t rng_s = 0x51A09999u;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void load_best(void) {
    memset(best, 0, sizeof best);
    if (!wup_fs_ok()) return;
    fs_read("/save/simon_says/best.dat", 0, best, sizeof best);
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/simon_says");
    fs_write("/save/simon_says/best.dat", best, sizeof best);
}

static void play_sym(int s, int ms) {
    if (s == 4) sfx_tone(620, 920, ms, 7800, 0);
    else if (s == 5) sfx_tone(220, 420, ms, 8200, 1);
    else sfx_tone(SYM_FREQ[s], SYM_FREQ[s], ms, 8200, 0);
}

static uint8_t pick_sym(void) {
    if (mode == 3 && seq_len >= 1 && (rnd() % 100) < 32) {
        return (uint8_t)(4 + (rnd() & 1)); /* 4 mic or 5 shake */
    }
    return (uint8_t)(rnd() & 3);
}

static void start_round(void) {
    if (seq_len < MAX_SEQ) seq[seq_len++] = pick_sym();
    state = 1;
    demo_idx = 0;
    demo_lit = -1;
    demo_timer = 26;
    input_idx = 0;
    sensor_cd = 15;
}

static void start_game(void) {
    seq_len = 0;
    score = 0;
    lit_pad = -1; lit_timer = 0;
    start_round();
}

static void trigger_fail(void) {
    state = 3;
    wup_home_led(0);
    wup_rumble(1); rumble_t = 14;
    if (score > best[mode]) { best[mode] = score; save_best(); }
    static const int bad[3] = { 260, 210, 145 };
    sfx_arp(bad, 3, 65, 9200, 1);
}

static int expected_sym(void) {
    int idx = (mode == 2) ? (seq_len - 1 - input_idx) : input_idx;
    if (idx < 0 || idx >= seq_len) return 0;
    return seq[idx];
}

static void handle_input(int sym) {
    if (state != 2) return;
    lit_pad = sym;
    lit_timer = 16;
    play_sym(sym, 140);
    wup_home_led(70);

    if (sym != expected_sym()) {
        trigger_fail();
        return;
    }

    input_idx++;
    turn_timer = (mode == 1) ? 160 : 320;
    if (input_idx >= seq_len) {
        score = seq_len;
        if (score > best[mode]) { best[mode] = score; save_best(); }
        wup_rumble(1); rumble_t = 4;
        static const int ok[3] = { 523, 659, 784 };
        sfx_arp(ok, 3, 36, 7500, 0);
        start_round();
    }
}

static void draw_pad(int x, int y, int w, int h, px_t dark, px_t bright, int lit, const char *lbl, const char *key) {
    px_t c = lit ? bright : dark;
    gfx_rrect(x, y, w, h, 22, c, 256);
    gfx_rrect_outline(x, y, w, h, 22, lit ? 5 : 2, lit ? RGB(255, 255, 255) : gfx_mix(dark, RGB(255, 255, 255), 75));
    if (lit) gfx_rrect(x + 12, y + 12, w - 24, 18, 8, RGB(255, 255, 255), 115);
    gfx_text_c(&font_label, x + w / 2, y + h / 2 + 4, lbl, lit ? RGB(20, 20, 28) : RGB(240, 245, 255));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 30, key, lit ? RGB(30, 30, 42) : RGB(205, 215, 232));
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(16, 18, 30), C24(10, 11, 20));

    int active_sym = (state == 1) ? demo_lit : ((lit_timer > 0) ? lit_pad : -1);

    /* 4 Giant illuminated pads (left area: x = 26..522, y = 26..454) */
    const int pw = 236, ph = 202, gap = 18;
    const int x0 = 26, y0 = 26;
    draw_pad(x0,          y0,          pw, ph, RGB(26, 118, 56),  RGB(92, 252, 134), active_sym == 0, "VERT",  "[Y / HAUT]");
    draw_pad(x0 + pw + gap, y0,        pw, ph, RGB(148, 30, 40),  RGB(255, 96, 108), active_sym == 1, "ROUGE", "[X / DROITE]");
    draw_pad(x0,          y0 + ph + gap, pw, ph, RGB(154, 128, 22), RGB(255, 238, 86), active_sym == 2, "JAUNE", "[B / GAUCHE]");
    draw_pad(x0 + pw + gap, y0 + ph + gap, pw, ph, RGB(28, 76, 162), RGB(84, 186, 255), active_sym == 3, "BLEU", "[A / BAS]");

    /* Center hub badge */
    int cx = x0 + pw + gap / 2, cy = y0 + ph + gap / 2;
    d2_disc(cx, cy, 56, RGB(18, 20, 32), 256);
    d2_ring(cx, cy, 56, 4, active_sym >= 4 ? RGB(255, 192, 56) : RGB(90, 105, 145), 256);
    if (active_sym == 4) {
        d2_disc(cx, cy, 48, RGB(0, 186, 225), 256);
        gfx_text_c(&font_body, cx, cy - 2, "SOUFFLE!", RGB(255, 255, 255));
        gfx_text_c(&font_small, cx, cy + 20, "Micro / [L]", RGB(225, 250, 255));
    } else if (active_sym == 5) {
        d2_disc(cx, cy, 48, RGB(236, 124, 34), 256);
        gfx_text_c(&font_body, cx, cy - 2, "SECOUE!", RGB(255, 255, 255));
        gfx_text_c(&font_small, cx, cy + 20, "Pad / [R]", RGB(255, 244, 220));
    } else {
        char scb[16];
        snprintf(scb, sizeof scb, "%d", score);
        gfx_text_c(&font_title, cx, cy + 6, scb, RGB(255, 228, 88));
        gfx_text_c(&font_small, cx, cy + 28, "MANCHE", RGB(170, 185, 215));
    }

    /* Right panel (x = 542..834) */
    const int rx = 542, rw = 292;
    gfx_rrect(rx, 24, rw, 432, 16, RGB(22, 26, 44), 256);
    gfx_rrect_outline(rx, 24, rw, 432, 16, 2, RGB(52, 64, 102));

    gfx_text_c(&font_label, rx + rw / 2, 58, "SIMON SAYS", RGB(255, 222, 74));

    /* Status banner */
    const char *st_txt = (state == 0) ? "PRET A JOUER" :
                         (state == 1) ? "OBSERVEZ SIMON..." :
                         (state == 2) ? "A VOUS DE JOUER !" : "PERDU !";
    px_t st_col = (state == 1) ? RGB(255, 212, 72) :
                  (state == 2) ? RGB(92, 245, 148) :
                  (state == 3) ? RGB(255, 92, 86) : RGB(140, 215, 255);
    gfx_rrect(rx + 16, 72, rw - 32, 36, 10, RGB(14, 18, 32), 256);
    gfx_text_c(&font_body, rx + rw / 2, 97, st_txt, st_col);

    /* Mode selector */
    gfx_text(&font_small, rx + 18, 130, "MODE DE JEU :", RGB(165, 180, 212));
    for (int i = 0; i < NUM_MODES; i++) {
        int my = 138 + i * 36;
        int sel = (i == mode);
        gfx_rrect(rx + 16, my, rw - 32, 30, 8, sel ? RGB(44, 114, 212) : RGB(32, 38, 62), 256);
        char mb[40];
        snprintf(mb, sizeof mb, "%s  (Rec: %d)", MODE_NAMES[i], best[i]);
        gfx_text_c(&font_small, rx + rw / 2, my + 20, mb, sel ? RGB(255, 255, 255) : RGB(188, 200, 224));
    }
    gfx_text_c(&font_small, rx + rw / 2, 298, MODE_DESC[mode], RGB(150, 210, 245));

    /* Live sensor meters (for Defi GamePad) */
    if (mode == 3) {
        gfx_text(&font_small, rx + 18, 324, "Micro [L]:", RGB(130, 224, 255));
        gfx_rrect(rx + 104, 312, 168, 14, 5, RGB(16, 22, 38), 256);
        if (mic_level > 0) gfx_rrect(rx + 106, 314, (mic_level * 164) / 100, 10, 4, RGB(0, 215, 255), 256);

        gfx_text(&font_small, rx + 18, 348, "Secou.[R]:", RGB(255, 190, 110));
        gfx_rrect(rx + 104, 336, 168, 14, 5, RGB(16, 22, 38), 256);
        if (shake_level > 0) gfx_rrect(rx + 106, 338, (shake_level * 164) / 100, 10, 4, RGB(255, 152, 52), 256);
    } else if (state == 2) {
        char prog[40];
        snprintf(prog, sizeof prog, "Etape : %d / %d", input_idx + 1, seq_len);
        gfx_text_c(&font_body, rx + rw / 2, 338, prog, RGB(220, 238, 255));
    }

    /* Action buttons */
    gfx_rrect(rx + 16, 368, rw - 32, 38, 10, RGB(44, 168, 92), 256);
    gfx_text_c(&font_body, rx + rw / 2, 394, state == 0 ? "DEMARRER [+]" : "NOUVELLE PARTIE [+]", RGB(255, 255, 255));

    gfx_rrect(rx + 16, 412, rw - 32, 34, 10, RGB(175, 52, 50), 256);
    gfx_text_c(&font_small, rx + rw / 2, 434, "[HOME] Quitter", RGB(255, 255, 255));

    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s ^= wup_us();
    load_best();
    wup_motion(&m_prev);
    if (wup_mic_open() == 0) mic_ok = 1;

    unsigned prev_b = wup_buttons();
    int t_was = 0;
    int16_t mic_buf[512];

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        if (rumble_t > 0 && --rumble_t == 0) wup_rumble(0);
        if (lit_timer > 0) {
            lit_timer--;
            if (lit_timer == 0) wup_home_led(0);
        }
        if (sensor_cd > 0) sensor_cd--;

        /* Read mic & motion continuously so meters stay live */
        if (mic_ok) {
            int n = wup_mic_read(mic_buf, 512);
            int peak = 0;
            for (int i = 0; i < n; i++) {
                int v = mic_buf[i] < 0 ? -mic_buf[i] : mic_buf[i];
                if (v > peak) peak = v;
            }
            int lvl = peak / 220;
            if (lvl > 100) lvl = 100;
            mic_level = (lvl > mic_level) ? lvl : (mic_level * 8) / 10;
        }
        wup_motion_t m; wup_motion(&m);
        int32_t da = (m.accel[0] - m_prev.accel[0]); if (da < 0) da = -da;
        int32_t db = (m.accel[1] - m_prev.accel[1]); if (db < 0) db = -db;
        int32_t dc = (m.accel[2] - m_prev.accel[2]); if (dc < 0) dc = -dc;
        m_prev = m;
        int slvl = (int)((da + db + dc) / 55);
        if (slvl > 100) slvl = 100;
        shake_level = (slvl > shake_level) ? slvl : (shake_level * 8) / 10;

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        /* Right panel UI clicks */
        if (pr & WUP_PLUS) start_game();
        if (tapped && tx >= 542 && tx <= 834) {
            for (int i = 0; i < NUM_MODES; i++) {
                int my = 138 + i * 36;
                if (ty >= my && ty <= my + 30) {
                    mode = i; state = 0; score = 0; seq_len = 0;
                    sfx_tone(480 + i * 60, 620 + i * 60, 32, 6500, 0);
                }
            }
            if (ty >= 368 && ty <= 406) start_game();
            else if (ty >= 412 && ty <= 446) break;
        }

        if (state == 0 || state == 3) {
            if (pr & WUP_A) start_game();
        } else if (state == 1) {
            /* Simon demo playback */
            int on_t  = (mode == 1) ? 18 : 28;
            int off_t = (mode == 1) ? 8  : 14;
            if (demo_timer > 0) demo_timer--;
            else {
                if (demo_lit < 0) {
                    if (demo_idx >= seq_len) {
                        state = 2;
                        turn_timer = (mode == 1) ? 160 : 320;
                        wup_home_led(0);
                    } else {
                        demo_lit = seq[demo_idx];
                        demo_timer = (demo_lit >= 4) ? on_t + 10 : on_t;
                        play_sym(demo_lit, (mode == 1) ? 160 : 220);
                        wup_home_led(85);
                    }
                } else {
                    demo_lit = -1;
                    demo_idx++;
                    demo_timer = off_t;
                    wup_home_led(0);
                }
            }
        } else if (state == 2) {
            /* Waiting for player input */
            if (mode == 1 && --turn_timer <= 0) {
                trigger_fail();
            } else {
                int inp = -1;
                if (pr & (WUP_Y | WUP_UP))    inp = 0;
                else if (pr & (WUP_X | WUP_RIGHT)) inp = 1;
                else if (pr & (WUP_B | WUP_LEFT))  inp = 2;
                else if (pr & (WUP_A | WUP_DOWN))  inp = 3;
                else if (mode == 3 && (pr & (WUP_L | WUP_ZL))) inp = 4;
                else if (mode == 3 && (pr & (WUP_R | WUP_ZR))) inp = 5;

                if (inp < 0 && mode == 3 && sensor_cd == 0) {
                    if (mic_level >= 55) { inp = 4; sensor_cd = 28; }
                    else if (shake_level >= 62) { inp = 5; sensor_cd = 28; }
                }

                if (inp < 0 && tapped && tx >= 26 && tx <= 516 && ty >= 26 && ty <= 448) {
                    /* Avoid center hub */
                    int dx = tx - 271, dy = ty - 237;
                    if (dx * dx + dy * dy > 56 * 56) {
                        int col = (tx > 271) ? 1 : 0;
                        int row = (ty > 237) ? 2 : 0;
                        inp = row + col;
                    }
                }
                if (inp >= 0) handle_input(inp);
            }
        }

        t_was = td;
        render();
        wup_sleep(14);
    }

    wup_rumble(0);
    wup_home_led(0);
    if (mic_ok) wup_mic_close();
    sfx_close();
    return 0;
}
