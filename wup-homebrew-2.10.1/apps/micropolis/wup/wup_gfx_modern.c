/* wup_gfx_modern.c: Modern HD palette, Day/Dusk/Night lighting with glowing city windows,
 * Scale2x smooth upscaling, dynamic weather FX & 10-step delta Undo engine for Micropolis v2.0 Pro. */
#include <string.h>
#include <stdlib.h>
#include "wup.h"
#include "sim.h"
#include "micropolis_assets.h"
#include "wup_micropolis.h"
#include "wup_gfx_modern.h"

/* ---- Modern HD 16-Color Remastered Palette (lush meadow, sapphire ocean, sleek asphalt) ---- */
static const px_t PAL_MODERN[16] = {
    RGB(142, 178, 108), /* 0: Terrain / Meadow (replaces 1989 muddy tan with lush soft grass) */
    RGB( 52,  60,  72), /* 1: Asphalt / Dark slate roofs */
    RGB( 18,  22,  32), /* 2: Deep outlines / shadows */
    RGB( 52, 136, 214), /* 3: Coastal water / commercial blue glass */
    RGB( 24,  78, 158), /* 4: Deep ocean / police accent */
    RGB(162, 128,  92), /* 5: Brick / warm earth / shoreline */
    RGB(126, 136, 152), /* 6: Mid concrete / architecture */
    RGB( 72, 198,  92), /* 7: Vibrant park / residential lawn */
    RGB( 34, 128,  62), /* 8: Deep forest canopy */
    RGB(244, 248, 252), /* 9: Crisp ivory / road markings / skyscrapers */
    RGB(232,  64,  64), /* 10: Coral crimson / fire / emergency */
    RGB(248, 214,  68), /* 11: Warm gold / industrial / streetlights */
    RGB(240, 136,  48), /* 12: Warm amber / terracotta / fire glow */
    RGB(198, 208, 222), /* 13: Light architectural silver */
    RGB(  0,   0,   0), /* 14: Unused */
    RGB(  0,   0,   0)  /* 15: Transparent */
};

px_t mp_pal_base[16];
px_t mp_pal_lit[16];
px_t mp_pal_ui_icon[16];

/* Day/Night & Weather simulation state */
static uint32_t day_ms = 24000u;     /* full cycle = 120,000 ms (2 min real-time) */
static int      cur_night = 0;       /* 0..255 night factor */
static int      cur_dusk = 0;        /* 0..255 golden sunset/dawn factor */
static int      cur_phase = 0;       /* 0=Jour, 1=Crep, 2=Nuit, 3=Aube */
static int      active_weather = 1;  /* 1=Soleil, 2=Nuages, 3=Pluie, 4=Orage */
static uint32_t weather_timer_ms = 0;
static int      lightning_flash = 0;
static uint32_t wx_rng = 0x9E3779B9u;
static int      last_mood = -1;

static uint32_t wx_rand(void) {
    wx_rng = wx_rng * 1664525u + 1013904223u;
    return wx_rng;
}

static px_t scale_rgb565(px_t c, int r_mul, int g_mul, int b_mul) {
    /* r_mul/g_mul/b_mul in 0..512 (256 = 1.0x) */
    int r = (((c >> 11) & 31) * r_mul) >> 8;
    int g = (((c >> 5)  & 63) * g_mul) >> 8;
    int b = ((c & 31)         * b_mul) >> 8;
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;
    return (px_t)((r << 11) | (g << 5) | b);
}

void mp_gfx_rebuild_palettes(void) {
    const px_t *src = mp_prefs.pal_modern ? PAL_MODERN : mp_pal565;

    for (int i = 0; i < 16; i++) {
        mp_pal_ui_icon[i] = src[i];
        px_t c = src[i];

        /* Rain/Storm overcast cooling */
        if (active_weather >= 3) {
            c = gfx_mix(c, RGB(46, 62, 86), (active_weather == 4) ? 58 : 34);
        }

        /* Golden dusk / dawn warmth */
        if (cur_dusk > 4) {
            px_t warm = scale_rgb565(c, 286, 224, 178);
            c = gfx_mix(c, warm, cur_dusk);
        }

        /* Deep moonlit night shading */
        px_t base_c = c;
        if (cur_night > 4) {
            px_t dark = scale_rgb565(c, 74, 96, 152);
            /* Keep fire / lava glowing red/orange even at night */
            if (i == 10 || i == 12) dark = gfx_mix(c, dark, 80);
            base_c = gfx_mix(c, dark, cur_night);
        }
        mp_pal_base[i] = base_c;

        /* Lit palette for powered zones/roads/buildings at Dusk/Night */
        px_t lit_c = base_c;
        if (cur_night > 24 || cur_dusk > 64) {
            int glow = (cur_night > cur_dusk) ? cur_night : (cur_dusk >> 1);
            if (i == 9)       lit_c = gfx_mix(base_c, RGB(255, 240, 175), glow); /* Warm lit windows */
            else if (i == 11) lit_c = gfx_mix(base_c, RGB(255, 224,  86), glow); /* Streetlamps & gold windows */
            else if (i == 12) lit_c = gfx_mix(base_c, RGB(255, 160,  64), glow); /* Warm amber neon */
            else if (i == 3)  lit_c = gfx_mix(base_c, RGB(120, 220, 255), (glow * 2) / 3); /* Cyan office glass */
            else if (i == 13) lit_c = gfx_mix(base_c, RGB(225, 212, 168), glow >> 1); /* Lit facades */
            else if (i == 10) lit_c = src[10]; /* Red beacons stay crisp */
        }
        mp_pal_lit[i] = lit_c;
    }
}

void mp_gfx_init(void) {
    day_ms = 24000u;
    active_weather = (mp_prefs.weather_mode == 0) ? 1 : mp_prefs.weather_mode;
    weather_timer_ms = 0;
    lightning_flash = 0;
    cur_night = 0;
    cur_dusk = 0;
    cur_phase = 0;
    mp_gfx_rebuild_palettes();
}

void mp_gfx_tick(uint32_t dt_ms, int in_game, int paused) {
    int prev_night = cur_night, prev_dusk = cur_dusk, prev_wx = active_weather;

    /* 1. Day/Night cycle */
    if (mp_prefs.time_mode == 0) {
        if (in_game && !paused) {
            day_ms = (day_ms + dt_ms) % 120000u; /* 2-minute full day/night cycle */
        }
        /* 0..55s: Day | 55..70s: Dusk | 70..105s: Night | 105..120s: Dawn */
        if (day_ms < 55000u) {
            cur_phase = 0; cur_dusk = 0; cur_night = 0;
        } else if (day_ms < 70000u) {
            cur_phase = 1;
            int t = (int)((day_ms - 55000u) * 255u / 15000u);
            cur_dusk  = (t < 128) ? (t * 2) : ((255 - t) * 2);
            cur_night = (t > 90)  ? ((t - 90) * 255) / 165 : 0;
        } else if (day_ms < 105000u) {
            cur_phase = 2; cur_dusk = 0; cur_night = 228;
        } else {
            cur_phase = 3;
            int t = (int)((day_ms - 105000u) * 255u / 15000u);
            cur_dusk  = (t < 128) ? (t * 2) : ((255 - t) * 2);
            cur_night = (t < 165) ? (((165 - t) * 228) / 165) : 0;
        }
    } else if (mp_prefs.time_mode == 1) {
        cur_phase = 0; cur_dusk = 0; cur_night = 0;
    } else if (mp_prefs.time_mode == 2) {
        cur_phase = 1; cur_dusk = 225; cur_night = 78;
    } else {
        cur_phase = 2; cur_dusk = 0; cur_night = 228;
    }

    /* Sync ambient soundtrack mood with time of day */
    int mood = (cur_night >= 140) ? 2 : (cur_dusk >= 80 ? 1 : 0);
    if (mood != last_mood) {
        last_mood = mood;
        mp_audio_set_mood(mood);
    }

    /* 2. Dynamic Weather */
    if (mp_prefs.weather_mode == 0) {
        if (in_game && !paused) {
            weather_timer_ms += dt_ms;
            if (weather_timer_ms >= 42000u) {
                weather_timer_ms = 0;
                uint32_t r = wx_rand() % 100u;
                if (r < 48u)      active_weather = 1; /* Soleil */
                else if (r < 74u) active_weather = 2; /* Nuages */
                else if (r < 91u) active_weather = 3; /* Pluie */
                else              active_weather = 4; /* Orage */
            }
        }
    } else {
        active_weather = mp_prefs.weather_mode;
    }

    /* Lightning trigger in Storm */
    if (lightning_flash > 0) lightning_flash--;
    if (in_game && active_weather == 4 && lightning_flash == 0 && (wx_rand() & 511u) == 0u) {
        lightning_flash = 6;
        if (UserSoundOn) mp_audio_play_thunder();
    }

    /* Rebuild 16-color LUT only when lighting changed significantly */
    if (abs(cur_night - prev_night) >= 4 || abs(cur_dusk - prev_dusk) >= 4 || active_weather != prev_wx) {
        mp_gfx_rebuild_palettes();
    }
}

int mp_gfx_get_phase(void)   { return cur_phase; }
int mp_gfx_night_factor(void){ return cur_night; }

const char *mp_gfx_time_label(void) {
    static const char *const L[4] = { "Jour", "Soir", "Nuit", "Aube" };
    return L[cur_phase & 3];
}

const char *mp_gfx_weather_label(void) {
    static const char *const W[5] = { "Auto", "Soleil", "Nuages", "Pluie", "Orage" };
    return (active_weather >= 1 && active_weather <= 4) ? W[active_weather] : "Soleil";
}

/* ---- Fast Tile Blitters (8px, 16px, 32px Pixel & 32px Scale2x Smooth) ---- */
static inline uint8_t tile_px4(const uint8_t *src, int x, int y) {
    uint8_t b = src[y * 8 + (x >> 1)];
    return (x & 1) ? (b & 15u) : (b >> 4);
}

void mp_blit_tile(px_t *fb, int dx, int dy, int tile_id, int lit, int zoom_mode,
                  int vx, int vy, int vw, int vh) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    const px_t *pal = lit ? mp_pal_lit : mp_pal_base;
    int vx1 = vx + vw, vy1 = vy + vh;

    if (zoom_mode == 1) {
        int y0 = (dy < vy) ? (vy - dy) : 0;
        int y1 = (dy + 16 > vy1) ? (vy1 - dy) : 16;
        int x0 = (dx < vx) ? (vx - dx) : 0;
        int x1 = (dx + 16 > vx1) ? (vx1 - dx) : 16;
        if (y0 >= y1 || x0 >= x1) return;
        for (int y = y0; y < y1; y++) {
            px_t *dp = fb + (dy + y) * GFX_W + dx;
            const uint8_t *sp = src + y * 8;
            if (x0 == 0 && x1 == 16) {
                for (int i = 0; i < 8; i++) {
                    uint8_t b = sp[i];
                    dp[2 * i]     = pal[b >> 4];
                    dp[2 * i + 1] = pal[b & 15u];
                }
            } else {
                for (int x = x0; x < x1; x++) {
                    uint8_t b = sp[x >> 1];
                    dp[x] = pal[(x & 1) ? (b & 15u) : (b >> 4)];
                }
            }
        }
    } else if (zoom_mode == 0) {
        int y0 = (dy < vy) ? (vy - dy) : 0;
        int y1 = (dy + 8 > vy1) ? (vy1 - dy) : 8;
        int x0 = (dx < vx) ? (vx - dx) : 0;
        int x1 = (dx + 8 > vx1) ? (vx1 - dx) : 8;
        if (y0 >= y1 || x0 >= x1) return;
        for (int y = y0; y < y1; y++) {
            px_t *dp = fb + (dy + y) * GFX_W + dx;
            const uint8_t *sp = src + (y * 2) * 8;
            for (int x = x0; x < x1; x++) {
                dp[x] = pal[sp[x] >> 4];
            }
        }
    } else if (!mp_prefs.smooth_2x) {
        /* 2x crisp pixel doubling */
        for (int sy = 0; sy < 16; sy++) {
            int py0 = dy + sy * 2, py1 = py0 + 1;
            if (py1 < vy || py0 >= vy1) continue;
            const uint8_t *sp = src + sy * 8;
            px_t *r0 = (py0 >= vy && py0 < vy1) ? (fb + py0 * GFX_W) : NULL;
            px_t *r1 = (py1 >= vy && py1 < vy1) ? (fb + py1 * GFX_W) : NULL;
            for (int sx = 0; sx < 16; sx++) {
                int px0 = dx + sx * 2;
                uint8_t b = sp[sx >> 1];
                px_t col = pal[(sx & 1) ? (b & 15u) : (b >> 4)];
                if (px0 >= vx && px0 < vx1) {
                    if (r0) r0[px0] = col;
                    if (r1) r1[px0] = col;
                }
                if (px0 + 1 >= vx && px0 + 1 < vx1) {
                    if (r0) r0[px0 + 1] = col;
                    if (r1) r1[px0 + 1] = col;
                }
            }
        }
    } else {
        /* 2x EPX / Scale2x smooth edge-preserving upscaler (pure integer, super crisp diagonals!) */
        for (int sy = 0; sy < 16; sy++) {
            int py0 = dy + sy * 2, py1 = py0 + 1;
            if (py1 < vy || py0 >= vy1) continue;
            px_t *r0 = (py0 >= vy && py0 < vy1) ? (fb + py0 * GFX_W) : NULL;
            px_t *r1 = (py1 >= vy && py1 < vy1) ? (fb + py1 * GFX_W) : NULL;
            int ym = (sy > 0) ? (sy - 1) : 0;
            int yp = (sy < 15) ? (sy + 1) : 15;
            for (int sx = 0; sx < 16; sx++) {
                int px0 = dx + sx * 2;
                if (px0 + 1 < vx || px0 >= vx1) continue;
                int xm = (sx > 0) ? (sx - 1) : 0;
                int xp = (sx < 15) ? (sx + 1) : 15;
                uint8_t E = tile_px4(src, sx, sy);
                uint8_t B = tile_px4(src, sx, ym);
                uint8_t D = tile_px4(src, xm, sy);
                uint8_t F = tile_px4(src, xp, sy);
                uint8_t H = tile_px4(src, sx, yp);
                uint8_t e0 = E, e1 = E, e2 = E, e3 = E;
                if (B != H && D != F) {
                    if (D == B) e0 = D;
                    if (B == F) e1 = F;
                    if (D == H) e2 = D;
                    if (H == F) e3 = F;
                }
                if (px0 >= vx && px0 < vx1) {
                    if (r0) r0[px0] = pal[e0];
                    if (r1) r1[px0] = pal[e2];
                }
                if (px0 + 1 >= vx && px0 + 1 < vx1) {
                    if (r0) r0[px0 + 1] = pal[e1];
                    if (r1) r1[px0 + 1] = pal[e3];
                }
            }
        }
    }
}

void mp_blit_icon_16(px_t *fb, int dx, int dy, int tile_id) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    for (int y = 0; y < 16; y++) {
        px_t *dp = fb + (dy + y) * GFX_W + dx;
        const uint8_t *sp = src + y * 8;
        for (int i = 0; i < 8; i++) {
            uint8_t b = sp[i];
            dp[2 * i]     = mp_pal_ui_icon[b >> 4];
            dp[2 * i + 1] = mp_pal_ui_icon[b & 15u];
        }
    }
}

static const mp_sprite_t *find_sprite_frame(int type, int frame_idx) {
    for (int i = 0; i < MP_NUM_SPRITES; i++) {
        if (mp_sprites[i].type == type && mp_sprites[i].frame == frame_idx)
            return &mp_sprites[i];
    }
    return NULL;
}

void mp_draw_sprites_modern(px_t *fb, int cam_px, int cam_py, int zoom_mode,
                            int shake_x, int shake_y, int vx, int vy, int vw, int vh) {
    int tsz = (zoom_mode == 0) ? 8 : ((zoom_mode == 1) ? 16 : 32);
    int vx1 = vx + vw, vy1 = vy + vh;
    const px_t *pal = mp_pal_lit; /* vehicles & disasters keep bright lights at night */

    for (SimSprite *sp = sim->sprite; sp != NULL; sp = sp->next) {
        if (sp->frame <= 0) continue;
        const mp_sprite_t *ms = find_sprite_frame(sp->type, sp->frame - 1);
        if (!ms) continue;
        int wx = sp->x + sp->x_offset;
        int wy = sp->y + sp->y_offset;
        int sx = vx + ((wx - cam_px) * tsz) / 16 + shake_x;
        int sy = vy + ((wy - cam_py) * tsz) / 16 + shake_y;
        int sw = ms->w, sh = ms->h;
        int row_bytes = (sw + 1) >> 1;
        const uint8_t *pix = mp_sprite_pix + ms->off;

        if (zoom_mode == 1) {
            for (int y = 0; y < sh; y++) {
                int py = sy + y;
                if (py < vy || py >= vy1) continue;
                const uint8_t *sr = pix + y * row_bytes;
                px_t *dr = fb + py * GFX_W;
                for (int x = 0; x < sw; x++) {
                    int px = sx + x;
                    if (px < vx || px >= vx1) continue;
                    uint8_t b = sr[x >> 1];
                    uint8_t ci = (x & 1) ? (b & 15u) : (b >> 4);
                    if (ci != 15u) dr[px] = pal[ci];
                }
            }
        } else if (zoom_mode == 0) {
            for (int y = 0; y < sh; y += 2) {
                int py = sy + (y >> 1);
                if (py < vy || py >= vy1) continue;
                const uint8_t *sr = pix + y * row_bytes;
                px_t *dr = fb + py * GFX_W;
                for (int x = 0; x < sw; x += 2) {
                    int px = sx + (x >> 1);
                    if (px < vx || px >= vx1) continue;
                    uint8_t ci = sr[x >> 1] >> 4;
                    if (ci != 15u) dr[px] = pal[ci];
                }
            }
        } else {
            for (int y = 0; y < sh; y++) {
                int py0 = sy + y * 2;
                const uint8_t *sr = pix + y * row_bytes;
                for (int x = 0; x < sw; x++) {
                    uint8_t b = sr[x >> 1];
                    uint8_t ci = (x & 1) ? (b & 15u) : (b >> 4);
                    if (ci == 15u) continue;
                    px_t col = pal[ci];
                    int px0 = sx + x * 2;
                    for (int dy = 0; dy < 2; dy++) {
                        int py = py0 + dy;
                        if (py < vy || py >= vy1) continue;
                        if (px0 >= vx && px0 < vx1) fb[py * GFX_W + px0] = col;
                        if (px0 + 1 >= vx && px0 + 1 < vx1) fb[py * GFX_W + px0 + 1] = col;
                    }
                }
            }
        }
    }
}

void mp_draw_line(px_t *fb, int x0, int y0, int x1, int y1, px_t col,
                  int cx0, int cy0, int cx1, int cy1) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (x0 >= cx0 && x0 < cx1 && y0 >= cy0 && y0 < cy1) {
            fb[y0 * GFX_W + x0] = col;
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* ---- Dynamic Weather Overlay (Drifting Clouds, Rain, Storm Lightning) ---- */
void mp_draw_weather_fx(px_t *fb, int vx, int vy, int vw, int vh, uint32_t anim_frame) {
    if (active_weather <= 1) return;

    /* Soft drifting cloud shadows (Nuages / Pluie / Orage) */
    if (active_weather >= 2) {
        int nclouds = (active_weather == 2) ? 3 : 4;
        px_t ccol = (cur_night > 120) ? RGB(8, 12, 24) : RGB(22, 32, 48);
        int calpha = (active_weather == 2) ? 28 : 42;
        for (int i = 0; i < nclouds; i++) {
            int cw = 150 + (i * 47) % 110;
            int ch = 46 + (i * 29) % 36;
            int cx = vx + (int)((anim_frame * (1u + (i & 1u)) + i * 240u) % (uint32_t)(vw + cw)) - cw;
            int cy = vy + 28 + (i * 97) % (vh - ch - 20);
            int rx0 = (cx < vx) ? vx : cx;
            int rx1 = (cx + cw > vx + vw) ? (vx + vw) : (cx + cw);
            if (rx1 > rx0) gfx_fill_a(rx0, cy, rx1 - rx0, ch, ccol, calpha);
        }
    }

    /* Angled translucent rain streaks (Pluie / Orage) */
    if (active_weather >= 3) {
        int ndrops = (active_weather == 4) ? 105 : 64;
        int vx1 = vx + vw, vy1 = vy + vh;
        px_t rcol = (cur_night > 100) ? RGB(130, 175, 225) : RGB(185, 220, 250);
        int len = (active_weather == 4) ? 14 : 10;
        for (int i = 0; i < ndrops; i++) {
            uint32_t h = (uint32_t)(i * 2654435761u);
            int rx = vx + (int)(((h & 0xFFFFu) + anim_frame * 5u) % (uint32_t)vw);
            int ry = vy + (int)((((h >> 16) & 0xFFFFu) + anim_frame * 14u) % (uint32_t)vh);
            mp_draw_line(fb, rx, ry, rx - (len >> 2), ry + len, rcol, vx, vy, vx1, vy1);
        }
    }

    /* Brief atmospheric lightning flash in Storm */
    if (lightning_flash > 0) {
        int a = (lightning_flash >= 4) ? 110 : (lightning_flash * 22);
        gfx_fill_a(vx, vy, vw, vh, RGB(230, 244, 255), a);
    }
}

/* ---- 10-Step Delta Undo Engine (~5 KB RAM total) ---- */
#define UNDO_MAX_STEPS 10
#define UNDO_MAX_TILES 96

typedef struct {
    uint8_t  x, y;
    short    old_val;
} undo_tile_t;

typedef struct {
    int         used;
    QUAD        old_funds;
    int         n_tiles;
    undo_tile_t tiles[UNDO_MAX_TILES];
} undo_step_t;

static undo_step_t undo_ring[UNDO_MAX_STEPS];
static int         undo_head = 0;
static int         undo_cnt  = 0;
static undo_step_t undo_cur;
static int         undo_recording = 0;

void mp_undo_clear(void) {
    memset(undo_ring, 0, sizeof undo_ring);
    undo_head = 0;
    undo_cnt  = 0;
    undo_recording = 0;
}

void mp_undo_begin(void) {
    undo_cur.used      = 1;
    undo_cur.old_funds = TotalFunds;
    undo_cur.n_tiles   = 0;
    undo_recording     = 1;
}

static void undo_add_tile(int tx, int ty) {
    if (!undo_recording || tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return;
    for (int i = 0; i < undo_cur.n_tiles; i++) {
        if (undo_cur.tiles[i].x == (uint8_t)tx && undo_cur.tiles[i].y == (uint8_t)ty) return;
    }
    if (undo_cur.n_tiles >= UNDO_MAX_TILES) return;
    undo_cur.tiles[undo_cur.n_tiles].x       = (uint8_t)tx;
    undo_cur.tiles[undo_cur.n_tiles].y       = (uint8_t)ty;
    undo_cur.tiles[undo_cur.n_tiles].old_val = Map[tx][ty];
    undo_cur.n_tiles++;
}

void mp_undo_record_box(int cx, int cy, int size, int offset) {
    if (!undo_recording) return;
    /* Include 1-tile border so auto-connecting road/wire/rail neighbors also restore cleanly */
    int x0 = cx - offset - 1;
    int y0 = cy - offset - 1;
    int x1 = cx - offset + size;
    int y1 = cy - offset + size;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            undo_add_tile(x, y);
        }
    }
}

void mp_undo_commit(void) {
    if (!undo_recording) return;
    undo_recording = 0;
    /* Keep only tiles that actually changed */
    int kept = 0;
    for (int i = 0; i < undo_cur.n_tiles; i++) {
        int tx = undo_cur.tiles[i].x, ty = undo_cur.tiles[i].y;
        if (Map[tx][ty] != undo_cur.tiles[i].old_val) {
            undo_cur.tiles[kept++] = undo_cur.tiles[i];
        }
    }
    undo_cur.n_tiles = kept;
    if (kept == 0 && TotalFunds == undo_cur.old_funds) return;

    undo_ring[undo_head] = undo_cur;
    undo_head = (undo_head + 1) % UNDO_MAX_STEPS;
    if (undo_cnt < UNDO_MAX_STEPS) undo_cnt++;
}

int mp_undo_pop(void) {
    if (undo_cnt <= 0) return 0;
    undo_head = (undo_head + UNDO_MAX_STEPS - 1) % UNDO_MAX_STEPS;
    undo_cnt--;
    const undo_step_t *st = &undo_ring[undo_head];
    for (int i = 0; i < st->n_tiles; i++) {
        Map[st->tiles[i].x][st->tiles[i].y] = st->tiles[i].old_val;
    }
    SetFunds((int)st->old_funds);
    NewMap = 1;
    snprintf(mp_ticker_msg, sizeof mp_ticker_msg,
             "Action annulee (%d tuile%s restauree%s, reste %d Undo).",
             st->n_tiles, st->n_tiles > 1 ? "s" : "", st->n_tiles > 1 ? "s" : "", undo_cnt);
    mp_audio_play_chime(0);
    return 1;
}

int mp_undo_count(void) { return undo_cnt; }
