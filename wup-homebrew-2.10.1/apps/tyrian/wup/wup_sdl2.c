/* wup_sdl2.c: Native libwup backend (SDL2 shim, 8-bit video, 48 kHz audio thread,
 *             GamePad + Stylus/Touchscreen input, and clean exit) for Tyrian 2000 (OpenTyrian). */
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_tyrian.h"
#include "SDL.h"

WUP_APP("Tyrian 2000");

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static char pak_path[192] = "";
static char save_dir[128] = "/save/tyrian_2000";

static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- Screen 8-bit & Scaling ---------------- */
static uint8_t *fb8 = NULL;
static uint32_t fb8_stride = 864;
static int scale_mode = 0; /* 0: 768x480 (4:3), 1: 854x480 (full), 2: 640x400 (2x) */
static int dst_x0 = 43, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint16_t lut_x[GFX_W];
static uint16_t lut_y[GFX_H];
static const uint8_t *last_pixels = NULL;
static int last_pitch = 320, last_w = 320, last_h = 200;

static void rebuild_scale_lut(void) {
    if (scale_mode == 0) {
        dst_w = 768; dst_h = 480;
    } else if (scale_mode == 1) {
        dst_w = GFX_W; dst_h = GFX_H;
    } else {
        dst_w = 640; dst_h = 400;
    }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++) lut_x[x] = (uint16_t)((x * 320) / dst_w);
    for (int y = 0; y < dst_h; y++) lut_y[y] = (uint16_t)((y * 200) / dst_h);
    if (fb8) {
        memset(fb8, 0, fb8_stride * GFX_H);
        wup_present8(0, GFX_H);
    }
}

void wup_tyrian_init_screen8(void) {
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
}

void wup_tyrian_set_palette(int index, uint8_t r, uint8_t g, uint8_t b) {
    if (!fb8 || index < 0 || index >= 256) return;
    wup_palette(index, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
}

void wup_tyrian_blit8(const uint8_t *pixels, int pitch, int w, int h) {
    if (!fb8 || !pixels) return;
    last_pixels = pixels;
    last_pitch = pitch;
    last_w = w;
    last_h = h;
    int prev_sy = -1;
    uint8_t *prev_row = NULL;
    for (int y = 0; y < dst_h; y++) {
        uint8_t *dst = fb8 + (dst_y0 + y) * fb8_stride + dst_x0;
        int sy = lut_y[y];
        if (sy == prev_sy && prev_row) {
            memcpy(dst, prev_row, (size_t)dst_w);
        } else {
            const uint8_t *srow = pixels + sy * pitch;
            for (int x = 0; x < dst_w; x++) dst[x] = srow[lut_x[x]];
            prev_sy = sy;
            prev_row = dst;
        }
    }
    wup_present8(dst_y0, dst_h);
}

void wup_tyrian_cycle_aspect(void) {
    scale_mode = (scale_mode + 1) % 3;
    rebuild_scale_lut();
    if (last_pixels) wup_tyrian_blit8(last_pixels, last_pitch, last_w, last_h);
}

void wup_tyrian_get_dst_rect(int *x, int *y, int *w, int *h) {
    if (x) *x = dst_x0;
    if (y) *y = dst_y0;
    if (w) *w = dst_w;
    if (h) *h = dst_h;
}

/* ---------------- Rumble & Error UI ---------------- */
void wup_tyrian_rumble(int ms) {
    if (ms <= 0) return;
    uint32_t end = SDL_GetTicks() + (uint32_t)ms;
    if ((int32_t)(end - rumble_until_ms) > 0) rumble_until_ms = end;
    wup_rumble(1);
}

static void update_rumble(void) {
    if (rumble_until_ms && (int32_t)(SDL_GetTicks() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0;
        wup_rumble(0);
    }
}

void wup_tyrian_show_error(const char *title, const char *line1, const char *line2) {
    if (line1) { wup_log("[tyrian] "); wup_log(line1); wup_log("\n"); }
    if (line2) { wup_log("[tyrian] "); wup_log(line2); wup_log("\n"); }
    if (large_rest_taken) return;
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(24, 16, 46), C24(10, 8, 22));
    gfx_rrect(62, 95, 730, 290, 18, RGB(18, 14, 36), 240);
    gfx_rrect_outline(62, 95, 730, 290, 18, 3, RGB(245, 166, 35));
    gfx_text_c(&font_title, 427, 152, title ? title : "TYRIAN 2000 - ERREUR", RGB(255, 198, 64));
    if (line1) gfx_text_c(&font_body, 427, 212, line1, RGB(245, 240, 230));
    if (line2) gfx_text_c(&font_small, 427, 254, line2, RGB(150, 220, 255));
    char fb[64];
    snprintf(fb, sizeof fb, "Flash libre : %u Ko", (unsigned)(fs_size_kb() - fs_used_kb()));
    gfx_text_c(&font_small, 427, 296, fb, RGB(190, 195, 215));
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

void wup_tyrian_quit(int code) {
    (void)code;
    wup_rumble(0);
    SDL_Quit();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    exit(0);
}

/* ---------------- Data PAK Locator ---------------- */
static int locate_pak(void) {
    const char *appd = wup_app_dir();
    char cands[6][192];
    int n = 0;
    if (appd && appd[0]) {
        snprintf(cands[n++], 192, "%s/tyrian21.pak", appd);
        snprintf(cands[n++], 192, "%s/data/tyrian21.pak", appd);
    }
    snprintf(cands[n++], 192, "/apps/tyrian_2000/tyrian21.pak");
    snprintf(cands[n++], 192, "/apps/tyrian/tyrian21.pak");
    snprintf(cands[n++], 192, "/tyrian21.pak");
    for (int i = 0; i < n; i++) {
        if (fs_filesize(cands[i]) > 0) {
            snprintf(pak_path, sizeof pak_path, "%s", cands[i]);
            return 0;
        }
    }
    return -1;
}

const char *wup_tyrian_pak_path(void) { return pak_path; }
const char *wup_tyrian_savedir(void)  { return save_dir; }

/* ---------------- Input Event Queue (GamePad + Stylus/Touch) ---------------- */
#define EVQ_MAX 64
static SDL_Event evq[EVQ_MAX];
static int evq_r = 0, evq_w = 0;
static int rel_mouse_mode = 0;

static void push_ev(const SDL_Event *e) {
    int nxt = (evq_w + 1) % EVQ_MAX;
    if (nxt == evq_r) return;
    evq[evq_w] = *e;
    evq_w = nxt;
}

static void push_key(SDL_Scancode sc, int down) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.state = down ? 1 : 0;
    e.key.keysym.scancode = sc;
    e.key.keysym.sym = (sc == SDL_SCANCODE_RETURN) ? SDLK_RETURN
                     : (sc == SDL_SCANCODE_ESCAPE) ? SDLK_ESCAPE
                     : (sc == SDL_SCANCODE_SPACE)  ? SDLK_SPACE : 0;
    push_ev(&e);
}

#define STICK_DZ 300
enum {
    TB_UP = 0, TB_DOWN, TB_LEFT, TB_RIGHT,
    TB_FIRE, TB_CHGFIRE, TB_LSIDE, TB_RSIDE, TB_ESC,
    TB_COUNT
};
static const SDL_Scancode tb_sc[TB_COUNT] = {
    SDL_SCANCODE_UP,
    SDL_SCANCODE_DOWN,
    SDL_SCANCODE_LEFT,
    SDL_SCANCODE_RIGHT,
    SDL_SCANCODE_SPACE,
    SDL_SCANCODE_RETURN,
    SDL_SCANCODE_LCTRL,
    SDL_SCANCODE_LALT,
    SDL_SCANCODE_ESCAPE
};
static uint8_t tb_prev[TB_COUNT];
static unsigned raw_prev = 0;
static int touch_was = 0;
static int touch_prev_x = 0, touch_prev_y = 0;

static void poll_gamepad(void) {
    update_rumble();
    unsigned b = wup_buttons();
    unsigned pressed = b & ~raw_prev;
    raw_prev = b;

    if (pressed & WUP_HOME) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_QUIT;
        push_ev(&e);
        return;
    }
    if (pressed & WUP_MINUS) {
        wup_tyrian_cycle_aspect();
    }

    int sx = wup_stick(0, 0);
    int sy = wup_stick(0, 1); /* +Y is up */

    uint8_t cur[TB_COUNT];
    cur[TB_UP]      = ((b & WUP_UP)    || sy >  STICK_DZ) ? 1 : 0;
    cur[TB_DOWN]    = ((b & WUP_DOWN)  || sy < -STICK_DZ) ? 1 : 0;
    cur[TB_LEFT]    = ((b & WUP_LEFT)  || sx < -STICK_DZ) ? 1 : 0;
    cur[TB_RIGHT]   = ((b & WUP_RIGHT) || sx >  STICK_DZ) ? 1 : 0;
    cur[TB_FIRE]    = (b & (WUP_B | WUP_ZR)) ? 1 : 0;
    cur[TB_CHGFIRE] = (b & (WUP_A | WUP_ZL)) ? 1 : 0;
    cur[TB_LSIDE]   = (b & (WUP_Y | WUP_L))  ? 1 : 0;
    cur[TB_RSIDE]   = (b & (WUP_X | WUP_R))  ? 1 : 0;
    cur[TB_ESC]     = (b & WUP_PLUS) ? 1 : 0;

    for (int i = 0; i < TB_COUNT; i++) {
        if (cur[i] != tb_prev[i]) {
            push_key(tb_sc[i], cur[i]);
            tb_prev[i] = cur[i];
        }
    }

    /* Stylus / Touchscreen -> Mouse (Absolute in menus, 1:1 Relative drag + auto-fire in flight!) */
    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    if (td) {
        if (!touch_was) {
            if (rel_mouse_mode) {
                /* Start dragging ship + hold left mouse button (fire!) */
                SDL_Event eb;
                memset(&eb, 0, sizeof eb);
                eb.type = SDL_MOUSEBUTTONDOWN;
                eb.button.button = SDL_BUTTON_LEFT;
                eb.button.state = 1;
                eb.button.x = tx;
                eb.button.y = ty;
                push_ev(&eb);
            } else {
                /* Menu click: move cursor to tapped spot, then press LMB */
                SDL_Event em, eb;
                memset(&em, 0, sizeof em);
                em.type = SDL_MOUSEMOTION;
                em.motion.x = tx;
                em.motion.y = ty;
                em.motion.state = SDL_BUTTON_LMASK;
                push_ev(&em);
                memset(&eb, 0, sizeof eb);
                eb.type = SDL_MOUSEBUTTONDOWN;
                eb.button.button = SDL_BUTTON_LEFT;
                eb.button.state = 1;
                eb.button.x = tx;
                eb.button.y = ty;
                push_ev(&eb);
            }
            touch_prev_x = tx;
            touch_prev_y = ty;
        } else {
            int dx = tx - touch_prev_x;
            int dy = ty - touch_prev_y;
            if (dx != 0 || dy != 0) {
                SDL_Event em;
                memset(&em, 0, sizeof em);
                em.type = SDL_MOUSEMOTION;
                em.motion.x = tx;
                em.motion.y = ty;
                em.motion.xrel = dx;
                em.motion.yrel = dy;
                em.motion.state = SDL_BUTTON_LMASK;
                push_ev(&em);
                touch_prev_x = tx;
                touch_prev_y = ty;
            }
        }
    } else if (touch_was) {
        SDL_Event eb;
        memset(&eb, 0, sizeof eb);
        eb.type = SDL_MOUSEBUTTONUP;
        eb.button.button = SDL_BUTTON_LEFT;
        eb.button.state = 0;
        eb.button.x = touch_prev_x;
        eb.button.y = touch_prev_y;
        push_ev(&eb);
    }
    touch_was = td;
}

/* ---------------- Audio Thread (24 kHz mono synth -> 48 kHz stereo output) ---------------- */
#define WUP_SYNTH_RATE 24000
#define WUP_SLICE_SRC  240   /* 10 ms @ 24 kHz */
#define WUP_SLICE_OUT  480   /* 10 ms @ 48 kHz */

static SDL_AudioCallback audio_cb = NULL;
static void *audio_ud = NULL;
static volatile int audio_running = 0;
static volatile int audio_paused = 1;
static int audio_thr = -1;
static int audio_sem = -1;
static int audio_hw_open = 0;

static void audio_thread_fn(void *arg) {
    (void)arg;
    static int16_t mono[WUP_SLICE_SRC];
    static int16_t out_lr[WUP_SLICE_OUT * 2];
    int16_t prev_s = 0;

    while (audio_running) {
        if (audio_paused || !audio_cb || !audio_hw_open) {
            wup_thread_sleep(10);
            continue;
        }
        if (wup_audio_queued() > 1440 || wup_audio_room() < WUP_SLICE_OUT) {
            wup_thread_sleep(4);
            continue;
        }
        if (audio_sem > 0) wup_sem_wait(audio_sem, -1);
        audio_cb(audio_ud, (Uint8 *)mono, WUP_SLICE_SRC * (int)sizeof(int16_t));
        if (audio_sem > 0) wup_sem_signal(audio_sem);

        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int16_t cur = mono[i];
            int16_t mid = (int16_t)(((int32_t)prev_s + (int32_t)cur) >> 1);
            out_lr[4 * i + 0] = mid;
            out_lr[4 * i + 1] = mid;
            out_lr[4 * i + 2] = cur;
            out_lr[4 * i + 3] = cur;
            prev_s = cur;
        }
        wup_audio_queue(out_lr, WUP_SLICE_OUT);
    }
}

/* ---------------- SDL2 API Implementation ---------------- */
int SDL_Init(Uint32 flags) {
    (void)flags;
    raw_prev = wup_buttons();
    memset(tb_prev, 0, sizeof tb_prev);
    return 0;
}
int  SDL_InitSubSystem(Uint32 flags) { (void)flags; return 0; }
void SDL_QuitSubSystem(Uint32 flags) { (void)flags; }
void SDL_Quit(void) {
    SDL_CloseAudioDevice(1);
    wup_rumble(0);
}
const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *name, const char *value) { (void)name; (void)value; return SDL_TRUE; }
char *SDL_GetBasePath(void) {
    const char *d = wup_app_dir();
    size_t n = strlen(d ? d : "") + 2;
    char *s = (char *)malloc(n);
    if (s) snprintf(s, n, "%s/", d ? d : "");
    return s;
}
void SDL_free(void *mem) { free(mem); }
size_t SDL_strlcpy(char *dst, const char *src, size_t maxlen) {
    size_t slen = strlen(src);
    if (maxlen > 0) {
        size_t n = (slen >= maxlen) ? maxlen - 1 : slen;
        memcpy(dst, src, n);
        dst[n] = '\0';
    }
    return slen;
}

Uint32 SDL_GetTicks(void) { return (Uint32)((wup_us() - t0_us) / 1000u); }
void SDL_Delay(Uint32 ms) {
    if (ms == 0) { wup_sleep(1); return; }
    wup_sleep((int)ms);
}

SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    (void)flags; (void)R; (void)G; (void)B; (void)A;
    SDL_Surface *s = (SDL_Surface *)calloc(1, sizeof(SDL_Surface));
    SDL_PixelFormat *f = (SDL_PixelFormat *)calloc(1, sizeof(SDL_PixelFormat));
    if (!s || !f) { free(s); free(f); return NULL; }
    f->BitsPerPixel = (Uint8)depth;
    f->BytesPerPixel = (Uint8)((depth + 7) / 8);
    s->format = f;
    s->w = w; s->h = h;
    s->pitch = w * f->BytesPerPixel;
    s->clip_rect.w = w; s->clip_rect.h = h;
    s->pixels = calloc((size_t)s->pitch * (size_t)h, 1);
    if (!s->pixels) { free(f); free(s); return NULL; }
    return s;
}
void SDL_FreeSurface(SDL_Surface *s) {
    if (!s) return;
    free(s->pixels);
    free(s->format);
    free(s);
}
int SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color) {
    if (!dst || !dst->pixels) return -1;
    int x = rect ? rect->x : 0, y = rect ? rect->y : 0;
    int w = rect ? rect->w : dst->w, h = rect ? rect->h : dst->h;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > dst->w) w = dst->w - x;
    if (y + h > dst->h) h = dst->h - y;
    if (w <= 0 || h <= 0) return 0;
    uint8_t *p = (uint8_t *)dst->pixels;
    for (int row = y; row < y + h; row++)
        memset(p + row * dst->pitch + x, (int)(color & 0xFF), (size_t)w);
    return 0;
}
int SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
    if (!src || !dst || !src->pixels || !dst->pixels) return -1;
    int sx = sr ? sr->x : 0, sy = sr ? sr->y : 0;
    int sw = sr ? sr->w : src->w, sh = sr ? sr->h : src->h;
    int dx = dr ? dr->x : 0, dy = dr ? dr->y : 0;
    if (dx < 0) { sx -= dx; sw += dx; dx = 0; }
    if (dy < 0) { sy -= dy; sh += dy; dy = 0; }
    if (sx < 0) { dx -= sx; sw += sx; sx = 0; }
    if (sy < 0) { dy -= sy; sh += sy; sy = 0; }
    if (sx + sw > src->w) sw = src->w - sx;
    if (sy + sh > src->h) sh = src->h - sy;
    if (dx + sw > dst->w) sw = dst->w - dx;
    if (dy + sh > dst->h) sh = dst->h - dy;
    if (sw <= 0 || sh <= 0) return 0;
    const uint8_t *sp = (const uint8_t *)src->pixels;
    uint8_t *dp = (uint8_t *)dst->pixels;
    for (int r = 0; r < sh; r++)
        memcpy(dp + (dy + r) * dst->pitch + dx, sp + (sy + r) * src->pitch + sx, (size_t)sw);
    return 0;
}
Uint32 SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b) {
    (void)fmt;
    return ((Uint32)r << 16) | ((Uint32)g << 8) | (Uint32)b;
}
static SDL_PixelFormat dummy_fmt = { SDL_PIXELFORMAT_RGB888, NULL, 32, 4 };
SDL_PixelFormat *SDL_AllocFormat(Uint32 pf) { (void)pf; return &dummy_fmt; }
void SDL_FreeFormat(SDL_PixelFormat *f) { (void)f; }
const char *SDL_GetPixelFormatName(Uint32 f) { (void)f; return "PAL8"; }

int SDL_GetNumVideoDisplays(void) { return 1; }
int SDL_GetDisplayBounds(int idx, SDL_Rect *r) {
    (void)idx;
    if (r) { r->x = 0; r->y = 0; r->w = GFX_W; r->h = GFX_H; }
    return 0;
}
SDL_Window   *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f) { (void)t;(void)x;(void)y;(void)w;(void)h;(void)f; return (SDL_Window *)1; }
void          SDL_DestroyWindow(SDL_Window *w) { (void)w; }
void          SDL_ShowWindow(SDL_Window *w) { (void)w; }
void          SDL_GetWindowSize(SDL_Window *win, int *w, int *h) { (void)win; if (w) *w = GFX_W; if (h) *h = GFX_H; }
void          SDL_SetWindowSize(SDL_Window *win, int w, int h) { (void)win; (void)w; (void)h; }
void          SDL_SetWindowPosition(SDL_Window *win, int x, int y) { (void)win; (void)x; (void)y; }
int           SDL_GetWindowDisplayIndex(SDL_Window *win) { (void)win; return 0; }
int           SDL_SetWindowFullscreen(SDL_Window *win, Uint32 f) { (void)win; (void)f; return 0; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *win, int i, Uint32 f) { (void)win;(void)i;(void)f; return (SDL_Renderer *)1; }
void          SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
int           SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 R, Uint8 G, Uint8 B, Uint8 A) { (void)r;(void)R;(void)G;(void)B;(void)A; return 0; }
int           SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int           SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *sr, const SDL_Rect *dr) { (void)r;(void)t;(void)sr;(void)dr; return 0; }
void          SDL_RenderPresent(SDL_Renderer *r) { (void)r; }
int           SDL_RenderFlush(SDL_Renderer *r) { (void)r; return 0; }
SDL_Texture  *SDL_CreateTexture(SDL_Renderer *r, Uint32 f, int a, int w, int h) { (void)r;(void)f;(void)a;(void)w;(void)h; return (SDL_Texture *)1; }
void          SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
int           SDL_QueryTexture(SDL_Texture *t, Uint32 *f, int *a, int *w, int *h) { (void)t;(void)f;(void)a; if (w) *w = 320; if (h) *h = 200; return 0; }
int           SDL_ShowSimpleMessageBox(Uint32 f, const char *t, const char *m, SDL_Window *w) {
    (void)f; (void)w;
    wup_tyrian_show_error(t, m, NULL);
    return 0;
}

int SDL_PollEvent(SDL_Event *ev) {
    if (evq_r == evq_w) poll_gamepad();
    if (evq_r == evq_w) return 0;
    if (ev) *ev = evq[evq_r];
    evq_r = (evq_r + 1) % EVQ_MAX;
    return 1;
}
int SDL_PushEvent(SDL_Event *ev) { if (ev) push_ev(ev); return 1; }
int SDL_ShowCursor(int toggle) { (void)toggle; return 0; }
int SDL_SetRelativeMouseMode(SDL_bool enabled) { rel_mouse_mode = enabled ? 1 : 0; return 0; }
void SDL_StartTextInput(void) {}
void SDL_StopTextInput(void) {}
const char *SDL_GetScancodeName(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP:     return "Up";
    case SDL_SCANCODE_DOWN:   return "Down";
    case SDL_SCANCODE_LEFT:   return "Left";
    case SDL_SCANCODE_RIGHT:  return "Right";
    case SDL_SCANCODE_SPACE:  return "Space";
    case SDL_SCANCODE_RETURN: return "Return";
    case SDL_SCANCODE_LCTRL:  return "Left Ctrl";
    case SDL_SCANCODE_LALT:   return "Left Alt";
    case SDL_SCANCODE_ESCAPE: return "Escape";
    default:                  return "";
    }
}
SDL_Scancode SDL_GetScancodeFromName(const char *name) {
    if (!name) return SDL_SCANCODE_UNKNOWN;
    if (!strcmp(name, "Up")) return SDL_SCANCODE_UP;
    if (!strcmp(name, "Down")) return SDL_SCANCODE_DOWN;
    if (!strcmp(name, "Left")) return SDL_SCANCODE_LEFT;
    if (!strcmp(name, "Right")) return SDL_SCANCODE_RIGHT;
    if (!strcmp(name, "Space")) return SDL_SCANCODE_SPACE;
    if (!strcmp(name, "Return")) return SDL_SCANCODE_RETURN;
    if (!strcmp(name, "Left Ctrl")) return SDL_SCANCODE_LCTRL;
    if (!strcmp(name, "Left Alt")) return SDL_SCANCODE_LALT;
    if (!strcmp(name, "Escape")) return SDL_SCANCODE_ESCAPE;
    return SDL_SCANCODE_UNKNOWN;
}

/* Joysticks: handled directly via our low-latency GamePad keyboard/mouse mapper */
int SDL_NumJoysticks(void) { return 0; }
int SDL_JoystickEventState(int s) { return s; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return NULL; }
void SDL_JoystickClose(SDL_Joystick *j) { (void)j; }
const char *SDL_JoystickName(SDL_Joystick *j) { (void)j; return "GamePad"; }
int SDL_JoystickNumAxes(SDL_Joystick *j) { (void)j; return 0; }
int SDL_JoystickNumButtons(SDL_Joystick *j) { (void)j; return 0; }
int SDL_JoystickNumHats(SDL_Joystick *j) { (void)j; return 0; }
void SDL_JoystickUpdate(void) {}
Sint16 SDL_JoystickGetAxis(SDL_Joystick *j, int a) { (void)j;(void)a; return 0; }
Uint8  SDL_JoystickGetButton(SDL_Joystick *j, int b) { (void)j;(void)b; return 0; }
Uint8  SDL_JoystickGetHat(SDL_Joystick *j, int h) { (void)j;(void)h; return 0; }

/* Audio device */
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *dev, int iscap, const SDL_AudioSpec *des, SDL_AudioSpec *obt, int allow) {
    (void)dev; (void)iscap; (void)allow;
    if (!des) return 0;
    audio_cb = des->callback;
    audio_ud = des->userdata;
    if (obt) {
        *obt = *des;
        obt->freq = WUP_SYNTH_RATE;
        obt->format = AUDIO_S16SYS;
        obt->channels = 1;
        obt->samples = WUP_SLICE_SRC;
    }
    audio_sem = wup_sem_new(1, 1);
    audio_hw_open = (!audio_muted && wup_audio_open() == 0) ? 1 : 0;
    audio_paused = 1;
    audio_running = 1;
    audio_thr = wup_thread_start(audio_thread_fn, NULL, 16384, 1);
    return 1;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev) {
    (void)dev;
    if (audio_running) {
        audio_running = 0;
        if (audio_thr >= 0) {
            wup_thread_join(audio_thr, 1000);
            audio_thr = -1;
        }
    }
    if (audio_hw_open) {
        wup_audio_close();
        audio_hw_open = 0;
    }
    if (audio_sem > 0) {
        wup_sem_free(audio_sem);
        audio_sem = -1;
    }
    audio_cb = NULL;
}
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on) { (void)dev; audio_paused = pause_on; }
void SDL_LockAudioDevice(SDL_AudioDeviceID dev)   { (void)dev; if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID dev) { (void)dev; if (audio_sem > 0) wup_sem_signal(audio_sem); }
int  SDL_BuildAudioCVT(SDL_AudioCVT *c, SDL_AudioFormat sf, Uint8 sc, int sr, SDL_AudioFormat df, Uint8 dc, int dr) {
    (void)c;(void)sf;(void)sc;(void)sr;(void)df;(void)dc;(void)dr; return -1;
}
int  SDL_ConvertAudio(SDL_AudioCVT *c) { (void)c; return -1; }

/* Logging */
static void wup_log_out(void *ud, int cat, SDL_LogPriority prio, const char *msg) {
    (void)ud; (void)cat; (void)prio;
    if (msg) { wup_log("[tyrian] "); wup_log(msg); wup_log("\n"); }
}
void SDL_LogSetPriority(int cat, SDL_LogPriority p) { (void)cat; (void)p; }
void SDL_LogGetOutputFunction(SDL_LogOutputFunction *cb, void **ud) {
    if (cb) *cb = wup_log_out;
    if (ud) *ud = NULL;
}
void SDL_Log(const char *fmt, ...) {
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    wup_log_out(NULL, 0, SDL_LOG_PRIORITY_INFO, b);
}
void SDL_LogDebug(int c, const char *fmt, ...) { (void)c; (void)fmt; }
void SDL_LogWarn(int c, const char *fmt, ...) {
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    wup_log_out(NULL, c, SDL_LOG_PRIORITY_WARN, b);
}
void SDL_LogError(int c, const char *fmt, ...) {
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    wup_log_out(NULL, c, SDL_LOG_PRIORITY_ERROR, b);
}

/* ---------------- Network & Scaler Stubs ---------------- */
#include "network.h"
#include "video_scale.h"
bool isNetworkGame = false;
int network_delay = 1;
char *network_opponent_host = NULL;
Uint16 network_player_port = 1333, network_opponent_port = 1333;
char *network_player_name = NULL, *network_opponent_name = NULL;
uint thisPlayerNum = 0;
JE_boolean haltGame = false;
JE_boolean moveOk = true;
JE_boolean pauseRequest = false, skipLevelRequest = false, helpRequest = false, nortShipRequest = false;
JE_boolean yourInGameMenuRequest = false, inGameMenuRequest = false;

uint scaler = 0;
const struct Scalers scalers[] = {
    { 320, 200, NULL, NULL, "GamePad 8-bit" }
};
const uint scalers_count = 1;
void set_scaler_by_name(const char *name) { (void)name; scaler = 0; }

/* ---------------- Entry Point ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    if (!wup_fs_ok()) {
        wup_tyrian_show_error("TYRIAN 2000 - ERREUR", "Filesystem LittleFS indisponible.", NULL);
        return 0;
    }

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, save_dir);

    if (locate_pak() != 0) {
        wup_tyrian_show_error(
            "TYRIAN 2000 - DONNEES MANQUANTES",
            "Fichier tyrian21.pak introuvable !",
            "Installez via + Store ou copiez tyrian21.pak dans /apps/tyrian_2000/");
        return 0;
    }

    char *argv[] = { (char *)"opentyrian", NULL };
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        opentyrian_main(1, argv);
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    return 0;
}
