/* Tower Defense pour Wii U GamePad (854x480 RGB565).
 * Tactique au stylet (ou curseur Croix/Stick + A) : 3 cartes, 4 types de tours
 * (Canon, Glace, Laser, Mortier) ameliorables Niv 1..3 + vente, vitesse x1/x2,
 * 4 types d'ennemis dont Boss, 15 vagues + infini, particules, vibrations & record. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "wup.h"
#include "../common/sfx.h"
#include "../common/draw2d.h"

WUP_APP("Tower Defense");

#define GW 16
#define GH 10
#define CS 42
#define OX 14
#define OY 48

#define MAX_WP      20
#define MAX_TOWERS  64
#define MAX_ENEMIES 48
#define MAX_PROJS   48
#define MAX_FX      40

typedef struct { int c, r; } wp_t;

typedef struct {
    const char *name;
    int wp_cnt;
    wp_t wp[MAX_WP];
} map_def_t;

static const map_def_t MAPS[3] = {
    { "Vallee Sinueuse", 8, {
        {0, 1}, {13, 1}, {13, 4}, {2, 4}, {2, 7}, {13, 7}, {13, 9}, {15, 9}
    }},
    { "Spirale Fort", 9, {
        {0, 1}, {14, 1}, {14, 8}, {1, 8}, {1, 3}, {11, 3}, {11, 6}, {4, 6}, {4, 9}
    }},
    { "Double Boucle", 10, {
        {0, 2}, {6, 2}, {6, 7}, {2, 7}, {2, 4}, {11, 4}, {11, 1}, {14, 1}, {14, 8}, {9, 8}
    }},
};

enum { T_CANNON = 0, T_ICE, T_LASER, T_MORTAR };
static const char *T_NAME[4] = { "Canon", "Glace", "Laser", "Mortier" };
static const int   T_COST[4] = { 50, 70, 110, 135 };
static const int   T_RNG[4]  = { 118, 108, 175, 142 };
static const int   T_DMG[4]  = { 24, 12, 48, 36 };
static const int   T_CD[4]   = { 24, 30, 42, 56 };
static const px_t  T_COL[4]  = { RGB(58, 146, 245), RGB(66, 224, 245), RGB(215, 76, 245), RGB(245, 136, 48) };

typedef struct {
    int active, c, r, type, lvl, cd, spent;
    float angle;
} tower_t;

typedef struct {
    int active, kind; /* 0 std, 1 fast, 2 tank, 3 boss */
    float x, y, hp, max_hp, spd;
    int wp_i, slow_t, reward;
} enemy_t;

typedef struct {
    int active, type;
    float x, y, tx, ty, vx, vy, dmg;
    int target_id, ttl, aoe;
} proj_t;

typedef struct {
    int active, ttl, r;
    float x, y;
    px_t col;
} fx_t;

static uint8_t grid[GH][GW]; /* 0 grass, 1 path, 2 tower */
static tower_t towers[MAX_TOWERS];
static enemy_t enemies[MAX_ENEMIES];
static proj_t  projs[MAX_PROJS];
static fx_t    fxs[MAX_FX];

static int map_idx = 0;
static int state = 0; /* 0 menu, 1 playing, 2 gameover, 3 victory */
static int gold = 160, lives = 20, wave = 0, score = 0, best_score = 0;
static int sel_build = 0; /* 0..3 */
static int sel_tower = -1;
static int cur_c = 7, cur_r = 4;
static int fast_mode = 0; /* 0 = x1, 1 = x2 */
static int wave_active = 0, to_spawn = 0, spawn_cd = 0, wave_idx_spawn = 0;
static int rumble_t = 0;

static void load_best(void) {
    best_score = 0;
    if (!wup_fs_ok()) return;
    int v = 0;
    if (fs_read("/save/tower_defense/best.dat", 0, &v, sizeof v) == (int)sizeof v && v > 0) best_score = v;
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/tower_defense");
    fs_write("/save/tower_defense/best.dat", &best_score, sizeof best_score);
}

static void add_fx(float x, float y, int r, px_t col, int ttl) {
    for (int i = 0; i < MAX_FX; i++) {
        if (!fxs[i].active) {
            fxs[i] = (fx_t){ 1, ttl, r, x, y, col };
            return;
        }
    }
}

static void build_grid(void) {
    memset(grid, 0, sizeof grid);
    const map_def_t *m = &MAPS[map_idx];
    for (int i = 0; i < m->wp_cnt - 1; i++) {
        int c = m->wp[i].c, r = m->wp[i].r;
        int dc = (m->wp[i + 1].c > c) ? 1 : (m->wp[i + 1].c < c ? -1 : 0);
        int dr = (m->wp[i + 1].r > r) ? 1 : (m->wp[i + 1].r < r ? -1 : 0);
        for (;;) {
            if (c >= 0 && c < GW && r >= 0 && r < GH) grid[r][c] = 1;
            if (c == m->wp[i + 1].c && r == m->wp[i + 1].r) break;
            c += dc; r += dr;
        }
    }
}

static void start_game(int m_idx) {
    map_idx = m_idx % 3;
    build_grid();
    memset(towers, 0, sizeof towers);
    memset(enemies, 0, sizeof enemies);
    memset(projs, 0, sizeof projs);
    memset(fxs, 0, sizeof fxs);
    gold = 165; lives = 20; wave = 0; score = 0;
    sel_build = 0; sel_tower = -1;
    fast_mode = 0; wave_active = 0; to_spawn = 0;
    state = 1;
    sfx_tone(440, 740, 65, 7800, 0);
}

static void launch_wave(void) {
    if (wave_active) return;
    wave++;
    wave_active = 1;
    to_spawn = 6 + wave * 2;
    if (wave % 5 == 0) to_spawn += 1; /* Boss! */
    wave_idx_spawn = 0;
    spawn_cd = 10;
    if (wave % 5 == 0) {
        wup_rumble(1); rumble_t = 8;
        sfx_tone(180, 110, 140, 9000, 1);
    } else {
        sfx_tone(480, 720, 48, 7200, 0);
    }
}

static void spawn_enemy(void) {
    int slot = -1;
    for (int i = 0; i < MAX_ENEMIES; i++) if (!enemies[i].active) { slot = i; break; }
    if (slot < 0) return;

    enemy_t *e = &enemies[slot];
    const map_def_t *m = &MAPS[map_idx];
    e->active = 1;
    e->x = (float)(m->wp[0].c * CS + CS / 2);
    e->y = (float)(m->wp[0].r * CS + CS / 2);
    e->wp_i = 1;
    e->slow_t = 0;

    int is_boss = ((wave % 5 == 0) && to_spawn == 1);
    int kind = 0;
    if (is_boss) kind = 3;
    else if (wave >= 3 && (wave_idx_spawn % 3 == 1)) kind = 1; /* fast */
    else if (wave >= 4 && (wave_idx_spawn % 4 == 2)) kind = 2; /* tank */

    e->kind = kind;
    float scale = 1.0f + (float)(wave - 1) * 0.24f;
    if (kind == 0) { e->max_hp = 55.0f * scale; e->spd = 1.35f; e->reward = 10; }
    else if (kind == 1) { e->max_hp = 36.0f * scale; e->spd = 2.20f; e->reward = 12; }
    else if (kind == 2) { e->max_hp = 128.0f * scale; e->spd = 0.88f; e->reward = 18; }
    else { e->max_hp = 420.0f * scale; e->spd = 0.72f; e->reward = 65; }
    e->hp = e->max_hp;
    wave_idx_spawn++;
}

static int find_tower_at(int c, int r) {
    for (int i = 0; i < MAX_TOWERS; i++)
        if (towers[i].active && towers[i].c == c && towers[i].r == r) return i;
    return -1;
}

static int tower_upgrade_cost(const tower_t *t) {
    return (T_COST[t->type] * (t->lvl + 1) * 7) / 10;
}
static int tower_range(const tower_t *t) {
    return T_RNG[t->type] + (t->lvl - 1) * 24;
}
static float tower_dmg(const tower_t *t) {
    return (float)T_DMG[t->type] * (1.0f + (float)(t->lvl - 1) * 0.72f);
}

static void click_cell(int c, int r) {
    if (c < 0 || c >= GW || r < 0 || r >= GH) return;
    cur_c = c; cur_r = r;
    int ti = find_tower_at(c, r);
    if (ti >= 0) {
        sel_tower = ti;
        sfx_tone(520, 660, 22, 6000, 0);
        return;
    }
    sel_tower = -1;
    if (grid[r][c] != 0) return;
    int cost = T_COST[sel_build];
    if (gold < cost) {
        sfx_tone(220, 160, 45, 7000, 1);
        return;
    }
    for (int i = 0; i < MAX_TOWERS; i++) {
        if (!towers[i].active) {
            towers[i] = (tower_t){ 1, c, r, sel_build, 1, 0, cost, 0.0f };
            grid[r][c] = 2;
            gold -= cost;
            sel_tower = i;
            sfx_tone(460, 740, 36, 7200, 0);
            return;
        }
    }
}

static void upgrade_selected(void) {
    if (sel_tower < 0 || !towers[sel_tower].active) return;
    tower_t *t = &towers[sel_tower];
    if (t->lvl >= 3) return;
    int cost = tower_upgrade_cost(t);
    if (gold < cost) { sfx_tone(220, 160, 45, 7000, 1); return; }
    gold -= cost;
    t->spent += cost;
    t->lvl++;
    sfx_tone(580, 960, 48, 7800, 0);
}

static void sell_selected(void) {
    if (sel_tower < 0 || !towers[sel_tower].active) return;
    tower_t *t = &towers[sel_tower];
    gold += (t->spent * 7) / 10;
    grid[t->r][t->c] = 0;
    t->active = 0;
    sel_tower = -1;
    sfx_tone(420, 280, 38, 6800, 0);
}

static void damage_enemy(int ei, float dmg, int slow) {
    enemy_t *e = &enemies[ei];
    if (!e->active) return;
    e->hp -= dmg;
    if (slow && e->slow_t < 95) e->slow_t = 95;
    if (e->hp <= 0.0f) {
        e->active = 0;
        gold += e->reward;
        score += e->reward * 10;
        if (score > best_score) { best_score = score; save_best(); }
        add_fx(e->x, e->y, e->kind == 3 ? 30 : 14, RGB(255, 210, 72), 16);
        if (e->kind == 3) { wup_rumble(1); rumble_t = 8; sfx_tone(320, 980, 95, 9000, 0); }
    }
}

static void step_sim(void) {
    /* Spawning */
    if (wave_active && to_spawn > 0) {
        if (--spawn_cd <= 0) {
            spawn_enemy();
            to_spawn--;
            spawn_cd = (wave > 8) ? 26 : (40 - wave);
        }
    }

    /* Move enemies */
    const map_def_t *m = &MAPS[map_idx];
    int alive = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &enemies[i];
        if (!e->active) continue;
        alive++;
        float tx = (float)(m->wp[e->wp_i].c * CS + CS / 2);
        float ty = (float)(m->wp[e->wp_i].r * CS + CS / 2);
        float dx = tx - e->x, dy = ty - e->y;
        float d = sqrtf(dx * dx + dy * dy);
        float sp = e->spd * (e->slow_t > 0 ? 0.48f : 1.0f);
        if (e->slow_t > 0) e->slow_t--;
        if (d <= sp) {
            e->x = tx; e->y = ty;
            e->wp_i++;
            if (e->wp_i >= m->wp_cnt) {
                e->active = 0;
                int loss = (e->kind == 3) ? 5 : 1;
                lives -= loss;
                wup_rumble(1); rumble_t = 8;
                sfx_tone(220, 95, 110, 9000, 2);
                if (lives <= 0) {
                    lives = 0;
                    state = 2;
                    if (score > best_score) { best_score = score; save_best(); }
                    return;
                }
            }
        } else {
            e->x += (dx / d) * sp;
            e->y += (dy / d) * sp;
        }
    }

    if (wave_active && to_spawn == 0 && alive == 0) {
        wave_active = 0;
        gold += 25 + wave * 5;
        score += 100 * wave;
        if (score > best_score) { best_score = score; save_best(); }
        static const int wf[3] = { 523, 659, 784 };
        sfx_arp(wf, 3, 40, 7500, 0);
        if (wave == 15) state = 3;
    }

    /* Towers acquire & fire */
    for (int i = 0; i < MAX_TOWERS; i++) {
        tower_t *t = &towers[i];
        if (!t->active) continue;
        if (t->cd > 0) { t->cd--; continue; }
        float tx = (float)(t->c * CS + CS / 2), ty = (float)(t->r * CS + CS / 2);
        float rng = (float)tower_range(t);
        int best_e = -1, best_wp = -1;
        for (int ei = 0; ei < MAX_ENEMIES; ei++) {
            if (!enemies[ei].active) continue;
            float dx = enemies[ei].x - tx, dy = enemies[ei].y - ty;
            if (dx * dx + dy * dy <= rng * rng) {
                if (enemies[ei].wp_i > best_wp) { best_wp = enemies[ei].wp_i; best_e = ei; }
            }
        }
        if (best_e < 0) continue;

        t->angle = atan2f(enemies[best_e].y - ty, enemies[best_e].x - tx);
        int cd = T_CD[t->type] - (t->lvl - 1) * 3;
        if (cd < 10) cd = 10;
        t->cd = cd;

        if (t->type == T_LASER) {
            /* Instant beam */
            damage_enemy(best_e, tower_dmg(t), 0);
            for (int p = 0; p < MAX_PROJS; p++) {
                if (!projs[p].active) {
                    projs[p] = (proj_t){ 1, T_LASER, tx, ty, enemies[best_e].x, enemies[best_e].y, 0, 0, 0, best_e, 7, 0 };
                    break;
                }
            }
            sfx_tone(920, 420, 24, 5200, 1);
        } else {
            for (int p = 0; p < MAX_PROJS; p++) {
                if (!projs[p].active) {
                    float sp = (t->type == T_MORTAR) ? 5.2f : 8.5f;
                    projs[p] = (proj_t){
                        1, t->type, tx, ty, enemies[best_e].x, enemies[best_e].y,
                        cosf(t->angle) * sp, sinf(t->angle) * sp,
                        tower_dmg(t), best_e, 60, (t->type == T_MORTAR ? 52 + t->lvl * 10 : 0)
                    };
                    break;
                }
            }
            if (t->type == T_CANNON) sfx_tone(320, 180, 16, 4500, 0);
            else if (t->type == T_ICE) sfx_tone(760, 980, 18, 4500, 0);
            else sfx_tone(180, 90, 28, 5800, 2);
        }
    }

    /* Update projectiles */
    for (int i = 0; i < MAX_PROJS; i++) {
        proj_t *p = &projs[i];
        if (!p->active) continue;
        if (p->type == T_LASER) {
            if (--p->ttl <= 0) p->active = 0;
            continue;
        }
        if (p->type != T_MORTAR && p->target_id >= 0 && enemies[p->target_id].active) {
            p->tx = enemies[p->target_id].x;
            p->ty = enemies[p->target_id].y;
            float dx = p->tx - p->x, dy = p->ty - p->y;
            float d = sqrtf(dx * dx + dy * dy);
            if (d > 1.0f) { p->vx = (dx / d) * 8.5f; p->vy = (dy / d) * 8.5f; }
        }
        p->x += p->vx; p->y += p->vy;
        float dx = p->tx - p->x, dy = p->ty - p->y;
        if (dx * dx + dy * dy < 14.0f * 14.0f || --p->ttl <= 0) {
            p->active = 0;
            if (p->aoe > 0) {
                add_fx(p->x, p->y, p->aoe, RGB(255, 148, 46), 16);
                for (int ei = 0; ei < MAX_ENEMIES; ei++) {
                    if (!enemies[ei].active) continue;
                    float ex = enemies[ei].x - p->x, ey = enemies[ei].y - p->y;
                    if (ex * ex + ey * ey <= (float)(p->aoe * p->aoe))
                        damage_enemy(ei, p->dmg, 0);
                }
            } else if (p->target_id >= 0 && enemies[p->target_id].active) {
                damage_enemy(p->target_id, p->dmg, p->type == T_ICE);
                add_fx(p->x, p->y, 10, T_COL[p->type], 10);
            }
        }
    }

    for (int i = 0; i < MAX_FX; i++) {
        if (fxs[i].active && --fxs[i].ttl <= 0) fxs[i].active = 0;
    }
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(16, 22, 30), C24(10, 14, 20));

    /* Top bar */
    gfx_fill(0, 0, GFX_W, 42, RGB(18, 24, 38));
    char buf[48];
    snprintf(buf, sizeof buf, "OR: %d$", gold);
    gfx_text(&font_body, 18, 29, buf, RGB(255, 222, 68));
    snprintf(buf, sizeof buf, "VIES: %d", lives);
    gfx_text(&font_body, 146, 29, buf, lives <= 5 ? RGB(255, 82, 72) : RGB(96, 240, 136));
    snprintf(buf, sizeof buf, "VAGUE: %d/15", wave);
    gfx_text(&font_body, 266, 29, buf, RGB(118, 212, 255));
    snprintf(buf, sizeof buf, "SCORE: %d", score);
    gfx_text(&font_body, 424, 29, buf, RGB(230, 238, 248));
    snprintf(buf, sizeof buf, "REC: %d", best_score);
    gfx_text(&font_small, 580, 28, buf, RGB(180, 195, 215));

    gfx_rrect(700, 6, 62, 30, 7, fast_mode ? RGB(232, 148, 36) : RGB(50, 64, 92), 256);
    gfx_text_c(&font_small, 731, 26, fast_mode ? "x2" : "x1", RGB(255, 255, 255));
    gfx_rrect(770, 6, 74, 30, 7, RGB(172, 48, 48), 256);
    gfx_text_c(&font_small, 807, 26, "MENU", RGB(255, 255, 255));

    /* Map grid */
    for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
        int x = OX + c * CS, y = OY + r * CS;
        px_t col;
        if (grid[r][c] == 1) col = ((r + c) & 1) ? RGB(152, 128, 94) : RGB(144, 120, 88);
        else col = ((r + c) & 1) ? RGB(42, 102, 54) : RGB(38, 94, 50);
        gfx_fill(x, y, CS, CS, col);
    }

    /* Entry / Base markers */
    const map_def_t *m = &MAPS[map_idx];
    int sx = OX + m->wp[0].c * CS + CS / 2, sy = OY + m->wp[0].r * CS + CS / 2;
    int ex = OX + m->wp[m->wp_cnt - 1].c * CS + CS / 2, ey = OY + m->wp[m->wp_cnt - 1].r * CS + CS / 2;
    d2_disc(sx, sy, 15, RGB(220, 56, 56), 256);
    gfx_text_c(&font_small, sx, sy + 5, "IN", RGB(255, 255, 255));
    d2_disc(ex, ey, 16, RGB(44, 186, 98), 256);
    gfx_text_c(&font_small, ex, ey + 5, "QG", RGB(255, 255, 255));

    /* Grid cursor */
    gfx_rrect_outline(OX + cur_c * CS + 1, OY + cur_r * CS + 1, CS - 2, CS - 2, 4, 2, RGB(255, 240, 120));

    /* Selected tower range ring */
    if (sel_tower >= 0 && towers[sel_tower].active) {
        tower_t *t = &towers[sel_tower];
        d2_ring(OX + t->c * CS + CS / 2, OY + t->r * CS + CS / 2, tower_range(t), 2, RGB(255, 255, 255), 140);
    }

    /* Towers */
    for (int i = 0; i < MAX_TOWERS; i++) {
        tower_t *t = &towers[i];
        if (!t->active) continue;
        int cx = OX + t->c * CS + CS / 2, cy = OY + t->r * CS + CS / 2;
        gfx_rrect(cx - 16, cy - 16, 32, 32, 8, RGB(34, 42, 58), 256);
        d2_disc(cx, cy, 12, T_COL[t->type], 256);
        d2_line(cx, cy, cx + (int)(cosf(t->angle) * 16.0f), cy + (int)(sinf(t->angle) * 16.0f), 3, RGB(230, 240, 255), 256);
        for (int lv = 0; lv < t->lvl; lv++)
            d2_disc(cx - 8 + lv * 8, cy + 13, 2, RGB(255, 224, 64), 256);
        if (i == sel_tower) d2_ring(cx, cy, 19, 2, RGB(255, 232, 86), 256);
    }

    /* Enemies */
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemy_t *e = &enemies[i];
        if (!e->active) continue;
        int x = OX + (int)e->x, y = OY + (int)e->y;
        int r = (e->kind == 3) ? 16 : (e->kind == 2 ? 12 : (e->kind == 1 ? 8 : 10));
        px_t c = (e->kind == 3) ? RGB(188, 52, 238) :
                 (e->kind == 2) ? RGB(140, 152, 168) :
                 (e->kind == 1) ? RGB(248, 212, 52) : RGB(236, 62, 62);
        if (e->slow_t > 0) c = gfx_mix(c, RGB(80, 230, 255), 110);
        d2_disc(x, y, r, c, 256);
        d2_ring(x, y, r, 2, RGB(20, 20, 28), 256);
        /* HP bar */
        int bw = r * 2 + 4;
        int hw = (int)((e->hp / e->max_hp) * bw);
        if (hw < 0) hw = 0;
        gfx_fill(x - bw / 2, y - r - 7, bw, 4, RGB(30, 20, 20));
        gfx_fill(x - bw / 2, y - r - 7, hw, 4, RGB(80, 238, 110));
    }

    /* Projectiles & FX */
    for (int i = 0; i < MAX_PROJS; i++) {
        proj_t *p = &projs[i];
        if (!p->active) continue;
        if (p->type == T_LASER) {
            d2_line(OX + (int)p->x, OY + (int)p->y, OX + (int)p->tx, OY + (int)p->ty, 2, RGB(242, 118, 255), 256);
        } else {
            d2_disc(OX + (int)p->x, OY + (int)p->y, p->type == T_MORTAR ? 5 : 4, T_COL[p->type], 256);
        }
    }
    for (int i = 0; i < MAX_FX; i++) {
        if (!fxs[i].active) continue;
        d2_ring(OX + (int)fxs[i].x, OY + (int)fxs[i].y, fxs[i].r, 3, fxs[i].col, fxs[i].ttl * 14);
    }

    /* Right panel (x = 696..844) */
    const int rx = 696, rw = 148;
    gfx_text_c(&font_small, rx + rw / 2, 66, "TOURS [L/R]", RGB(180, 205, 235));
    for (int i = 0; i < 4; i++) {
        int ty = 74 + i * 54;
        int sel = (sel_build == i);
        gfx_rrect(rx, ty, rw, 46, 10, sel ? RGB(42, 76, 128) : RGB(24, 32, 48), 256);
        if (sel) gfx_rrect_outline(rx, ty, rw, 46, 10, 2, T_COL[i]);
        d2_disc(rx + 18, ty + 23, 10, T_COL[i], 256);
        gfx_text(&font_small, rx + 34, ty + 21, T_NAME[i], RGB(255, 255, 255));
        snprintf(buf, sizeof buf, "%d$", T_COST[i]);
        gfx_text(&font_small, rx + 34, ty + 39, buf, gold >= T_COST[i] ? RGB(255, 224, 72) : RGB(185, 85, 85));
    }

    /* Selected tower actions */
    if (sel_tower >= 0 && towers[sel_tower].active) {
        tower_t *t = &towers[sel_tower];
        snprintf(buf, sizeof buf, "%s Niv.%d", T_NAME[t->type], t->lvl);
        gfx_text_c(&font_small, rx + rw / 2, 310, buf, T_COL[t->type]);

        if (t->lvl < 3) {
            int uc = tower_upgrade_cost(t);
            gfx_rrect(rx, 318, rw, 38, 9, gold >= uc ? RGB(46, 152, 86) : RGB(56, 62, 72), 256);
            snprintf(buf, sizeof buf, "[X] +Niv (%d$)", uc);
            gfx_text_c(&font_small, rx + rw / 2, 342, buf, RGB(255, 255, 255));
        } else {
            gfx_rrect(rx, 318, rw, 38, 9, RGB(52, 58, 72), 256);
            gfx_text_c(&font_small, rx + rw / 2, 342, "NIVEAU MAX", RGB(255, 224, 88));
        }
        gfx_rrect(rx, 362, rw, 36, 9, RGB(166, 62, 48), 256);
        snprintf(buf, sizeof buf, "[Y] Vendre +%d$", (t->spent * 7) / 10);
        gfx_text_c(&font_small, rx + rw / 2, 385, buf, RGB(255, 255, 255));
    } else {
        gfx_text_c(&font_small, rx + rw / 2, 336, "Touchez l'herbe", RGB(150, 175, 195));
        gfx_text_c(&font_small, rx + rw / 2, 356, "pour batir !", RGB(150, 175, 195));
    }

    /* Next wave button */
    gfx_rrect(rx, 412, rw, 50, 12, wave_active ? RGB(50, 62, 82) : RGB(224, 128, 34), 256);
    gfx_text_c(&font_body, rx + rw / 2, 444, wave_active ? "EN COURS..." : "VAGUE [+]", RGB(255, 255, 255));

    /* Menu */
    if (state == 0) {
        gfx_rrect(132, 62, 590, 356, 20, RGB(14, 20, 34), 245);
        gfx_rrect_outline(132, 62, 590, 356, 20, 3, RGB(58, 168, 245));
        gfx_text_c(&font_title, 427, 112, "TOWER DEFENSE", RGB(255, 220, 72));
        gfx_text_c(&font_small, 427, 142, "Choisissez une carte et defendez votre QG au stylet !", RGB(190, 215, 242));

        for (int i = 0; i < 3; i++) {
            int my = 166 + i * 54;
            int sel = (map_idx == i);
            gfx_rrect(192, my, 470, 44, 12, sel ? RGB(44, 108, 186) : RGB(28, 36, 56), 256);
            if (sel) gfx_rrect_outline(192, my, 470, 44, 12, 2, RGB(120, 215, 255));
            gfx_text_c(&font_body, 427, my + 29, MAPS[i].name, RGB(255, 255, 255));
        }

        gfx_rrect(210, 342, 240, 52, 12, RGB(46, 178, 96), 256);
        gfx_text_c(&font_label, 330, 376, "JOUER [A]", RGB(255, 255, 255));
        gfx_rrect(476, 342, 166, 52, 12, RGB(175, 52, 50), 256);
        gfx_text_c(&font_body, 559, 375, "QUITTER", RGB(255, 255, 255));
    }

    if (state == 2 || state == 3) {
        gfx_rrect(192, 122, 470, 234, 18, RGB(14, 20, 34), 245);
        px_t bc = (state == 3) ? RGB(80, 245, 138) : RGB(245, 76, 72);
        gfx_rrect_outline(192, 122, 470, 234, 18, 3, bc);
        gfx_text_c(&font_title, 427, 174, state == 3 ? "VICTOIRE (15 VAGUES) !" : "QG DETRUIT !", bc);
        snprintf(buf, sizeof buf, "Vague %d  -  Score : %d  (Rec : %d)", wave, score, best_score);
        gfx_text_c(&font_body, 427, 220, buf, RGB(255, 232, 120));

        gfx_rrect(226, 266, 190, 52, 12, RGB(46, 178, 96), 256);
        gfx_text_c(&font_body, 321, 299, state == 3 ? "CONTINUER [A]" : "REJOUER [A]", RGB(255, 255, 255));
        gfx_rrect(438, 266, 190, 52, 12, RGB(70, 84, 114), 256);
        gfx_text_c(&font_body, 533, 299, "MENU [B]", RGB(255, 255, 255));
    }

    gfx_present_all();
}

int main(void) {
    wup_screen();
    sfx_init();
    load_best();
    build_grid();

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        if (rumble_t > 0 && --rumble_t == 0) wup_rumble(0);

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        if (state == 0) {
            if (pr & WUP_UP)   { map_idx = (map_idx + 2) % 3; build_grid(); }
            if (pr & WUP_DOWN) { map_idx = (map_idx + 1) % 3; build_grid(); }
            if (pr & WUP_A)    start_game(map_idx);
            if (pr & WUP_B)    break;
            if (tapped) {
                for (int i = 0; i < 3; i++) {
                    int my = 166 + i * 54;
                    if (tx >= 192 && tx <= 662 && ty >= my && ty <= my + 44) { map_idx = i; build_grid(); }
                }
                if (tx >= 210 && tx <= 450 && ty >= 342 && ty <= 394) start_game(map_idx);
                if (tx >= 476 && tx <= 642 && ty >= 342 && ty <= 394) break;
            }
        } else if (state == 2 || state == 3) {
            if (pr & WUP_A) { if (state == 3) state = 1; else start_game(map_idx); }
            if (pr & WUP_B) state = 0;
            if (tapped) {
                if (tx >= 226 && tx <= 416 && ty >= 266 && ty <= 318) {
                    if (state == 3) state = 1; else start_game(map_idx);
                }
                if (tx >= 438 && tx <= 628 && ty >= 266 && ty <= 318) state = 0;
            }
        } else {
            /* Playing */
            if (pr & WUP_B) { sel_tower = -1; }
            if (pr & WUP_LEFT  && cur_c > 0) cur_c--;
            if (pr & WUP_RIGHT && cur_c < GW - 1) cur_c++;
            if (pr & WUP_UP    && cur_r > 0) cur_r--;
            if (pr & WUP_DOWN  && cur_r < GH - 1) cur_r++;
            if (pr & WUP_L) sel_build = (sel_build + 3) % 4;
            if (pr & WUP_R) sel_build = (sel_build + 1) % 4;
            if (pr & WUP_A) click_cell(cur_c, cur_r);
            if (pr & WUP_X) upgrade_selected();
            if (pr & WUP_Y) sell_selected();
            if (pr & WUP_PLUS) {
                if (!wave_active) launch_wave();
                else fast_mode = !fast_mode;
            }
            if (pr & WUP_MINUS) fast_mode = !fast_mode;

            if (tapped) {
                if (ty < 42) {
                    if (tx >= 700 && tx <= 762) fast_mode = !fast_mode;
                    else if (tx >= 770) state = 0;
                } else if (tx >= OX && tx < OX + GW * CS && ty >= OY && ty < OY + GH * CS) {
                    click_cell((tx - OX) / CS, (ty - OY) / CS);
                } else if (tx >= 696 && tx <= 844) {
                    for (int i = 0; i < 4; i++) {
                        int by = 74 + i * 54;
                        if (ty >= by && ty <= by + 46) {
                            sel_build = i; sel_tower = -1;
                            sfx_tone(480 + i * 70, 620 + i * 70, 22, 6000, 0);
                        }
                    }
                    if (ty >= 318 && ty <= 356) upgrade_selected();
                    else if (ty >= 362 && ty <= 398) sell_selected();
                    else if (ty >= 412 && ty <= 462) launch_wave();
                }
            }

            if (state == 1) {
                step_sim();
                if (fast_mode && state == 1) step_sim();
            }
        }

        t_was = td;
        render();
        wup_sleep(14);
    }

    wup_rumble(0);
    sfx_close();
    return 0;
}
