/* wup_doom.c: Native libwup backend for DOOM (Shareware Episode 1) on Wii U GamePad (WUP-010).
 *  - Video: Direct 8-bit paletted blit from DOOM's 320x200 I_VideoBuffer to wup_screen8()
 *           with row-cached LUT and 3 aspect modes toggled by MINUS:
 *           768x480 (4:3), 854x480 (full screen), 640x400 (2x crisp).
 *  - Controls: Twin-Stick FPS + Classic D-Pad + Touchscreen HUD weapon bar!
 *      Left Stick Y : Move Forward / Back   | Left Stick X : Strafe Left / Right
 *      Right Stick X: Smooth Analog Turn    | D-Pad        : Move & Turn / Menu Nav
 *      ZR / Y       : Fire (with rumble!)   | A            : Use / Door / Menu Confirm
 *      B            : Use / Menu Back       | L / R        : Prev / Next Weapon
 *      ZL           : Hold to Walk (Autorun)| X            : Automap (TAB)
 *      PLUS (+)     : Menu (ESC)            | MINUS (-)    : Aspect Ratio
 *      Touch bottom : Quick Weapon 1..5     | HOME         : Clean exit to Homebrew Menu. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_doom.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomstat.h"
#include "d_event.h"
#include "i_video.h"

WUP_APP("DOOM");

/* Exported by i_video.c under CMAP256 */
extern boolean palette_changed;
extern struct color colors[256];
extern byte *I_VideoBuffer;
extern uint32_t wup_prof_fs_us;
extern uint32_t wup_prof_inf_us;
extern uint32_t wup_prof_wad_cnt;
extern int Z_FreeMemory(void);
uint32_t wup_prof_rend_us = 0;
static int show_perf_hud = 0;
static char perf_line[64] = "";
static uint32_t prof_last_ms = 0;
static uint32_t prof_frames = 0;
static uint32_t prof_blit_us = 0;
static void fb8_fill(int x, int y, int w, int h, uint8_t c);
static void fb8_draw_str(int x, int y, const char *s, uint8_t c, int sc);

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static char pak_path[192] = "";
static char save_dir[64] = "/save/doom";
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;
static volatile int want_quit = 0;

/* ---------------- 8-bit Video Scaler ---------------- */
static uint8_t *fb8 = NULL;
static int fb8_stride = 0;
static int aspect_mode = 0; /* 0 = 4:3 (768x480), 1 = full (854x480), 2 = 2x (640x400) */
static uint16_t lut_x[GFX_W];
static int dst_x0 = 0, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint8_t row_buf[GFX_W + 4] __attribute__((aligned(4)));

static void rebuild_scale_lut(void) {
    if (aspect_mode == 0) {
        dst_w = 768; dst_h = 480;
    } else if (aspect_mode == 1) {
        dst_w = GFX_W; dst_h = GFX_H;
    } else {
        dst_w = 640; dst_h = 400;
    }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++) {
        lut_x[x] = (uint16_t)((x * SCREENWIDTH) / dst_w);
    }
    if (fb8) {
        for (int y = 0; y < GFX_H; y++)
            memset(fb8 + y * fb8_stride, 0, GFX_W);
    }
}

void wup_doom_cycle_aspect(void) {
    aspect_mode = (aspect_mode + 1) % 3;
    rebuild_scale_lut();
}

static void sync_palette(void) {
    if (!palette_changed) return;
    palette_changed = false;
    for (int i = 0; i < 256; i++) {
        uint32_t rgb = ((uint32_t)colors[i].r << 16)
                     | ((uint32_t)colors[i].g << 8)
                     |  (uint32_t)colors[i].b;
        wup_palette(i, rgb);
    }
}

static void blit_doom_screen(void) {
    if (!fb8 || !I_VideoBuffer) return;
    uint32_t bt0 = wup_us();
    sync_palette();

    const uint8_t *src = (const uint8_t *)I_VideoBuffer;
    int last_sy = -1;
    if (aspect_mode == 0) {
        /* 320 -> 768 (exact 5 -> 12 expansion, 64 groups x 3 uint32_t words!) */
        for (int y = 0; y < 480; y++) {
            int sy = (y * 200) / 480;
            if (sy != last_sy) {
                const uint8_t *s = src + sy * 320;
                uint32_t *d = (uint32_t *)row_buf;
                for (int g = 0; g < 64; g++, s += 5, d += 3) {
                    uint32_t p0 = s[0], p1 = s[1], p2 = s[2], p3 = s[3], p4 = s[4];
                    /* 12 pixels: p0,p0,p0, p1,p1, p2,p2, p3,p3,p3, p4,p4 */
                    d[0] = p0 | (p0 << 8) | (p0 << 16) | (p1 << 24);
                    d[1] = p1 | (p2 << 8) | (p2 << 16) | (p3 << 24);
                    d[2] = p3 | (p3 << 8) | (p4 << 16) | (p4 << 24);
                }
                last_sy = sy;
            }
            memcpy(fb8 + (dst_y0 + y) * fb8_stride + dst_x0, row_buf, 768);
        }
    } else if (aspect_mode == 2) {
        /* 320 -> 640 (exact 2x expansion, 160 pairs -> uint32_t words!) */
        for (int sy = 0; sy < 200; sy++) {
            const uint8_t *s = src + sy * 320;
            uint32_t *d = (uint32_t *)row_buf;
            for (int g = 0; g < 160; g++, s += 2) {
                uint32_t p0 = s[0], p1 = s[1];
                d[g] = p0 | (p0 << 8) | (p1 << 16) | (p1 << 24);
            }
            uint8_t *out = fb8 + (dst_y0 + sy * 2) * fb8_stride + dst_x0;
            memcpy(out, row_buf, 640);
            memcpy(out + fb8_stride, row_buf, 640);
        }
    } else {
        for (int y = 0; y < dst_h; y++) {
            int sy = (y * SCREENHEIGHT) / dst_h;
            if (sy != last_sy) {
                const uint8_t *srow = src + sy * SCREENWIDTH;
                for (int x = 0; x < dst_w; x++)
                    row_buf[x] = srow[lut_x[x]];
                last_sy = sy;
            }
            memcpy(fb8 + (dst_y0 + y) * fb8_stride + dst_x0, row_buf, (size_t)dst_w);
        }
    }

    if (show_perf_hud && perf_line[0]) {
        fb8_fill(dst_x0 + 4, dst_y0 + 4, 520, 22, 0);
        fb8_draw_str(dst_x0 + 10, dst_y0 + 8, perf_line, 4, 2);
    }

    wup_present8(dst_y0, dst_h);

    prof_blit_us += (wup_us() - bt0);
    prof_frames++;
    uint32_t now_ms = DG_GetTicksMs();
    if (now_ms - prof_last_ms >= 500) {
        uint32_t dt = now_ms - prof_last_ms;
        if (dt == 0) dt = 1;
        uint32_t fps = (prof_frames * 1000u) / dt;
        uint32_t rms = prof_frames ? (wup_prof_rend_us / (prof_frames * 1000u)) : 0;
        uint32_t bms = prof_frames ? (prof_blit_us     / (prof_frames * 1000u)) : 0;
        uint32_t fms = wup_prof_fs_us  / 1000u;
        uint32_t ims = wup_prof_inf_us / 1000u;
        uint32_t zkb = (uint32_t)Z_FreeMemory() / 1024u;
        snprintf(perf_line, sizeof perf_line, "FPS:%u R:%u B:%u F:%u I:%u N:%u Z:%u",
                 (unsigned)fps, (unsigned)rms, (unsigned)bms,
                 (unsigned)fms, (unsigned)ims, (unsigned)wup_prof_wad_cnt, (unsigned)zkb);
        prof_last_ms = now_ms;
        prof_frames = 0;
        prof_blit_us = 0;
        wup_prof_rend_us = 0;
        wup_prof_fs_us = 0;
        wup_prof_inf_us = 0;
        wup_prof_wad_cnt = 0;
    }
}

/* ---------------- Rumble ---------------- */
static int rumble_active = 0;

void wup_doom_rumble(int ms) {
    uint32_t now = DG_GetTicksMs();
    uint32_t until = now + (uint32_t)ms;
    if (until > rumble_until_ms) rumble_until_ms = until;
    if (!rumble_active) {
        rumble_active = 1;
        wup_rumble(1);
    }
}

static void update_rumble(void) {
    if (rumble_active && (int32_t)(DG_GetTicksMs() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0;
        rumble_active = 0;
        wup_rumble(0);
    }
}

/* Tiny 5x7 uppercase/ASCII bitmap draw directly into 8-bit fb8 (works even after FB1 reclaimed!) */
static void fb8_fill(int x, int y, int w, int h, uint8_t c) {
    if (!fb8) return;
    for (int r = y; r < y + h && r < GFX_H; r++) {
        if (r < 0) continue;
        int x0 = x < 0 ? 0 : x;
        int x1 = x + w > GFX_W ? GFX_W : x + w;
        if (x1 > x0) memset(fb8 + r * fb8_stride + x0, c, (size_t)(x1 - x0));
    }
}

static void fb8_draw_char(int x, int y, char ch, uint8_t c, int sc) {
    /* Minimal 5x7 uppercase glyphs for diagnostic error text */
    static const uint8_t g_az[26][7] = {
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x12,0x12,0x0C},
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
        {0x11,0x1B,0x15,0x11,0x11,0x11,0x11}, {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
        {0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    };
    static const uint8_t g_09[10][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E},
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    };
    const uint8_t *g = NULL;
    uint8_t tmp[7] = {0};
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch >= 'A' && ch <= 'Z') g = g_az[ch - 'A'];
    else if (ch >= '0' && ch <= '9') g = g_09[ch - '0'];
    else if (ch == ':') { tmp[2] = 0x04; tmp[5] = 0x04; g = tmp; }
    else if (ch == '-') { tmp[3] = 0x1F; g = tmp; }
    else if (ch == '_') { tmp[6] = 0x1F; g = tmp; }
    else if (ch == '.') { tmp[6] = 0x04; g = tmp; }
    else if (ch == '/') { tmp[1]=1; tmp[2]=2; tmp[3]=4; tmp[4]=8; tmp[5]=16; g = tmp; }
    else if (ch == '!') { tmp[0]=4; tmp[1]=4; tmp[2]=4; tmp[3]=4; tmp[4]=4; tmp[6]=4; g = tmp; }
    else return;
    for (int ry = 0; ry < 7; ry++) {
        for (int rx = 0; rx < 5; rx++) {
            if (g[ry] & (1 << (4 - rx))) fb8_fill(x + rx * sc, y + ry * sc, sc, sc, c);
        }
    }
}

static void fb8_draw_str(int x, int y, const char *s, uint8_t c, int sc) {
    int cx = x, cy = y;
    for (; s && *s; s++) {
        if (*s == '\n' || cx > GFX_W - 80) { cx = x; cy += 9 * sc; if (*s == '\n') continue; }
        fb8_draw_char(cx, cy, *s, c, sc);
        cx += 6 * sc;
    }
}

/* ---------------- Error Popup ---------------- */
void wup_doom_show_error(const char *title, const char *line1, const char *line2) {
    if (line1) { wup_log("[doom] "); wup_log(line1); wup_log("\n"); }
    if (line2) { wup_log("[doom] "); wup_log(line2); wup_log("\n"); }
    wup_rumble(0);
    wup_doom_audio_shutdown();
    if (large_rest_taken) {
        if (fb8) {
            wup_palette(0, 0x140808);
            wup_palette(1, 0x261012);
            wup_palette(2, 0xE04424);
            wup_palette(3, 0xFFFFFF);
            wup_palette(4, 0xFFE066);
            fb8_fill(0, 0, GFX_W, GFX_H, 0);
            fb8_fill(50, 80, GFX_W - 100, 320, 1);
            fb8_fill(50, 80, GFX_W - 100, 3, 2);
            fb8_fill(50, 397, GFX_W - 100, 3, 2);
            fb8_draw_str(80, 108, title ? title : "DOOM - ERREUR", 2, 3);
            if (line1) fb8_draw_str(80, 168, line1, 3, 2);
            if (line2) fb8_draw_str(80, 260, line2, 4, 2);
            fb8_draw_str(80, 344, "APPUYEZ SUR A OU HOME POUR QUITTER", 4, 2);
            unsigned prev = wup_buttons();
            for (;;) {
                unsigned b = wup_buttons(), pr = b & ~prev;
                prev = b;
                if (pr & (WUP_A | WUP_B | WUP_HOME)) break;
                wup_sleep(16);
            }
        }
        return;
    }
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(40, 12, 12), C24(16, 6, 8));
    gfx_rrect(62, 95, 730, 290, 18, RGB(28, 12, 14), 240);
    gfx_rrect_outline(62, 95, 730, 290, 18, 3, RGB(220, 65, 35));
    gfx_text_c(&font_title, 427, 152, title ? title : "DOOM - ERREUR", RGB(255, 110, 70));
    if (line1) gfx_text_c(&font_body, 427, 212, line1, RGB(250, 245, 240));
    if (line2) gfx_text_c(&font_small, 427, 254, line2, RGB(255, 195, 140));
    char fb[64];
    snprintf(fb, sizeof fb, "Flash libre : %u Ko", (unsigned)(fs_size_kb() - fs_used_kb()));
    gfx_text_c(&font_small, 427, 296, fb, RGB(210, 185, 180));
    gfx_text_c(&font_body, 427, 348, "Appuyez sur [A] ou [HOME] pour revenir au menu", RGB(255, 224, 110));
    gfx_present_all();
    unsigned prev = wup_buttons();
    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev;
        prev = b;
        if (pr & (WUP_A | WUP_B | WUP_HOME)) break;
        wup_sleep(16);
    }
}

void wup_doom_quit(int code) {
    (void)code;
    wup_rumble(0);
    wup_doom_audio_shutdown();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    while (1) wup_sleep(100);
}

static int locate_pak(void) {
    const char *appd = wup_app_dir();
    char cands[6][192];
    int n = 0;
    if (appd && appd[0]) {
        snprintf(cands[n++], 192, "%s/doom1.pak", appd);
        snprintf(cands[n++], 192, "%s/data/doom1.pak", appd);
    }
    snprintf(cands[n++], 192, "/apps/doom/doom1.pak");
    snprintf(cands[n++], 192, "/apps/doom_shareware/doom1.pak");
    snprintf(cands[n++], 192, "/doom1.pak");
    for (int i = 0; i < n; i++) {
        if (fs_filesize(cands[i]) > 0) {
            snprintf(pak_path, sizeof pak_path, "%s", cands[i]);
            return 0;
        }
    }
    return -1;
}

const char *wup_doom_pak_path(void) { return pak_path; }
const char *wup_doom_savedir(void)  { return save_dir; }
int         wup_doom_is_muted(void) { return audio_muted; }

/* ---------------- Input Event Queue ---------------- */
#define KEYQ_MAX 64
typedef struct {
    uint8_t pressed;
    uint8_t key;
} keyev_t;

static keyev_t keyq[KEYQ_MAX];
static int keyq_r = 0, keyq_w = 0;
static unsigned raw_prev = 0;
static int touch_was_down = 0;
static unsigned char touch_held_key = 0;

static void push_key(int pressed, unsigned char key) {
    int nxt = (keyq_w + 1) % KEYQ_MAX;
    if (nxt == keyq_r) return;
    keyq[keyq_w].pressed = (uint8_t)(pressed ? 1 : 0);
    keyq[keyq_w].key = key;
    keyq_w = nxt;
}

#define STICK_DZ    280
#define RSTICK_DZ   160

enum {
    DB_UP = 0, DB_DOWN, DB_LEFT, DB_RIGHT,
    DB_STRAFE_L, DB_STRAFE_R,
    DB_FIRE, DB_USE, DB_RUN,
    DB_PREV_W, DB_NEXT_W,
    DB_MAP, DB_MENU, DB_ENTER, DB_BACK, DB_YES, DB_NO,
    DB_COUNT
};

static const unsigned char db_doomkey[DB_COUNT] = {
    KEY_UPARROW,
    KEY_DOWNARROW,
    KEY_LEFTARROW,
    KEY_RIGHTARROW,
    KEY_STRAFE_L,
    KEY_STRAFE_R,
    KEY_FIRE,
    KEY_USE,
    KEY_RSHIFT,
    '[',
    ']',
    KEY_TAB,
    KEY_ESCAPE,
    KEY_ENTER,
    KEY_BACKSPACE,
    'y',
    'n'
};

static uint8_t db_prev[DB_COUNT];

static void poll_gamepad(void) {
    update_rumble();

    unsigned b = wup_buttons();
    unsigned pressed = b & ~raw_prev;
    raw_prev = b;

    if (pressed & WUP_HOME) {
        want_quit = 1;
        wup_doom_quit(0);
    }
    if (pressed & WUP_MINUS) {
        if (b & WUP_ZL) show_perf_hud ^= 1;
        else            wup_doom_cycle_aspect();
    }

    int lx = wup_stick(0, 0);
    int ly = wup_stick(0, 1); /* +Y is up */
    int rx = wup_stick(1, 0);

    /* Right stick smooth analog turn via DOOM's ev_mouse (only during gameplay) */
    if (!menuactive && gamestate == GS_LEVEL) {
        int rturn = 0;
        if (rx > RSTICK_DZ)       rturn = (rx - RSTICK_DZ) / 28;
        else if (rx < -RSTICK_DZ) rturn = (rx + RSTICK_DZ) / 28;
        if (rturn != 0) {
            event_t mev;
            mev.type = ev_mouse;
            mev.data1 = 0;
            mev.data2 = rturn;
            mev.data3 = 0;
            D_PostEvent(&mev);
        }
    }

    /* Touchscreen: bottom status bar = Weapons 1..5, top-left = Menu, top-right = Automap */
    int tx = 0, ty = 0;
    int td = wup_touch(&tx, &ty);
    if (td && !touch_was_down) {
        unsigned char tk = 0;
        if (ty >= 390) {
            int slot = (tx * 5) / GFX_W;
            if (slot < 0) slot = 0;
            if (slot > 4) slot = 4;
            tk = (unsigned char)('1' + slot);
        } else if (ty < 85 && tx < 140) {
            tk = KEY_ESCAPE;
        } else if (ty < 85 && tx >= GFX_W - 140) {
            tk = KEY_TAB;
        } else if (menuactive || gamestate == GS_DEMOSCREEN) {
            tk = KEY_ENTER;
        }
        if (tk) {
            touch_held_key = tk;
            push_key(1, tk);
        }
    } else if (!td && touch_was_down) {
        if (touch_held_key) {
            push_key(0, touch_held_key);
            touch_held_key = 0;
        }
    }
    touch_was_down = td;

    int in_menu = (menuactive || gamestate == GS_DEMOSCREEN) ? 1 : 0;

    uint8_t cur[DB_COUNT];
    cur[DB_UP]       = ((b & WUP_UP)    || ly >  STICK_DZ) ? 1 : 0;
    cur[DB_DOWN]     = ((b & WUP_DOWN)  || ly < -STICK_DZ) ? 1 : 0;
    cur[DB_LEFT]     = ((b & WUP_LEFT)  || (in_menu && lx < -STICK_DZ)) ? 1 : 0;
    cur[DB_RIGHT]    = ((b & WUP_RIGHT) || (in_menu && lx >  STICK_DZ)) ? 1 : 0;
    cur[DB_STRAFE_L] = (!in_menu && lx < -STICK_DZ) ? 1 : 0;
    cur[DB_STRAFE_R] = (!in_menu && lx >  STICK_DZ) ? 1 : 0;
    cur[DB_FIRE]     = (b & (WUP_ZR | WUP_Y)) ? 1 : 0;
    cur[DB_USE]      = (!in_menu && (b & (WUP_A | WUP_B))) ? 1 : 0;
    /* Autorun enabled in gameplay; hold ZL to walk slowly */
    cur[DB_RUN]      = (!in_menu && !(b & WUP_ZL)) ? 1 : 0;
    cur[DB_PREV_W]   = (b & WUP_L) ? 1 : 0;
    cur[DB_NEXT_W]   = (b & WUP_R) ? 1 : 0;
    cur[DB_MAP]      = (b & WUP_X) ? 1 : 0;
    cur[DB_MENU]     = (b & WUP_PLUS) ? 1 : 0;
    cur[DB_ENTER]    = (in_menu && (b & WUP_A)) ? 1 : 0;
    cur[DB_BACK]     = (in_menu && (b & WUP_B)) ? 1 : 0;
    cur[DB_YES]      = (in_menu && (b & WUP_A)) ? 1 : 0;
    cur[DB_NO]       = (in_menu && (b & WUP_B)) ? 1 : 0;

    for (int i = 0; i < DB_COUNT; i++) {
        if (cur[i] != db_prev[i]) {
            push_key(cur[i], db_doomkey[i]);
            db_prev[i] = cur[i];
        }
    }
}

void wup_doom_poll_analog(void) {
    poll_gamepad();
}

/* ---------------- doomgeneric Platform Callbacks ---------------- */
void DG_Init(void) {
    if (!fb8) {
        fb8 = wup_screen8();
        fb8_stride = wup_stride8();
        if (!large_rest_taken) {
            wup_large_take_screen_rest();
            large_rest_taken = 1;
        }
        for (int i = 0; i < 256; i++) wup_palette(i, 0);
        rebuild_scale_lut();
    }
    raw_prev = wup_buttons();
    memset(db_prev, 0, sizeof db_prev);
}

void DG_DrawFrame(void) {
    blit_doom_screen();
}

void DG_SleepMs(uint32_t ms) {
    wup_sleep(ms ? (int)ms : 1);
}

uint32_t DG_GetTicksMs(void) {
    return (uint32_t)((wup_us() - t0_us) / 1000u);
}

int DG_GetKey(int *pressed, unsigned char *key) {
    if (keyq_r == keyq_w) return 0;
    if (pressed) *pressed = keyq[keyq_r].pressed;
    if (key)     *key     = keyq[keyq_r].key;
    keyq_r = (keyq_r + 1) % KEYQ_MAX;
    return 1;
}

void DG_SetWindowTitle(const char *title) {
    (void)title;
}

/* ---------------- Entry Point ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    if (!wup_fs_ok()) {
        wup_doom_show_error("DOOM - ERREUR", "Filesystem LittleFS indisponible.", NULL);
        return 0;
    }

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, save_dir);

    if (locate_pak() != 0) {
        wup_doom_show_error(
            "DOOM - DONNEES MANQUANTES",
            "Fichier doom1.pak introuvable !",
            "Installez via + Store ou copiez doom1.pak dans /apps/doom/");
        return 0;
    }

    /* Take screen8 + FB1 rest BEFORE Z_Init so I_ZoneBase sees maximum free RAM! */
    DG_Init();

    char *argv[] = { "doom", "-iwad", "doom1.wad", NULL };
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        doomgeneric_Create(3, argv);
        while (!want_quit) {
            doomgeneric_Tick();
        }
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    wup_doom_audio_shutdown();
    return 0;
}
