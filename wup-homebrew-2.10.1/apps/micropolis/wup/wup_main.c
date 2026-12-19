/* wup_main.c: Native Wii U GamePad Stylus Touchscreen + GamePad UI for Micropolis (SimCity Classic).
 *
 * Screen layout (854 x 480 RGB565):
 *   - Top Status Bar   : x=0..853,   y=0..33   (City name, Date, Funds, Pop, Speed || > >> >>>)
 *   - Left Tool Dock   : x=0..125,   y=34..455 (2 x 9 large stylus tool buttons w/ icon + label + cost)
 *   - Main City Canvas : x=126..721, y=34..455 (596 x 422 live map, 3 zoom levels: 0.5x / 1x / 2x,
 *                                               animated tiles, moving vehicles/disasters, footprint preview)
 *   - Right Sidebar    : x=722..853, y=34..455 (120x100 tactile minimap, 8 overlay pills, R/C/I demand meter,
 *                                               Budget / Catastrophes / Sauver / Menu tactile buttons)
 *   - Bottom Ticker    : x=0..853,   y=456..479 (French advisor messages & live Query inspection bar)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "sim.h"
#include "micropolis_assets.h"
#include "wup_micropolis.h"

WUP_APP("Micropolis");

/* ---------------- Layout Constants ---------------- */
#define TOP_H     34
#define BOT_Y     456
#define BOT_H     24
#define LEFT_W    126
#define RIGHT_X   722
#define RIGHT_W   (GFX_W - RIGHT_X)
#define VIEW_X    LEFT_W
#define VIEW_Y    TOP_H
#define VIEW_W    (RIGHT_X - LEFT_W)  /* 596 */
#define VIEW_H    (BOT_Y - TOP_H)     /* 422 */

#define MMAP_X    728
#define MMAP_Y    40
#define MMAP_W    WORLD_X             /* 120 */
#define MMAP_H    WORLD_Y             /* 100 */

/* ---------------- Crisp 5x7 Pixel Mini Font (ASCII 32..126) ---------------- */
static const uint8_t font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10},
    {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00},
    {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E},
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04},
    {0x40,0x40,0x40,0x40,0x40}, {0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78},
    {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F},
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x0C,0x52,0x52,0x52,0x3E},
    {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00},
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78},
    {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08},
    {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C},
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, {0x0C,0x50,0x50,0x50,0x3C},
    {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, {0x00,0x00,0x7F,0x00,0x00},
    {0x00,0x41,0x36,0x08,0x00}, {0x08,0x04,0x08,0x10,0x08}
};

static void draw_mini_str(int x, int y, const char *s, px_t col) {
    px_t *fb = gfx_fb();
    for (; *s; s++, x += 6) {
        unsigned char c = (unsigned char)*s;
        if (c < 32 || c > 126) c = ' ';
        const uint8_t *g = font5x7[c - 32];
        for (int cx = 0; cx < 5; cx++) {
            int px = x + cx;
            if (px < 0 || px >= GFX_W) continue;
            uint8_t colbits = g[cx];
            for (int cy = 0; cy < 7; cy++) {
                if (colbits & (1u << cy)) {
                    int py = y + cy;
                    if (py >= 0 && py < GFX_H) fb[py * GFX_W + px] = col;
                }
            }
        }
    }
}

static void draw_mini_str_c(int cx, int y, const char *s, px_t col) {
    int w = (int)strlen(s) * 6;
    draw_mini_str(cx - w / 2, y, s, col);
}

static void draw_rect_outline(int x, int y, int w, int h, px_t c) {
    gfx_fill(x, y, w, 1, c);
    gfx_fill(x, y + h - 1, w, 1, c);
    gfx_fill(x, y, 1, h, c);
    gfx_fill(x + w - 1, y, 1, h, c);
}

/* ---------------- Tools Definition (18 tactile buttons in 2x9 grid) ---------------- */
enum {
    UITOOL_PAN = 0,
    UITOOL_QUERY,
    UITOOL_DOZE,
    UITOOL_ROAD,
    UITOOL_RAIL,
    UITOOL_WIRE,
    UITOOL_PARK,
    UITOOL_RES,
    UITOOL_COM,
    UITOOL_IND,
    UITOOL_POLICE,
    UITOOL_FIRE,
    UITOOL_COAL,
    UITOOL_NUC,
    UITOOL_STADIUM,
    UITOOL_PORT,
    UITOOL_AIRPORT,
    UITOOL_ZOOM,
    UITOOL_COUNT
};

typedef struct {
    const char *label;
    const char *cost_str;
    int         sim_state;   /* -1 for Pan, -2 for Zoom */
    int         size;        /* footprint in tiles (1, 3, 4, 6) */
    int         offset;      /* footprint offset from click tile */
    uint16_t    icon_tile;   /* representative Micropolis tile ID */
    px_t        accent;
} ui_tool_t;

static const ui_tool_t UI_TOOLS[UITOOL_COUNT] = {
    { "Main",   "Depl.", -1,              1, 0, DIRT,          RGB(140,200,255) },
    { "Info ?", "Gratis",queryState,      1, 0, FOUNTAIN,      RGB(100,220,255) },
    { "Raser",  "$1",    dozeState,       1, 0, RUBBLE,        RGB(240,145,60)  },
    { "Route",  "$10",   roadState,       1, 0, ROADS,         RGB(190,190,200) },
    { "Rail",   "$20",   rrState,         1, 0, HRAIL,         RGB(185,150,110) },
    { "Ligne",  "$5",    wireState,       1, 0, HPOWER,        RGB(255,220,70)  },
    { "Parc",   "$10",   parkState,       1, 0, WOODS,         RGB(90,210,95)   },
    { "Resid.", "$100",  residentialState,3, 1, FREEZ,         RGB(70,225,90)   },
    { "Comm.",  "$100",  commercialState, 3, 1, COMCLR,        RGB(70,145,255)  },
    { "Indus.", "$100",  industrialState, 3, 1, INDCLR,        RGB(245,215,65)  },
    { "Police", "$500",  policeState,     3, 1, POLICESTATION, RGB(80,150,255)  },
    { "Pomp.",  "$500",  fireState,       3, 1, FIRESTATION,   RGB(245,85,75)   },
    { "Charb.", "$3k",   powerState,      4, 1, POWERPLANT,    RGB(210,160,90)  },
    { "Nucl.",  "$5k",   nuclearState,    4, 1, NUCLEAR,       RGB(190,255,95)  },
    { "Stade",  "$5k",   stadiumState,    4, 1, STADIUM,       RGB(120,235,170) },
    { "Port",   "$3k",   seaportState,    4, 1, PORT,          RGB(90,190,245)  },
    { "Aerop.", "$10k",  airportState,    6, 1, AIRPORT,       RGB(205,210,230) },
    { "Zoom",   "1x",    -2,              1, 0, RADAR,         RGB(190,150,255) },
};

/* ---------------- Overlays (8 modes) ---------------- */
enum {
    OV_NONE = 0, OV_POWER, OV_TRAFFIC, OV_POLLUTION,
    OV_CRIME, OV_LANDVAL, OV_POLICE, OV_FIRE,
    OV_COUNT
};
static const char *const OV_LABELS[OV_COUNT] = {
    "Ville", "Energ.", "Trafic", "Pollut",
    "Crime", "Valeur", "Police", "Pomp."
};

/* ---------------- App & Modal State ---------------- */
enum {
    MODAL_TITLE = 0,
    MODAL_NONE,
    MODAL_MENU,
    MODAL_SCENARIOS,
    MODAL_BUDGET,
    MODAL_DISASTERS,
    MODAL_SAVELOAD
};

static int modal = MODAL_TITLE;
static int title_diff = 0; /* 0 Easy ($20k), 1 Medium ($10k), 2 Hard ($5k) */
static int cur_tool = UITOOL_RES;
static int cur_overlay = OV_NONE;
static int zoom_mode = 1; /* 0 = 0.5x (8px), 1 = 1x (16px), 2 = 2x (32px) */
static int cam_px = 42 * 16; /* camera top-left in world pixels (0..1920, 0..1600) */
static int cam_py = 36 * 16;
static int cur_tx = 60, cur_ty = 50; /* keyboard/stick cursor tile */
static int show_cursor = 0;

/* Touch tracking */
static int touch_down = 0;
static int touch_mode = 0; /* 0=none, 1=pan_map, 2=draw_tool, 3=drag_minimap */
static int drag_start_tx = 0, drag_start_ty = 0;
static int drag_start_cam_x = 0, drag_start_cam_y = 0;
static int last_draw_tx = -1, last_draw_ty = -1;
static int hover_tx = -1, hover_ty = -1;

/* Simulation timing */
static uint32_t anim_frame = 0;
static uint32_t sim_accum_ms = 0;
static int quit_requested = 0;

static int tile_px_size(void) {
    return (zoom_mode == 0) ? 8 : ((zoom_mode == 1) ? 16 : 32);
}

static void clamp_camera(void) {
    int tsz = tile_px_size();
    int vis_w_wpix = (VIEW_W * 16) / tsz;
    int vis_h_wpix = (VIEW_H * 16) / tsz;
    int max_x = EDITOR_W - vis_w_wpix;
    int max_y = EDITOR_H - vis_h_wpix;
    if (max_x < 0) max_x = 0;
    if (max_y < 0) max_y = 0;
    if (cam_px < 0) cam_px = 0;
    if (cam_py < 0) cam_py = 0;
    if (cam_px > max_x) cam_px = max_x;
    if (cam_py > max_y) cam_py = max_y;
}

static void center_camera_on_tile(int tx, int ty) {
    int tsz = tile_px_size();
    int vis_w_wpix = (VIEW_W * 16) / tsz;
    int vis_h_wpix = (VIEW_H * 16) / tsz;
    cam_px = tx * 16 + 8 - vis_w_wpix / 2;
    cam_py = ty * 16 + 8 - vis_h_wpix / 2;
    clamp_camera();
}

static void cycle_zoom(void) {
    int tsz = tile_px_size();
    int cx = cam_px + ((VIEW_W * 16) / tsz) / 2;
    int cy = cam_py + ((VIEW_H * 16) / tsz) / 2;
    zoom_mode = (zoom_mode + 1) % 3;
    tsz = tile_px_size();
    cam_px = cx - ((VIEW_W * 16) / tsz) / 2;
    cam_py = cy - ((VIEW_H * 16) / tsz) / 2;
    clamp_camera();
}

static int screen_to_tile(int sx, int sy, int *otx, int *oty) {
    if (sx < VIEW_X || sx >= VIEW_X + VIEW_W || sy < VIEW_Y || sy >= VIEW_Y + VIEW_H)
        return 0;
    int tsz = tile_px_size();
    int wx = cam_px + ((sx - VIEW_X) * 16) / tsz;
    int wy = cam_py + ((sy - VIEW_Y) * 16) / tsz;
    int tx = wx >> 4;
    int ty = wy >> 4;
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return 0;
    *otx = tx;
    *oty = ty;
    return 1;
}

/* ---------------- Tile & Sprite Fast RGB565 Renderers ---------------- */
static void blit_tile_16(px_t *fb, int dx, int dy, int tile_id) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    int y0 = (dy < VIEW_Y) ? (VIEW_Y - dy) : 0;
    int y1 = (dy + 16 > VIEW_Y + VIEW_H) ? (VIEW_Y + VIEW_H - dy) : 16;
    int x0 = (dx < VIEW_X) ? (VIEW_X - dx) : 0;
    int x1 = (dx + 16 > VIEW_X + VIEW_W) ? (VIEW_X + VIEW_W - dx) : 16;
    if (y0 >= y1 || x0 >= x1) return;

    for (int y = y0; y < y1; y++) {
        px_t *dp = fb + (dy + y) * GFX_W + dx;
        const uint8_t *sp = src + y * 8;
        if (x0 == 0 && x1 == 16) {
            for (int i = 0; i < 8; i++) {
                uint8_t b = sp[i];
                dp[2 * i]     = mp_pal565[b >> 4];
                dp[2 * i + 1] = mp_pal565[b & 15];
            }
        } else {
            for (int x = x0; x < x1; x++) {
                uint8_t b = sp[x >> 1];
                dp[x] = mp_pal565[(x & 1) ? (b & 15) : (b >> 4)];
            }
        }
    }
}

static void blit_tile_8(px_t *fb, int dx, int dy, int tile_id) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    int y0 = (dy < VIEW_Y) ? (VIEW_Y - dy) : 0;
    int y1 = (dy + 8 > VIEW_Y + VIEW_H) ? (VIEW_Y + VIEW_H - dy) : 8;
    int x0 = (dx < VIEW_X) ? (VIEW_X - dx) : 0;
    int x1 = (dx + 8 > VIEW_X + VIEW_W) ? (VIEW_X + VIEW_W - dx) : 8;
    if (y0 >= y1 || x0 >= x1) return;

    for (int y = y0; y < y1; y++) {
        px_t *dp = fb + (dy + y) * GFX_W + dx;
        const uint8_t *sp = src + (y * 2) * 8;
        for (int x = x0; x < x1; x++) {
            dp[x] = mp_pal565[sp[x] >> 4];
        }
    }
}

static void blit_tile_32(px_t *fb, int dx, int dy, int tile_id) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    for (int sy = 0; sy < 16; sy++) {
        int py0 = dy + sy * 2;
        int py1 = py0 + 1;
        if (py1 < VIEW_Y || py0 >= VIEW_Y + VIEW_H) continue;
        const uint8_t *sp = src + sy * 8;
        px_t *r0 = (py0 >= VIEW_Y && py0 < VIEW_Y + VIEW_H) ? (fb + py0 * GFX_W) : NULL;
        px_t *r1 = (py1 >= VIEW_Y && py1 < VIEW_Y + VIEW_H) ? (fb + py1 * GFX_W) : NULL;
        for (int sx = 0; sx < 16; sx++) {
            int px0 = dx + sx * 2;
            uint8_t b = sp[sx >> 1];
            px_t col = mp_pal565[(sx & 1) ? (b & 15) : (b >> 4)];
            if (px0 >= VIEW_X && px0 < VIEW_X + VIEW_W) {
                if (r0) r0[px0] = col;
                if (r1) r1[px0] = col;
            }
            if (px0 + 1 >= VIEW_X && px0 + 1 < VIEW_X + VIEW_W) {
                if (r0) r0[px0 + 1] = col;
                if (r1) r1[px0 + 1] = col;
            }
        }
    }
}

static void blit_icon_tile_16(px_t *fb, int dx, int dy, int tile_id) {
    if (tile_id < 0 || tile_id >= MP_NUM_TILES) tile_id = 0;
    const uint8_t *src = mp_tiles_4bpp[tile_id];
    for (int y = 0; y < 16; y++) {
        px_t *dp = fb + (dy + y) * GFX_W + dx;
        const uint8_t *sp = src + y * 8;
        for (int i = 0; i < 8; i++) {
            uint8_t b = sp[i];
            dp[2 * i]     = mp_pal565[b >> 4];
            dp[2 * i + 1] = mp_pal565[b & 15];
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

static void draw_all_sprites(px_t *fb, int shake_x, int shake_y) {
    int tsz = tile_px_size();
    for (SimSprite *sp = sim->sprite; sp != NULL; sp = sp->next) {
        if (sp->frame <= 0) continue;
        const mp_sprite_t *ms = find_sprite_frame(sp->type, sp->frame - 1);
        if (!ms) continue;
        int wx = sp->x + sp->x_offset;
        int wy = sp->y + sp->y_offset;
        int sx = VIEW_X + ((wx - cam_px) * tsz) / 16 + shake_x;
        int sy = VIEW_Y + ((wy - cam_py) * tsz) / 16 + shake_y;
        int sw = ms->w, sh = ms->h;
        int row_bytes = (sw + 1) >> 1;
        const uint8_t *pix = mp_sprite_pix + ms->off;

        if (zoom_mode == 1) {
            for (int y = 0; y < sh; y++) {
                int py = sy + y;
                if (py < VIEW_Y || py >= VIEW_Y + VIEW_H) continue;
                const uint8_t *sr = pix + y * row_bytes;
                px_t *dr = fb + py * GFX_W;
                for (int x = 0; x < sw; x++) {
                    int px = sx + x;
                    if (px < VIEW_X || px >= VIEW_X + VIEW_W) continue;
                    uint8_t b = sr[x >> 1];
                    uint8_t ci = (x & 1) ? (b & 15) : (b >> 4);
                    if (ci != 15) dr[px] = mp_pal565[ci];
                }
            }
        } else if (zoom_mode == 0) {
            for (int y = 0; y < sh; y += 2) {
                int py = sy + (y >> 1);
                if (py < VIEW_Y || py >= VIEW_Y + VIEW_H) continue;
                const uint8_t *sr = pix + y * row_bytes;
                px_t *dr = fb + py * GFX_W;
                for (int x = 0; x < sw; x += 2) {
                    int px = sx + (x >> 1);
                    if (px < VIEW_X || px >= VIEW_X + VIEW_W) continue;
                    uint8_t ci = sr[x >> 1] >> 4;
                    if (ci != 15) dr[px] = mp_pal565[ci];
                }
            }
        } else {
            for (int y = 0; y < sh; y++) {
                int py0 = sy + y * 2;
                const uint8_t *sr = pix + y * row_bytes;
                for (int x = 0; x < sw; x++) {
                    uint8_t b = sr[x >> 1];
                    uint8_t ci = (x & 1) ? (b & 15) : (b >> 4);
                    if (ci == 15) continue;
                    px_t col = mp_pal565[ci];
                    int px0 = sx + x * 2;
                    for (int dy = 0; dy < 2; dy++) {
                        int py = py0 + dy;
                        if (py < VIEW_Y || py >= VIEW_Y + VIEW_H) continue;
                        if (px0 >= VIEW_X && px0 < VIEW_X + VIEW_W) fb[py * GFX_W + px0] = col;
                        if (px0 + 1 >= VIEW_X && px0 + 1 < VIEW_X + VIEW_W) fb[py * GFX_W + px0 + 1] = col;
                    }
                }
            }
        }
    }
}

/* ---------------- Overlay Heatmap Color Helper ---------------- */
static px_t heat_color(int v, int maxv) {
    if (v <= 0) return 0;
    if (v > maxv) v = maxv;
    int t = (v * 255) / maxv;
    if (t < 85)  return RGB(0, 170 + t, 60);
    if (t < 170) return RGB(240, 230 - (t - 85), 30);
    return RGB(255, 70 - ((t - 170) * 60) / 85, 25);
}

static int get_overlay_tint(int tx, int ty, px_t *out_col) {
    int hx = tx >> 1, hy = ty >> 1;
    int sx = tx >> 3, sy = ty >> 3;
    unsigned short cell = (unsigned short)Map[tx][ty];
    switch (cur_overlay) {
    case OV_POWER:
        if (cell & CONDBIT) {
            *out_col = (cell & PWRBIT) ? RGB(255, 220, 40) : RGB(240, 50, 50);
            return 1;
        }
        return 0;
    case OV_TRAFFIC:
        if (TrfDensity[hx][hy] > 10) { *out_col = heat_color(TrfDensity[hx][hy], 220); return 1; }
        return 0;
    case OV_POLLUTION:
        if (PollutionMem[hx][hy] > 10) { *out_col = heat_color(PollutionMem[hx][hy], 200); return 1; }
        return 0;
    case OV_CRIME:
        if (CrimeMem[hx][hy] > 15) { *out_col = heat_color(CrimeMem[hx][hy], 220); return 1; }
        return 0;
    case OV_LANDVAL:
        if (LandValueMem[hx][hy] > 10) {
            int lv = LandValueMem[hx][hy];
            *out_col = (lv > 150) ? RGB(60, 255, 130) : ((lv > 75) ? RGB(80, 190, 255) : RGB(150, 130, 90));
            return 1;
        }
        return 0;
    case OV_POLICE:
        if (PoliceMapEffect[sx][sy] > 8) { *out_col = RGB(60, 145, 255); return 1; }
        return 0;
    case OV_FIRE:
        if (FireRate[sx][sy] > 8) { *out_col = RGB(255, 100, 55); return 1; }
        return 0;
    default:
        return 0;
    }
}

/* ---------------- Animate Map Tiles (authentic aniTile[]) ---------------- */
static void animate_map_tiles(void) {
    if (!DoAnimation || sim_paused) return;
    for (int x = 0; x < WORLD_X; x++) {
        short *col = Map[x];
        for (int y = 0; y < WORLD_Y; y++) {
            unsigned short c = (unsigned short)col[y];
            if (c & ANIMBIT) {
                col[y] = (short)((c & ALLBITS) | (aniTile[c & LOMASK] & LOMASK));
            }
        }
    }
}

/* ---------------- Main City Map Rendering ---------------- */
static void draw_city_viewport(px_t *fb) {
    int shake_x = 0, shake_y = 0;
    if (mp_shake_frames > 0) {
        shake_x = ((anim_frame & 1) ? 4 : -4);
        shake_y = ((anim_frame & 2) ? 3 : -3);
    }

    int tsz = tile_px_size();
    int tx0 = cam_px >> 4;
    int ty0 = cam_py >> 4;
    int off_x = -(((cam_px & 15) * tsz) >> 4) + shake_x;
    int off_y = -(((cam_py & 15) * tsz) >> 4) + shake_y;
    int vis_tx = (VIEW_W / tsz) + 2;
    int vis_ty = (VIEW_H / tsz) + 2;
    int blink_bolt = ((anim_frame >> 4) & 1);

    for (int gy = 0; gy <= vis_ty; gy++) {
        int ty = ty0 + gy;
        int py = VIEW_Y + off_y + gy * tsz;
        if (ty < 0 || ty >= WORLD_Y || py >= VIEW_Y + VIEW_H || py + tsz <= VIEW_Y) continue;
        for (int gx = 0; gx <= vis_tx; gx++) {
            int tx = tx0 + gx;
            int px = VIEW_X + off_x + gx * tsz;
            if (tx < 0 || tx >= WORLD_X || px >= VIEW_X + VIEW_W || px + tsz <= VIEW_X) continue;
            unsigned short cell = (unsigned short)Map[tx][ty];
            int tid = cell & LOMASK;
            if (blink_bolt && (cell & ZONEBIT) && !(cell & PWRBIT)) {
                tid = LIGHTNINGBOLT;
            }
            if (zoom_mode == 1)      blit_tile_16(fb, px, py, tid);
            else if (zoom_mode == 0) blit_tile_8(fb, px, py, tid);
            else                     blit_tile_32(fb, px, py, tid);

            if (cur_overlay != OV_NONE) {
                px_t oc = 0;
                if (get_overlay_tint(tx, ty, &oc)) {
                    int rx0 = px < VIEW_X ? VIEW_X : px;
                    int ry0 = py < VIEW_Y ? VIEW_Y : py;
                    int rx1 = px + tsz > VIEW_X + VIEW_W ? VIEW_X + VIEW_W : px + tsz;
                    int ry1 = py + tsz > VIEW_Y + VIEW_H ? VIEW_Y + VIEW_H : py + tsz;
                    if (rx1 > rx0 && ry1 > ry0) gfx_fill_a(rx0, ry0, rx1 - rx0, ry1 - ry0, oc, 110);
                }
            }
        }
    }

    draw_all_sprites(fb, shake_x, shake_y);

    /* Draw live tool footprint preview (hover or gamepad cursor) */
    int ptx = (hover_tx >= 0) ? hover_tx : (show_cursor ? cur_tx : -1);
    int pty = (hover_ty >= 0) ? hover_ty : (show_cursor ? cur_ty : -1);
    if (ptx >= 0 && pty >= 0 && UI_TOOLS[cur_tool].sim_state >= 0) {
        const ui_tool_t *ut = &UI_TOOLS[cur_tool];
        int bx = ptx - ut->offset;
        int by = pty - ut->offset;
        int sx = VIEW_X + ((bx * 16 - cam_px) * tsz) / 16;
        int sy = VIEW_Y + ((by * 16 - cam_py) * tsz) / 16;
        int sw = ut->size * tsz;
        int sh = ut->size * tsz;
        int rx0 = sx < VIEW_X ? VIEW_X : sx;
        int ry0 = sy < VIEW_Y ? VIEW_Y : sy;
        int rx1 = sx + sw > VIEW_X + VIEW_W ? VIEW_X + VIEW_W : sx + sw;
        int ry1 = sy + sh > VIEW_Y + VIEW_H ? VIEW_Y + VIEW_H : sy + sh;
        if (rx1 > rx0 && ry1 > ry0) {
            int ok_funds = (TotalFunds >= costOf[ut->sim_state]);
            px_t fc = ok_funds ? ut->accent : RGB(255, 65, 65);
            gfx_fill_a(rx0, ry0, rx1 - rx0, ry1 - ry0, fc, 70);
            draw_rect_outline(rx0, ry0, rx1 - rx0, ry1 - ry0, fc);
            if (rx1 - rx0 > 4 && ry1 - ry0 > 4)
                draw_rect_outline(rx0 + 1, ry0 + 1, rx1 - rx0 - 2, ry1 - ry0 - 2, RGB(255, 255, 255));
        }
    }

    /* Highlight queried tile */
    if (mp_query_active && cur_tool == UITOOL_QUERY) {
        int sx = VIEW_X + ((mp_query_tx * 16 - cam_px) * tsz) / 16;
        int sy = VIEW_Y + ((mp_query_ty * 16 - cam_py) * tsz) / 16;
        if (sx >= VIEW_X && sy >= VIEW_Y && sx + tsz <= VIEW_X + VIEW_W && sy + tsz <= VIEW_Y + VIEW_H) {
            draw_rect_outline(sx, sy, tsz, tsz, RGB(255, 255, 80));
        }
    }
}

/* ---------------- Top Bar, Tool Dock, Right Minimap & Sidebar, Bottom Ticker ---------------- */
static void draw_top_bar(void) {
    gfx_vgrad(0, 0, GFX_W, TOP_H, RGB(24, 34, 52), RGB(16, 22, 34));
    gfx_fill(0, TOP_H - 1, GFX_W, 1, RGB(60, 82, 118));

    int year = StartingYear + (int)(CityTime / 48);
    int month = (int)((CityTime % 48) >> 2);
    char buf[96];

    /* City name & date */
    snprintf(buf, sizeof buf, "%s", mp_city_name);
    gfx_text(&font_small, 10, 22, buf, RGB(240, 246, 255));

    snprintf(buf, sizeof buf, "%s %d", mp_month_fr(month), year);
    gfx_text(&font_small, 192, 22, buf, RGB(170, 215, 255));

    /* Funds */
    snprintf(buf, sizeof buf, "$%ld", (long)TotalFunds);
    px_t fcol = (TotalFunds < 500) ? RGB(255, 95, 95) : RGB(255, 218, 85);
    gfx_text(&font_small, 290, 22, buf, fcol);

    /* Population & City Class */
    snprintf(buf, sizeof buf, "Pop: %ld (%s)", (long)CityPop, mp_class_fr(CityClass));
    gfx_text(&font_small, 405, 22, buf, RGB(145, 240, 165));

    /* Tactile Speed Buttons: || > >> >>> at x=664..848 */
    static const char *const spd_lbl[4] = { "||", ">", ">>", ">>>" };
    int cur_spd = sim_paused ? 0 : SimSpeed;
    for (int i = 0; i < 4; i++) {
        int bx = 668 + i * 45;
        int sel = (cur_spd == i);
        px_t bg = sel ? RGB(48, 130, 220) : RGB(34, 46, 68);
        gfx_rrect(bx, 5, 41, 24, 5, bg, 255);
        draw_rect_outline(bx, 5, 41, 24, sel ? RGB(175, 225, 255) : RGB(75, 95, 128));
        draw_mini_str_c(bx + 20, 14, spd_lbl[i], sel ? RGB(255, 255, 255) : RGB(195, 210, 230));
    }
}

static void draw_tool_dock(px_t *fb) {
    gfx_fill(0, VIEW_Y, LEFT_W, VIEW_H, RGB(18, 24, 36));
    gfx_fill(LEFT_W - 1, VIEW_Y, 1, VIEW_H, RGB(58, 78, 110));

    for (int i = 0; i < UITOOL_COUNT; i++) {
        int col = i & 1;
        int row = i >> 1;
        int bx = 3 + col * 61;
        int by = VIEW_Y + 4 + row * 46;
        int bw = 58, bh = 43;
        int sel = (cur_tool == i);
        const ui_tool_t *ut = &UI_TOOLS[i];

        px_t bg = sel ? RGB(42, 68, 108) : RGB(28, 36, 52);
        gfx_rrect(bx, by, bw, bh, 5, bg, 255);
        if (sel) {
            gfx_rrect_outline(bx, by, bw, bh, 5, 2, ut->accent);
        } else {
            draw_rect_outline(bx, by, bw, bh, RGB(52, 66, 92));
        }

        /* 16x16 authentic Micropolis tile preview icon on left */
        blit_icon_tile_16(fb, bx + 4, by + 5, ut->icon_tile);
        draw_rect_outline(bx + 3, by + 4, 18, 18, ut->accent);

        /* Cost top-right */
        const char *cstr = ut->cost_str;
        if (i == UITOOL_ZOOM) {
            cstr = (zoom_mode == 0) ? "0.5x" : ((zoom_mode == 1) ? "1x" : "2x");
        }
        draw_mini_str(bx + 24, by + 9, cstr, RGB(255, 224, 110));

        /* Tool label bottom centered */
        draw_mini_str_c(bx + bw / 2, by + 29, ut->label, sel ? RGB(255, 255, 255) : RGB(205, 218, 235));
    }
}

static void draw_minimap(px_t *fb) {
    draw_rect_outline(MMAP_X - 1, MMAP_Y - 1, MMAP_W + 2, MMAP_H + 2, RGB(90, 120, 165));
    for (int y = 0; y < WORLD_Y; y++) {
        px_t *dp = fb + (MMAP_Y + y) * GFX_W + MMAP_X;
        for (int x = 0; x < WORLD_X; x++) {
            unsigned short cell = (unsigned short)Map[x][y];
            px_t c = mp_tile_avg565[cell & LOMASK];
            if (cur_overlay != OV_NONE) {
                px_t oc = 0;
                if (get_overlay_tint(x, y, &oc)) c = gfx_mix(c, oc, 190);
            }
            dp[x] = c;
        }
    }

    /* Draw white viewport box on minimap */
    int tsz = tile_px_size();
    int vx = cam_px >> 4;
    int vy = cam_py >> 4;
    int vw = (VIEW_W + tsz - 1) / tsz;
    int vh = (VIEW_H + tsz - 1) / tsz;
    if (vx < 0) vx = 0;
    if (vy < 0) vy = 0;
    if (vx + vw > WORLD_X) vw = WORLD_X - vx;
    if (vy + vh > WORLD_Y) vh = WORLD_Y - vy;
    if (vw > 1 && vh > 1) {
        draw_rect_outline(MMAP_X + vx, MMAP_Y + vy, vw, vh, RGB(255, 255, 255));
    }
}

static void draw_demand_bar(int x, int y, int h, int val, px_t col, const char *lbl) {
    /* val in -2000..2000 -> center bar at y + h/2 */
    int mid = y + h / 2;
    gfx_fill(x, y, 22, h, RGB(20, 26, 38));
    draw_rect_outline(x, y, 22, h, RGB(65, 82, 110));
    gfx_fill(x + 1, mid, 20, 1, RGB(140, 155, 175));
    int clamped = val;
    if (clamped > 2000) clamped = 2000;
    if (clamped < -2000) clamped = -2000;
    int bh = (clamped * (h / 2 - 3)) / 2000;
    if (bh > 0) {
        gfx_fill(x + 3, mid - bh, 16, bh, col);
    } else if (bh < 0) {
        gfx_fill(x + 3, mid + 1, 16, -bh, col);
    }
    draw_mini_str_c(x + 11, y + h + 4, lbl, col);
}

static void draw_right_sidebar(px_t *fb) {
    gfx_fill(RIGHT_X, VIEW_Y, RIGHT_W, VIEW_H, RGB(18, 24, 36));
    gfx_fill(RIGHT_X, VIEW_Y, 1, VIEW_H, RGB(58, 78, 110));

    draw_minimap(fb);

    /* 8 Overlay selector pills (2 cols x 4 rows) at y=148..242 */
    for (int i = 0; i < OV_COUNT; i++) {
        int c = i & 1, r = i >> 1;
        int bx = RIGHT_X + 6 + c * 61;
        int by = 148 + r * 24;
        int sel = (cur_overlay == i);
        gfx_rrect(bx, by, 58, 21, 4, sel ? RGB(45, 120, 205) : RGB(30, 40, 58), 255);
        draw_rect_outline(bx, by, 58, 21, sel ? RGB(170, 220, 255) : RGB(62, 78, 108));
        draw_mini_str_c(bx + 29, by + 7, OV_LABELS[i], sel ? RGB(255, 255, 255) : RGB(185, 200, 222));
    }

    /* R / C / I Demand Meter at y=250..324 */
    draw_mini_str_c(RIGHT_X + RIGHT_W / 2, 248, "DEMANDE R/C/I", RGB(175, 195, 220));
    draw_demand_bar(RIGHT_X + 18, 260, 56, RValve, RGB(70, 225, 90),  "R");
    draw_demand_bar(RIGHT_X + 55, 260, 56, CValve, RGB(75, 150, 255), "C");
    draw_demand_bar(RIGHT_X + 92, 260, 56, IValve, RGB(245, 215, 65), "I");

    /* Quick Action Tactile Buttons at y=336..448 (4 stacked buttons) */
    static const char *const act_lbl[4] = { "Budget / Impots", "Catastrophes", "Sauvegarder", "Menu / Villes" };
    static const px_t act_col[4] = {
        RGB(44, 96, 62), RGB(125, 48, 48), RGB(44, 84, 130), RGB(72, 58, 118)
    };
    for (int i = 0; i < 4; i++) {
        int bx = RIGHT_X + 7;
        int by = 336 + i * 29;
        gfx_rrect(bx, by, 118, 25, 5, act_col[i], 255);
        draw_rect_outline(bx, by, 118, 25, RGB(160, 185, 215));
        draw_mini_str_c(bx + 59, by + 9, act_lbl[i], RGB(250, 252, 255));
    }
}

static void draw_bottom_ticker(void) {
    gfx_fill(0, BOT_Y, GFX_W, BOT_H, RGB(14, 18, 28));
    gfx_fill(0, BOT_Y, GFX_W, 1, RGB(60, 82, 118));
    px_t col = mp_query_active ? RGB(135, 235, 255) : RGB(245, 236, 190);
    draw_mini_str(10, BOT_Y + 9, mp_ticker_msg, col);

    /* Right hint */
    draw_mini_str(GFX_W - 210, BOT_Y + 9, "Stick:Depl. | +:Menu | HOME:Quitter", RGB(130, 150, 180));
}

/* ---------------- Modals (Title, Main Menu, Scenarios, Budget, Disasters, Save/Load) ---------------- */
static int hit_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return (x >= rx && x < rx + rw && y >= ry && y < ry + rh);
}

static void draw_modal_bg(int x, int y, int w, int h, const char *title) {
    gfx_dim_target();
    gfx_rrect(x, y, w, h, 14, RGB(20, 28, 44), 248);
    gfx_rrect_outline(x, y, w, h, 14, 2, RGB(105, 165, 240));
    gfx_text_c(&font_title, x + w / 2, y + 38, title, RGB(255, 224, 110));
    gfx_fill(x + 24, y + 50, w - 48, 1, RGB(70, 96, 138));
}

static void draw_btn(int x, int y, int w, int h, const char *label, px_t bg, px_t border) {
    gfx_rrect(x, y, w, h, 8, bg, 255);
    gfx_rrect_outline(x, y, w, h, 8, 2, border);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 6, label, RGB(255, 255, 255));
}

static void draw_title_modal(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(16, 30, 56), C24(8, 14, 26));
    gfx_rrect(112, 34, 630, 412, 16, RGB(22, 32, 50), 245);
    gfx_rrect_outline(112, 34, 630, 412, 16, 3, RGB(95, 175, 250));

    gfx_text_c(&font_big, 427, 94, "MICROPOLIS", RGB(255, 220, 85));
    gfx_text_c(&font_small, 427, 122, "SimCity Classic Open-Source  -  Edition Tactile Wii U GamePad", RGB(165, 210, 255));

    /* Difficulty selector pills */
    gfx_text_c(&font_small, 427, 162, "Difficulte de depart :", RGB(215, 225, 240));
    static const char *const dlbl[3] = { "Facile ($20 000)", "Moyen ($10 000)", "Difficile ($5 000)" };
    for (int i = 0; i < 3; i++) {
        int bx = 152 + i * 188;
        int sel = (title_diff == i);
        draw_btn(bx, 174, 176, 38, dlbl[i],
                 sel ? RGB(45, 130, 220) : RGB(34, 46, 68),
                 sel ? RGB(190, 235, 255) : RGB(80, 100, 130));
    }

    /* Main actions */
    draw_btn(187, 232, 480, 46, "Nouvelle Ville Aleatoire", RGB(42, 138, 72), RGB(145, 245, 170));
    draw_btn(187, 290, 480, 46, "8 Scenarios Classiques (Tokyo, San Francisco, Rio...)", RGB(52, 96, 175), RGB(150, 205, 255));
    draw_btn(187, 348, 480, 46, "Charger une Ville Sauvegardee", RGB(120, 84, 44), RGB(240, 195, 115));

    draw_mini_str_c(427, 418, "Stylet: Construire / Minimap  |  Stick: Deplacer carte  |  HOME: Quitter", RGB(155, 178, 208));
}

static void draw_menu_modal(void) {
    draw_modal_bg(197, 60, 460, 360, "MENU PRINCIPAL");
    draw_btn(237, 122, 380, 40, "Reprendre la partie", RGB(44, 132, 74), RGB(145, 240, 170));
    draw_btn(237, 172, 380, 40, "Sauvegarder / Charger (3 emplacements)", RGB(48, 96, 168), RGB(150, 205, 255));
    draw_btn(237, 222, 380, 40, "Nouvelle Ville Aleatoire", RGB(96, 84, 42), RGB(230, 205, 115));
    draw_btn(237, 272, 380, 40, "8 Scenarios Classiques", RGB(82, 62, 138), RGB(185, 165, 250));

    char opt1[48], opt2[48];
    snprintf(opt1, sizeof opt1, "Auto-Bulldozer : %s", autoBulldoze ? "OUI" : "NON");
    snprintf(opt2, sizeof opt2, "Son : %s", UserSoundOn ? "OUI" : "NON");
    draw_btn(237, 322, 185, 38, opt1, RGB(42, 56, 78), RGB(120, 150, 190));
    draw_btn(432, 322, 185, 38, opt2, RGB(42, 56, 78), RGB(120, 150, 190));

    draw_btn(237, 370, 380, 36, "Quitter vers le Homebrew Menu", RGB(145, 48, 48), RGB(245, 140, 140));
}

static void draw_scenarios_modal(void) {
    draw_modal_bg(97, 36, 660, 408, "8 SCENARIOS CLASSIQUES MICROPOLIS");
    for (int i = 0; i < MP_NUM_SNROS; i++) {
        int c = i & 1, r = i >> 2; /* 2 cols x 4 rows? use i/2 for rows! */
        r = i >> 1;
        int bx = 120 + c * 314;
        int by = 98 + r * 72;
        gfx_rrect(bx, by, 300, 62, 8, RGB(34, 48, 72), 255);
        draw_rect_outline(bx, by, 300, 62, RGB(115, 165, 230));
        gfx_text(&font_small, bx + 12, by + 24, mp_snros[i].title, RGB(255, 224, 105));
        draw_mini_str(bx + 12, by + 40, mp_snros[i].desc, RGB(195, 215, 240));
    }
    draw_btn(327, 396, 200, 36, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

static void draw_budget_modal(void) {
    UpdateBudget();
    draw_modal_bg(107, 40, 640, 400, "BUDGET, IMPOTS & EVALUATION");

    char line[96];
    /* Left column: Budget sliders with - / + tactile buttons */
    snprintf(line, sizeof line, "Taux d'impots : %d%%", CityTax);
    gfx_text(&font_small, 136, 122, line, RGB(255, 224, 105));
    draw_btn(340, 98, 42, 32, "-", RGB(120, 52, 52), RGB(230, 140, 140));
    draw_btn(390, 98, 42, 32, "+", RGB(48, 120, 68), RGB(140, 235, 165));

    snprintf(line, sizeof line, "Routes : %d%% ($%ld)", (int)(roadPercent * 100.0f + 0.5f), (long)RoadSpend);
    gfx_text(&font_small, 136, 168, line, RGB(215, 225, 240));
    draw_btn(340, 144, 42, 32, "-", RGB(65, 76, 98), RGB(145, 170, 205));
    draw_btn(390, 144, 42, 32, "+", RGB(65, 76, 98), RGB(145, 170, 205));

    snprintf(line, sizeof line, "Pompiers : %d%% ($%ld)", (int)(firePercent * 100.0f + 0.5f), (long)FireSpend);
    gfx_text(&font_small, 136, 214, line, RGB(255, 175, 155));
    draw_btn(340, 190, 42, 32, "-", RGB(65, 76, 98), RGB(145, 170, 205));
    draw_btn(390, 190, 42, 32, "+", RGB(65, 76, 98), RGB(145, 170, 205));

    snprintf(line, sizeof line, "Police : %d%% ($%ld)", (int)(policePercent * 100.0f + 0.5f), (long)PoliceSpend);
    gfx_text(&font_small, 136, 260, line, RGB(150, 200, 255));
    draw_btn(340, 236, 42, 32, "-", RGB(65, 76, 98), RGB(145, 170, 205));
    draw_btn(390, 236, 42, 32, "+", RGB(65, 76, 98), RGB(145, 170, 205));

    QUAD flow = TaxFund - (RoadSpend + FireSpend + PoliceSpend);
    snprintf(line, sizeof line, "Recettes: $%ld  |  Bilan: %+ld/an", (long)TaxFund, (long)flow);
    gfx_text(&font_small, 136, 310, line, flow >= 0 ? RGB(130, 240, 155) : RGB(255, 110, 110));
    snprintf(line, sizeof line, "Tresorerie actuelle : $%ld", (long)TotalFunds);
    gfx_text(&font_small, 136, 342, line, RGB(255, 224, 105));

    /* Right column: City Evaluation */
    gfx_fill(454, 100, 1, 255, RGB(65, 88, 124));
    gfx_text(&font_small, 474, 120, "EVALUATION DU MAIRE", RGB(165, 215, 255));
    snprintf(line, sizeof line, "Satisfaction : %d%% OUI", CityYes);
    gfx_text(&font_small, 474, 154, line, CityYes >= 50 ? RGB(130, 240, 155) : RGB(255, 125, 125));
    snprintf(line, sizeof line, "Score ville : %d / 1000", CityScore);
    gfx_text(&font_small, 474, 184, line, RGB(255, 224, 105));
    snprintf(line, sizeof line, "Statut : %s", mp_class_fr(CityClass));
    gfx_text(&font_small, 474, 214, line, RGB(220, 232, 250));

    gfx_text(&font_small, 474, 252, "Principaux problemes :", RGB(255, 195, 130));
    for (int i = 0; i < 4; i++) {
        int pi = ProblemOrder[i];
        if (pi >= 0 && pi < PROBNUM && ProblemVotes[pi] > 0) {
            snprintf(line, sizeof line, "- %s (%d%%)", mp_problem_fr(pi), ProblemVotes[pi]);
            draw_mini_str(478, 266 + i * 18, line, RGB(230, 235, 245));
        }
    }

    draw_btn(327, 386, 200, 38, "Fermer [A / B]", RGB(48, 115, 195), RGB(165, 218, 255));
}

static void draw_disasters_modal(void) {
    draw_modal_bg(177, 68, 500, 344, "CATASTROPHES");
    char tog[64];
    snprintf(tog, sizeof tog, "Catastrophes aleatoires : %s", NoDisasters ? "DESACTIVEES" : "ACTIVEES");
    draw_btn(217, 130, 420, 40, tog,
             NoDisasters ? RGB(44, 108, 68) : RGB(135, 58, 48), RGB(210, 220, 235));

    static const char *const dnames[6] = {
        "Incendie", "Inondation", "Seisme", "Tornade", "Monstre !", "Fusion Nucleaire"
    };
    for (int i = 0; i < 6; i++) {
        int c = i & 1, r = i >> 1;
        draw_btn(217 + c * 215, 184 + r * 52, 205, 42, dnames[i], RGB(115, 45, 52), RGB(240, 140, 145));
    }
    draw_btn(327, 354, 200, 38, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

static void draw_saveload_modal(void) {
    draw_modal_bg(147, 66, 560, 348, "SAUVEGARDER / CHARGER (FLASH)");
    for (int s = 1; s <= 3; s++) {
        int by = 132 + (s - 1) * 74;
        char info[64] = "Emplacement vide";
        int exists = mp_sim_slot_exists(s, info, (int)sizeof info);
        gfx_rrect(172, by, 510, 62, 8, RGB(30, 42, 62), 255);
        draw_rect_outline(172, by, 510, 62, RGB(95, 130, 185));

        char hdr[32];
        snprintf(hdr, sizeof hdr, "Emplacement %d", s);
        gfx_text(&font_small, 186, by + 25, hdr, RGB(255, 224, 105));
        draw_mini_str(186, by + 40, info, exists ? RGB(155, 235, 175) : RGB(150, 165, 185));

        draw_btn(454, by + 13, 104, 36, "Sauver", RGB(44, 118, 72), RGB(145, 235, 170));
        draw_btn(568, by + 13, 104, 36, "Charger",
                 exists ? RGB(48, 96, 175) : RGB(45, 52, 64),
                 exists ? RGB(155, 210, 255) : RGB(80, 90, 105));
    }
    draw_btn(327, 362, 200, 36, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

/* ---------------- Tool Application Helper ---------------- */
static void apply_current_tool(int tx, int ty) {
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return;
    int st = UI_TOOLS[cur_tool].sim_state;
    if (st < 0) return;
    sim->editor->tool_state = (short)st;
    int res = do_tool(sim->editor, (short)st, (short)(tx << 4), (short)(ty << 4), 1);
    if (res == -2) {
        SendMes(33); /* Fonds insuffisants */
        mp_audio_play("uhuh");
    } else if (res == -1) {
        if (st != queryState && st != dozeState) {
            SendMes(34); /* Rasez d'abord */
            mp_audio_play("uhuh");
        }
    }
}

/* ---------------- Modal Touch / Button Handlers ---------------- */
static void handle_modal_click(int tx, int ty) {
    if (modal == MODAL_TITLE) {
        for (int i = 0; i < 3; i++) {
            if (hit_rect(tx, ty, 152 + i * 188, 174, 176, 38)) {
                title_diff = i;
                mp_audio_play("query");
                return;
            }
        }
        if (hit_rect(tx, ty, 187, 232, 480, 46)) {
            mp_sim_new_city(title_diff);
            center_camera_on_tile(60, 50);
            modal = MODAL_NONE;
            mp_audio_play("build");
        } else if (hit_rect(tx, ty, 187, 290, 480, 46)) {
            modal = MODAL_SCENARIOS;
            mp_audio_play("query");
        } else if (hit_rect(tx, ty, 187, 348, 480, 46)) {
            modal = MODAL_SAVELOAD;
            mp_audio_play("query");
        }
    } else if (modal == MODAL_MENU) {
        if (hit_rect(tx, ty, 237, 122, 380, 40))      { modal = MODAL_NONE; }
        else if (hit_rect(tx, ty, 237, 172, 380, 40)) { modal = MODAL_SAVELOAD; }
        else if (hit_rect(tx, ty, 237, 222, 380, 40)) { mp_sim_new_city(title_diff); center_camera_on_tile(60, 50); modal = MODAL_NONE; }
        else if (hit_rect(tx, ty, 237, 272, 380, 40)) { modal = MODAL_SCENARIOS; }
        else if (hit_rect(tx, ty, 237, 322, 185, 38)) { autoBulldoze = !autoBulldoze; mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 432, 322, 185, 38)) { UserSoundOn = !UserSoundOn; }
        else if (hit_rect(tx, ty, 237, 370, 380, 36)) { quit_requested = 1; }
    } else if (modal == MODAL_SCENARIOS) {
        for (int i = 0; i < MP_NUM_SNROS; i++) {
            int c = i & 1, r = i >> 1;
            if (hit_rect(tx, ty, 120 + c * 314, 98 + r * 72, 300, 62)) {
                mp_sim_load_scenario(i + 1);
                center_camera_on_tile(60, 50);
                modal = MODAL_NONE;
                mp_audio_play("build");
                return;
            }
        }
        if (hit_rect(tx, ty, 327, 396, 200, 36)) modal = MODAL_NONE;
    } else if (modal == MODAL_BUDGET) {
        if (hit_rect(tx, ty, 340, 98, 42, 32) && CityTax > 0)   { CityTax--; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 390, 98, 42, 32) && CityTax < 20)  { CityTax++; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 340, 144, 42, 32)) { roadPercent -= 0.1f; if (roadPercent < 0) roadPercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 390, 144, 42, 32)) { roadPercent += 0.1f; if (roadPercent > 1) roadPercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 340, 190, 42, 32)) { firePercent -= 0.1f; if (firePercent < 0) firePercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 390, 190, 42, 32)) { firePercent += 0.1f; if (firePercent > 1) firePercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 340, 236, 42, 32)) { policePercent -= 0.1f; if (policePercent < 0) policePercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 390, 236, 42, 32)) { policePercent += 0.1f; if (policePercent > 1) policePercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 327, 386, 200, 38)) modal = MODAL_NONE;
        UpdateBudget();
    } else if (modal == MODAL_DISASTERS) {
        if (hit_rect(tx, ty, 217, 130, 420, 40)) { NoDisasters = !NoDisasters; mp_audio_play("query"); return; }
        for (int i = 0; i < 6; i++) {
            int c = i & 1, r = i >> 1;
            if (hit_rect(tx, ty, 217 + c * 215, 184 + r * 52, 205, 42)) {
                modal = MODAL_NONE;
                switch (i) {
                    case 0: MakeFire(); break;
                    case 1: MakeFlood(); break;
                    case 2: MakeEarthquake(); break;
                    case 3: MakeTornado(); break;
                    case 4: MakeMonster(); break;
                    case 5: MakeMeltdown(); break;
                }
                return;
            }
        }
        if (hit_rect(tx, ty, 327, 354, 200, 38)) modal = MODAL_NONE;
    } else if (modal == MODAL_SAVELOAD) {
        for (int s = 1; s <= 3; s++) {
            int by = 132 + (s - 1) * 74;
            if (hit_rect(tx, ty, 454, by + 13, 104, 36)) {
                mp_sim_save_slot(s);
                modal = MODAL_NONE;
                return;
            }
            if (hit_rect(tx, ty, 568, by + 13, 104, 36)) {
                if (mp_sim_load_slot(s)) {
                    center_camera_on_tile(60, 50);
                    modal = MODAL_NONE;
                } else {
                    mp_audio_play("uhuh");
                }
                return;
            }
        }
        if (hit_rect(tx, ty, 327, 362, 200, 36)) modal = MODAL_NONE;
    }
}

/* ---------------- Main Game Input Handling ---------------- */
static void handle_input(unsigned b, unsigned pressed) {
    if (pressed & WUP_HOME) {
        quit_requested = 1;
        return;
    }

    int tx = 0, ty = 0;
    int td = wup_touch(&tx, &ty);
    int just_touched = (td && !touch_down);

    if (modal != MODAL_NONE) {
        if (just_touched) handle_modal_click(tx, ty);
        if (modal == MODAL_TITLE && (pressed & WUP_A)) {
            mp_sim_new_city(title_diff);
            center_camera_on_tile(60, 50);
            modal = MODAL_NONE;
            mp_audio_play("build");
        } else if (modal != MODAL_TITLE && (pressed & (WUP_B | WUP_PLUS | WUP_MINUS))) {
            modal = MODAL_NONE;
        }
        touch_down = td;
        return;
    }

    /* Hardware Buttons */
    if (pressed & WUP_PLUS)  { modal = MODAL_MENU;   touch_down = td; return; }
    if (pressed & WUP_MINUS) { modal = MODAL_BUDGET; touch_down = td; return; }
    if (pressed & WUP_X)     { cycle_zoom(); mp_audio_play("query"); }
    if (pressed & WUP_Y)     {
        if (sim_paused) { sim_paused = 0; setSpeed(1); }
        else if (SimSpeed < 3) setSpeed((short)(SimSpeed + 1));
        else { sim_paused = 1; SimSpeed = 0; }
        mp_audio_play("query");
    }
    if (pressed & WUP_L) {
        cur_tool = (cur_tool + UITOOL_COUNT - 1) % UITOOL_COUNT;
        if (cur_tool == UITOOL_ZOOM) cur_tool = UITOOL_AIRPORT;
        mp_audio_play("query");
    }
    if (pressed & WUP_R) {
        cur_tool = (cur_tool + 1) % UITOOL_COUNT;
        if (cur_tool == UITOOL_ZOOM) cur_tool = UITOOL_PAN;
        mp_audio_play("query");
    }
    if (pressed & WUP_B) {
        cur_tool = (cur_tool == UITOOL_DOZE) ? UITOOL_PAN : UITOOL_DOZE;
        mp_audio_play("query");
    }

    /* Smooth Camera Pan with Left Stick or D-Pad (simultaneous with stylus drawing!) */
    int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
    int pan_dx = 0, pan_dy = 0;
    if (sx < -240 || sx > 240) pan_dx = sx / 90;
    if (sy < -240 || sy > 240) pan_dy = -sy / 90;
    if (b & WUP_LEFT)  pan_dx -= 8;
    if (b & WUP_RIGHT) pan_dx += 8;
    if (b & WUP_UP)    pan_dy -= 8;
    if (b & WUP_DOWN)  pan_dy += 8;
    if (pan_dx || pan_dy) {
        cam_px += pan_dx;
        cam_py += pan_dy;
        clamp_camera();
        int tsz = tile_px_size();
        cur_tx = (cam_px + ((VIEW_W * 16) / tsz) / 2) >> 4;
        cur_ty = (cam_py + ((VIEW_H * 16) / tsz) / 2) >> 4;
        show_cursor = 1;
    }
    if (pressed & WUP_A) {
        int tsz = tile_px_size();
        cur_tx = (cam_px + ((VIEW_W * 16) / tsz) / 2) >> 4;
        cur_ty = (cam_py + ((VIEW_H * 16) / tsz) / 2) >> 4;
        show_cursor = 1;
        apply_current_tool(cur_tx, cur_ty);
    }

    /* Stylus Touchscreen Interaction */
    hover_tx = hover_ty = -1;
    if (just_touched) {
        touch_mode = 0;
        last_draw_tx = last_draw_ty = -1;

        /* 1. Top speed buttons */
        if (ty < TOP_H) {
            for (int i = 0; i < 4; i++) {
                if (hit_rect(tx, ty, 668 + i * 45, 5, 41, 24)) {
                    if (i == 0) { sim_paused = 1; SimSpeed = 0; }
                    else        { sim_paused = 0; setSpeed((short)i); }
                    mp_audio_play("query");
                    break;
                }
            }
        }
        /* 2. Left Tool Dock */
        else if (tx < LEFT_W && ty >= VIEW_Y && ty < BOT_Y) {
            int col = (tx - 3) / 61;
            int row = (ty - VIEW_Y - 4) / 46;
            if (col >= 0 && col < 2 && row >= 0 && row < 9) {
                int idx = row * 2 + col;
                if (idx >= 0 && idx < UITOOL_COUNT) {
                    if (idx == UITOOL_ZOOM) {
                        cycle_zoom();
                    } else {
                        cur_tool = idx;
                        if (cur_tool != UITOOL_QUERY) mp_query_active = 0;
                    }
                    mp_audio_play("query");
                }
            }
        }
        /* 3. Right Sidebar */
        else if (tx >= RIGHT_X && ty >= VIEW_Y && ty < BOT_Y) {
            if (hit_rect(tx, ty, MMAP_X, MMAP_Y, MMAP_W, MMAP_H)) {
                touch_mode = 3;
                center_camera_on_tile(tx - MMAP_X, ty - MMAP_Y);
            } else {
                /* Overlays */
                for (int i = 0; i < OV_COUNT; i++) {
                    int c = i & 1, r = i >> 1;
                    if (hit_rect(tx, ty, RIGHT_X + 6 + c * 61, 148 + r * 24, 58, 21)) {
                        cur_overlay = i;
                        mp_audio_play("query");
                        break;
                    }
                }
                /* Action buttons */
                if (hit_rect(tx, ty, RIGHT_X + 7, 336, 118, 25))      modal = MODAL_BUDGET;
                else if (hit_rect(tx, ty, RIGHT_X + 7, 365, 118, 25)) modal = MODAL_DISASTERS;
                else if (hit_rect(tx, ty, RIGHT_X + 7, 394, 118, 25)) modal = MODAL_SAVELOAD;
                else if (hit_rect(tx, ty, RIGHT_X + 7, 423, 118, 25)) modal = MODAL_MENU;
            }
        }
        /* 4. Main City Viewport */
        else if (tx >= VIEW_X && tx < VIEW_X + VIEW_W && ty >= VIEW_Y && ty < VIEW_Y + VIEW_H) {
            show_cursor = 0;
            if (cur_tool == UITOOL_PAN || (b & WUP_ZL)) {
                touch_mode = 1;
                drag_start_tx = tx; drag_start_ty = ty;
                drag_start_cam_x = cam_px; drag_start_cam_y = cam_py;
            } else {
                touch_mode = 2;
                int mtx = 0, mty = 0;
                if (screen_to_tile(tx, ty, &mtx, &mty)) {
                    hover_tx = mtx; hover_ty = mty;
                    apply_current_tool(mtx, mty);
                    last_draw_tx = mtx; last_draw_ty = mty;
                }
            }
        }
    } else if (td) {
        /* Continuous Stylus Drag */
        if (touch_mode == 1) {
            int tsz = tile_px_size();
            cam_px = drag_start_cam_x - ((tx - drag_start_tx) * 16) / tsz;
            cam_py = drag_start_cam_y - ((ty - drag_start_ty) * 16) / tsz;
            clamp_camera();
        } else if (touch_mode == 3) {
            int mx = tx - MMAP_X, my = ty - MMAP_Y;
            if (mx < 0) mx = 0; else if (mx >= WORLD_X) mx = WORLD_X - 1;
            if (my < 0) my = 0; else if (my >= WORLD_Y) my = WORLD_Y - 1;
            center_camera_on_tile(mx, my);
        } else if (touch_mode == 2) {
            int mtx = 0, mty = 0;
            if (screen_to_tile(tx, ty, &mtx, &mty)) {
                hover_tx = mtx; hover_ty = mty;
                /* Drag-paint continuously for 1x1 linear tools (road/rail/wire/park/bulldozer/query) */
                if ((mtx != last_draw_tx || mty != last_draw_ty) && UI_TOOLS[cur_tool].size == 1) {
                    apply_current_tool(mtx, mty);
                    last_draw_tx = mtx; last_draw_ty = mty;
                }
            }
        }
    } else {
        touch_mode = 0;
    }

    touch_down = td;
}

/* ---------------- Main Loop ---------------- */
int main(void) {
    const wup_handoff_t *ho = wup_handoff();
    int muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    wup_screen();
    mp_audio_init(muted);
    mp_sim_boot();
    center_camera_on_tile(60, 50);

    unsigned prev_b = wup_buttons();
    uint32_t last_ms = wup_us() / 1000u;

    while (!quit_requested) {
        uint32_t now = wup_us() / 1000u;
        uint32_t dt = now - last_ms;
        if (dt > 100u) dt = 100u;
        last_ms = now;

        mp_rumble_tick();
        if (mp_shake_frames > 0) mp_shake_frames--;

        unsigned b = wup_buttons();
        unsigned pressed = b & ~prev_b;
        prev_b = b;

        handle_input(b, pressed);
        if (quit_requested) break;

        /* Advance authentic Micropolis simulation when in gameplay */
        if (modal == MODAL_NONE && !sim_paused && SimSpeed > 0) {
            static const uint32_t step_ms[4] = { 1000, 140, 55, 16 };
            sim_accum_ms += dt;
            int max_steps = (SimSpeed == 3) ? 3 : 1;
            int steps = 0;
            while (sim_accum_ms >= step_ms[SimSpeed] && steps < max_steps) {
                sim_accum_ms -= step_ms[SimSpeed];
                SimFrame();
                MoveObjects();
                steps++;
            }
            if ((anim_frame & 7u) == 0) animate_map_tiles();
        }

        if (mp_autogoto_pending) {
            mp_autogoto_pending = 0;
            center_camera_on_tile(mp_autogoto_tx, mp_autogoto_ty);
        }

        /* Render frame */
        px_t *fb = gfx_fb();
        if (modal == MODAL_TITLE) {
            draw_title_modal();
        } else {
            draw_top_bar();
            draw_tool_dock(fb);
            draw_city_viewport(fb);
            draw_right_sidebar(fb);
            draw_bottom_ticker();

            if (modal == MODAL_MENU)           draw_menu_modal();
            else if (modal == MODAL_SCENARIOS) draw_scenarios_modal();
            else if (modal == MODAL_BUDGET)    draw_budget_modal();
            else if (modal == MODAL_DISASTERS) draw_disasters_modal();
            else if (modal == MODAL_SAVELOAD)  draw_saveload_modal();
        }

        gfx_present_all();
        anim_frame++;
        wup_sleep(14);
    }

    mp_audio_shutdown();
    return 0;
}
