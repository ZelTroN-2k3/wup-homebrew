/* wup_main.c: Micropolis v2.0 Pro for Wii U GamePad (854x480 RGB565)
 * Modern Fullscreen Stylus HUD, Collapsible Panels, Dark/Light Themes, Day/Night + Lit Windows,
 * Dynamic Weather, Scale2x Smooth Zoom, Bresenham Drag-Building, 10-Step Undo, Municipal Loans,
 * 10/120-Year Historical Graphs, Mayor Evaluation & 4 Advisors, 48 kHz Ambient Synth & 6-Slot Auto-Save. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "sim.h"
#include "micropolis_assets.h"
#include "wup_micropolis.h"
#include "wup_gfx_modern.h"

WUP_APP("Micropolis");

/* ---------------- Layout Constants (Dynamic Collapsible Sidebars) ---------------- */
#define TOP_H     34
#define BOT_Y     456
#define BOT_H     24
#define LEFT_W    126
#define RIGHT_W   132
#define RIGHT_X   (GFX_W - RIGHT_W) /* 722 */
#define VIEW_Y    TOP_H
#define VIEW_H    (BOT_Y - TOP_H)   /* 422 */

#define MMAP_X    (RIGHT_X + 6)     /* 728 */
#define MMAP_Y    38
#define MMAP_W    WORLD_X           /* 120 */
#define MMAP_H    WORLD_Y           /* 100 */

static int show_left  = 1;
static int show_right = 1;

static inline int view_x(void) { return show_left ? LEFT_W : 0; }
static inline int view_w(void) { return GFX_W - (show_left ? LEFT_W : 0) - (show_right ? RIGHT_W : 0); }

/* ---------------- Dark / Light UI Theme System ---------------- */
typedef struct {
    px_t bar_hi, bar_lo;
    px_t panel, card, card_sel, bdr, bdr_hi;
    px_t txt, sub, accent, gold, green, red, cyan, purple;
    px_t modal_bg;
} ui_theme_t;

static const ui_theme_t THEME_DARK = {
    .bar_hi   = RGB(22, 32, 50),  .bar_lo   = RGB(13, 19, 32),
    .panel    = RGB(16, 22, 34),  .card     = RGB(26, 35, 52),
    .card_sel = RGB(36, 74, 124), .bdr      = RGB(52, 68, 98),
    .bdr_hi   = RGB(118, 182, 250),
    .txt      = RGB(242, 246, 252), .sub    = RGB(154, 174, 204),
    .accent   = RGB(46, 132, 228),  .gold   = RGB(255, 218, 86),
    .green    = RGB(42, 196, 118),  .red    = RGB(236, 78, 78),
    .cyan     = RGB(56, 198, 244),  .purple = RGB(148, 108, 244),
    .modal_bg = RGB(18, 26, 42)
};

static const ui_theme_t THEME_LIGHT = {
    .bar_hi   = RGB(244, 248, 254), .bar_lo   = RGB(224, 232, 244),
    .panel    = RGB(234, 240, 248), .card     = RGB(250, 252, 255),
    .card_sel = RGB(210, 230, 255), .bdr      = RGB(176, 192, 214),
    .bdr_hi   = RGB(36, 118, 218),
    .txt      = RGB(20, 28, 44),    .sub      = RGB(78, 96, 124),
    .accent   = RGB(32, 114, 216),  .gold     = RGB(176, 118, 8),
    .green    = RGB(22, 146, 76),   .red      = RGB(204, 46, 46),
    .cyan     = RGB(16, 136, 196),  .purple   = RGB(112, 68, 206),
    .modal_bg = RGB(244, 248, 254)
};

static inline const ui_theme_t *TH(void) {
    return mp_prefs.theme_light ? &THEME_LIGHT : &THEME_DARK;
}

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
    if (w <= 0 || h <= 0) return;
    gfx_fill(x, y, w, 1, c);
    gfx_fill(x, y + h - 1, w, 1, c);
    gfx_fill(x, y, 1, h, c);
    gfx_fill(x + w - 1, y, 1, h, c);
}

static int hit_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return (x >= rx && x < rx + rw && y >= ry && y < ry + rh);
}

/* ---------------- Tools Definition (18 tactile buttons in 2x9 grid) ---------------- */
enum {
    UITOOL_PAN = 0, UITOOL_QUERY, UITOOL_DOZE, UITOOL_ROAD,
    UITOOL_RAIL, UITOOL_WIRE, UITOOL_PARK, UITOOL_RES,
    UITOOL_COM, UITOOL_IND, UITOOL_POLICE, UITOOL_FIRE,
    UITOOL_COAL, UITOOL_NUC, UITOOL_STADIUM, UITOOL_PORT,
    UITOOL_AIRPORT, UITOOL_ZOOM, UITOOL_COUNT
};

typedef struct {
    const char *label;
    const char *cost_str;
    int         sim_state;   /* -1 for Pan, -2 for Zoom */
    int         size;
    int         offset;
    uint16_t    icon_tile;
    px_t        accent;
} ui_tool_t;

static const ui_tool_t UI_TOOLS[UITOOL_COUNT] = {
    { "Main",   "Depl.", -1,              1, 0, DIRT,          RGB(90,185,255)  },
    { "Info ?", "$0",    queryState,      1, 0, FOUNTAIN,      RGB(60,210,245)  },
    { "Raser",  "$1",    dozeState,       1, 0, RUBBLE,        RGB(240,145,60)  },
    { "Route",  "$10",   roadState,       1, 0, ROADS,         RGB(165,175,190) },
    { "Rail",   "$20",   rrState,         1, 0, HRAIL,         RGB(185,150,110) },
    { "Ligne",  "$5",    wireState,       1, 0, HPOWER,        RGB(245,205,55)  },
    { "Parc",   "$10",   parkState,       1, 0, WOODS,         RGB(62,198,92)   },
    { "Resid.", "$100",  residentialState,3, 1, FREEZ,         RGB(56,214,96)   },
    { "Comm.",  "$100",  commercialState, 3, 1, COMCLR,        RGB(58,142,248)  },
    { "Indus.", "$100",  industrialState, 3, 1, INDCLR,        RGB(238,198,48)  },
    { "Police", "$500",  policeState,     3, 1, POLICESTATION, RGB(70,148,255)  },
    { "Pomp.",  "$500",  fireState,       3, 1, FIRESTATION,   RGB(240,78,70)   },
    { "Charb.", "$3k",   powerState,      4, 1, POWERPLANT,    RGB(205,150,82)  },
    { "Nucl.",  "$5k",   nuclearState,    4, 1, NUCLEAR,       RGB(145,232,78)  },
    { "Stade",  "$5k",   stadiumState,    4, 1, STADIUM,       RGB(64,218,162)  },
    { "Port",   "$3k",   seaportState,    4, 1, PORT,          RGB(66,178,242)  },
    { "Aerop.", "$10k",  airportState,    6, 1, AIRPORT,       RGB(178,188,210) },
    { "Zoom",   "1x",    -2,              1, 0, RADAR,         RGB(166,128,250) },
};

/* ---------------- Overlays (8 modes) ---------------- */
enum {
    OV_NONE = 0, OV_POWER, OV_TRAFFIC, OV_POLLUTION,
    OV_CRIME, OV_LANDVAL, OV_POLICE, OV_FIRE, OV_COUNT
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
    MODAL_GRAPHS,
    MODAL_MAYOR,
    MODAL_DISASTERS,
    MODAL_SAVELOAD
};

static int modal = MODAL_TITLE;
static int title_diff = 0;
static int cur_tool = UITOOL_RES;
static int cur_overlay = OV_NONE;
static int zoom_mode = 1; /* 0 = 0.5x (8px), 1 = 1x (16px), 2 = 2x (32px) */
static int cam_px = 42 * 16;
static int cam_py = 36 * 16;
static int cur_tx = 60, cur_ty = 50;
static int show_cursor = 0;

/* Historical Graphs options */
static int graph_120yr = 0;
static int graph_mask  = 0x3F; /* bit 0..5: Res, Com, Ind, Money, Crime, Pollut */

/* Auto-save tracker */
static int last_autosave_year = -1;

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
    int vis_w_wpix = (view_w() * 16) / tsz;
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
    int vis_w_wpix = (view_w() * 16) / tsz;
    int vis_h_wpix = (VIEW_H * 16) / tsz;
    cam_px = tx * 16 + 8 - vis_w_wpix / 2;
    cam_py = ty * 16 + 8 - vis_h_wpix / 2;
    clamp_camera();
}

static void cycle_zoom(void) {
    int tsz = tile_px_size();
    int cx = cam_px + ((view_w() * 16) / tsz) / 2;
    int cy = cam_py + ((VIEW_H * 16) / tsz) / 2;
    zoom_mode = (zoom_mode + 1) % 3;
    tsz = tile_px_size();
    cam_px = cx - ((view_w() * 16) / tsz) / 2;
    cam_py = cy - ((VIEW_H * 16) / tsz) / 2;
    clamp_camera();
}

static int screen_to_tile(int sx, int sy, int *otx, int *oty) {
    int vx = view_x(), vw = view_w();
    if (sx < vx || sx >= vx + vw || sy < VIEW_Y || sy >= VIEW_Y + VIEW_H)
        return 0;
    int tsz = tile_px_size();
    int wx = cam_px + ((sx - vx) * 16) / tsz;
    int wy = cam_py + ((sy - VIEW_Y) * 16) / tsz;
    int tx = wx >> 4;
    int ty = wy >> 4;
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return 0;
    *otx = tx;
    *oty = ty;
    return 1;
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

/* ---------------- Main City Map Rendering (Day/Night, Lights, Weather, Scale2x) ---------------- */
static void draw_city_viewport(px_t *fb) {
    int vx = view_x(), vw = view_w();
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
    int vis_tx = (vw / tsz) + 2;
    int vis_ty = (VIEW_H / tsz) + 2;
    int blink_bolt = ((anim_frame >> 4) & 1);
    int night_on = (mp_gfx_night_factor() > 24 || mp_gfx_get_phase() == 1 || mp_gfx_get_phase() == 3);

    for (int gy = 0; gy <= vis_ty; gy++) {
        int ty = ty0 + gy;
        int py = VIEW_Y + off_y + gy * tsz;
        if (ty < 0 || ty >= WORLD_Y || py >= VIEW_Y + VIEW_H || py + tsz <= VIEW_Y) continue;
        for (int gx = 0; gx <= vis_tx; gx++) {
            int tx = tx0 + gx;
            int px = vx + off_x + gx * tsz;
            if (tx < 0 || tx >= WORLD_X || px >= vx + vw || px + tsz <= vx) continue;
            unsigned short cell = (unsigned short)Map[tx][ty];
            int tid = cell & LOMASK;
            int is_lit = 0;
            if (blink_bolt && (cell & ZONEBIT) && !(cell & PWRBIT)) {
                tid = LIGHTNINGBOLT;
                is_lit = 1;
            } else if (night_on && ((cell & PWRBIT) || (tid >= FIRE && tid <= LASTFIRE))) {
                if (tid >= ROADS || (tid >= FIRE && tid <= LASTFIRE)) is_lit = 1;
            }

            mp_blit_tile(fb, px, py, tid, is_lit, zoom_mode, vx, VIEW_Y, vw, VIEW_H);

            if (cur_overlay != OV_NONE) {
                px_t oc = 0;
                if (get_overlay_tint(tx, ty, &oc)) {
                    int rx0 = px < vx ? vx : px;
                    int ry0 = py < VIEW_Y ? VIEW_Y : py;
                    int rx1 = px + tsz > vx + vw ? vx + vw : px + tsz;
                    int ry1 = py + tsz > VIEW_Y + VIEW_H ? VIEW_Y + VIEW_H : py + tsz;
                    if (rx1 > rx0 && ry1 > ry0) gfx_fill_a(rx0, ry0, rx1 - rx0, ry1 - ry0, oc, 110);
                }
            }
        }
    }

    mp_draw_sprites_modern(fb, cam_px, cam_py, zoom_mode, shake_x, shake_y, vx, VIEW_Y, vw, VIEW_H);
    mp_draw_weather_fx(fb, vx, VIEW_Y, vw, VIEW_H, anim_frame);

    /* Live tool footprint preview + floating cost pill */
    int ptx = (hover_tx >= 0) ? hover_tx : (show_cursor ? cur_tx : -1);
    int pty = (hover_ty >= 0) ? hover_ty : (show_cursor ? cur_ty : -1);
    if (ptx >= 0 && pty >= 0 && UI_TOOLS[cur_tool].sim_state >= 0) {
        const ui_tool_t *ut = &UI_TOOLS[cur_tool];
        int bx = ptx - ut->offset;
        int by = pty - ut->offset;
        int sx = vx + ((bx * 16 - cam_px) * tsz) / 16;
        int sy = VIEW_Y + ((by * 16 - cam_py) * tsz) / 16;
        int sw = ut->size * tsz;
        int sh = ut->size * tsz;
        int rx0 = sx < vx ? vx : sx;
        int ry0 = sy < VIEW_Y ? VIEW_Y : sy;
        int rx1 = sx + sw > vx + vw ? vx + vw : sx + sw;
        int ry1 = sy + sh > VIEW_Y + VIEW_H ? VIEW_Y + VIEW_H : sy + sh;
        if (rx1 > rx0 && ry1 > ry0) {
            int cost = (int)costOf[ut->sim_state];
            int ok_funds = (TotalFunds >= cost);
            px_t fc = ok_funds ? ut->accent : RGB(255, 65, 65);
            gfx_fill_a(rx0, ry0, rx1 - rx0, ry1 - ry0, fc, 76);
            draw_rect_outline(rx0, ry0, rx1 - rx0, ry1 - ry0, fc);
            if (rx1 - rx0 > 4 && ry1 - ry0 > 4)
                draw_rect_outline(rx0 + 1, ry0 + 1, rx1 - rx0 - 2, ry1 - ry0 - 2, RGB(255, 255, 255));
            if (cost > 0) {
                char cb[16];
                snprintf(cb, sizeof cb, "$%d", cost);
                int cw = (int)strlen(cb) * 6 + 8;
                int cx = rx0;
                int cy = (ry0 >= VIEW_Y + 18) ? (ry0 - 16) : (ry1 + 3);
                if (cx + cw > vx + vw - 2) cx = vx + vw - cw - 2;
                gfx_rrect(cx, cy, cw, 14, 4, RGB(14, 20, 32), 230);
                draw_mini_str(cx + 4, cy + 4, cb, ok_funds ? RGB(255, 224, 96) : RGB(255, 96, 96));
            }
        }
    }

    /* Highlight queried tile */
    if (mp_query_active && cur_tool == UITOOL_QUERY) {
        int sx = vx + ((mp_query_tx * 16 - cam_px) * tsz) / 16;
        int sy = VIEW_Y + ((mp_query_ty * 16 - cam_py) * tsz) / 16;
        if (sx >= vx && sy >= VIEW_Y && sx + tsz <= vx + vw && sy + tsz <= VIEW_Y + VIEW_H) {
            draw_rect_outline(sx, sy, tsz, tsz, RGB(255, 255, 80));
        }
    }

    /* Floating compact pill when both panels are collapsed (Fullscreen mode) */
    if (!show_left && !show_right) {
        const ui_theme_t *th = TH();
        int fx = vx + vw - 156, fy = VIEW_Y + VIEW_H - 32;
        gfx_rrect(fx, fy, 148, 26, 8, th->panel, 225);
        gfx_rrect_outline(fx, fy, 148, 26, 8, 1, th->bdr_hi);
        draw_mini_str_c(fx + 74, fy + 10, "Plein Ecran [ZR]", th->cyan);
    }
}

/* ---------------- Top Status Bar (Collapsible Chevrons + Time/Weather + Undo + Speed) ---------------- */
static void draw_top_bar(void) {
    const ui_theme_t *th = TH();
    gfx_vgrad(0, 0, GFX_W, TOP_H, th->bar_hi, th->bar_lo);
    gfx_fill(0, TOP_H - 1, GFX_W, 1, th->bdr);

    /* Left collapse chevron [<<] / [>>] */
    gfx_rrect(4, 5, 26, 24, 5, show_left ? th->card : th->accent, 255);
    draw_rect_outline(4, 5, 26, 24, show_left ? th->bdr : th->bdr_hi);
    draw_mini_str_c(17, 14, show_left ? "<<" : ">>", show_left ? th->txt : RGB(255,255,255));

    int year  = StartingYear + (int)(CityTime / 48);
    int month = (int)((CityTime % 48) >> 2);
    char buf[64];

    /* City Name (truncated cleanly if long) */
    snprintf(buf, sizeof buf, "%.13s", mp_city_name);
    gfx_text(&font_small, 36, 22, buf, th->txt);

    /* Date */
    snprintf(buf, sizeof buf, "%s %d", mp_month_fr(month), year);
    draw_mini_str(150, 14, buf, th->cyan);

    /* Funds */
    snprintf(buf, sizeof buf, "$%ld", (long)TotalFunds);
    px_t fcol = (TotalFunds < 500) ? th->red : th->gold;
    gfx_text(&font_small, 220, 22, buf, fcol);

    /* Population */
    snprintf(buf, sizeof buf, "Pop:%ld", (long)CityPop);
    gfx_text(&font_small, 326, 22, buf, th->green);

    /* Time + Weather interactive pill (x=446..560) */
    snprintf(buf, sizeof buf, "%s | %s", mp_gfx_time_label(), mp_gfx_weather_label());
    int ph = mp_gfx_get_phase();
    px_t tw_bg = (ph == 2) ? RGB(24, 34, 68) : (ph == 1 || ph == 3) ? RGB(82, 50, 32) : th->card;
    px_t tw_fg = (ph == 2 || ph == 1 || ph == 3) ? RGB(255, 232, 165) : th->txt;
    gfx_rrect(446, 5, 114, 24, 6, tw_bg, 255);
    draw_rect_outline(446, 5, 114, 24, th->bdr);
    draw_mini_str_c(503, 14, buf, tw_fg);

    /* Undo tactile pill (x=566..626) */
    int uc = mp_undo_count();
    snprintf(buf, sizeof buf, "<- %d", uc);
    gfx_rrect(566, 5, 60, 24, 6, uc > 0 ? RGB(130, 82, 24) : th->card, 255);
    draw_rect_outline(566, 5, 60, 24, uc > 0 ? RGB(250, 195, 95) : th->bdr);
    draw_mini_str_c(596, 14, buf, uc > 0 ? RGB(255, 248, 220) : th->sub);

    /* Speed Buttons (x=632..816) */
    static const char *const spd_lbl[4] = { "||", ">", ">>", ">>>" };
    int cur_spd = sim_paused ? 0 : SimSpeed;
    for (int i = 0; i < 4; i++) {
        int bx = 632 + i * 46;
        int sel = (cur_spd == i);
        gfx_rrect(bx, 5, 43, 24, 5, sel ? th->accent : th->card, 255);
        draw_rect_outline(bx, 5, 43, 24, sel ? th->bdr_hi : th->bdr);
        draw_mini_str_c(bx + 21, 14, spd_lbl[i], sel ? RGB(255, 255, 255) : th->sub);
    }

    /* Right collapse chevron [>>] / [<<] */
    gfx_rrect(824, 5, 26, 24, 5, show_right ? th->card : th->accent, 255);
    draw_rect_outline(824, 5, 26, 24, show_right ? th->bdr : th->bdr_hi);
    draw_mini_str_c(837, 14, show_right ? ">>" : "<<", show_right ? th->txt : RGB(255,255,255));
}

/* ---------------- Left Tool Dock (Collapsible) ---------------- */
static void draw_tool_dock(px_t *fb) {
    if (!show_left) return;
    const ui_theme_t *th = TH();
    gfx_fill(0, VIEW_Y, LEFT_W, VIEW_H, th->panel);
    gfx_fill(LEFT_W - 1, VIEW_Y, 1, VIEW_H, th->bdr);

    for (int i = 0; i < UITOOL_COUNT; i++) {
        int col = i & 1, row = i >> 1;
        int bx = 3 + col * 61;
        int by = VIEW_Y + 4 + row * 46;
        int bw = 58, bh = 43;
        int sel = (cur_tool == i);
        const ui_tool_t *ut = &UI_TOOLS[i];

        px_t bg = sel ? th->card_sel : th->card;
        gfx_rrect(bx, by, bw, bh, 6, bg, 255);
        if (sel) gfx_rrect_outline(bx, by, bw, bh, 6, 2, ut->accent);
        else     draw_rect_outline(bx, by, bw, bh, th->bdr);

        mp_blit_icon_16(fb, bx + 4, by + 5, ut->icon_tile);
        draw_rect_outline(bx + 3, by + 4, 18, 18, ut->accent);

        const char *cstr = ut->cost_str;
        if (i == UITOOL_ZOOM) {
            cstr = (zoom_mode == 0) ? "0.5x" : ((zoom_mode == 1) ? "1x" : "2x");
        }
        draw_mini_str(bx + 24, by + 9, cstr, th->gold);
        draw_mini_str_c(bx + bw / 2, by + 29, ut->label, sel ? th->txt : th->sub);
    }
}

/* ---------------- Right Sidebar (Minimap, Overlays, RCI, 6 Action Buttons) ---------------- */
static void draw_minimap(px_t *fb) {
    const ui_theme_t *th = TH();
    draw_rect_outline(MMAP_X - 1, MMAP_Y - 1, MMAP_W + 2, MMAP_H + 2, th->bdr_hi);
    int night = mp_gfx_night_factor();
    for (int y = 0; y < WORLD_Y; y++) {
        px_t *dp = fb + (MMAP_Y + y) * GFX_W + MMAP_X;
        for (int x = 0; x < WORLD_X; x++) {
            unsigned short cell = (unsigned short)Map[x][y];
            int tid = cell & LOMASK;
            px_t c;
            if (mp_prefs.pal_modern && tid == DIRT) {
                c = mp_pal_base[0];
            } else if (mp_prefs.pal_modern && tid >= 2 && tid <= 20) {
                c = mp_pal_base[3];
            } else if (mp_prefs.pal_modern && tid >= 21 && tid <= 39) {
                c = mp_pal_base[8];
            } else {
                c = mp_tile_avg565[tid];
                if (night > 24) {
                    if ((cell & PWRBIT) && tid >= ROADS) c = gfx_mix(c, RGB(255, 224, 120), night >> 1);
                    else                                 c = gfx_mix(c, RGB(14, 22, 48), (night * 2) / 3);
                }
            }
            if (cur_overlay != OV_NONE) {
                px_t oc = 0;
                if (get_overlay_tint(x, y, &oc)) c = gfx_mix(c, oc, 190);
            }
            dp[x] = c;
        }
    }

    int tsz = tile_px_size();
    int vx = cam_px >> 4;
    int vy = cam_py >> 4;
    int vw = (view_w() + tsz - 1) / tsz;
    int vh = (VIEW_H + tsz - 1) / tsz;
    if (vx < 0) vx = 0;
    if (vy < 0) vy = 0;
    if (vx + vw > WORLD_X) vw = WORLD_X - vx;
    if (vy + vh > WORLD_Y) vh = WORLD_Y - vy;
    if (vw > 1 && vh > 1) draw_rect_outline(MMAP_X + vx, MMAP_Y + vy, vw, vh, RGB(255, 255, 255));
}

static void draw_demand_bar(int x, int y, int h, int val, px_t col, const char *lbl) {
    const ui_theme_t *th = TH();
    int mid = y + h / 2;
    gfx_fill(x, y, 22, h, th->card);
    draw_rect_outline(x, y, 22, h, th->bdr);
    gfx_fill(x + 1, mid, 20, 1, th->sub);
    int clamped = val;
    if (clamped > 2000) clamped = 2000;
    if (clamped < -2000) clamped = -2000;
    int bh = (clamped * (h / 2 - 2)) / 2000;
    if (bh > 0)      gfx_fill(x + 3, mid - bh, 16, bh, col);
    else if (bh < 0) gfx_fill(x + 3, mid + 1, 16, -bh, col);
    draw_mini_str_c(x + 11, y + h + 3, lbl, col);
}

static void draw_right_sidebar(px_t *fb) {
    if (!show_right) return;
    const ui_theme_t *th = TH();
    gfx_fill(RIGHT_X, VIEW_Y, RIGHT_W, VIEW_H, th->panel);
    gfx_fill(RIGHT_X, VIEW_Y, 1, VIEW_H, th->bdr);

    draw_minimap(fb);

    /* 8 Overlay pills (2 cols x 4 rows) at y=144..228 */
    for (int i = 0; i < OV_COUNT; i++) {
        int c = i & 1, r = i >> 1;
        int bx = RIGHT_X + 6 + c * 61;
        int by = 144 + r * 22;
        int sel = (cur_overlay == i);
        gfx_rrect(bx, by, 58, 19, 4, sel ? th->accent : th->card, 255);
        draw_rect_outline(bx, by, 58, 19, sel ? th->bdr_hi : th->bdr);
        draw_mini_str_c(bx + 29, by + 6, OV_LABELS[i], sel ? RGB(255, 255, 255) : th->sub);
    }

    /* R/C/I Demand Meter at y=236..304 */
    draw_mini_str_c(RIGHT_X + RIGHT_W / 2, 236, "DEMANDE R/C/I", th->sub);
    draw_demand_bar(RIGHT_X + 18, 247, 48, RValve, RGB(58, 212, 92),  "R");
    draw_demand_bar(RIGHT_X + 55, 247, 48, CValve, RGB(58, 146, 248), "C");
    draw_demand_bar(RIGHT_X + 92, 247, 48, IValve, RGB(238, 198, 48), "I");

    /* 6 Modern Action Buttons (2 cols x 3 rows) at y=316..446 */
    static const char *const act_lbl[6] = {
        "Budget", "Graphes", "Maire", "Catast.", "Sauver", "Menu"
    };
    static const px_t act_col[6] = {
        RGB(38, 114, 68), RGB(26, 112, 152),
        RGB(44, 86, 162), RGB(142, 48, 48),
        RGB(148, 96, 32), RGB(84, 58, 144)
    };
    for (int i = 0; i < 6; i++) {
        int c = i & 1, r = i >> 1;
        int bx = RIGHT_X + 6 + c * 61;
        int by = 316 + r * 44;
        gfx_rrect(bx, by, 58, 38, 7, act_col[i], 255);
        gfx_rrect_outline(bx, by, 58, 38, 7, 1, gfx_mix(act_col[i], RGB(255, 255, 255), 80));
        draw_mini_str_c(bx + 29, by + 16, act_lbl[i], RGB(255, 255, 255));
    }
}

static void draw_bottom_ticker(void) {
    const ui_theme_t *th = TH();
    gfx_fill(0, BOT_Y, GFX_W, BOT_H, th->bar_lo);
    gfx_fill(0, BOT_Y, GFX_W, 1, th->bdr);
    px_t col = mp_query_active ? th->cyan : th->gold;
    draw_mini_str(10, BOT_Y + 9, mp_ticker_msg, col);
    draw_mini_str(GFX_W - 224, BOT_Y + 9, "ZR:PleinEcran | X:Zoom | +:Menu", th->sub);
}

/* ---------------- Modal UI Primitives ---------------- */
static void draw_modal_bg(int x, int y, int w, int h, const char *title) {
    const ui_theme_t *th = TH();
    gfx_dim_target();
    gfx_rrect(x, y, w, h, 14, th->modal_bg, 250);
    gfx_rrect_outline(x, y, w, h, 14, 2, th->bdr_hi);
    gfx_text_c(&font_title, x + w / 2, y + 34, title, th->gold);
    gfx_fill(x + 22, y + 46, w - 44, 1, th->bdr);
}

static void draw_btn(int x, int y, int w, int h, const char *label, px_t bg, px_t border) {
    gfx_rrect(x, y, w, h, 8, bg, 255);
    gfx_rrect_outline(x, y, w, h, 8, 2, border);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 6, label, RGB(255, 255, 255));
}

static void draw_opt_btn(int x, int y, int w, int h, const char *label, int active) {
    const ui_theme_t *th = TH();
    px_t bg = active ? th->accent : th->card;
    px_t bd = active ? th->bdr_hi : th->bdr;
    px_t fg = active ? RGB(255, 255, 255) : th->txt;
    gfx_rrect(x, y, w, h, 7, bg, 255);
    gfx_rrect_outline(x, y, w, h, 7, 1, bd);
    draw_mini_str_c(x + w / 2, y + h / 2 - 3, label, fg);
}

/* ---------------- Modal: Title Screen (Modernized with Skyline, Auto-Save & Quick Toggles) ---------------- */
static void draw_title_modal(void) {
    const ui_theme_t *th = TH();
    if (mp_prefs.theme_light) gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(212, 228, 248), C24(238, 244, 252));
    else                      gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 26, 52), C24(7, 12, 24));

    /* Stylized modern city skyline silhouette in background */
    px_t sky_col = mp_prefs.theme_light ? RGB(186, 206, 232) : RGB(18, 30, 52);
    static const uint8_t bld_h[28] = {
        48,82,60,115,74,40,96,132,68,52,108,88,44,124,90,62,110,72,48,128,84,56,98,118,64,78,50,92
    };
    for (int i = 0; i < 28; i++) {
        int bx = i * 31, bh = bld_h[i];
        gfx_fill(bx, GFX_H - bh, 27, bh, sky_col);
        if (!mp_prefs.theme_light) {
            for (int wy = GFX_H - bh + 8; wy < GFX_H - 12; wy += 12) {
                for (int wx = bx + 5; wx < bx + 22; wx += 7) {
                    if (((wx + wy + i) & 3) != 0) gfx_fill(wx, wy, 3, 5, RGB(248, 212, 92));
                }
            }
        }
    }

    gfx_rrect(92, 22, 670, 436, 16, th->modal_bg, 242);
    gfx_rrect_outline(92, 22, 670, 436, 16, 2, th->bdr_hi);

    gfx_text_c(&font_big, 427, 76, "MICROPOLIS PRO", th->gold);
    gfx_text_c(&font_small, 427, 102, "Edition Moderne v2.0  -  Jour/Nuit, Meteo, Graphes, Conseillers & Audio 48 kHz", th->cyan);

    /* Quick appearance & city name bar */
    char nb[64];
    snprintf(nb, sizeof nb, "Ville : %s [>]", mp_city_name);
    draw_opt_btn(126, 118, 206, 30, nb, 0);
    draw_opt_btn(342, 118, 186, 30, mp_prefs.theme_light ? "Theme : Clair" : "Theme : Sombre Pro", 1);
    draw_opt_btn(538, 118, 190, 30, mp_prefs.pal_modern ? "Tuiles : Moderne HD" : "Tuiles : 1989 Retro", 1);

    /* Difficulty selector pills */
    static const char *const dlbl[3] = { "Facile ($20 000)", "Moyen ($10 000)", "Difficile ($5 000)" };
    for (int i = 0; i < 3; i++) {
        int bx = 126 + i * 204;
        int sel = (title_diff == i);
        draw_btn(bx, 162, 194, 36, dlbl[i],
                 sel ? th->accent : RGB(44, 56, 78),
                 sel ? RGB(180, 230, 255) : th->bdr);
    }

    /* Continue Auto-Save button (if present) + Main actions */
    char ainfo[64] = "";
    int has_auto = mp_sim_slot_exists(0, ainfo, (int)sizeof ainfo);
    if (has_auto) {
        char lbl[96];
        snprintf(lbl, sizeof lbl, "Continuer Auto-Save (%s)", ainfo);
        draw_btn(157, 212, 540, 42, lbl, RGB(28, 134, 152), RGB(130, 235, 250));
        draw_btn(157, 264, 540, 42, "Nouvelle Ville Aleatoire", RGB(38, 136, 74), RGB(140, 240, 170));
        draw_btn(157, 316, 540, 42, "8 Scenarios Classiques (Tokyo, San Francisco, Rio...)", RGB(48, 92, 174), RGB(148, 204, 255));
        draw_btn(157, 368, 540, 42, "Charger une Ville (6 emplacements + Auto-Save)", RGB(132, 86, 36), RGB(242, 196, 115));
    } else {
        draw_btn(157, 218, 540, 48, "Nouvelle Ville Aleatoire", RGB(38, 136, 74), RGB(140, 240, 170));
        draw_btn(157, 278, 540, 48, "8 Scenarios Classiques (Tokyo, San Francisco, Rio...)", RGB(48, 92, 174), RGB(148, 204, 255));
        draw_btn(157, 338, 540, 48, "Charger une Ville (6 emplacements)", RGB(132, 86, 36), RGB(242, 196, 115));
    }

    draw_mini_str_c(427, 434, "Stylet: Construire / Tracer | ZR: Plein Ecran | Stick: Carte | HOME: Quitter", th->sub);
}

/* ---------------- Modal: Main Menu & Modern Settings Hub ---------------- */
static void draw_menu_modal(void) {
    const ui_theme_t *th = TH();
    draw_modal_bg(92, 26, 670, 428, "MENU & REGLAGES MODERNES");

    /* Top 4 navigation actions (2x2) */
    draw_btn(116, 84,  306, 38, "Reprendre la partie", RGB(38, 132, 74), RGB(140, 240, 170));
    draw_btn(432, 84,  306, 38, "Sauver / Charger (6+Auto)", RGB(44, 96, 174), RGB(150, 206, 255));
    draw_btn(116, 130, 306, 38, "Nouvelle Ville Aleatoire", RGB(128, 94, 34), RGB(240, 205, 118));
    draw_btn(432, 130, 306, 38, "8 Scenarios Classiques", RGB(84, 58, 146), RGB(188, 168, 250));

    draw_mini_str(116, 180, "GRAPHISMES & AMBIANCE :", th->cyan);
    static const char *const tm_lbl[4] = { "Cycle : Auto", "Cycle : Jour", "Cycle : Soir", "Cycle : Nuit" };
    static const char *const wx_lbl[5] = { "Meteo : Auto", "Meteo : Soleil", "Meteo : Nuages", "Meteo : Pluie", "Meteo : Orage" };
    draw_opt_btn(116, 194, 200, 34, mp_prefs.theme_light ? "Theme UI : Clair" : "Theme UI : Sombre", 1);
    draw_opt_btn(326, 194, 200, 34, mp_prefs.pal_modern ? "Palette : Moderne HD" : "Palette : 1989 Retro", 1);
    draw_opt_btn(536, 194, 202, 34, mp_prefs.smooth_2x ? "Lissage 2x : OUI" : "Lissage 2x : NON", mp_prefs.smooth_2x);

    draw_opt_btn(116, 236, 306, 34, tm_lbl[mp_prefs.time_mode & 3], 1);
    draw_opt_btn(432, 236, 306, 34, wx_lbl[mp_prefs.weather_mode % 5], 1);

    draw_mini_str(116, 282, "AUDIO & CONFORT :", th->cyan);
    draw_opt_btn(116, 296, 150, 34, mp_prefs.music_on ? "Musique : OUI" : "Musique : NON", mp_prefs.music_on);
    draw_opt_btn(274, 296, 150, 34, UserSoundOn ? "Effets SFX : OUI" : "Effets SFX : NON", UserSoundOn);
    draw_opt_btn(432, 296, 150, 34, autoBulldoze ? "Auto-Raser : OUI" : "Auto-Raser : NON", autoBulldoze);
    draw_opt_btn(590, 296, 148, 34, mp_prefs.auto_save ? "Auto-Save : OUI" : "Auto-Save : NON", mp_prefs.auto_save);

    draw_opt_btn(116, 342, 306, 32, (show_left || show_right) ? "Passer en Plein Ecran [ZR]" : "Afficher les Panneaux [ZR]", 0);
    char nb[64];
    snprintf(nb, sizeof nb, "Renommer : %s [>]", mp_city_name);
    draw_opt_btn(432, 342, 306, 32, nb, 0);

    draw_btn(217, 392, 420, 42, "Quitter vers le Homebrew Menu", RGB(148, 46, 46), RGB(248, 142, 142));
}

/* ---------------- Modal: 8 Classic Scenarios ---------------- */
static void draw_scenarios_modal(void) {
    const ui_theme_t *th = TH();
    draw_modal_bg(92, 34, 670, 412, "8 SCENARIOS CLASSIQUES MICROPOLIS");
    for (int i = 0; i < MP_NUM_SNROS; i++) {
        int c = i & 1, r = i >> 1;
        int bx = 114 + c * 318;
        int by = 94 + r * 72;
        gfx_rrect(bx, by, 306, 62, 8, th->card, 255);
        draw_rect_outline(bx, by, 306, 62, th->bdr_hi);
        gfx_text(&font_small, bx + 12, by + 24, mp_snros[i].title, th->gold);
        draw_mini_str(bx + 12, by + 40, mp_snros[i].desc, th->sub);
    }
    draw_btn(327, 396, 200, 36, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

/* ---------------- Modal: Budget, Taxes & Municipal Bonds (Loans) ---------------- */
static void draw_budget_modal(void) {
    const ui_theme_t *th = TH();
    UpdateBudget();
    draw_modal_bg(82, 34, 690, 412, "BUDGET, IMPOTS & EMPRUNTS BANCAIRES");

    char line[96];
    /* Left column: Taxes & Public Services */
    snprintf(line, sizeof line, "Taux d'impots : %d%%", CityTax);
    gfx_text(&font_small, 110, 116, line, th->gold);
    draw_btn(324, 92, 40, 32, "-", RGB(130, 52, 52), RGB(236, 140, 140));
    draw_btn(372, 92, 40, 32, "+", RGB(44, 126, 68), RGB(140, 236, 166));

    snprintf(line, sizeof line, "Routes : %d%% ($%ld)", (int)(roadPercent * 100.0f + 0.5f), (long)RoadSpend);
    gfx_text(&font_small, 110, 162, line, th->txt);
    draw_btn(324, 138, 40, 32, "-", RGB(65, 78, 102), th->bdr_hi);
    draw_btn(372, 138, 40, 32, "+", RGB(65, 78, 102), th->bdr_hi);

    snprintf(line, sizeof line, "Pompiers : %d%% ($%ld)", (int)(firePercent * 100.0f + 0.5f), (long)FireSpend);
    gfx_text(&font_small, 110, 208, line, th->red);
    draw_btn(324, 184, 40, 32, "-", RGB(65, 78, 102), th->bdr_hi);
    draw_btn(372, 184, 40, 32, "+", RGB(65, 78, 102), th->bdr_hi);

    snprintf(line, sizeof line, "Police : %d%% ($%ld)", (int)(policePercent * 100.0f + 0.5f), (long)PoliceSpend);
    gfx_text(&font_small, 110, 254, line, th->cyan);
    draw_btn(324, 230, 40, 32, "-", RGB(65, 78, 102), th->bdr_hi);
    draw_btn(372, 230, 40, 32, "+", RGB(65, 78, 102), th->bdr_hi);

    QUAD loan_int = (QUAD)(mp_loan_count * MP_LOAN_INT);
    QUAD expenses = RoadSpend + FireSpend + PoliceSpend + loan_int;
    QUAD flow     = TaxFund - expenses;
    gfx_rrect(108, 278, 308, 96, 8, th->card, 255);
    draw_rect_outline(108, 278, 308, 96, th->bdr);
    snprintf(line, sizeof line, "Recettes fiscales : +$%ld / an", (long)TaxFund);
    draw_mini_str(120, 290, line, th->green);
    snprintf(line, sizeof line, "Depenses + Interets: -$%ld / an", (long)expenses);
    draw_mini_str(120, 308, line, th->red);
    snprintf(line, sizeof line, "Bilan annuel net : %+ld / an", (long)flow);
    gfx_text(&font_small, 120, 342, line, flow >= 0 ? th->green : th->red);
    snprintf(line, sizeof line, "Tresorerie : $%ld", (long)TotalFunds);
    draw_mini_str(120, 358, line, th->gold);

    /* Right column: Municipal Bonds / Loans */
    gfx_fill(432, 92, 1, 282, th->bdr);
    gfx_text(&font_small, 450, 114, "BANQUE MUNICIPALE (EMPRUNTS)", th->cyan);
    gfx_rrect(448, 126, 300, 108, 8, th->card, 255);
    draw_rect_outline(448, 126, 300, 108, th->bdr);

    snprintf(line, sizeof line, "Obligations actives : %d / %d", mp_loan_count, MP_MAX_LOANS);
    gfx_text(&font_small, 462, 152, line, mp_loan_count > 0 ? th->gold : th->green);
    snprintf(line, sizeof line, "Dette totale : $%d", mp_loan_count * MP_LOAN_AMOUNT);
    draw_mini_str(462, 170, line, th->txt);
    snprintf(line, sizeof line, "Interets annuels (5%%) : $%d / an", mp_loan_count * MP_LOAN_INT);
    draw_mini_str(462, 188, line, mp_loan_count > 0 ? th->red : th->sub);
    draw_mini_str(462, 210, "Pret immediat de $10 000 par tranche.", th->sub);

    draw_btn(448, 248, 300, 42, "Emprunter +$10 000 (5%/an)",
             mp_loan_count < MP_MAX_LOANS ? RGB(36, 126, 74) : RGB(60, 68, 82),
             mp_loan_count < MP_MAX_LOANS ? RGB(135, 240, 172) : th->bdr);
    draw_btn(448, 300, 300, 42, "Rembourser -$10 000",
             (mp_loan_count > 0 && TotalFunds >= MP_LOAN_AMOUNT) ? RGB(44, 96, 176) : RGB(60, 68, 82),
             (mp_loan_count > 0 && TotalFunds >= MP_LOAN_AMOUNT) ? RGB(150, 210, 255) : th->bdr);

    draw_btn(327, 392, 200, 38, "Fermer [A / B]", th->accent, th->bdr_hi);
}

/* ---------------- Modal: Interactive 10 / 120 Year Historical Graphs ---------------- */
static void draw_graphs_modal(px_t *fb) {
    const ui_theme_t *th = TH();
    draw_modal_bg(62, 28, 730, 424, "GRAPHIQUES HISTORIQUES DE LA VILLE");

    /* Scale toggle pills (10 ans / 120 ans) */
    draw_opt_btn(84,  84, 130, 28, "Echelle : 10 ans",  !graph_120yr);
    draw_opt_btn(222, 84, 130, 28, "Echelle : 120 ans", graph_120yr);

    static const char *const snames[6] = { "Resid.", "Comm.", "Indus.", "Argent", "Crime", "Pollut" };
    static const px_t scols[6] = {
        RGB(56, 224, 98),  RGB(62, 152, 252), RGB(248, 212, 58),
        RGB(56, 220, 232), RGB(246, 76, 76),  RGB(186, 108, 252)
    };
    const short *sbufs[6] = { ResHis, ComHis, IndHis, MoneyHis, CrimeHis, PollutionHis };

    /* 6 series legend toggle pills */
    for (int i = 0; i < 6; i++) {
        int bx = 368 + i * 68;
        int on = (graph_mask >> i) & 1;
        gfx_rrect(bx, 84, 63, 28, 6, on ? scols[i] : th->card, on ? 230 : 255);
        draw_rect_outline(bx, 84, 63, 28, on ? RGB(255, 255, 255) : th->bdr);
        draw_mini_str_c(bx + 31, 95, snames[i], on ? RGB(10, 14, 22) : th->sub);
    }

    /* Plot area */
    int gx = 92, gy = 124, gw = 672, gh = 226;
    gfx_rrect(gx, gy, gw, gh, 8, mp_prefs.theme_light ? RGB(255, 255, 255) : RGB(10, 15, 26), 255);
    draw_rect_outline(gx, gy, gw, gh, th->bdr);

    /* Horizontal & vertical grid lines */
    for (int i = 1; i <= 3; i++) {
        int ly = gy + (gh * i) / 4;
        gfx_fill(gx + 1, ly, gw - 2, 1, th->bdr);
    }
    for (int i = 1; i <= 5; i++) {
        int lx = gx + (gw * i) / 6;
        gfx_fill(lx, gy + 1, 1, gh - 2, th->bdr);
    }

    int base_off = graph_120yr ? 120 : 0;
    /* Find global max across active series for clean auto-scaling */
    int vmax = 32;
    for (int s = 0; s < 6; s++) {
        if (!((graph_mask >> s) & 1) || !sbufs[s]) continue;
        for (int i = 0; i < 120; i++) {
            int v = sbufs[s][base_off + i];
            if (v > vmax) vmax = v;
        }
    }

    /* Plot curves from oldest (i=119, left) to newest (i=0, right) */
    for (int s = 0; s < 6; s++) {
        if (!((graph_mask >> s) & 1) || !sbufs[s]) continue;
        int prev_x = -1, prev_y = -1;
        for (int k = 0; k < 120; k++) {
            int idx = base_off + (119 - k);
            int v = sbufs[s][idx];
            if (v < 0) v = 0;
            int px = gx + 6 + (k * (gw - 12)) / 119;
            int py = gy + gh - 8 - (v * (gh - 16)) / vmax;
            if (prev_x >= 0) {
                mp_draw_line(fb, prev_x, prev_y, px, py, scols[s], gx + 1, gy + 1, gx + gw - 1, gy + gh - 1);
                mp_draw_line(fb, prev_x, prev_y + 1, px, py + 1, scols[s], gx + 1, gy + 1, gx + gw - 1, gy + gh - 1);
            }
            prev_x = px; prev_y = py;
        }
    }

    /* Axis labels & current KPI strip */
    draw_mini_str(gx + 6, gy + 6, graph_120yr ? "120 ans (Ancien -> Present)" : "10 ans (Ancien -> Present)", th->sub);
    char kpi[112];
    snprintf(kpi, sizeof kpi, "Actuel -> R:%d  C:%d  I:%d  |  Crime:%d  Pollut:%d  Trafic:%d  Val.Fonc:%d",
             (int)ResPop, (int)ComPop, (int)IndPop, (int)CrimeAverage, (int)PolluteAverage, (int)TrafficAverage, (int)LVAverage);
    draw_mini_str_c(427, 364, kpi, th->txt);

    draw_btn(327, 396, 200, 38, "Fermer [A / B]", th->accent, th->bdr_hi);
}

/* ---------------- Modal: Mayor Evaluation & 4 Smart French Advisors ---------------- */
static void draw_mayor_modal(void) {
    const ui_theme_t *th = TH();
    draw_modal_bg(62, 28, 730, 424, "EVALUATION DU MAIRE & CONSEILLERS");

    /* Left Card: Approval, Score, Class, Infrastructure Counts */
    gfx_rrect(84, 86, 310, 294, 10, th->card, 255);
    draw_rect_outline(84, 86, 310, 294, th->bdr);

    char b[96];
    gfx_text(&font_small, 98, 110, "POPULARITE & SCORE", th->cyan);
    snprintf(b, sizeof b, "Approbation : %d%% OUI", CityYes);
    gfx_text(&font_small, 98, 136, b, CityYes >= 50 ? th->green : th->red);
    /* Approval bar */
    gfx_rrect(98, 144, 282, 12, 4, th->panel, 255);
    int aw = (282 * CityYes) / 100;
    if (aw > 2) gfx_rrect(98, 144, aw, 12, 4, CityYes >= 50 ? th->green : th->red, 255);

    snprintf(b, sizeof b, "Score : %d / 1000 (%+d)", CityScore, deltaCityScore);
    gfx_text(&font_small, 98, 180, b, th->gold);
    snprintf(b, sizeof b, "Statut : %s | Val: $%ld", mp_class_fr(CityClass), (long)CityAssValue);
    draw_mini_str(98, 192, b, th->txt);

    gfx_fill(98, 208, 282, 1, th->bdr);
    draw_mini_str(98, 216, "INFRASTRUCTURES :", th->cyan);
    snprintf(b, sizeof b, "Zones R:%d  C:%d  I:%d", ResZPop, ComZPop, IndZPop);
    draw_mini_str(98, 232, b, th->txt);
    snprintf(b, sizeof b, "Centrales: %d Charb. / %d Nucl.", CoalPop, NuclearPop);
    draw_mini_str(98, 246, b, th->txt);
    snprintf(b, sizeof b, "Zones alimentees: %d | Coupees: %d", PwrdZCnt, unPwrdZCnt);
    draw_mini_str(98, 260, b, unPwrdZCnt > 0 ? th->red : th->green);
    snprintf(b, sizeof b, "Police:%d  Pompiers:%d  Stades:%d", PolicePop, FireStPop, StadiumPop);
    draw_mini_str(98, 274, b, th->txt);
    snprintf(b, sizeof b, "Routes:%d  Rails:%d  Ports:%d  Aero:%d", RoadTotal, RailTotal, PortPop, APortPop);
    draw_mini_str(98, 288, b, th->txt);

    gfx_fill(98, 304, 282, 1, th->bdr);
    draw_mini_str(98, 312, "TOP PROBLEMES CITOYENS :", th->gold);
    for (int i = 0; i < 4; i++) {
        int pi = ProblemOrder[i];
        if (pi >= 0 && pi < PROBNUM && ProblemVotes[pi] > 0) {
            snprintf(b, sizeof b, "%d. %s (%d%%)", i + 1, mp_problem_fr(pi), ProblemVotes[pi]);
            draw_mini_str(102, 326 + i * 13, b, th->txt);
        }
    }

    /* Right Column: 4 Smart French Advisors */
    const char *adv_title[4] = {
        "CONSEILLER FINANCES",
        "CONSEILLER ENERGIE & RESEAU",
        "CONSEILLER SECURITE & ECOLOGIE",
        "CONSEILLER URBANISME R/C/I"
    };
    px_t adv_col[4] = { th->gold, th->cyan, th->red, th->green };
    char adv_msg[4][96];

    /* 1. Finance */
    QUAD net = TaxFund - (RoadSpend + FireSpend + PoliceSpend + (QUAD)(mp_loan_count * MP_LOAN_INT));
    if (TotalFunds < 500)       snprintf(adv_msg[0], 96, "Alerte tresorerie ! Contractez un emprunt ou montez les impots.");
    else if (CityTax > 10)      snprintf(adv_msg[0], 96, "Impots eleves (%d%%) : la croissance ralentit. Visez 7%%-9%%.", CityTax);
    else if (net < 0)           snprintf(adv_msg[0], 96, "Deficit annuel (%+ld$/an) : developpez vos zones imposables.", (long)net);
    else                        snprintf(adv_msg[0], 96, "Finances saines (+$%ld/an, %d pret actif). Continuez ainsi !", (long)net, mp_loan_count);

    /* 2. Energy & Roads */
    if (CoalPop + NuclearPop == 0) snprintf(adv_msg[1], 96, "Aucune centrale ! Construisez Charbon ($3k) ou Nucleaire ($5k).");
    else if (unPwrdZCnt > 0)       snprintf(adv_msg[1], 96, "%d zone(s) sans courant ! Tirez des lignes ou ajoutez une centrale.", unPwrdZCnt);
    else if (TrafficAverage > 110) snprintf(adv_msg[1], 96, "Trafic dense (%d) : soulagez les axes avec des voies ferrees.", TrafficAverage);
    else                           snprintf(adv_msg[1], 96, "Reseau electrique 100%% stable et circulation fluide.");

    /* 3. Security & Pollution */
    if (CrimeAverage > 85)         snprintf(adv_msg[2], 96, "Criminalite forte (%d) : ajoutez des commissariats !", CrimeAverage);
    else if (PolluteAverage > 85)  snprintf(adv_msg[2], 96, "Pollution elevee (%d) : eloignez l industrie et plantez des parcs.", PolluteAverage);
    else if (FireStPop == 0 && TotalZPop > 6) snprintf(adv_msg[2], 96, "Aucune caserne : construisez des Pompiers contre les incendies.");
    else                           snprintf(adv_msg[2], 96, "Ville sure et agreable (Crime:%d, Pollut:%d).", CrimeAverage, PolluteAverage);

    /* 4. Urbanism R/C/I */
    if (RValve > 500 && RValve >= CValve && RValve >= IValve)
        snprintf(adv_msg[3], 96, "Forte demande Residentielle : tracez de nouveaux quartiers R !");
    else if (CValve > 500 && CValve >= IValve)
        snprintf(adv_msg[3], 96, "Le Commerce explose : placez des zones C pres des axes centraux.");
    else if (IValve > 500)
        snprintf(adv_msg[3], 96, "Besoin d emplois : construisez des zones Industrielles en bordure.");
    else
        snprintf(adv_msg[3], 96, "Equilibre R/C/I stable. Ajoutez parcs/stade pour booster la valeur.");

    for (int i = 0; i < 4; i++) {
        int ry = 86 + i * 75;
        gfx_rrect(406, ry, 364, 67, 9, th->card, 255);
        draw_rect_outline(406, ry, 364, 67, th->bdr);
        gfx_fill(406, ry + 8, 4, 51, adv_col[i]);
        draw_mini_str(418, ry + 10, adv_title[i], adv_col[i]);
        /* Word-wrap into 2 crisp lines (55 chars max per line) */
        char l1[60] = "", l2[60] = "";
        const char *m = adv_msg[i];
        int len = (int)strlen(m);
        if (len <= 54) {
            snprintf(l1, sizeof l1, "%s", m);
        } else {
            int split = 54;
            while (split > 20 && m[split] != ' ') split--;
            if (split <= 20) split = 54;
            int n1 = split < 58 ? split : 58;
            memcpy(l1, m, (size_t)n1); l1[n1] = '\0';
            while (m[split] == ' ') split++;
            snprintf(l2, sizeof l2, "%s", m + split);
        }
        draw_mini_str(418, ry + 28, l1, th->txt);
        if (l2[0]) draw_mini_str(418, ry + 43, l2, th->txt);
    }

    draw_btn(327, 396, 200, 38, "Fermer [A / B]", th->accent, th->bdr_hi);
}

/* ---------------- Modal: Disasters ---------------- */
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
        draw_btn(217 + c * 215, 184 + r * 52, 205, 42, dnames[i], RGB(126, 45, 52), RGB(242, 142, 146));
    }
    draw_btn(327, 354, 200, 38, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

/* ---------------- Modal: 6 Save Slots + Auto-Save ---------------- */
static void draw_saveload_modal(void) {
    const ui_theme_t *th = TH();
    draw_modal_bg(52, 24, 750, 432, "SAUVEGARDES FLASH (AUTO-SAVE + 6 SLOTS)");

    /* Top Auto-Save row (Slot 0) */
    char ainfo[72] = "Aucune sauvegarde automatique";
    int aok = mp_sim_slot_exists(0, ainfo, (int)sizeof ainfo);
    gfx_rrect(74, 80, 706, 48, 8, th->card, 255);
    draw_rect_outline(74, 80, 706, 48, th->cyan);
    gfx_text(&font_small, 88, 101, "Auto-Save (tous les 2 ans)", th->cyan);
    draw_mini_str(88, 112, ainfo, aok ? th->green : th->sub);
    draw_btn(542, 88, 110, 32, "Sauver", RGB(36, 122, 74), RGB(140, 238, 168));
    draw_btn(660, 88, 110, 32, "Charger",
             aok ? RGB(42, 98, 178) : RGB(56, 64, 78),
             aok ? RGB(150, 212, 255) : th->bdr);

    /* 6 Manual Slots in 2 columns x 3 rows */
    for (int s = 1; s <= MP_SAVE_SLOTS; s++) {
        int col = (s - 1) & 1;
        int row = (s - 1) >> 1;
        int bx = 74 + col * 358;
        int by = 140 + row * 82;
        char info[72] = "Emplacement vide";
        int exists = mp_sim_slot_exists(s, info, (int)sizeof info);

        gfx_rrect(bx, by, 348, 72, 8, th->card, 255);
        draw_rect_outline(bx, by, 348, 72, exists ? th->bdr_hi : th->bdr);

        char hdr[32];
        snprintf(hdr, sizeof hdr, "Emplacement #%d", s);
        gfx_text(&font_small, bx + 12, by + 23, hdr, th->gold);
        draw_mini_str(bx + 12, by + 32, info, exists ? th->green : th->sub);

        draw_btn(bx + 12,  by + 44, 120, 24, "Sauver", RGB(38, 120, 72), RGB(135, 236, 168));
        draw_btn(bx + 140, by + 44, 120, 24, "Charger",
                 exists ? RGB(44, 96, 176) : RGB(54, 62, 76),
                 exists ? RGB(150, 210, 255) : th->bdr);
        draw_btn(bx + 268, by + 44, 68,  24, "Eff.",
                 exists ? RGB(136, 46, 48) : RGB(54, 62, 76),
                 exists ? RGB(240, 140, 142) : th->bdr);
    }

    draw_btn(327, 404, 200, 36, "Retour", RGB(70, 82, 104), RGB(160, 180, 210));
}

/* ---------------- Tool Application with Bresenham Stroke & Delta Undo ---------------- */
static void apply_tool_single(int tx, int ty, int record_undo) {
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return;
    int st = UI_TOOLS[cur_tool].sim_state;
    if (st < 0) return;
    if (record_undo && st != queryState) {
        mp_undo_record_box(tx, ty, UI_TOOLS[cur_tool].size, UI_TOOLS[cur_tool].offset);
    }
    sim->editor->tool_state = (short)st;
    int res = do_tool(sim->editor, (short)st, (short)(tx << 4), (short)(ty << 4), 1);
    if (res == -2) {
        SendMes(33);
        mp_audio_play("uhuh");
    } else if (res == -1) {
        if (st != queryState && st != dozeState) {
            SendMes(34);
            mp_audio_play("uhuh");
        }
    }
}

static void apply_tool_line(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    int guard = 0;
    for (;;) {
        apply_tool_single(x0, y0, 1);
        if ((x0 == x1 && y0 == y1) || ++guard > 64) break;
        int e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void start_new_city_and_reset(int diff) {
    mp_sim_new_city(diff);
    mp_undo_clear();
    last_autosave_year = StartingYear;
    center_camera_on_tile(60, 50);
    modal = MODAL_NONE;
    mp_audio_play_chime(1);
}

/* ---------------- Modal Click Handlers ---------------- */
static void handle_modal_click(int tx, int ty) {
    if (modal == MODAL_TITLE) {
        if (hit_rect(tx, ty, 126, 118, 206, 30)) {
            setCityName((char *)mp_next_city_preset());
            mp_audio_play("query");
            return;
        }
        if (hit_rect(tx, ty, 342, 118, 186, 30)) {
            mp_prefs.theme_light = !mp_prefs.theme_light;
            mp_prefs_save();
            mp_audio_play("query");
            return;
        }
        if (hit_rect(tx, ty, 538, 118, 190, 30)) {
            mp_prefs.pal_modern = !mp_prefs.pal_modern;
            mp_gfx_rebuild_palettes();
            mp_prefs_save();
            mp_audio_play("query");
            return;
        }
        for (int i = 0; i < 3; i++) {
            if (hit_rect(tx, ty, 126 + i * 204, 162, 194, 36)) {
                title_diff = i;
                mp_audio_play("query");
                return;
            }
        }
        int has_auto = mp_sim_slot_exists(0, NULL, 0);
        if (has_auto) {
            if (hit_rect(tx, ty, 157, 212, 540, 42)) {
                if (mp_sim_load_slot(0)) {
                    mp_undo_clear();
                    last_autosave_year = StartingYear + (int)(CityTime / 48);
                    center_camera_on_tile(60, 50);
                    modal = MODAL_NONE;
                }
            } else if (hit_rect(tx, ty, 157, 264, 540, 42)) {
                start_new_city_and_reset(title_diff);
            } else if (hit_rect(tx, ty, 157, 316, 540, 42)) {
                modal = MODAL_SCENARIOS; mp_audio_play("query");
            } else if (hit_rect(tx, ty, 157, 368, 540, 42)) {
                modal = MODAL_SAVELOAD; mp_audio_play("query");
            }
        } else {
            if (hit_rect(tx, ty, 157, 218, 540, 48))      start_new_city_and_reset(title_diff);
            else if (hit_rect(tx, ty, 157, 278, 540, 48)) { modal = MODAL_SCENARIOS; mp_audio_play("query"); }
            else if (hit_rect(tx, ty, 157, 338, 540, 48)) { modal = MODAL_SAVELOAD; mp_audio_play("query"); }
        }
    } else if (modal == MODAL_MENU) {
        if (hit_rect(tx, ty, 116, 84, 306, 38))       { modal = MODAL_NONE; }
        else if (hit_rect(tx, ty, 432, 84, 306, 38))  { modal = MODAL_SAVELOAD; }
        else if (hit_rect(tx, ty, 116, 130, 306, 38)) { start_new_city_and_reset(title_diff); }
        else if (hit_rect(tx, ty, 432, 130, 306, 38)) { modal = MODAL_SCENARIOS; }
        else if (hit_rect(tx, ty, 116, 194, 200, 34)) { mp_prefs.theme_light = !mp_prefs.theme_light; mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 326, 194, 200, 34)) { mp_prefs.pal_modern = !mp_prefs.pal_modern; mp_gfx_rebuild_palettes(); mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 536, 194, 202, 34)) { mp_prefs.smooth_2x = !mp_prefs.smooth_2x; mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 116, 236, 306, 34)) { mp_prefs.time_mode = (mp_prefs.time_mode + 1) % 4; mp_gfx_tick(0, 1, 0); mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 432, 236, 306, 34)) { mp_prefs.weather_mode = (mp_prefs.weather_mode + 1) % 5; mp_gfx_tick(0, 1, 0); mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 116, 296, 150, 34)) { mp_prefs.music_on = !mp_prefs.music_on; mp_audio_set_music(mp_prefs.music_on); mp_prefs_save(); }
        else if (hit_rect(tx, ty, 274, 296, 150, 34)) { UserSoundOn = !UserSoundOn; mp_prefs.sfx_on = UserSoundOn; mp_prefs_save(); }
        else if (hit_rect(tx, ty, 432, 296, 150, 34)) { autoBulldoze = !autoBulldoze; mp_prefs.auto_doze = autoBulldoze; mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 590, 296, 148, 34)) { mp_prefs.auto_save = !mp_prefs.auto_save; mp_prefs_save(); mp_audio_play("query"); }
        else if (hit_rect(tx, ty, 116, 342, 306, 32)) {
            int fs = (show_left || show_right) ? 0 : 1;
            show_left = show_right = fs;
            clamp_camera();
            modal = MODAL_NONE;
            mp_audio_play("query");
        } else if (hit_rect(tx, ty, 432, 342, 306, 32)) {
            setCityName((char *)mp_next_city_preset());
            mp_audio_play("query");
        } else if (hit_rect(tx, ty, 217, 392, 420, 42)) {
            if (mp_prefs.auto_save) mp_sim_save_slot(0);
            quit_requested = 1;
        }
    } else if (modal == MODAL_SCENARIOS) {
        for (int i = 0; i < MP_NUM_SNROS; i++) {
            int c = i & 1, r = i >> 1;
            if (hit_rect(tx, ty, 114 + c * 318, 94 + r * 72, 306, 62)) {
                mp_sim_load_scenario(i + 1);
                mp_undo_clear();
                last_autosave_year = StartingYear + (int)(CityTime / 48);
                center_camera_on_tile(60, 50);
                modal = MODAL_NONE;
                mp_audio_play_chime(1);
                return;
            }
        }
        if (hit_rect(tx, ty, 327, 396, 200, 36)) modal = MODAL_NONE;
    } else if (modal == MODAL_BUDGET) {
        if (hit_rect(tx, ty, 324, 92, 40, 32) && CityTax > 0)   { CityTax--; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 372, 92, 40, 32) && CityTax < 20)  { CityTax++; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 324, 138, 40, 32)) { roadPercent -= 0.1f; if (roadPercent < 0) roadPercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 372, 138, 40, 32)) { roadPercent += 0.1f; if (roadPercent > 1) roadPercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 324, 184, 40, 32)) { firePercent -= 0.1f; if (firePercent < 0) firePercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 372, 184, 40, 32)) { firePercent += 0.1f; if (firePercent > 1) firePercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 324, 230, 40, 32)) { policePercent -= 0.1f; if (policePercent < 0) policePercent = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 372, 230, 40, 32)) { policePercent += 0.1f; if (policePercent > 1) policePercent = 1; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 448, 248, 300, 42)) { mp_sim_take_loan(); }
        if (hit_rect(tx, ty, 448, 300, 300, 42)) { mp_sim_repay_loan(); }
        if (hit_rect(tx, ty, 327, 392, 200, 38)) modal = MODAL_NONE;
        UpdateBudget();
    } else if (modal == MODAL_GRAPHS) {
        if (hit_rect(tx, ty, 84,  84, 130, 28)) { graph_120yr = 0; mp_audio_play("query"); }
        if (hit_rect(tx, ty, 222, 84, 130, 28)) { graph_120yr = 1; mp_audio_play("query"); }
        for (int i = 0; i < 6; i++) {
            if (hit_rect(tx, ty, 368 + i * 68, 84, 63, 28)) {
                graph_mask ^= (1 << i);
                if (!graph_mask) graph_mask = (1 << i);
                mp_audio_play("query");
            }
        }
        if (hit_rect(tx, ty, 327, 396, 200, 38)) modal = MODAL_NONE;
    } else if (modal == MODAL_MAYOR) {
        if (hit_rect(tx, ty, 327, 396, 200, 38)) modal = MODAL_NONE;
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
        /* Slot 0 Auto-Save */
        if (hit_rect(tx, ty, 542, 88, 110, 32)) {
            mp_sim_save_slot(0);
            modal = MODAL_NONE;
            return;
        }
        if (hit_rect(tx, ty, 660, 88, 110, 32)) {
            if (mp_sim_load_slot(0)) {
                mp_undo_clear();
                last_autosave_year = StartingYear + (int)(CityTime / 48);
                center_camera_on_tile(60, 50);
                modal = MODAL_NONE;
            } else mp_audio_play("uhuh");
            return;
        }
        /* Slots 1..6 */
        for (int s = 1; s <= MP_SAVE_SLOTS; s++) {
            int col = (s - 1) & 1, row = (s - 1) >> 1;
            int bx = 74 + col * 358, by = 140 + row * 82;
            if (hit_rect(tx, ty, bx + 12, by + 44, 120, 24)) {
                mp_sim_save_slot(s);
                modal = MODAL_NONE;
                return;
            }
            if (hit_rect(tx, ty, bx + 140, by + 44, 120, 24)) {
                if (mp_sim_load_slot(s)) {
                    mp_undo_clear();
                    last_autosave_year = StartingYear + (int)(CityTime / 48);
                    center_camera_on_tile(60, 50);
                    modal = MODAL_NONE;
                } else mp_audio_play("uhuh");
                return;
            }
            if (hit_rect(tx, ty, bx + 268, by + 44, 68, 24)) {
                if (mp_sim_delete_slot(s)) mp_audio_play("bulldozer");
                return;
            }
        }
        if (hit_rect(tx, ty, 327, 404, 200, 36)) modal = MODAL_NONE;
    }
}

/* ---------------- Main Game Input Handling ---------------- */
static void handle_input(unsigned b, unsigned pressed) {
    if (pressed & WUP_HOME) {
        if (modal != MODAL_TITLE && mp_prefs.auto_save) mp_sim_save_slot(0);
        quit_requested = 1;
        return;
    }

    int tx = 0, ty = 0;
    int td = wup_touch(&tx, &ty);
    int just_touched  = (td && !touch_down);
    int just_released = (!td && touch_down);

    if (just_released && touch_mode == 2) {
        mp_undo_commit();
    }

    if (modal != MODAL_NONE) {
        if (just_touched) handle_modal_click(tx, ty);
        if (modal == MODAL_TITLE && (pressed & WUP_A)) {
            start_new_city_and_reset(title_diff);
        } else if (modal != MODAL_TITLE && (pressed & (WUP_B | WUP_PLUS | WUP_MINUS))) {
            modal = MODAL_NONE;
        }
        touch_down = td;
        return;
    }

    /* Hardware Buttons */
    if (pressed & WUP_PLUS)  { modal = MODAL_MENU;   touch_down = td; return; }
    if (pressed & WUP_MINUS) { modal = MODAL_BUDGET; touch_down = td; return; }
    if (pressed & WUP_ZR)    {
        int fs = (show_left || show_right) ? 0 : 1;
        show_left = show_right = fs;
        clamp_camera();
        mp_audio_play("query");
    }
    if (pressed & WUP_X) { cycle_zoom(); mp_audio_play("query"); }
    if (pressed & WUP_Y) {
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
        if (b & WUP_ZL) {
            if (!mp_undo_pop()) mp_audio_play("uhuh");
        } else {
            cur_tool = (cur_tool == UITOOL_DOZE) ? UITOOL_PAN : UITOOL_DOZE;
            mp_audio_play("query");
        }
    }

    /* Smooth Camera Pan with Left Stick or D-Pad */
    int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
    int pan_dx = 0, pan_dy = 0;
    if (sx < -240 || sx > 240) pan_dx = sx / 88;
    if (sy < -240 || sy > 240) pan_dy = -sy / 88;
    if (b & WUP_LEFT)  pan_dx -= 8;
    if (b & WUP_RIGHT) pan_dx += 8;
    if (b & WUP_UP)    pan_dy -= 8;
    if (b & WUP_DOWN)  pan_dy += 8;
    if (pan_dx || pan_dy) {
        cam_px += pan_dx;
        cam_py += pan_dy;
        clamp_camera();
        int tsz = tile_px_size();
        cur_tx = (cam_px + ((view_w() * 16) / tsz) / 2) >> 4;
        cur_ty = (cam_py + ((VIEW_H * 16) / tsz) / 2) >> 4;
        show_cursor = 1;
    }
    if (pressed & WUP_A) {
        int tsz = tile_px_size();
        cur_tx = (cam_px + ((view_w() * 16) / tsz) / 2) >> 4;
        cur_ty = (cam_py + ((VIEW_H * 16) / tsz) / 2) >> 4;
        show_cursor = 1;
        mp_undo_begin();
        apply_tool_single(cur_tx, cur_ty, 1);
        mp_undo_commit();
    }

    /* Stylus Touchscreen Interaction */
    hover_tx = hover_ty = -1;
    if (just_touched) {
        touch_mode = 0;
        last_draw_tx = last_draw_ty = -1;

        /* 1. Top Status Bar */
        if (ty < TOP_H) {
            if (hit_rect(tx, ty, 4, 5, 26, 24)) {
                show_left = !show_left; clamp_camera(); mp_audio_play("query");
            } else if (hit_rect(tx, ty, 824, 5, 26, 24)) {
                show_right = !show_right; clamp_camera(); mp_audio_play("query");
            } else if (hit_rect(tx, ty, 446, 5, 114, 24)) {
                mp_prefs.time_mode = (mp_prefs.time_mode + 1) % 4;
                mp_gfx_tick(0, 1, 0);
                mp_prefs_save();
                mp_audio_play("query");
            } else if (hit_rect(tx, ty, 566, 5, 60, 24)) {
                if (!mp_undo_pop()) mp_audio_play("uhuh");
            } else {
                for (int i = 0; i < 4; i++) {
                    if (hit_rect(tx, ty, 632 + i * 46, 5, 43, 24)) {
                        if (i == 0) { sim_paused = 1; SimSpeed = 0; }
                        else        { sim_paused = 0; setSpeed((short)i); }
                        mp_audio_play("query");
                        break;
                    }
                }
            }
        }
        /* 2. Left Tool Dock */
        else if (show_left && tx < LEFT_W && ty >= VIEW_Y && ty < BOT_Y) {
            int col = (tx - 3) / 61;
            int row = (ty - VIEW_Y - 4) / 46;
            if (col >= 0 && col < 2 && row >= 0 && row < 9) {
                int idx = row * 2 + col;
                if (idx >= 0 && idx < UITOOL_COUNT) {
                    if (idx == UITOOL_ZOOM) cycle_zoom();
                    else {
                        cur_tool = idx;
                        if (cur_tool != UITOOL_QUERY) mp_query_active = 0;
                    }
                    mp_audio_play("query");
                }
            }
        }
        /* 3. Right Sidebar */
        else if (show_right && tx >= RIGHT_X && ty >= VIEW_Y && ty < BOT_Y) {
            if (hit_rect(tx, ty, MMAP_X, MMAP_Y, MMAP_W, MMAP_H)) {
                touch_mode = 3;
                center_camera_on_tile(tx - MMAP_X, ty - MMAP_Y);
            } else {
                for (int i = 0; i < OV_COUNT; i++) {
                    int c = i & 1, r = i >> 1;
                    if (hit_rect(tx, ty, RIGHT_X + 6 + c * 61, 144 + r * 22, 58, 19)) {
                        cur_overlay = i;
                        mp_audio_play("query");
                        break;
                    }
                }
                for (int i = 0; i < 6; i++) {
                    int c = i & 1, r = i >> 1;
                    if (hit_rect(tx, ty, RIGHT_X + 6 + c * 61, 316 + r * 44, 58, 38)) {
                        static const int m_map[6] = {
                            MODAL_BUDGET, MODAL_GRAPHS, MODAL_MAYOR,
                            MODAL_DISASTERS, MODAL_SAVELOAD, MODAL_MENU
                        };
                        modal = m_map[i];
                        mp_audio_play("query");
                        break;
                    }
                }
            }
        }
        /* 4. Main City Viewport */
        else if (tx >= view_x() && tx < view_x() + view_w() && ty >= VIEW_Y && ty < VIEW_Y + VIEW_H) {
            /* Fullscreen floating exit pill */
            if (!show_left && !show_right && hit_rect(tx, ty, view_x() + view_w() - 156, VIEW_Y + VIEW_H - 32, 148, 26)) {
                show_left = show_right = 1;
                clamp_camera();
                mp_audio_play("query");
            } else if (cur_tool == UITOOL_PAN || (b & WUP_ZL)) {
                show_cursor = 0;
                touch_mode = 1;
                drag_start_tx = tx; drag_start_ty = ty;
                drag_start_cam_x = cam_px; drag_start_cam_y = cam_py;
            } else {
                show_cursor = 0;
                touch_mode = 2;
                int mtx = 0, mty = 0;
                if (screen_to_tile(tx, ty, &mtx, &mty)) {
                    hover_tx = mtx; hover_ty = mty;
                    mp_undo_begin();
                    apply_tool_single(mtx, mty, 1);
                    last_draw_tx = mtx; last_draw_ty = mty;
                }
            }
        }
    } else if (td) {
        if (touch_mode == 1) {
            int tsz = tile_px_size();
            cam_px = drag_start_cam_x - ((tx - drag_start_tx) * 16) / tsz;
            cam_py = drag_start_cam_y - ((ty - drag_start_ty) * 16) / tsz;
            clamp_camera();
        } else if (touch_mode == 3 && show_right) {
            int mx = tx - MMAP_X, my = ty - MMAP_Y;
            if (mx < 0) mx = 0; else if (mx >= WORLD_X) mx = WORLD_X - 1;
            if (my < 0) my = 0; else if (my >= WORLD_Y) my = WORLD_Y - 1;
            center_camera_on_tile(mx, my);
        } else if (touch_mode == 2) {
            int mtx = 0, mty = 0;
            if (screen_to_tile(tx, ty, &mtx, &mty)) {
                hover_tx = mtx; hover_ty = mty;
                if ((mtx != last_draw_tx || mty != last_draw_ty) && UI_TOOLS[cur_tool].size == 1) {
                    apply_tool_line(last_draw_tx, last_draw_ty, mtx, mty);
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
    mp_gfx_init();
    mp_undo_clear();
    center_camera_on_tile(60, 50);
    last_autosave_year = StartingYear;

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

        /* Advance authentic Micropolis simulation + Day/Night + Weather */
        int in_game = (modal == MODAL_NONE);
        mp_gfx_tick(dt, in_game, sim_paused || SimSpeed == 0);

        if (in_game && !sim_paused && SimSpeed > 0) {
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

            /* Automatic background save every 2 in-game years */
            int cur_year = StartingYear + (int)(CityTime / 48);
            if (mp_prefs.auto_save && cur_year >= last_autosave_year + 2) {
                last_autosave_year = cur_year;
                mp_sim_save_slot(0);
            }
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
            else if (modal == MODAL_GRAPHS)    draw_graphs_modal(fb);
            else if (modal == MODAL_MAYOR)     draw_mayor_modal();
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
