/* Mini Golf / Labyrinthe au stylet pour Wii U GamePad (854x480 RGB565).
 * 9 parcours progressifs : murs, sable, eau, bumpers rebondissants, pentes et portails.
 * Tirer-relacher au stylet (ou viser au stick + A), vibrations, carte de score & Par. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "wup.h"
#include "../common/sfx.h"
#include "../common/draw2d.h"

WUP_APP("Mini Golf");

#define GW 18
#define GH 12
#define CS 36
#define OX 18
#define OY 24
#define BALL_R 9.0f
#define NUM_HOLES 9

typedef struct {
    int par;
    const char *name;
    const char *map[GH];
} hole_t;

/* '#' wall, '.' grass, 'S' start, 'H' hole, '~' water, ':' sand, 'B' bumper,
 * '>' '<' '^' 'v' slope boost, '1' '2' portals */
static const hole_t HOLES[NUM_HOLES] = {
    { 2, "Echauffement", {
        "##################",
        "#................#",
        "#..S..........H..#",
        "#................#",
        "#......####......#",
        "#......#..#......#",
        "#......#..#......#",
        "#......####......#",
        "#................#",
        "#................#",
        "#................#",
        "##################",
    }},
    { 3, "Coude Boise", {
        "##################",
        "#..S...#.........#",
        "#......#.........#",
        "#......#....H....#",
        "#......#.........#",
        "#......####......#",
        "#.........#......#",
        "#.........#......#",
        "#....B....#......#",
        "#................#",
        "#................#",
        "##################",
    }},
    { 3, "Bunkers d'Or", {
        "##################",
        "#................#",
        "#..S..:::....H...#",
        "#.....:::........#",
        "#.....:::..###...#",
        "#..........#.#...#",
        "#...####...#.#...#",
        "#...#..#...###...#",
        "#...#..#.........#",
        "#......::::......#",
        "#......::::......#",
        "##################",
    }},
    { 3, "Lagon Bleu", {
        "##################",
        "#..S.............#",
        "#.....~~~~~~.....#",
        "#.....~~~~~~.....#",
        "#.....~~~~~~..H..#",
        "#........>>>.....#",
        "#........>>>.....#",
        "#.....~~~~~~.....#",
        "#.....~~~~~~.....#",
        "#................#",
        "#................#",
        "##################",
    }},
    { 3, "Flipper", {
        "##################",
        "#................#",
        "#..S..#..........#",
        "#.....#..B....B..#",
        "#.....#..........#",
        "#.....#.....B....#",
        "#..B..#..........#",
        "#.....#..B....B..#",
        "#.....#..........#",
        "#..........H.....#",
        "#................#",
        "##################",
    }},
    { 4, "Labyrinthe", {
        "##################",
        "#S...#.......#..H#",
        "#.##.#.#####.#.#.#",
        "#..#...#...#.#.#.#",
        "##.#####.#.#.#.#.#",
        "#........#...#...#",
        "#.########.#####.#",
        "#.#......#.....#.#",
        "#.#.####.#####.#.#",
        "#...#........#...#",
        "#.......B........#",
        "##################",
    }},
    { 3, "Portails", {
        "##################",
        "#..S....#........#",
        "#.......#..~~~...#",
        "#..:::..#..~~~.H.#",
        "#..:::..#..~~~...#",
        "#.......#........#",
        "#.......#..2.....#",
        "#....1..#........#",
        "#.......#....B...#",
        "#.......#........#",
        "#.......#........#",
        "##################",
    }},
    { 4, "Toboggans", {
        "##################",
        "#..S.>>>>>#......#",
        "#.........#..H...#",
        "#..~~~~...#......#",
        "#..~~~~..v#..^^^.#",
        "#........v#..^^^.#",
        "#...B....v#......#",
        "#........v#..~~~.#",
        "#........v#..~~~.#",
        "#...<<<<<<#......#",
        "#................#",
        "##################",
    }},
    { 4, "Grand Final", {
        "##################",
        "#S..#..~~~..#...H#",
        "#...#..~~~..#....#",
        "#..B#.......#..B.#",
        "#...#.>>1...#....#",
        "#...#########....#",
        "#..........:#....#",
        "#..2....B..:#....#",
        "#..........:#....#",
        "#..~~~~....:#.^^.#",
        "#..~~~~.......^^.#",
        "##################",
    }},
};

static int hole_idx = 0;
static int strokes = 0, total_strokes = 0, best_total = 0;
static int hole_scores[NUM_HOLES];
static int state = 0; /* 0 aiming/rolling, 1 hole cleared, 2 finished all 9 */
static float bx, by, vx, vy, safe_x, safe_y;
static int aiming = 0, aim_x0 = 0, aim_y0 = 0, aim_x1 = 0, aim_y1 = 0;
static float stick_ang = 0.0f, stick_pow = 0.0f;
static int portal_cd = 0, rumble_t = 0, msg_t = 0;
static char msg_txt[32] = "";
static px_t msg_col = 0xFFFF;

static void load_best(void) {
    best_total = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/mini_golf/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_total = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/mini_golf");
    fs_write("/save/mini_golf/best.dat", &best_total, sizeof best_total);
}

static void show_msg(const char *s, px_t c) {
    snprintf(msg_txt, sizeof msg_txt, "%s", s);
    msg_col = c;
    msg_t = 90;
}

static void load_hole(int idx) {
    hole_idx = idx % NUM_HOLES;
    strokes = 0;
    state = 0;
    vx = vy = 0.0f;
    aiming = 0;
    portal_cd = 0;
    stick_pow = 0.0f;
    for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
        if (HOLES[hole_idx].map[r][c] == 'S') {
            bx = safe_x = (float)(c * CS + CS / 2);
            by = safe_y = (float)(r * CS + CS / 2);
        }
    }
}

static void new_round(void) {
    total_strokes = 0;
    memset(hole_scores, 0, sizeof hole_scores);
    load_hole(0);
}

static int ball_moving(void) {
    return (vx * vx + vy * vy) > 0.015f;
}

static void shoot(float dx, float dy) {
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 10.0f) return;
    if (dist > 165.0f) dist = 165.0f;
    float spd = (dist / 165.0f) * 11.2f;
    vx = (dx / sqrtf(dx * dx + dy * dy)) * spd;
    vy = (dy / sqrtf(dx * dx + dy * dy)) * spd;
    safe_x = bx; safe_y = by;
    strokes++;
    total_strokes++;
    sfx_tone(240 + (int)(spd * 25), 520 + (int)(spd * 20), 38, 7200, 0);
}

static void step_physics(void) {
    /* Sub-step 3 times per frame for rock-solid wall & bumper collisions */
    for (int sub = 0; sub < 3; sub++) {
        bx += vx / 3.0f;
        by += vy / 3.0f;

        int c0 = (int)((bx - BALL_R) / CS) - 1, c1 = (int)((bx + BALL_R) / CS) + 1;
        int r0 = (int)((by - BALL_R) / CS) - 1, r1 = (int)((by + BALL_R) / CS) + 1;
        if (c0 < 0) c0 = 0; if (c1 >= GW) c1 = GW - 1;
        if (r0 < 0) r0 = 0; if (r1 >= GH) r1 = GH - 1;

        for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) {
            char ch = HOLES[hole_idx].map[r][c];
            if (ch == '#') {
                float rx0 = (float)(c * CS), ry0 = (float)(r * CS);
                float rx1 = rx0 + CS, ry1 = ry0 + CS;
                float cx = bx < rx0 ? rx0 : bx > rx1 ? rx1 : bx;
                float cy = by < ry0 ? ry0 : by > ry1 ? ry1 : by;
                float dx = bx - cx, dy = by - cy;
                float d2 = dx * dx + dy * dy;
                if (d2 < BALL_R * BALL_R) {
                    float d = sqrtf(d2);
                    if (d < 0.001f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
                    float nx = dx / d, ny = dy / d;
                    bx += nx * (BALL_R - d);
                    by += ny * (BALL_R - d);
                    float vn = vx * nx + vy * ny;
                    if (vn < 0.0f) {
                        vx -= 1.80f * vn * nx;
                        vy -= 1.80f * vn * ny;
                        if (vn < -1.5f) sfx_tone(210, 140, 22, 5500, 0);
                    }
                }
            } else if (ch == 'B') {
                float cx = (float)(c * CS + CS / 2), cy = (float)(r * CS + CS / 2);
                float br = 13.0f + BALL_R;
                float dx = bx - cx, dy = by - cy;
                float d2 = dx * dx + dy * dy;
                if (d2 < br * br) {
                    float d = sqrtf(d2);
                    if (d < 0.001f) { dx = 1.0f; dy = 0.0f; d = 1.0f; }
                    float nx = dx / d, ny = dy / d;
                    bx = cx + nx * (br + 0.5f);
                    by = cy + ny * (br + 0.5f);
                    float sp = sqrtf(vx * vx + vy * vy);
                    if (sp < 6.2f) sp = 6.2f;
                    if (sp > 11.5f) sp = 11.5f;
                    vx = nx * sp * 1.12f;
                    vy = ny * sp * 1.12f;
                    sfx_tone(640, 980, 42, 8000, 0);
                    wup_rumble(1); rumble_t = 3;
                }
            }
        }
    }

    int cc = (int)(bx / CS), cr = (int)(by / CS);
    if (cc >= 0 && cc < GW && cr >= 0 && cr < GH) {
        char tile = HOLES[hole_idx].map[cr][cc];
        float fric = (tile == ':') ? 0.90f : 0.976f;
        vx *= fric;
        vy *= fric;

        if (tile == '>') vx += 0.34f;
        else if (tile == '<') vx -= 0.34f;
        else if (tile == '^') vy -= 0.34f;
        else if (tile == 'v') vy += 0.34f;
        else if (tile == '~') {
            strokes++; total_strokes++;
            bx = safe_x; by = safe_y; vx = vy = 0.0f;
            sfx_tone(420, 120, 130, 8200, 2);
            wup_rumble(1); rumble_t = 6;
            show_msg("PLOUF ! +1 PENALITE", RGB(96, 196, 255));
            return;
        } else if ((tile == '1' || tile == '2') && portal_cd == 0) {
            char dst = (tile == '1') ? '2' : '1';
            for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
                if (HOLES[hole_idx].map[r][c] == dst) {
                    bx = (float)(c * CS + CS / 2);
                    by = (float)(r * CS + CS / 2);
                    portal_cd = 35;
                    sfx_tone(480, 1180, 75, 8000, 0);
                    show_msg("TELEPORTATION !", RGB(210, 130, 255));
                    break;
                }
            }
        } else if (tile == 'H') {
            float hx = (float)(cc * CS + CS / 2), hy = (float)(cr * CS + CS / 2);
            float d2 = (bx - hx) * (bx - hx) + (by - hy) * (by - hy);
            float sp2 = vx * vx + vy * vy;
            if (d2 < 12.0f * 12.0f && sp2 < 46.0f) {
                bx = hx; by = hy; vx = vy = 0.0f;
                hole_scores[hole_idx] = strokes;
                int diff = strokes - HOLES[hole_idx].par;
                if (strokes == 1) show_msg("TROU EN UN !!", RGB(255, 224, 68));
                else if (diff <= -2) show_msg("EAGLE !", RGB(100, 245, 165));
                else if (diff == -1) show_msg("BIRDIE !", RGB(120, 240, 130));
                else if (diff == 0)  show_msg("PAR !", RGB(230, 245, 255));
                else show_msg("BOGEY", RGB(255, 180, 96));

                static const int fan[4] = { 523, 659, 784, 1047 };
                sfx_arp(fan, 4, 45, 8500, 0);
                wup_rumble(1); rumble_t = 5;

                if (hole_idx == NUM_HOLES - 1) {
                    state = 2;
                    if (best_total == 0 || total_strokes < best_total) {
                        best_total = total_strokes;
                        save_best();
                    }
                } else {
                    state = 1;
                }
                return;
            }
        }
    }

    if (vx * vx + vy * vy < 0.015f) { vx = 0.0f; vy = 0.0f; }
    if (portal_cd > 0) portal_cd--;
}

static void render(int tick) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(18, 34, 24), C24(10, 20, 14));

    /* Outer wooden frame */
    gfx_rrect(OX - 6, OY - 6, GW * CS + 12, GH * CS + 12, 12, RGB(88, 56, 32), 256);

    for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
        int x = OX + c * CS, y = OY + r * CS;
        char ch = HOLES[hole_idx].map[r][c];
        px_t grass = ((r + c) & 1) ? RGB(54, 152, 72) : RGB(48, 140, 66);
        gfx_fill(x, y, CS, CS, grass);

        if (ch == '#') {
            gfx_rrect(x + 1, y + 1, CS - 2, CS - 2, 5, RGB(128, 86, 50), 256);
            gfx_fill(x + 3, y + 3, CS - 6, 4, RGB(166, 118, 76));
        } else if (ch == ':') {
            gfx_rrect(x + 1, y + 1, CS - 2, CS - 2, 6, RGB(222, 198, 128), 256);
            d2_disc(x + 10, y + 12, 1, RGB(188, 162, 92), 256);
            d2_disc(x + 24, y + 22, 1, RGB(188, 162, 92), 256);
        } else if (ch == '~') {
            int wave = ((tick >> 3) + c) & 3;
            gfx_fill(x, y, CS, CS, RGB(28, 118, 198));
            gfx_fill(x + 4, y + 8 + wave * 2, CS - 10, 3, RGB(96, 186, 245));
            gfx_fill(x + 8, y + 22 - wave, CS - 14, 2, RGB(126, 210, 255));
        } else if (ch == 'B') {
            d2_disc(x + CS / 2, y + CS / 2, 13, RGB(224, 54, 118), 256);
            d2_ring(x + CS / 2, y + CS / 2, 13, 3, RGB(255, 196, 220), 256);
            d2_disc(x + CS / 2 - 3, y + CS / 2 - 3, 4, RGB(255, 255, 255), 180);
        } else if (ch == '>' || ch == '<' || ch == '^' || ch == 'v') {
            gfx_rrect(x + 2, y + 2, CS - 4, CS - 4, 5, RGB(40, 124, 96), 256);
            int cx = x + CS / 2, cy = y + CS / 2;
            px_t ac = ((tick >> 3) & 1) ? RGB(130, 255, 190) : RGB(80, 215, 145);
            if (ch == '>') { d2_line(cx - 8, cy, cx + 8, cy, 2, ac, 256); d2_line(cx + 2, cy - 6, cx + 8, cy, 2, ac, 256); d2_line(cx + 2, cy + 6, cx + 8, cy, 2, ac, 256); }
            if (ch == '<') { d2_line(cx + 8, cy, cx - 8, cy, 2, ac, 256); d2_line(cx - 2, cy - 6, cx - 8, cy, 2, ac, 256); d2_line(cx - 2, cy + 6, cx - 8, cy, 2, ac, 256); }
            if (ch == '^') { d2_line(cx, cy + 8, cx, cy - 8, 2, ac, 256); d2_line(cx - 6, cy - 2, cx, cy - 8, 2, ac, 256); d2_line(cx + 6, cy - 2, cx, cy - 8, 2, ac, 256); }
            if (ch == 'v') { d2_line(cx, cy - 8, cx, cy + 8, 2, ac, 256); d2_line(cx - 6, cy + 2, cx, cy + 8, 2, ac, 256); d2_line(cx + 6, cy + 2, cx, cy + 8, 2, ac, 256); }
        } else if (ch == '1' || ch == '2') {
            px_t pc = (ch == '1') ? RGB(168, 72, 245) : RGB(46, 186, 245);
            d2_disc(x + CS / 2, y + CS / 2, 13, pc, 220);
            d2_ring(x + CS / 2, y + CS / 2, 10 + ((tick >> 2) & 3), 2, RGB(245, 240, 255), 220);
        } else if (ch == 'H') {
            int cx = x + CS / 2, cy = y + CS / 2;
            d2_disc(cx, cy, 12, RGB(18, 22, 18), 256);
            d2_ring(cx, cy, 12, 2, RGB(215, 230, 215), 256);
            /* Flag pole */
            d2_line(cx, cy, cx, cy - 22, 1, RGB(245, 245, 245), 256);
            gfx_fill(cx + 1, cy - 22, 13, 8, RGB(238, 48, 48));
        } else if (ch == 'S') {
            d2_ring(x + CS / 2, y + CS / 2, 10, 2, RGB(220, 245, 220), 140);
        }
    }

    /* Aim vector (slingshot or stick) */
    int bpx = OX + (int)bx, bpy = OY + (int)by;
    if (state == 0 && !ball_moving()) {
        float adx = 0, ady = 0;
        if (aiming) {
            adx = (float)(aim_x0 - aim_x1);
            ady = (float)(aim_y0 - aim_y1);
        } else if (stick_pow > 0.08f) {
            adx = cosf(stick_ang) * stick_pow * 155.0f;
            ady = sinf(stick_ang) * stick_pow * 155.0f;
        }
        float dist = sqrtf(adx * adx + ady * ady);
        if (dist >= 10.0f) {
            if (dist > 165.0f) { adx = adx * 165.0f / dist; ady = ady * 165.0f / dist; dist = 165.0f; }
            float pct = dist / 165.0f;
            px_t ac = (pct < 0.45f) ? RGB(90, 245, 120) : (pct < 0.8f ? RGB(255, 220, 68) : RGB(255, 82, 68));
            d2_dotted_line(bpx, bpy, bpx + (int)(adx * 1.1f), bpy + (int)(ady * 1.1f), 14, 3, ac, 240);
            if (aiming) d2_line(bpx, bpy, bpx - (int)(adx * 0.5f), bpy - (int)(ady * 0.5f), 2, RGB(255, 255, 255), 140);
            char pb[16];
            snprintf(pb, sizeof pb, "%d%%", (int)(pct * 100.0f));
            gfx_text_c(&font_small, bpx, bpy - 18, pb, ac);
        }
    }

    /* Golf ball */
    if (state == 0) {
        d2_disc(bpx + 2, bpy + 3, (int)BALL_R, RGB(14, 42, 18), 110);
        gfx_circle(bpx, bpy, (int)BALL_R, RGB(248, 250, 252), 256);
        d2_disc(bpx - 3, bpy - 3, 3, RGB(255, 255, 255), 256);
    }

    if (msg_t > 0) {
        gfx_rrect(OX + 174, OY + 18, 300, 38, 10, RGB(14, 22, 18), 220);
        gfx_text_c(&font_body, OX + 324, OY + 44, msg_txt, msg_col);
    }

    /* Right HUD sidebar (x = 682..838) */
    const int rx = 682, rw = 156;
    gfx_text_c(&font_label, rx + rw / 2, 42, "MINI GOLF", RGB(120, 245, 145));

    char buf[32];
    gfx_rrect(rx, 58, rw, 64, 10, RGB(26, 46, 34), 256);
    snprintf(buf, sizeof buf, "TROU %d / %d", hole_idx + 1, NUM_HOLES);
    gfx_text_c(&font_body, rx + rw / 2, 82, buf, RGB(255, 225, 95));
    gfx_text_c(&font_small, rx + rw / 2, 108, HOLES[hole_idx].name, RGB(195, 225, 205));

    gfx_rrect(rx, 132, rw, 78, 10, RGB(26, 46, 34), 256);
    snprintf(buf, sizeof buf, "PAR : %d", HOLES[hole_idx].par);
    gfx_text_c(&font_small, rx + rw / 2, 154, buf, RGB(175, 210, 185));
    snprintf(buf, sizeof buf, "COUPS : %d", strokes);
    gfx_text_c(&font_body, rx + rw / 2, 180, buf, RGB(255, 255, 255));
    snprintf(buf, sizeof buf, "TOTAL : %d", total_strokes);
    gfx_text_c(&font_small, rx + rw / 2, 202, buf, RGB(115, 215, 255));

    gfx_rrect(rx, 220, rw, 44, 10, RGB(34, 62, 46), 256);
    if (best_total > 0) snprintf(buf, sizeof buf, "RECORD : %d", best_total);
    else snprintf(buf, sizeof buf, "RECORD : --");
    gfx_text_c(&font_small, rx + rw / 2, 248, buf, RGB(255, 224, 105));

    gfx_text_c(&font_small, rx + rw / 2, 286, "Glisser stylet", RGB(180, 210, 188));
    gfx_text_c(&font_small, rx + rw / 2, 304, "ou Stick + [A]", RGB(180, 210, 188));

    gfx_rrect(rx, 322, rw, 40, 10, RGB(58, 128, 76), 256);
    gfx_text_c(&font_small, rx + rw / 2, 347, "[+] Recommencer", RGB(255, 255, 255));

    gfx_rrect(rx, 370, rw, 40, 10, RGB(58, 92, 128), 256);
    gfx_text_c(&font_small, rx + rw / 2, 395, "[X] Trou suivant", RGB(255, 255, 255));

    gfx_rrect(rx, 418, rw, 40, 10, RGB(178, 52, 48), 256);
    gfx_text_c(&font_small, rx + rw / 2, 443, "[HOME] Quitter", RGB(255, 255, 255));

    if (state != 0) {
        gfx_rrect(OX + 114, OY + 128, 420, 176, 16, RGB(16, 28, 22), 240);
        gfx_rrect_outline(OX + 114, OY + 128, 420, 176, 16, 2, RGB(96, 235, 138));
        gfx_text_c(&font_title, OX + 324, OY + 178, state == 2 ? "PARCOURS TERMINE !" : "TROU REUSSI !", RGB(110, 245, 145));
        if (state == 1) {
            snprintf(buf, sizeof buf, "%d coups (Par %d)  -  Total %d", strokes, HOLES[hole_idx].par, total_strokes);
            gfx_text_c(&font_body, OX + 324, OY + 220, buf, RGB(255, 235, 130));
            gfx_text_c(&font_body, OX + 324, OY + 266, "[A] ou Touchez : Trou suivant", RGB(230, 248, 235));
        } else {
            int par_sum = 0;
            for (int i = 0; i < NUM_HOLES; i++) par_sum += HOLES[i].par;
            snprintf(buf, sizeof buf, "Score Final : %d  (Par %d)", total_strokes, par_sum);
            gfx_text_c(&font_body, OX + 324, OY + 220, buf, RGB(255, 235, 130));
            gfx_text_c(&font_body, OX + 324, OY + 266, "[A] ou Touchez : Nouvelle partie", RGB(230, 248, 235));
        }
    }

    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    load_best();
    new_round();

    unsigned prev_b = wup_buttons();
    int t_was = 0, tick = 0;

    for (;;) {
        tick++;
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & (WUP_HOME | WUP_B)) break;
        if (rumble_t > 0 && --rumble_t == 0) wup_rumble(0);
        if (msg_t > 0) msg_t--;

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        if (tapped && tx >= 682 && tx <= 838) {
            if (ty >= 322 && ty < 362) { load_hole(hole_idx); sfx_tone(420, 560, 32, 6500, 0); }
            else if (ty >= 370 && ty < 410) { load_hole(hole_idx + 1); sfx_tone(520, 720, 32, 6500, 0); }
            else if (ty >= 418 && ty < 458) break;
        }
        if (pr & WUP_PLUS) { load_hole(hole_idx); sfx_tone(420, 560, 32, 6500, 0); }
        if (pr & WUP_X) { load_hole(hole_idx + 1); sfx_tone(520, 720, 32, 6500, 0); }

        if (state != 0) {
            if ((pr & WUP_A) || (tapped && tx < 670)) {
                if (state == 2) new_round();
                else load_hole(hole_idx + 1);
                sfx_tone(480, 760, 42, 7200, 0);
            }
        } else {
            if (!ball_moving()) {
                /* Touch slingshot */
                if (tapped && tx >= OX && tx <= OX + GW * CS && ty >= OY && ty <= OY + GH * CS) {
                    aiming = 1;
                    aim_x0 = tx; aim_y0 = ty;
                    aim_x1 = tx; aim_y1 = ty;
                } else if (td && aiming) {
                    aim_x1 = tx; aim_y1 = ty;
                } else if (!td && aiming) {
                    aiming = 0;
                    shoot((float)(aim_x0 - aim_x1), (float)(aim_y0 - aim_y1));
                }

                /* Stick aiming + A shoot */
                int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
                float mag = sqrtf((float)(sx * sx + sy * sy));
                if (mag > 180.0f) {
                    stick_ang = atan2f((float)(-sy), (float)sx);
                    stick_pow = (mag - 180.0f) / 920.0f;
                    if (stick_pow > 1.0f) stick_pow = 1.0f;
                } else {
                    if (b & WUP_LEFT)  stick_ang -= 0.05f;
                    if (b & WUP_RIGHT) stick_ang += 0.05f;
                    if (b & WUP_UP)    { stick_pow += 0.025f; if (stick_pow > 1.0f) stick_pow = 1.0f; }
                    if (b & WUP_DOWN)  { stick_pow -= 0.025f; if (stick_pow < 0.0f) stick_pow = 0.0f; }
                }
                if ((pr & WUP_A) && stick_pow > 0.08f) {
                    shoot(cosf(stick_ang) * stick_pow * 165.0f, sinf(stick_ang) * stick_pow * 165.0f);
                    stick_pow = 0.0f;
                }
            } else {
                aiming = 0;
                step_physics();
            }
        }

        t_was = td;
        render(tick);
        wup_sleep(14);
    }

    wup_rumble(0);
    sfx_close();
    return 0;
}
