/* Flappy Pad pour Wii U GamePad (854x480 RGB565).
 * Touchez l'ecran ou appuyez sur A/Haut pour battre des ailes !
 * Tuyaux defilants, ciel dynamique, medailles, record persistant, sons 48 kHz. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Flappy Pad");

#define GROUND_Y 418
#define BIRD_X   220.0f
#define BIRD_R   16.0f
#define PIPE_W   70
#define PIPE_GAP 142
#define MAX_PIPES 5

typedef struct {
    float x;
    int gap_y; /* center of gap */
    int scored;
} pipe_t;

static pipe_t pipes[MAX_PIPES];
static float bird_y, bird_vy;
static float ground_off, cloud_off;
static int score, best_score, state; /* 0 ready, 1 playing, 2 gameover */
static int flash_ticks, flap_anim;
static uint32_t rng_s;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/flappy_pad/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save"); lfs_mkdir(&fs_lfs, "/save/flappy_pad");
    fs_write("/save/flappy_pad/best.dat", &best_score, sizeof best_score);
}

static int rand_gap_y(void) {
    return 112 + (int)(rnd() % 192);
}

static void reset_game(void) {
    bird_y = 210.0f;
    bird_vy = 0.0f;
    score = 0;
    state = 0;
    flash_ticks = 0;
    flap_anim = 0;
    for (int i = 0; i < MAX_PIPES; i++) {
        pipes[i].x = 580.0f + (float)i * 235.0f;
        pipes[i].gap_y = rand_gap_y();
        pipes[i].scored = 0;
    }
}

static void do_flap(void) {
    if (state == 0) state = 1;
    if (state != 1) return;
    bird_vy = -7.6f;
    flap_anim = 10;
    sfx_tone(340, 560, 46, 95, 0);
}

static void trigger_hit(void) {
    state = 2;
    flash_ticks = 10;
    if (score > best_score) { best_score = score; save_best(); }
    wup_rumble(1);
    sfx_tone(240, 75, 160, 130, 2);
}

static void draw_cloud(int x, int y, int s) {
    px_t c = RGB(240, 248, 255);
    gfx_circle(x, y, s, c, 210);
    gfx_circle(x + s, y - s / 3, s + 4, c, 210);
    gfx_circle(x + s * 2, y, s, c, 210);
    gfx_rrect(x - s, y, s * 4, s + 2, s / 2, c, 210);
}

static void draw_pipe(int x, int gap_y) {
    int top_h = gap_y - PIPE_GAP / 2;
    int bot_y = gap_y + PIPE_GAP / 2;
    int bot_h = GROUND_Y - bot_y;

    px_t body = RGB(56, 186, 74);
    px_t hi   = RGB(118, 228, 120);
    px_t sh   = RGB(34, 132, 48);
    px_t out  = RGB(22, 84, 32);

    /* Top pipe */
    if (top_h > 0) {
        gfx_fill(x, 0, PIPE_W, top_h, body);
        gfx_fill(x + 8, 0, 12, top_h, hi);
        gfx_fill(x + PIPE_W - 14, 0, 14, top_h, sh);
        gfx_fill(x, 0, 3, top_h, out);
        gfx_fill(x + PIPE_W - 3, 0, 3, top_h, out);
        /* Cap */
        int cy = top_h - 26;
        gfx_rrect(x - 5, cy, PIPE_W + 10, 26, 4, body, 256);
        gfx_fill(x + 3, cy + 3, 12, 20, hi);
        gfx_fill(x + PIPE_W - 11, cy + 3, 12, 20, sh);
        gfx_rrect_outline(x - 5, cy, PIPE_W + 10, 26, 4, 2, out);
    }

    /* Bottom pipe */
    if (bot_h > 0) {
        gfx_fill(x, bot_y, PIPE_W, bot_h, body);
        gfx_fill(x + 8, bot_y, 12, bot_h, hi);
        gfx_fill(x + PIPE_W - 14, bot_y, 14, bot_h, sh);
        gfx_fill(x, bot_y, 3, bot_h, out);
        gfx_fill(x + PIPE_W - 3, bot_y, 3, bot_h, out);
        /* Cap */
        gfx_rrect(x - 5, bot_y, PIPE_W + 10, 26, 4, body, 256);
        gfx_fill(x + 3, bot_y + 3, 12, 20, hi);
        gfx_fill(x + PIPE_W - 11, bot_y + 3, 12, 20, sh);
        gfx_rrect_outline(x - 5, bot_y, PIPE_W + 10, 26, 4, 2, out);
    }
}

static void draw_bird(int cx, int cy) {
    /* Shadow/outline */
    gfx_circle(cx, cy, 19, RGB(126, 78, 12), 256);
    /* Body */
    gfx_circle(cx, cy, 17, RGB(255, 208, 38), 256);
    /* Belly */
    gfx_circle(cx + 2, cy + 6, 10, RGB(255, 240, 150), 256);
    /* Eye */
    gfx_circle(cx + 7, cy - 5, 7, RGB(255, 255, 255), 256);
    gfx_circle(cx + 9, cy - 5, 3, RGB(20, 24, 34), 256);
    /* Beak */
    gfx_rrect(cx + 12, cy - 1, 14, 9, 4, RGB(246, 98, 36), 256);
    gfx_fill(cx + 13, cy + 3, 11, 2, RGB(192, 62, 18));
    /* Flapping wing */
    int wy = (flap_anim > 0) ? (cy - 4) : (cy + 3);
    gfx_rrect(cx - 16, wy - 4, 18, 11, 5, RGB(255, 248, 210), 256);
    gfx_rrect_outline(cx - 16, wy - 4, 18, 11, 5, 1, RGB(180, 125, 20));
}

static void render(uint32_t tick) {
    /* Sky shifts gently between bright day and warm sunset every 15 pts */
    int sunset = (score / 15) & 1;
    if (!sunset) gfx_vgrad24(0, 0, GFX_W, GROUND_Y, C24(62, 178, 242), C24(165, 228, 255));
    else         gfx_vgrad24(0, 0, GFX_W, GROUND_Y, C24(48, 66, 138),  C24(245, 146, 102));

    /* Drifting clouds */
    int co = (int)cloud_off;
    for (int i = 0; i < 4; i++) {
        int cx = ((i * 260 - co) % 1040 + 1040) % 1040 - 90;
        int cy = 62 + (i % 3) * 44;
        draw_cloud(cx, cy, 18 + (i & 1) * 5);
    }

    /* Distant silhouette hills */
    for (int i = 0; i < 8; i++) {
        int hx = i * 130 - ((int)(cloud_off * 1.4f) % 130);
        gfx_circle(hx, GROUND_Y + 12, 74, sunset ? RGB(92, 76, 118) : RGB(118, 206, 152), 256);
    }

    /* Pipes */
    for (int i = 0; i < MAX_PIPES; i++) {
        if (pipes[i].x > -PIPE_W - 10 && pipes[i].x < GFX_W + 10)
            draw_pipe((int)pipes[i].x, pipes[i].gap_y);
    }

    /* Scrolling ground */
    gfx_fill(0, GROUND_Y, GFX_W, 14, RGB(94, 210, 74));
    gfx_fill(0, GROUND_Y, GFX_W, 3, RGB(40, 118, 36));
    int go = (int)ground_off;
    for (int x = -32; x < GFX_W + 32; x += 32) {
        gfx_fill(x - (go % 32), GROUND_Y + 3, 16, 11, RGB(68, 178, 54));
    }
    gfx_fill(0, GROUND_Y + 14, GFX_W, GFX_H - GROUND_Y - 14, RGB(218, 198, 134));
    gfx_fill(0, GROUND_Y + 14, GFX_W, 3, RGB(172, 148, 86));

    /* Bird */
    int by = (int)bird_y;
    if (state == 0) by += ((tick >> 3) & 1) ? -4 : 4;
    draw_bird((int)BIRD_X, by);

    /* Top HUD */
    char buf[48];
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_big, GFX_W / 2 + 2, 58, buf, RGB(20, 30, 48));
    gfx_text_c(&font_big, GFX_W / 2,     56, buf, RGB(255, 255, 255));

    /* Top-right Quit pill */
    gfx_rrect(GFX_W - 138, 14, 124, 32, 10, RGB(18, 28, 48), 195);
    gfx_text_c(&font_small, GFX_W - 76, 35, "HOME Quitter", RGB(230, 240, 255));

    if (state == 0) {
        gfx_rrect(286, 114, 384, 116, 16, RGB(18, 28, 50), 215);
        gfx_rrect_outline(286, 114, 384, 116, 16, 2, RGB(255, 212, 56));
        gfx_text_c(&font_big, 478, 158, "FLAPPY PAD", RGB(255, 216, 62));
        gfx_text_c(&font_body, 478, 192, "Touchez l'ecran ou A pour voler !", RGB(240, 248, 255));
        snprintf(buf, sizeof buf, "Record actuel : %d", best_score);
        gfx_text_c(&font_small, 478, 216, buf, RGB(160, 210, 255));
    }

    if (state == 2) {
        gfx_rrect(GFX_W / 2 - 190, 108, 380, 236, 18, RGB(22, 32, 56), 242);
        gfx_rrect_outline(GFX_W / 2 - 190, 108, 380, 236, 18, 2, RGB(255, 198, 52));
        gfx_text_c(&font_big, GFX_W / 2, 154, "GAME OVER", RGB(255, 106, 92));

        /* Medal */
        const char *medal = "Aucune";
        px_t mcol = RGB(90, 105, 130);
        if (score >= 50)      { medal = "Platine"; mcol = RGB(165, 235, 255); }
        else if (score >= 30) { medal = "Or";      mcol = RGB(255, 214, 56); }
        else if (score >= 15) { medal = "Argent";  mcol = RGB(212, 224, 238); }
        else if (score >= 5)  { medal = "Bronze";  mcol = RGB(214, 134, 68); }

        gfx_circle(GFX_W / 2 - 106, 216, 30, mcol, 256);
        gfx_circle(GFX_W / 2 - 106, 216, 22, RGB(22, 32, 56), 110);
        gfx_text_c(&font_small, GFX_W / 2 - 106, 221, medal, RGB(255, 255, 255));

        snprintf(buf, sizeof buf, "Score  : %d", score);
        gfx_text(&font_body, GFX_W / 2 - 48, 206, buf, RGB(255, 255, 255));
        snprintf(buf, sizeof buf, "Record : %d", best_score);
        gfx_text(&font_body, GFX_W / 2 - 48, 238, buf, RGB(255, 214, 68));

        gfx_rrect(GFX_W / 2 - 166, 282, 160, 44, 10, RGB(42, 178, 108), 256);
        gfx_text_c(&font_small, GFX_W / 2 - 86, 309, "Rejouer (A)", RGB(255, 255, 255));
        gfx_rrect(GFX_W / 2 + 6, 282, 160, 44, 10, RGB(184, 56, 56), 256);
        gfx_text_c(&font_small, GFX_W / 2 + 86, 309, "Quitter (HOME)", RGB(255, 255, 255));
    }

    if (flash_ticks > 0) {
        gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(255, 255, 255), flash_ticks * 18);
    }
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0xF1A99123u;
    load_best();
    reset_game();

    uint32_t tick = 0;
    int prev_t = 0;

    for (;;) {
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;

        if (trig & WUP_HOME) break;
        if (t_down && tx >= GFX_W - 138 && ty < 52) break;

        if (state == 2) {
            if (flash_ticks > 0) {
                flash_ticks--;
                if (flash_ticks == 0) wup_rumble(0);
            }
            if (bird_y < (float)(GROUND_Y - 17)) {
                bird_vy += 0.55f;
                bird_y += bird_vy;
                if (bird_y > (float)(GROUND_Y - 17)) bird_y = (float)(GROUND_Y - 17);
            }
            if (flash_ticks == 0) {
                if (t_down && tx >= GFX_W / 2 + 6 && tx < GFX_W / 2 + 166 &&
                    ty >= 282 && ty < 326) break;
                if ((trig & (WUP_A | WUP_UP)) ||
                    (t_down && tx >= GFX_W / 2 - 166 && tx < GFX_W / 2 - 6 &&
                     ty >= 282 && ty < 326)) {
                    reset_game();
                    sfx_tone(520, 740, 48, 95, 0);
                }
            }
        } else {
            if ((trig & (WUP_A | WUP_UP | WUP_R | WUP_ZR)) || t_down) {
                do_flap();
            }
            if (flap_anim > 0) flap_anim--;

            float speed = 3.5f + (float)(score / 10) * 0.25f;
            if (speed > 5.0f) speed = 5.0f;

            cloud_off += 0.5f;
            ground_off += speed;

            if (state == 1) {
                bird_vy += 0.44f;
                if (bird_vy > 10.5f) bird_vy = 10.5f;
                bird_y += bird_vy;

                if (bird_y < 18.0f) { bird_y = 18.0f; bird_vy = 0.0f; }
                if (bird_y + BIRD_R >= (float)GROUND_Y) {
                    bird_y = (float)GROUND_Y - BIRD_R;
                    trigger_hit();
                }

                float max_x = 0.0f;
                for (int i = 0; i < MAX_PIPES; i++)
                    if (pipes[i].x > max_x) max_x = pipes[i].x;

                for (int i = 0; i < MAX_PIPES; i++) {
                    pipes[i].x -= speed;
                    if (!pipes[i].scored && pipes[i].x + PIPE_W < BIRD_X) {
                        pipes[i].scored = 1;
                        score++;
                        static const int f[] = {880, 1318};
                        sfx_arp(f, 2, 34, 105, 0);
                    }
                    if (pipes[i].x < -PIPE_W - 10) {
                        pipes[i].x = max_x + 235.0f;
                        pipes[i].gap_y = rand_gap_y();
                        pipes[i].scored = 0;
                        max_x = pipes[i].x;
                    }
                    /* Collision check */
                    if (state == 1 && BIRD_X + BIRD_R - 3 > pipes[i].x && BIRD_X - BIRD_R + 3 < pipes[i].x + PIPE_W) {
                        int top = pipes[i].gap_y - PIPE_GAP / 2;
                        int bot = pipes[i].gap_y + PIPE_GAP / 2;
                        if (bird_y - BIRD_R + 3 < (float)top || bird_y + BIRD_R - 3 > (float)bot) {
                            trigger_hit();
                        }
                    }
                }
            }
        }

        render(tick);
        gfx_present_all();
        wup_vblank();
        tick++;
    }

    wup_rumble(0);
    sfx_close();
    return 0;
}
