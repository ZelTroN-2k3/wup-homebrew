/* wup_bstone.c: Native libwup backend & SDL2 shim for Blake Stone: Aliens of Gold (.BS1).
 *  - Video: Direct 8-bit paletted blit from 320x200 screen.buffer to wup_screen8()
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3), 854x480 (full), 640x400 (2x).
 *  - Controls: Twin-Stick FPS + D-Pad + Touch HUD Weapons 1..5!
 *      Left Stick   : Move & Strafe (WASD)  | Right Stick X : Smooth Analog Turn
 *      D-Pad        : Move / Turn / Menus   | ZR / Y        : Fire (with rumble!)
 *      A            : Open / Interrogate / Confirm | B      : Menu Back (ESC)
 *      L / R        : Prev / Next Weapon (1..5)    | ZL     : Hold to Walk (Autorun default)
 *      X            : Overhead Radar / Automap     | PLUS   : Menu (ESC)
 *      MINUS (-)    : Aspect Ratio          | Touch bottom  : Quick Weapon 1..5
 *      HOME         : Clean exit to Homebrew Menu. */
#define WUP_VFS_NO_MACROS
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_vfs.h"
#include "SDL.h"

WUP_APP("Blake Stone");

extern int bstone_main(int argc, char *argv[]);
extern void SD_Shutdown(void);

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int rumble_active = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- 8-bit Video Scaler ---------------- */
static uint8_t *fb8 = NULL;
static int fb8_stride = 0;
static int aspect_mode = 0; /* 0 = 768x480 (4:3), 1 = 854x480 (full), 2 = 640x400 (2x) */
static uint16_t lut_x[GFX_W];
static int dst_x0 = 0, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint8_t row_buf[GFX_W + 4] __attribute__((aligned(4)));
static SDL_Surface *active_buf8 = NULL;
static SDL_Color   pal_colors[256];
static SDL_Palette pal_obj = { 256, pal_colors };
static SDL_PixelFormat fmt8_obj  = { 0, &pal_obj, 8, 1 };
static SDL_PixelFormat fmt32_obj = { SDL_PIXELFORMAT_ARGB8888, NULL, 32, 4 };
static SDL_Window   win_obj;
static SDL_Renderer ren_obj;
static SDL_Texture  tex_obj;
static SDL_Surface  stub32_surf;
static SDL_Surface  buf8_surf;
static uint8_t      buf8_pixels[320 * 200] __attribute__((aligned(4)));

static void rebuild_scale_lut(void) {
    if (aspect_mode == 0) { dst_w = 768; dst_h = 480; }
    else if (aspect_mode == 1) { dst_w = GFX_W; dst_h = GFX_H; }
    else { dst_w = 640; dst_h = 400; }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++)
        lut_x[x] = (uint16_t)((x * 320) / dst_w);
    if (fb8) {
        for (int y = 0; y < GFX_H; y++)
            memset(fb8 + y * fb8_stride, 0, GFX_W);
    }
}

static void init_video_early(void) {
    if (!fb8) {
        fb8 = wup_screen8();
        fb8_stride = (int)wup_stride8();
        if (!large_rest_taken) {
            wup_large_take_screen_rest();
            large_rest_taken = 1;
        }
        for (int i = 0; i < 256; i++) wup_palette(i, 0);
        rebuild_scale_lut();
    }
}

static uint32_t get_ticks_ms(void) {
    return (uint32_t)((wup_us() - t0_us) / 1000u);
}

void wup_bstone_rumble(int ms) {
    uint32_t until = get_ticks_ms() + (uint32_t)ms;
    if (until > rumble_until_ms) rumble_until_ms = until;
    if (!rumble_active) { rumble_active = 1; wup_rumble(1); }
}

static void update_rumble(void) {
    if (rumble_active && (int32_t)(get_ticks_ms() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0; rumble_active = 0; wup_rumble(0);
    }
}

int wup_bstone_is_muted(void) { return audio_muted; }

static void present_screen8(void) {
    if (!fb8) return;
    const uint8_t *src = active_buf8 ? (const uint8_t *)active_buf8->pixels : buf8_pixels;
    int last_sy = -1;
    if (aspect_mode == 0) {
        for (int y = 0; y < 480; y++) {
            int sy = (y * 200) / 480;
            if (sy != last_sy) {
                const uint8_t *s = src + sy * 320;
                uint32_t *d = (uint32_t *)row_buf;
                for (int g = 0; g < 64; g++, s += 5, d += 3) {
                    uint32_t p0 = s[0], p1 = s[1], p2 = s[2], p3 = s[3], p4 = s[4];
                    d[0] = p0 | (p0 << 8) | (p0 << 16) | (p1 << 24);
                    d[1] = p1 | (p2 << 8) | (p2 << 16) | (p3 << 24);
                    d[2] = p3 | (p3 << 8) | (p4 << 16) | (p4 << 24);
                }
                last_sy = sy;
            }
            memcpy(fb8 + (dst_y0 + y) * fb8_stride + dst_x0, row_buf, 768);
        }
    } else if (aspect_mode == 2) {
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
            int sy = (y * 200) / dst_h;
            if (sy != last_sy) {
                const uint8_t *srow = src + sy * 320;
                for (int x = 0; x < dst_w; x++) row_buf[x] = srow[lut_x[x]];
                last_sy = sy;
            }
            memcpy(fb8 + (dst_y0 + y) * fb8_stride + dst_x0, row_buf, (size_t)dst_w);
        }
    }
    wup_present8(dst_y0, dst_h);
    update_rumble();
}

/* ---------------- Event Queue & GamePad Input ---------------- */
#define EVQ_MAX 64
static SDL_Event evq[EVQ_MAX];
static int evq_r = 0, evq_w = 0;
static unsigned prev_btn = 0;
static int prev_lstick_x = 0, prev_lstick_y = 0;
static int prev_touch_sc = 0;
static int cur_weapon = 1; /* 1..5 */
static int autorun_on = 0;

static void push_key(int down, SDL_Scancode sc) {
    int nxt = (evq_w + 1) % EVQ_MAX;
    if (nxt == evq_r) return;
    SDL_Event *e = &evq[evq_w];
    memset(e, 0, sizeof *e);
    e->type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e->key.state = down ? 1 : 0;
    e->key.keysym.scancode = sc;
    evq_w = nxt;
}

static void sync_btn(unsigned cur, unsigned prev, unsigned mask, SDL_Scancode sc) {
    int n = (cur & mask) != 0, o = (prev & mask) != 0;
    if (n != o) push_key(n, sc);
}

static void poll_gamepad_events(void) {
    unsigned b = wup_buttons();
    if (b & WUP_HOME) wup_bstone_quit(0);

    /* Autorun enabled by default (hold ZL to walk) */
    int want_run = !(b & WUP_ZL);
    if (want_run != autorun_on) {
        autorun_on = want_run;
        push_key(want_run, SDL_SCANCODE_LSHIFT);
    }

    if ((b & WUP_MINUS) && !(prev_btn & WUP_MINUS)) {
        aspect_mode = (aspect_mode + 1) % 3;
        rebuild_scale_lut();
    }

    /* D-Pad */
    sync_btn(b, prev_btn, WUP_UP,    SDL_SCANCODE_UP);
    sync_btn(b, prev_btn, WUP_DOWN,  SDL_SCANCODE_DOWN);
    sync_btn(b, prev_btn, WUP_LEFT,  SDL_SCANCODE_LEFT);
    sync_btn(b, prev_btn, WUP_RIGHT, SDL_SCANCODE_RIGHT);

    /* Fire, Automap, Menu/Back */
    sync_btn(b, prev_btn, WUP_ZR | WUP_Y, SDL_SCANCODE_LCTRL);
    sync_btn(b, prev_btn, WUP_X,          SDL_SCANCODE_TAB);
    sync_btn(b, prev_btn, WUP_PLUS | WUP_B, SDL_SCANCODE_ESCAPE);

    /* A = Use/Open/Interrogate (SPACE) + Menu Confirm (RETURN) + Yes ('Y') */
    int an = (b & WUP_A) != 0, ao = (prev_btn & WUP_A) != 0;
    if (an != ao) {
        push_key(an, SDL_SCANCODE_SPACE);
        push_key(an, SDL_SCANCODE_RETURN);
        push_key(an, SDL_SCANCODE_Y);
    }

    /* L / R: Prev / Next Weapon (1..5) */
    if ((b & WUP_L) && !(prev_btn & WUP_L)) {
        cur_weapon = (cur_weapon > 1) ? cur_weapon - 1 : 5;
        SDL_Scancode sc = (SDL_Scancode)(SDL_SCANCODE_1 + (cur_weapon - 1));
        push_key(1, sc); push_key(0, sc);
    }
    if ((b & WUP_R) && !(prev_btn & WUP_R)) {
        cur_weapon = (cur_weapon < 5) ? cur_weapon + 1 : 1;
        SDL_Scancode sc = (SDL_Scancode)(SDL_SCANCODE_1 + (cur_weapon - 1));
        push_key(1, sc); push_key(0, sc);
    }

    /* Left Stick: WASD Move & Strafe */
    int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
    int ls_y = (ly > 260) ? 1 : (ly < -260) ? -1 : 0;
    int ls_x = (lx > 260) ? 1 : (lx < -260) ? -1 : 0;
    if (ls_y != prev_lstick_y) {
        if (prev_lstick_y == 1)  push_key(0, SDL_SCANCODE_W);
        if (prev_lstick_y == -1) push_key(0, SDL_SCANCODE_S);
        if (ls_y == 1)  push_key(1, SDL_SCANCODE_W);
        if (ls_y == -1) push_key(1, SDL_SCANCODE_S);
        prev_lstick_y = ls_y;
    }
    if (ls_x != prev_lstick_x) {
        if (prev_lstick_x == -1) push_key(0, SDL_SCANCODE_A);
        if (prev_lstick_x == 1)  push_key(0, SDL_SCANCODE_D);
        if (ls_x == -1) push_key(1, SDL_SCANCODE_A);
        if (ls_x == 1)  push_key(1, SDL_SCANCODE_D);
        prev_lstick_x = ls_x;
    }

    /* Touch HUD: top corners = Menu/Automap, bottom strip = Weapons 1..5 */
    int tx = 0, ty = 0, tdown = wup_touch(&tx, &ty);
    int tsc = 0;
    if (tdown) {
        if (ty < 80 && tx < 140) tsc = SDL_SCANCODE_ESCAPE;
        else if (ty < 80 && tx > GFX_W - 140) tsc = SDL_SCANCODE_TAB;
        else if (ty >= 390) {
            int slot = 1 + (tx * 5) / GFX_W;
            if (slot < 1) slot = 1; if (slot > 5) slot = 5;
            cur_weapon = slot;
            tsc = SDL_SCANCODE_1 + (slot - 1);
        }
    }
    if (tsc != prev_touch_sc) {
        if (prev_touch_sc) push_key(0, (SDL_Scancode)prev_touch_sc);
        if (tsc) push_key(1, (SDL_Scancode)tsc);
        prev_touch_sc = tsc;
    }

    prev_btn = b;
}

/* ---------------- SDL2 Shim Implementation ---------------- */
int SDL_Init(uint32_t flags) { (void)flags; init_video_early(); return 0; }
void SDL_Quit(void) {}
const char *SDL_GetError(void) { return ""; }
uint32_t SDL_GetTicks(void) { return get_ticks_ms(); }
void SDL_Delay(uint32_t ms) {
    if (ms > 0) wup_sleep((int)ms);
    update_rumble();
}

int SDL_GetDesktopDisplayMode(int idx, SDL_DisplayMode *m) {
    (void)idx;
    if (m) { m->format = SDL_PIXELFORMAT_ARGB8888; m->w = 320; m->h = 200; m->refresh_rate = 60; m->driverdata = NULL; }
    return 0;
}
int SDL_GetWindowDisplayMode(SDL_Window *w, SDL_DisplayMode *m) { (void)w; return SDL_GetDesktopDisplayMode(0, m); }
int SDL_SetWindowDisplayMode(SDL_Window *w, const SDL_DisplayMode *m) { (void)w; (void)m; return 0; }
int SDL_GetNumRenderDrivers(void) { return 1; }
int SDL_GetRenderDriverInfo(int idx, SDL_RendererInfo *ri) {
    (void)idx;
    if (ri) { memset(ri, 0, sizeof *ri); ri->name = "libwup8"; ri->flags = SDL_RENDERER_SOFTWARE; }
    return 0;
}

SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, uint32_t f) {
    (void)t; (void)x; (void)y; (void)w; (void)h; (void)f;
    init_video_early();
    return &win_obj;
}
void SDL_DestroyWindow(SDL_Window *w) { (void)w; }
uint32_t SDL_GetWindowFlags(SDL_Window *w) { (void)w; return SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_INPUT_GRABBED; }
int SDL_SetWindowFullscreen(SDL_Window *w, uint32_t f) { (void)w; (void)f; return 0; }
void SDL_SetWindowGrab(SDL_Window *w, int g) { (void)w; (void)g; }
void SDL_SetWindowSize(SDL_Window *w, int wi, int hi) { (void)w; (void)wi; (void)hi; }
void SDL_SetWindowPosition(SDL_Window *w, int x, int y) { (void)w; (void)x; (void)y; }
void SDL_SetWindowMinimumSize(SDL_Window *w, int wi, int hi) { (void)w; (void)wi; (void)hi; }

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, uint32_t f) { (void)w; (void)i; (void)f; return &ren_obj; }
void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
int SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h) { (void)r; (void)w; (void)h; return 0; }
int SDL_RenderSetViewport(SDL_Renderer *r, const SDL_Rect *rc) { (void)r; (void)rc; return 0; }
int SDL_RenderSetVSync(SDL_Renderer *r, int v) { (void)r; (void)v; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *sr, const SDL_Rect *dr) {
    (void)r; (void)t; (void)sr; (void)dr; return 0;
}
void SDL_RenderPresent(SDL_Renderer *r) { (void)r; present_screen8(); }

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, uint32_t f, int a, int w, int h) {
    (void)r; (void)f; (void)a; (void)w; (void)h; return &tex_obj;
}
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *rc, const void *px, int pitch) {
    (void)t; (void)rc; (void)px; (void)pitch; return 0;
}

int SDL_PixelFormatEnumToMasks(uint32_t f, int *bpp, uint32_t *rm, uint32_t *gm, uint32_t *bm, uint32_t *am) {
    (void)f;
    if (bpp) *bpp = 32;
    if (rm) *rm = 0x00FF0000u; if (gm) *gm = 0x0000FF00u;
    if (bm) *bm = 0x000000FFu; if (am) *am = 0xFF000000u;
    return 1;
}

SDL_Surface *SDL_CreateRGBSurface(uint32_t fl, int w, int h, int depth, uint32_t rm, uint32_t gm, uint32_t bm, uint32_t am) {
    (void)fl; (void)rm; (void)gm; (void)bm; (void)am;
    if (depth == 8) {
        buf8_surf.flags = 0;
        buf8_surf.format = &fmt8_obj;
        buf8_surf.w = (w > 0 && w <= 320) ? w : 320;
        buf8_surf.h = (h > 0 && h <= 200) ? h : 200;
        buf8_surf.pitch = buf8_surf.w;
        buf8_surf.pixels = buf8_pixels;
        memset(buf8_pixels, 0, sizeof buf8_pixels);
        active_buf8 = &buf8_surf;
        return &buf8_surf;
    }
    stub32_surf.flags = 0;
    stub32_surf.format = &fmt32_obj;
    stub32_surf.w = w; stub32_surf.h = h;
    stub32_surf.pitch = w * 4;
    stub32_surf.pixels = NULL;
    return &stub32_surf;
}

void SDL_FreeSurface(SDL_Surface *s) { (void)s; }

int SDL_SetPaletteColors(SDL_Palette *pal, const SDL_Color *colors, int first, int ncolors) {
    if (!pal || !colors) return 0;
    for (int i = 0; i < ncolors; i++) {
        int idx = first + i;
        if (idx >= 0 && idx < 256) {
            pal_colors[idx] = colors[i];
            wup_palette(idx, ((uint32_t)colors[i].r << 16) | ((uint32_t)colors[i].g << 8) | colors[i].b);
        }
    }
    return 0;
}

int SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
    (void)sr; (void)dst; (void)dr;
    if (src && src->format && src->format->BitsPerPixel == 8) {
        active_buf8 = src;
    }
    return 0;
}

int SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rc, uint32_t color) {
    if (!dst || !dst->pixels) return 0;
    if (dst->format && dst->format->BitsPerPixel == 8) {
        int x0 = rc ? rc->x : 0, y0 = rc ? rc->y : 0;
        int w  = rc ? rc->w : dst->w, h = rc ? rc->h : dst->h;
        if (x0 < 0) { w += x0; x0 = 0; }
        if (y0 < 0) { h += y0; y0 = 0; }
        if (x0 + w > dst->w) w = dst->w - x0;
        if (y0 + h > dst->h) h = dst->h - y0;
        if (w <= 0 || h <= 0) return 0;
        uint8_t *p = (uint8_t *)dst->pixels + y0 * dst->pitch + x0;
        for (int y = 0; y < h; y++, p += dst->pitch) memset(p, (int)(color & 0xFF), (size_t)w);
    }
    return 0;
}

uint32_t SDL_MapRGBA(const SDL_PixelFormat *fmt, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    (void)fmt;
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

int SDL_PollEvent(SDL_Event *ev) {
    if (evq_r == evq_w) poll_gamepad_events();
    if (evq_r == evq_w) return 0;
    if (ev) *ev = evq[evq_r];
    evq_r = (evq_r + 1) % EVQ_MAX;
    return 1;
}

int SDL_WaitEvent(SDL_Event *ev) {
    while (evq_r == evq_w) {
        poll_gamepad_events();
        if (evq_r != evq_w) break;
        wup_sleep(10);
        update_rumble();
    }
    if (ev) {
        *ev = evq[evq_r];
        evq_r = (evq_r + 1) % EVQ_MAX;
    }
    return 1;
}

SDL_Keymod SDL_GetModState(void) { return KMOD_NONE; }
uint32_t SDL_GetMouseState(int *x, int *y) { if (x) *x = 0; if (y) *y = 0; return 0; }

uint32_t SDL_GetRelativeMouseState(int *x, int *y) {
    int rx = wup_stick(1, 0);
    int dx = 0;
    if (rx > 140 || rx < -140) {
        int mag = (rx > 0) ? (rx - 140) : (rx + 140);
        dx = (mag * 36) / (WUP_STICK_MAX - 140);
    }
    if (x) *x = dx;
    if (y) *y = 0;
    return 0;
}

int SDL_NumJoysticks(void) { return 0; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return NULL; }
void SDL_JoystickClose(SDL_Joystick *j) { (void)j; }
void SDL_JoystickUpdate(void) {}
int SDL_JoystickNumButtons(SDL_Joystick *j) { (void)j; return 0; }
int SDL_JoystickNumHats(SDL_Joystick *j) { (void)j; return 0; }
int16_t SDL_JoystickGetAxis(SDL_Joystick *j, int a) { (void)j; (void)a; return 0; }
uint8_t SDL_JoystickGetButton(SDL_Joystick *j, int b) { (void)j; (void)b; return 0; }
uint8_t SDL_JoystickGetHat(SDL_Joystick *j, int h) { (void)j; (void)h; return 0; }

int SDL_ShowSimpleMessageBox(uint32_t flags, const char *title, const char *msg, SDL_Window *w) {
    (void)flags; (void)w;
    wup_bstone_show_error(title ? title : "BLAKE STONE - ERREUR", msg ? msg : "Erreur inconnue", NULL);
    return 0;
}

void wup_bstone_show_error(const char *title, const char *line1, const char *line2) {
    wup_rumble(0);
    SD_Shutdown();
    wup_screen();
    gfx_fill(0, 0, GFX_W, GFX_H, RGB(12, 16, 26));
    gfx_rrect(70, 120, GFX_W - 140, 240, 18, RGB(20, 28, 44), 256);
    gfx_rrect_outline(70, 120, GFX_W - 140, 240, 18, 2, RGB(239, 68, 68));
    gfx_text_c(&font_title, GFX_W / 2, 178, title ? title : "BLAKE STONE", RGB(96, 195, 255));
    if (line1) gfx_text_c(&font_body, GFX_W / 2, 232, line1, RGB(240, 242, 248));
    if (line2) gfx_text_c(&font_small, GFX_W / 2, 268, line2, RGB(175, 188, 205));
    gfx_text_c(&font_small, GFX_W / 2, 326, "Appuyez sur A ou HOME pour revenir au Homebrew Menu", RGB(250, 204, 80));
    gfx_present_all();
    while (wup_buttons()) wup_sleep(16);
    for (;;) {
        if (wup_pressed() & (WUP_A | WUP_B | WUP_HOME)) break;
        wup_sleep(20);
    }
}

void wup_bstone_quit(int code) {
    (void)code;
    wup_rumble(0);
    SD_Shutdown();
    wup_vfs_shutdown();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    exit(0);
}

/* ---------------- Main Entry ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/bstone");

    /* Locate bs1data.pak next to the .wup or in /apps/blake_stone/ / /apps/bstone/ */
    const char *dir = wup_app_dir();
    char local_pak[192];
    const char *cands[4] = { NULL, "/apps/blake_stone/bs1data.pak", "/apps/bstone/bs1data.pak", "/bs1data.pak" };
    if (dir && dir[0]) {
        snprintf(local_pak, sizeof local_pak, "%s/bs1data.pak", dir);
        cands[0] = local_pak;
    }
    int opened = 0;
    for (int i = 0; i < 4; i++) {
        if (cands[i] && fs_filesize(cands[i]) > 0 && wup_vfs_init(cands[i]) == 0) {
            opened = 1;
            break;
        }
    }
    if (!opened) {
        wup_bstone_show_error("BLAKE STONE - DONNEES MANQUANTES",
            "Fichier bs1data.pak introuvable !",
            "Copiez bs1data.pak dans /apps/blake_stone/ ou installez via + Store.");
        return 0;
    }

    /* Switch to 8-bit framebuffer and reclaim FB1 rest (+404 KB) before game allocations! */
    init_video_early();

    char *argv[] = { "bstone", "--configpath", "/save/bstone", NULL };
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        bstone_main(3, argv);
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    SD_Shutdown();
    wup_vfs_shutdown();
    return 0;
}
