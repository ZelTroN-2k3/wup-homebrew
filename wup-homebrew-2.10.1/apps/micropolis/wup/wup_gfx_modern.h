#pragma once
#include <stdint.h>
#include "wup.h"

/* ---- Modern Palette, Day/Night Cycle & Weather Engine ---- */
void mp_gfx_init(void);
void mp_gfx_tick(uint32_t dt_ms, int in_game, int paused);
void mp_gfx_rebuild_palettes(void);

/* Current active phase/weather readouts for HUD pills */
int         mp_gfx_get_phase(void);       /* 0=Jour, 1=Crepuscule, 2=Nuit, 3=Aube */
const char *mp_gfx_time_label(void);
const char *mp_gfx_weather_label(void);
int         mp_gfx_night_factor(void);    /* 0 (day) .. 255 (full night) */

/* Active 16-color palettes (used by tiles, icons, sprites, minimap) */
extern px_t mp_pal_base[16];
extern px_t mp_pal_lit[16];
extern px_t mp_pal_ui_icon[16];

/* Dynamic viewport tile & sprite blitters */
void mp_blit_tile(px_t *fb, int dx, int dy, int tile_id, int lit, int zoom_mode,
                  int vx, int vy, int vw, int vh);
void mp_blit_icon_16(px_t *fb, int dx, int dy, int tile_id);
void mp_draw_sprites_modern(px_t *fb, int cam_px, int cam_py, int zoom_mode,
                            int shake_x, int shake_y, int vx, int vy, int vw, int vh);
void mp_draw_weather_fx(px_t *fb, int vx, int vy, int vw, int vh, uint32_t anim_frame);

/* Fast Bresenham line helper for graphs & weather */
void mp_draw_line(px_t *fb, int x0, int y0, int x1, int y1, px_t col,
                  int cx0, int cy0, int cx1, int cy1);

/* ---- 10-Step Delta Undo Engine ---- */
void mp_undo_clear(void);
void mp_undo_begin(void);
void mp_undo_record_box(int cx, int cy, int size, int offset);
void mp_undo_commit(void);
int  mp_undo_pop(void);
int  mp_undo_count(void);
