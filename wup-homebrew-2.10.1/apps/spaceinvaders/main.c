/* Space Invaders pour Wii U GamePad (854x480 RGB565).
 * 5x11 aliens animes, 4 boucliers destructibles, OVNI bonus, vagues,
 * meilleur score persistant (/save/space_invaders/best.dat), sons 48 kHz. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/sfx.h"

WUP_APP("Space Invaders");

#define AX 18
#define AY 18
#define AW 640
#define AH 444
#define PX 676
#define PW 162

#define A_ROWS 5
#define A_COLS 11
#define MAX_SHOTS 2
#define MAX_BOMBS 5
#define MAX_PARTS 24

/* 4 shields, each 16x10 cells of 4x4 px = 64x40 px */
#define SH_N 4
#define SH_W 16
#define SH_H 10
#define SH_Y (AY + AH - 98)

typedef struct { float x, y; int alive; } shot_t;
typedef struct { float x, y, vx, vy; int life; px_t col; } part_t;

/* 11-bit wide x 8-row alien sprites (2 animation frames each for 3 types) */
static const uint16_t SPR[3][2][8] = {
    { /* Squid (top row) */
        {0x040,0x0E0,0x1F0,0x358,0x3F8,0x0A0,0x110,0x208},
        {0x040,0x0E0,0x1F0,0x358,0x3F8,0x150,0x208,0x110}
    },
    { /* Crab (middle rows) */
        {0x104,0x088,0x1FC,0x36E,0x7FF,0x5FD,0x505,0x0D8},
        {0x104,0x489,0x5FD,0x76F,0x7FF,0x3FE,0x104,0x202}
    },
    { /* Octopus (bottom rows) */
        {0x0F0,0x3FC,0x7FE,0x6D6,0x7FE,0x198,0x36C,0x606},
        {0x0F0,0x3FC,0x7FE,0x6D6,0x7FE,0x330,0x6D8,0x198}
    }
};

static uint8_t aliens[A_ROWS][A_COLS];
static uint8_t shields[SH_N][SH_H][SH_W];
static shot_t shots[MAX_SHOTS];
static shot_t bombs[MAX_BOMBS];
static part_t parts[MAX_PARTS];

static float ax_off, ay_off;
static int a_dir, a_frame, a_step_tick, a_bass_idx;
static float player_x;
static int shot_cd, invuln_ticks;
static int ufo_alive, ufo_dir, ufo_timer;
static float ufo_x;

static int score, best_score, lives, wave, state; /* 0 play, 1 gameover */
static uint32_t rng_s;

static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/space_invaders/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save"); lfs_mkdir(&fs_lfs, "/save/space_invaders");
    fs_write("/save/space_invaders/best.dat", &best_score, sizeof best_score);
}

static void spawn_boom(float x, float y, px_t col, int count) {
    for (int i = 0; i < MAX_PARTS && count > 0; i++) {
        if (parts[i].life > 0) continue;
        parts[i].x = x; parts[i].y = y;
        parts[i].vx = ((float)(int)(rnd() % 9) - 4.0f) * 0.9f;
        parts[i].vy = ((float)(int)(rnd() % 9) - 4.0f) * 0.9f;
        parts[i].life = 14 + (int)(rnd() % 12);
        parts[i].col = col;
        count--;
    }
}

static void init_shields(void) {
    for (int s = 0; s < SH_N; s++) {
        for (int r = 0; r < SH_H; r++) {
            for (int c = 0; c < SH_W; c++) {
                int ok = 1;
                if (r == 0 && (c < 3 || c >= SH_W - 3)) ok = 0;
                if (r == 1 && (c < 2 || c >= SH_W - 2)) ok = 0;
                if (r == 2 && (c < 1 || c >= SH_W - 1)) ok = 0;
                if (r >= 7 && c >= 4 && c < SH_W - 4) ok = 0;
                if (r == 6 && c >= 5 && c < SH_W - 5) ok = 0;
                shields[s][r][c] = (uint8_t)ok;
            }
        }
    }
}

static void init_wave(void) {
    memset(aliens, 1, sizeof aliens);
    memset(shots, 0, sizeof shots);
    memset(bombs, 0, sizeof bombs);
    ax_off = (float)(AX + 48);
    ay_off = (float)(AY + 52 + ((wave - 1) % 4) * 14);
    a_dir = 1; a_frame = 0; a_step_tick = 0; a_bass_idx = 0;
    ufo_alive = 0; ufo_timer = 420 + (int)(rnd() % 300);
    if (wave == 1) init_shields();
}

static void new_game(void) {
    score = 0; lives = 3; wave = 1; state = 0;
    player_x = (float)(AX + AW / 2);
    shot_cd = 0; invuln_ticks = 0;
    memset(parts, 0, sizeof parts);
    init_wave();
}

static int shield_x(int s) { return AX + 66 + s * 148; }

static int damage_shield(float px, float py) {
    for (int s = 0; s < SH_N; s++) {
        int sx = shield_x(s);
        if (px < sx || px >= sx + SH_W * 4 || py < SH_Y || py >= SH_Y + SH_H * 4) continue;
        int c = (int)(px - sx) / 4;
        int r = (int)(py - SH_Y) / 4;
        if (r >= 0 && r < SH_H && c >= 0 && c < SH_W && shields[s][r][c]) {
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++) {
                    int nr = r + dr, nc = c + dc;
                    if (nr >= 0 && nr < SH_H && nc >= 0 && nc < SH_W && (dr == 0 || dc == 0 || (rnd() & 1)))
                        shields[s][nr][nc] = 0;
                }
            return 1;
        }
    }
    return 0;
}

static void fire_player(void) {
    if (shot_cd > 0 || state != 0) return;
    for (int i = 0; i < MAX_SHOTS; i++) {
        if (!shots[i].alive) {
            shots[i].alive = 1;
            shots[i].x = player_x;
            shots[i].y = (float)(AY + AH - 36);
            shot_cd = 14;
            sfx_tone(920, 440, 42, 95, 1);
            return;
        }
    }
}

static void draw_sprite11(int x, int y, const uint16_t rows[8], int scale, px_t col) {
    for (int r = 0; r < 8; r++) {
        uint16_t bits = rows[r];
        for (int c = 0; c < 11; c++) {
            if (bits & (1u << (10 - c)))
                gfx_fill(x + c * scale, y + r * scale, scale, scale, col);
        }
    }
}

static void render(uint32_t tick) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(8, 12, 24), C24(14, 18, 36));

    /* Arena */
    gfx_rrect(AX - 4, AY - 4, AW + 8, AH + 8, 12, RGB(34, 48, 82), 256);
    gfx_fill(AX, AY, AW, AH, RGB(8, 10, 20));

    /* Subtle starfield */
    for (int i = 0; i < 36; i++) {
        int sx = AX + ((i * 197 + 31) % (AW - 8)) + 4;
        int sy = AY + ((i * 131 + 17 + (int)(tick / 4) * ((i & 1) + 1)) % (AH - 40)) + 6;
        px_t sc = ((i + (tick >> 4)) & 3) ? RGB(60, 76, 118) : RGB(150, 175, 220);
        gfx_fill(sx, sy, 2, 2, sc);
    }

    /* Ground line */
    gfx_fill(AX + 8, AY + AH - 14, AW - 16, 2, RGB(46, 210, 118));

    /* UFO */
    if (ufo_alive) {
        int ux = (int)ufo_x, uy = AY + 14;
        gfx_rrect(ux - 22, uy + 4, 44, 12, 6, RGB(238, 56, 72), 256);
        gfx_rrect(ux - 11, uy - 2, 22, 10, 5, RGB(255, 130, 145), 256);
        for (int k = -12; k <= 12; k += 8)
            gfx_fill(ux + k - 2, uy + 8, 4, 4, ((tick >> 2) & 1) ? RGB(255, 235, 90) : RGB(255, 255, 255));
    }

    /* Aliens */
    static const px_t ACOL[3] = { RGB(235, 86, 235), RGB(40, 212, 255), RGB(76, 232, 116) };
    for (int r = 0; r < A_ROWS; r++) {
        int t = (r == 0) ? 0 : (r <= 2 ? 1 : 2);
        for (int c = 0; c < A_COLS; c++) {
            if (!aliens[r][c]) continue;
            int x = (int)ax_off + c * 44;
            int y = (int)ay_off + r * 34;
            draw_sprite11(x, y, SPR[t][a_frame], 3, ACOL[t]);
        }
    }

    /* Shields */
    for (int s = 0; s < SH_N; s++) {
        int sx = shield_x(s);
        for (int r = 0; r < SH_H; r++)
            for (int c = 0; c < SH_W; c++)
                if (shields[s][r][c])
                    gfx_fill(sx + c * 4, SH_Y + r * 4, 4, 4, RGB(52, 218, 116));
    }

    /* Player cannon */
    if (state == 0 && ((invuln_ticks & 4) == 0)) {
        int px = (int)player_x, py = AY + AH - 34;
        gfx_rrect(px - 22, py + 6, 44, 12, 4, RGB(0, 198, 255), 256);
        gfx_rrect(px - 8, py, 16, 8, 3, RGB(120, 232, 255), 256);
        gfx_fill(px - 2, py - 5, 4, 7, RGB(255, 255, 255));
    }

    /* Player shots */
    for (int i = 0; i < MAX_SHOTS; i++) {
        if (!shots[i].alive) continue;
        gfx_fill((int)shots[i].x - 2, (int)shots[i].y - 8, 4, 14, RGB(255, 245, 110));
    }

    /* Alien bombs */
    for (int i = 0; i < MAX_BOMBS; i++) {
        if (!bombs[i].alive) continue;
        int bx = (int)bombs[i].x, by = (int)bombs[i].y;
        int zig = ((tick >> 2) & 1) ? 2 : -2;
        gfx_fill(bx - 2 + zig, by - 6, 4, 6, RGB(255, 92, 82));
        gfx_fill(bx - 2 - zig, by,     4, 6, RGB(255, 185, 82));
    }

    /* Explosion particles */
    for (int i = 0; i < MAX_PARTS; i++) {
        if (parts[i].life > 0)
            gfx_fill((int)parts[i].x - 2, (int)parts[i].y - 2, 4, 4, parts[i].col);
    }

    /* Right panel */
    gfx_rrect(PX - 6, 18, PW + 12, 444, 14, RGB(18, 26, 46), 235);
    gfx_rrect_outline(PX - 6, 18, PW + 12, 444, 14, 1, RGB(46, 64, 98));
    gfx_text_c(&font_body, PX + PW / 2, 48, "SPACE", RGB(0, 204, 255));
    gfx_text_c(&font_body, PX + PW / 2, 72, "INVADERS", RGB(76, 232, 116));

    char buf[32];
    gfx_rrect(PX + 4, 90, PW - 8, 56, 10, RGB(24, 34, 58), 256);
    gfx_text_c(&font_small, PX + PW / 2, 110, "SCORE", RGB(145, 168, 204));
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_body, PX + PW / 2, 136, buf, RGB(255, 255, 255));

    gfx_rrect(PX + 4, 156, PW - 8, 56, 10, RGB(24, 34, 58), 256);
    gfx_text_c(&font_small, PX + PW / 2, 176, "RECORD", RGB(145, 168, 204));
    snprintf(buf, sizeof buf, "%d", best_score);
    gfx_text_c(&font_body, PX + PW / 2, 202, buf, RGB(255, 214, 72));

    gfx_rrect(PX + 4, 222, PW - 8, 50, 10, RGB(24, 34, 58), 256);
    snprintf(buf, sizeof buf, "Vague %d", wave);
    gfx_text_c(&font_body, PX + PW / 2, 253, buf, RGB(0, 204, 255));

    /* Lives */
    gfx_text_c(&font_small, PX + PW / 2, 294, "VIES", RGB(145, 168, 204));
    for (int i = 0; i < lives && i < 4; i++) {
        int lx = PX + 26 + i * 34;
        gfx_rrect(lx, 304, 24, 10, 3, RGB(0, 198, 255), 256);
        gfx_fill(lx + 9, 299, 6, 6, RGB(140, 236, 255));
    }

    gfx_text_c(&font_small, PX + PW / 2, 348, "Deplacer: Stick", RGB(130, 150, 185));
    gfx_text_c(&font_small, PX + PW / 2, 366, "ou Stylet", RGB(130, 150, 185));
    gfx_text_c(&font_small, PX + PW / 2, 388, "Tirer: A / Tactile", RGB(130, 150, 185));

    gfx_rrect(PX + 6, 408, PW - 12, 42, 10, RGB(176, 52, 56), 256);
    gfx_text_c(&font_small, PX + PW / 2, 434, "Quitter (HOME)", RGB(255, 255, 255));

    if (state == 1) {
        gfx_rrect(AX + 150, AY + 145, 340, 146, 16, RGB(22, 30, 54), 245);
        gfx_rrect_outline(AX + 150, AY + 145, 340, 146, 16, 2, RGB(238, 72, 72));
        gfx_text_c(&font_big, AX + 320, AY + 194, "GAME OVER", RGB(255, 92, 92));
        snprintf(buf, sizeof buf, "Score : %d   (Record : %d)", score, best_score);
        gfx_text_c(&font_small, AX + 320, AY + 228, buf, RGB(235, 242, 255));
        gfx_rrect(AX + 220, AY + 244, 200, 36, 10, RGB(0, 148, 224), 256);
        gfx_text_c(&font_small, AX + 320, AY + 267, "Rejouer (A / Tap)", RGB(255, 255, 255));
    }
}

int main(void) {
    wup_screen();
    sfx_init();
    rng_s = wup_us() ^ 0x51A8C317u;
    load_best();
    new_game();

    uint32_t tick = 0;
    int prev_t = 0;

    for (;;) {
        unsigned btns = wup_buttons();
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;

        if (trig & WUP_HOME) break;
        if (t_down && tx >= PX + 6 && tx < PX + PW - 6 && ty >= 408 && ty < 450) break;

        if (state == 1) {
            if ((trig & WUP_A) || (t_down && tx < PX - 10)) {
                new_game();
                sfx_tone(520, 740, 60, 100, 0);
            }
        } else {
            /* Player movement */
            float spd = 5.4f;
            if (btns & WUP_LEFT)  player_x -= spd;
            if (btns & WUP_RIGHT) player_x += spd;
            int lx = wup_stick(0, 0);
            if (lx < -180 || lx > 180) player_x += (float)lx / (float)WUP_STICK_MAX * 6.5f;
            if (t_now && tx >= AX && tx < AX + AW) {
                float dx = (float)tx - player_x;
                if (dx > 10.0f) dx = 10.0f;
                if (dx < -10.0f) dx = -10.0f;
                player_x += dx;
                fire_player();
            }
            if (player_x < (float)(AX + 26)) player_x = (float)(AX + 26);
            if (player_x > (float)(AX + AW - 26)) player_x = (float)(AX + AW - 26);

            if (btns & (WUP_A | WUP_Y | WUP_R | WUP_ZR)) fire_player();
            if (shot_cd > 0) shot_cd--;
            if (invuln_ticks > 0) invuln_ticks--;

            /* Count alive aliens + bounds */
            int alive_n = 0;
            int min_c = A_COLS, max_c = -1, max_r = -1;
            for (int r = 0; r < A_ROWS; r++)
                for (int c = 0; c < A_COLS; c++)
                    if (aliens[r][c]) {
                        alive_n++;
                        if (c < min_c) min_c = c;
                        if (c > max_c) max_c = c;
                        if (r > max_r) max_r = r;
                    }

            if (alive_n == 0) {
                wave++;
                static const int f[] = {523, 659, 784, 1047};
                sfx_arp(f, 4, 48, 120, 0);
                init_wave();
            } else {
                /* March cadence scales with remaining aliens */
                int step_interval = 4 + (alive_n * 28) / (A_ROWS * A_COLS) - (wave - 1) * 2;
                if (step_interval < 3) step_interval = 3;
                a_step_tick++;
                if (a_step_tick >= step_interval) {
                    a_step_tick = 0;
                    a_frame ^= 1;
                    static const int BASS[4] = {130, 116, 104, 92};
                    sfx_tone(BASS[a_bass_idx], BASS[a_bass_idx] - 10, 35, 65, 1);
                    a_bass_idx = (a_bass_idx + 1) & 3;

                    float nx = ax_off + (float)(a_dir * 10);
                    float left_edge = nx + min_c * 44;
                    float right_edge = nx + max_c * 44 + 33;
                    if (left_edge < (float)(AX + 10) || right_edge > (float)(AX + AW - 10)) {
                        a_dir = -a_dir;
                        ay_off += 16.0f;
                    } else {
                        ax_off = nx;
                    }
                    if (ay_off + max_r * 34 + 24 >= (float)(AY + AH - 36)) {
                        state = 1;
                        sfx_tone(240, 80, 180, 130, 2);
                    }
                }

                /* Alien bomb firing */
                int bomb_rate = 48 - wave * 4;
                if (bomb_rate < 18) bomb_rate = 18;
                if ((int)(rnd() % (uint32_t)bomb_rate) == 0) {
                    int col = (int)(rnd() % A_COLS);
                    for (int r = A_ROWS - 1; r >= 0; r--) {
                        if (aliens[r][col]) {
                            for (int i = 0; i < MAX_BOMBS; i++) {
                                if (!bombs[i].alive) {
                                    bombs[i].alive = 1;
                                    bombs[i].x = ax_off + col * 44 + 16.0f;
                                    bombs[i].y = ay_off + r * 34 + 24.0f;
                                    break;
                                }
                            }
                            break;
                        }
                    }
                }
            }

            /* UFO logic */
            if (!ufo_alive) {
                if (--ufo_timer <= 0) {
                    ufo_alive = 1;
                    ufo_dir = (rnd() & 1) ? 1 : -1;
                    ufo_x = (ufo_dir > 0) ? (float)(AX + 20) : (float)(AX + AW - 20);
                    ufo_timer = 540 + (int)(rnd() % 360);
                }
            } else {
                ufo_x += (float)ufo_dir * 2.5f;
                if ((tick % 14) == 0) sfx_tone(640, 520, 35, 55, 0);
                if (ufo_x < (float)(AX - 24) || ufo_x > (float)(AX + AW + 24)) ufo_alive = 0;
            }

            /* Update player shots */
            for (int i = 0; i < MAX_SHOTS; i++) {
                if (!shots[i].alive) continue;
                shots[i].y -= 8.8f;
                if (shots[i].y < (float)AY) { shots[i].alive = 0; continue; }
                if (damage_shield(shots[i].x, shots[i].y)) { shots[i].alive = 0; continue; }

                /* Hit UFO */
                if (ufo_alive && shots[i].y <= (float)(AY + 28) &&
                    shots[i].x >= ufo_x - 24 && shots[i].x <= ufo_x + 24) {
                    ufo_alive = 0; shots[i].alive = 0;
                    int bonus = (1 + (int)(rnd() % 3)) * 100;
                    score += bonus;
                    if (score > best_score) { best_score = score; save_best(); }
                    spawn_boom(ufo_x, (float)(AY + 18), RGB(255, 110, 120), 12);
                    sfx_tone(980, 1320, 95, 115, 0);
                    continue;
                }

                /* Hit alien */
                for (int r = 0; r < A_ROWS && shots[i].alive; r++) {
                    for (int c = 0; c < A_COLS; c++) {
                        if (!aliens[r][c]) continue;
                        float alx = ax_off + c * 44, aly = ay_off + r * 34;
                        if (shots[i].x >= alx - 2 && shots[i].x <= alx + 35 &&
                            shots[i].y >= aly && shots[i].y <= aly + 24) {
                            aliens[r][c] = 0;
                            shots[i].alive = 0;
                            score += (r == 0) ? 30 : (r <= 2 ? 20 : 10);
                            if (score > best_score) { best_score = score; save_best(); }
                            px_t pc = (r == 0) ? RGB(235, 86, 235) : (r <= 2 ? RGB(40, 212, 255) : RGB(76, 232, 116));
                            spawn_boom(alx + 16, aly + 12, pc, 8);
                            sfx_tone(520, 180, 55, 105, 2);
                            break;
                        }
                    }
                }
            }

            /* Update alien bombs */
            float bspd = 3.8f + (float)(wave - 1) * 0.35f;
            if (bspd > 6.5f) bspd = 6.5f;
            for (int i = 0; i < MAX_BOMBS; i++) {
                if (!bombs[i].alive) continue;
                bombs[i].y += bspd;
                if (bombs[i].y > (float)(AY + AH - 14)) { bombs[i].alive = 0; continue; }
                if (damage_shield(bombs[i].x, bombs[i].y)) { bombs[i].alive = 0; continue; }
                if (invuln_ticks == 0 && bombs[i].y >= (float)(AY + AH - 36) &&
                    bombs[i].x >= player_x - 22 && bombs[i].x <= player_x + 22) {
                    bombs[i].alive = 0;
                    lives--;
                    invuln_ticks = 90;
                    spawn_boom(player_x, (float)(AY + AH - 28), RGB(255, 160, 60), 14);
                    wup_rumble(1);
                    sfx_tone(260, 75, 160, 130, 2);
                    if (lives <= 0) state = 1;
                }
            }
            if (invuln_ticks == 82) wup_rumble(0);
        }

        /* Update particles */
        for (int i = 0; i < MAX_PARTS; i++) {
            if (parts[i].life > 0) {
                parts[i].x += parts[i].vx;
                parts[i].y += parts[i].vy;
                parts[i].life--;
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
