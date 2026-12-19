/* wup_sdl2.c: Native libwup SDL2 + PIMG backend for Prince of Persia (SDLPoP) on Wii U GamePad.
 *  - Video: 320x200 RGB24/RGBA32 scaled via fast row-cached LUT to wup_screen() (32-bit BGRX)
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3), 854x480 (full), 640x400 (2x).
 *  - Audio: dedicated 48 kHz stereo thread synthesizing 16 kHz stereo (Nuked OPL3 MIDI + digitized SFX)
 *           with exact 3x linear upsampling + full SDL_AudioCVT resampler.
 *  - Input: D-Pad + Left Stick, B Jump/Climb, Y/ZR Action/Sword/Grab, A Confirm+Action,
 *           X Show Time, L QuickSave (F6), R QuickLoad (F9), ZL Restart Level (Ctrl+A),
 *           PLUS Menu (ESC), MINUS Aspect, Touchscreen shortcuts, native rumble, HOME clean exit. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_pop.h"
#include "pop_bundle.h"
#include "SDL2/SDL.h"
#include "SDL2/SDL_image.h"

WUP_APP("Prince of Persia");

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int rumble_active = 0;
static int audio_muted = 0;
static char save_dir[64] = "/save/prince_of_persia";
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- Video (32-bit wup_screen) ---------------- */
struct SDL_Window   { int w, h; Uint32 flags; };
struct SDL_Renderer { int log_w, log_h; SDL_Texture *target; };
struct SDL_Texture  { int w, h; Uint32 format; const uint8_t *pixels; int pitch; int bpp; };

static struct SDL_Window   g_win = { 320, 200, SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN };
static struct SDL_Renderer g_ren = { 320, 200, NULL };
static SDL_Texture        *g_last_tex = NULL;

static int screen_ready = 0;
static int aspect_mode = 0; /* 0 = 4:3 (768x480), 1 = full (854x480), 2 = 2x (640x400) */
static int dst_x0 = 43, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint16_t lut_x[GFX_W];
static uint16_t lut_x3[GFX_W];
static uint16_t lut_x4[GFX_W];
static px_t row_px[GFX_W];

static SDL_Surface *g_overlay_surf = NULL;
static SDL_Rect     g_overlay_rect = { 0, 0, 0, 0 };

void wup_pop_set_overlay(void *surf, const void *rect) {
    g_overlay_surf = (SDL_Surface *)surf;
    if (rect) g_overlay_rect = *(const SDL_Rect *)rect;
    else { g_overlay_rect.x = 0; g_overlay_rect.y = 0; g_overlay_rect.w = 0; g_overlay_rect.h = 0; }
}

static void rebuild_scale_lut(int src_w) {
    if (src_w <= 0) src_w = 320;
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
        uint16_t sx = (uint16_t)((x * src_w) / dst_w);
        lut_x[x]  = sx;
        lut_x3[x] = (uint16_t)(sx * 3u);
        lut_x4[x] = (uint16_t)(sx * 4u);
    }
    if (screen_ready) {
        gfx_fill(0, 0, GFX_W, GFX_H, 0);
        gfx_present_all();
    }
}

void wup_pop_cycle_aspect(void) {
    aspect_mode = (aspect_mode + 1) % 3;
    rebuild_scale_lut(g_last_tex ? g_last_tex->w : 320);
}

static void present_texture(SDL_Texture *t) {
    if (wup_buttons() & WUP_HOME) wup_pop_quit(0);
    if (!t || !t->pixels) return;
    if (!screen_ready) {
        wup_screen();
        screen_ready = 1;
        rebuild_scale_lut(t->w);
    }
    px_t *fb = gfx_fb();
    int sw = t->w, sh = t->h, pitch = t->pitch, bpp = t->bpp;
    if (sw <= 0 || sh <= 0) return;

    SDL_Surface *ov = (g_overlay_surf && g_overlay_surf->pixels && g_overlay_rect.w > 0 && g_overlay_rect.h > 0)
                      ? g_overlay_surf : NULL;
    int ox0 = g_overlay_rect.x, oy0 = g_overlay_rect.y;
    int ox1 = ox0 + g_overlay_rect.w, oy1 = oy0 + g_overlay_rect.h;
    const uint8_t *ov_pix = ov ? (const uint8_t *)ov->pixels : NULL;
    int ov_pitch = ov ? ov->pitch : 0;

    int last_sy = -1;
    for (int y = 0; y < dst_h; y++) {
        int sy = (y * sh) / dst_h;
        if (sy != last_sy) {
            const uint8_t *srow = t->pixels + sy * pitch;
            int has_ov_row = (ov && sy >= oy0 && sy < oy1 && sy < ov->h);
            const uint8_t *orow = has_ov_row ? (ov_pix + sy * ov_pitch) : NULL;
            if (bpp == 3 && !has_ov_row) {
                for (int x = 0; x < dst_w; x++) {
                    const uint8_t *p = srow + lut_x3[x];
                    row_px[x] = RGB(p[0], p[1], p[2]);
                }
            } else if (bpp == 3) {
                for (int x = 0; x < dst_w; x++) {
                    int sx = lut_x[x];
                    const uint8_t *p = srow + lut_x3[x];
                    int r = p[0], g = p[1], b = p[2];
                    if (sx >= ox0 && sx < ox1 && sx < ov->w) {
                        const uint8_t *op = orow + lut_x4[x];
                        int a = op[3];
                        if (a == 255) {
                            r = op[0]; g = op[1]; b = op[2];
                        } else if (a > 0) {
                            int inv = 255 - a;
                            r = (op[0] * a + r * inv) >> 8;
                            g = (op[1] * a + g * inv) >> 8;
                            b = (op[2] * a + b * inv) >> 8;
                        }
                    }
                    row_px[x] = RGB(r, g, b);
                }
            } else if (bpp == 4) {
                for (int x = 0; x < dst_w; x++) {
                    const uint8_t *p = srow + lut_x4[x];
                    row_px[x] = RGB(p[0], p[1], p[2]);
                }
            }
            last_sy = sy;
        }
        memcpy(fb + (dst_y0 + y) * GFX_W + dst_x0, row_px, (size_t)dst_w * sizeof(px_t));
    }
    gfx_present_all();
}

/* ---------------- Rumble ---------------- */
void wup_pop_rumble(int ms) {
    if (ms <= 0) return;
    uint32_t until = SDL_GetTicks() + (uint32_t)ms;
    if (until > rumble_until_ms) rumble_until_ms = until;
    if (!rumble_active) {
        rumble_active = 1;
        wup_rumble(1);
    }
}

static void update_rumble(void) {
    if (rumble_active && (int32_t)(SDL_GetTicks() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0;
        rumble_active = 0;
        wup_rumble(0);
    }
}

/* ---------------- Error Popup & Exit ---------------- */
void wup_pop_show_error(const char *title, const char *line1, const char *line2) {
    if (line1) { wup_log("[pop] "); wup_log(line1); wup_log("\n"); }
    if (line2) { wup_log("[pop] "); wup_log(line2); wup_log("\n"); }
    wup_rumble(0);
    SDL_CloseAudio();
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(32, 18, 42), C24(14, 8, 22));
    gfx_rrect(62, 95, 730, 290, 18, RGB(24, 14, 34), 240);
    gfx_rrect_outline(62, 95, 730, 290, 18, 3, RGB(230, 175, 55));
    gfx_text_c(&font_title, 427, 152, title ? title : "PRINCE OF PERSIA - ERREUR", RGB(255, 210, 80));
    if (line1) gfx_text_c(&font_body, 427, 212, line1, RGB(250, 245, 240));
    if (line2) gfx_text_c(&font_small, 427, 254, line2, RGB(220, 195, 160));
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

void wup_pop_quit(int code) {
    (void)code;
    wup_rumble(0);
    SDL_CloseAudio();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    while (1) wup_sleep(100);
}

const char *wup_pop_savedir(void) { return save_dir; }

/* ---------------- Timers (polled cleanly on main thread) ---------------- */
#define MAX_TIMERS 8
typedef struct {
    int active;
    int id;
    uint32_t next_ms;
    SDL_TimerCallback cb;
    void *param;
} pop_timer_t;

static pop_timer_t timers[MAX_TIMERS];
static int next_timer_id = 1;

static void tick_timers(void) {
    uint32_t now = SDL_GetTicks();
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].active && (int32_t)(now - timers[i].next_ms) >= 0) {
            SDL_TimerCallback cb = timers[i].cb;
            void *param = timers[i].param;
            uint32_t interval = cb ? cb(0, param) : 0;
            if (interval > 0 && timers[i].active) {
                timers[i].next_ms = now + interval;
            } else {
                timers[i].active = 0;
            }
        }
    }
}

SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback cb, void *param) {
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (!timers[i].active) {
            timers[i].active = 1;
            timers[i].id = next_timer_id++;
            timers[i].next_ms = SDL_GetTicks() + (interval ? interval : 1);
            timers[i].cb = cb;
            timers[i].param = param;
            return timers[i].id;
        }
    }
    return 0;
}

SDL_bool SDL_RemoveTimer(SDL_TimerID id) {
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].active && timers[i].id == id) {
            timers[i].active = 0;
            return SDL_TRUE;
        }
    }
    return SDL_FALSE;
}

/* ---------------- Input Event Queue ---------------- */
#define EVQ_MAX 64
static SDL_Event evq[EVQ_MAX];
static int evq_r = 0, evq_w = 0;
static Uint8 key_state[SDL_NUM_SCANCODES];
static unsigned raw_prev = 0;
static int touch_was_down = 0;

static void push_ev(const SDL_Event *e) {
    int nxt = (evq_w + 1) % EVQ_MAX;
    if (nxt == evq_r) return;
    evq[evq_w] = *e;
    evq_w = nxt;
}

static void push_key(SDL_Scancode sc, SDL_Keycode sym, Uint16 mod, int down) {
    if (sc < SDL_NUM_SCANCODES) key_state[sc] = down ? 1 : 0;
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.timestamp = SDL_GetTicks();
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.keysym.scancode = sc;
    e.key.keysym.sym = sym;
    e.key.keysym.mod = mod;
    push_ev(&e);
}

#define STICK_DZ 280
enum {
    PB_UP = 0, PB_DOWN, PB_LEFT, PB_RIGHT,
    PB_SHIFT, PB_ENTER, PB_SPACE, PB_ESC,
    PB_F6, PB_F9, PB_CTRL_A,
    PB_COUNT
};
static uint8_t pb_prev[PB_COUNT];

static void emit_pb(int idx, int down) {
    switch (idx) {
    case PB_UP:     push_key(SDL_SCANCODE_UP,     SDLK_UP,     KMOD_NONE,   down); break;
    case PB_DOWN:   push_key(SDL_SCANCODE_DOWN,   SDLK_DOWN,   KMOD_NONE,   down); break;
    case PB_LEFT:   push_key(SDL_SCANCODE_LEFT,   SDLK_LEFT,   KMOD_NONE,   down); break;
    case PB_RIGHT:  push_key(SDL_SCANCODE_RIGHT,  SDLK_RIGHT,  KMOD_NONE,   down); break;
    case PB_SHIFT:  push_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, down ? KMOD_LSHIFT : KMOD_NONE, down); break;
    case PB_ENTER:  push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, KMOD_NONE,   down); break;
    case PB_SPACE:  push_key(SDL_SCANCODE_SPACE,  SDLK_SPACE,  KMOD_NONE,   down); break;
    case PB_ESC:    push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, KMOD_NONE,   down); break;
    case PB_F6:     push_key(SDL_SCANCODE_F6,     SDLK_F6,     KMOD_NONE,   down); break;
    case PB_F9:     push_key(SDL_SCANCODE_F9,     SDLK_F9,     KMOD_NONE,   down); break;
    case PB_CTRL_A:
        push_key(SDL_SCANCODE_LCTRL, SDLK_LCTRL, down ? KMOD_LCTRL : KMOD_NONE, down);
        push_key(SDL_SCANCODE_A,     SDLK_a,     down ? KMOD_LCTRL : KMOD_NONE, down);
        break;
    }
}

static void poll_gamepad(void) {
    update_rumble();
    tick_timers();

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
        wup_pop_cycle_aspect();
    }

    int sx = wup_stick(0, 0);
    int sy = wup_stick(0, 1); /* +Y is up */

    int tx = 0, ty = 0;
    int td = wup_touch(&tx, &ty);
    int touch_enter = 0, touch_esc = 0, touch_f6 = 0, touch_f9 = 0;
    if (td && !touch_was_down) {
        if (ty < 90 && tx < 160)             touch_esc = 1;
        else if (ty >= 380 && tx < 220)      touch_f6  = 1;
        else if (ty >= 380 && tx >= GFX_W - 220) touch_f9 = 1;
        else                                 touch_enter = 1;
    }
    touch_was_down = td;

    uint8_t cur[PB_COUNT];
    cur[PB_UP]     = ((b & (WUP_UP | WUP_B))    || sy >  STICK_DZ) ? 1 : 0;
    cur[PB_DOWN]   = ((b & WUP_DOWN)            || sy < -STICK_DZ) ? 1 : 0;
    cur[PB_LEFT]   = ((b & WUP_LEFT)            || sx < -STICK_DZ) ? 1 : 0;
    cur[PB_RIGHT]  = ((b & WUP_RIGHT)           || sx >  STICK_DZ) ? 1 : 0;
    cur[PB_SHIFT]  = (b & (WUP_Y | WUP_ZR | WUP_A)) ? 1 : 0;
    cur[PB_ENTER]  = ((b & WUP_A) || touch_enter) ? 1 : 0;
    cur[PB_SPACE]  = (b & WUP_X) ? 1 : 0;
    cur[PB_ESC]    = ((b & WUP_PLUS) || touch_esc) ? 1 : 0;
    cur[PB_F6]     = ((b & WUP_L) || touch_f6) ? 1 : 0;
    cur[PB_F9]     = ((b & WUP_R) || touch_f9) ? 1 : 0;
    cur[PB_CTRL_A] = (b & WUP_ZL) ? 1 : 0;

    for (int i = 0; i < PB_COUNT; i++) {
        if (cur[i] != pb_prev[i]) {
            emit_pb(i, cur[i]);
            pb_prev[i] = cur[i];
        }
    }
    if (touch_enter) { emit_pb(PB_ENTER, 0); pb_prev[PB_ENTER] = 0; }
    if (touch_esc)   { emit_pb(PB_ESC,   0); pb_prev[PB_ESC]   = 0; }
    if (touch_f6)    { emit_pb(PB_F6,    0); pb_prev[PB_F6]    = 0; }
    if (touch_f9)    { emit_pb(PB_F9,    0); pb_prev[PB_F9]    = 0; }
}

/* ---------------- Audio Thread (16 kHz stereo -> 48 kHz 3x linear) ---------------- */
#define WUP_SYNTH_RATE 16000
#define WUP_SLICE_SRC  160
#define WUP_SLICE_OUT  480

static SDL_AudioCallback audio_cb = NULL;
static void *audio_ud = NULL;
static volatile int audio_running = 0;
static volatile int audio_paused = 1;
static int audio_thr = -1;
static int audio_sem = -1;
static volatile int audio_lock_owner = -2;
static volatile int audio_lock_depth = 0;
static int audio_hw_open = 0;

static void audio_thread_fn(void *arg) {
    (void)arg;
    static int16_t raw16[WUP_SLICE_SRC * 2];
    static int16_t out48[WUP_SLICE_OUT * 2];
    int16_t prev_l = 0, prev_r = 0;

    int burst = 0;
    while (audio_running) {
        if (audio_paused || !audio_cb || !audio_hw_open) {
            burst = 0;
            wup_thread_sleep(10);
            continue;
        }
        if (wup_audio_queued() > 2880 || wup_audio_room() < WUP_SLICE_OUT) {
            burst = 0;
            wup_thread_sleep(4);
            continue;
        }
        SDL_LockAudio();
        memset(raw16, 0, sizeof raw16);
        audio_cb(audio_ud, (Uint8 *)raw16, (int)sizeof raw16);
        SDL_UnlockAudio();

        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int32_t cl = raw16[2 * i], cr = raw16[2 * i + 1];
            int32_t dl = cl - prev_l, dr = cr - prev_r;
            out48[6 * i + 0] = (int16_t)(prev_l + ((dl * 21845) >> 16));
            out48[6 * i + 1] = (int16_t)(prev_r + ((dr * 21845) >> 16));
            out48[6 * i + 2] = (int16_t)(prev_l + ((dl * 43691) >> 16));
            out48[6 * i + 3] = (int16_t)(prev_r + ((dr * 43691) >> 16));
            out48[6 * i + 4] = (int16_t)cl;
            out48[6 * i + 5] = (int16_t)cr;
            prev_l = (int16_t)cl; prev_r = (int16_t)cr;
        }
        wup_audio_queue(out48, WUP_SLICE_OUT);
        if (++burst >= 2) {
            burst = 0;
            wup_thread_sleep(2);
        }
    }
}

/* ---------------- Surfaces & Blitting ---------------- */
static Uint8 shift_from_mask(Uint32 m) {
    if (!m) return 0;
    Uint8 s = 0;
    while ((m & 1u) == 0 && s < 24) { m >>= 1; s++; }
    return s;
}

static SDL_Surface *alloc_surface_pal(int w, int h, int depth, int ncolors, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (ncolors < 16) ncolors = 16;
    if (ncolors > 256) ncolors = 256;
    SDL_Surface *s = (SDL_Surface *)calloc(1, sizeof(SDL_Surface));
    SDL_PixelFormat *f = (SDL_PixelFormat *)calloc(1, sizeof(SDL_PixelFormat));
    if (!s || !f) { free(f); free(s); goto oom; }

    f->refcount = 1;
    f->BitsPerPixel = (Uint8)depth;
    f->BytesPerPixel = (Uint8)((depth + 7) / 8);
    if (depth == 8) {
        f->format = SDL_PIXELFORMAT_INDEX8;
        SDL_Palette *p = (SDL_Palette *)calloc(1, sizeof(SDL_Palette));
        SDL_Color *cols = (SDL_Color *)calloc((size_t)ncolors, sizeof(SDL_Color));
        if (!p || !cols) { free(cols); free(p); free(f); free(s); goto oom; }
        p->ncolors = ncolors;
        p->colors = cols;
        p->refcount = 1;
        for (int i = 0; i < ncolors; i++) cols[i].a = 255;
        f->palette = p;
    } else if (depth == 24) {
        f->format = SDL_PIXELFORMAT_RGB24;
        f->Rmask = R ? R : 0x0000FFu; f->Rshift = shift_from_mask(f->Rmask);
        f->Gmask = G ? G : 0x00FF00u; f->Gshift = shift_from_mask(f->Gmask);
        f->Bmask = B ? B : 0xFF0000u; f->Bshift = shift_from_mask(f->Bmask);
        f->Amask = 0; f->Ashift = 0;
    } else {
        f->Rmask = R ? R : 0x000000FFu; f->Rshift = shift_from_mask(f->Rmask);
        f->Gmask = G ? G : 0x0000FF00u; f->Gshift = shift_from_mask(f->Gmask);
        f->Bmask = B ? B : 0x00FF0000u; f->Bshift = shift_from_mask(f->Bmask);
        f->Amask = A ? A : 0xFF000000u; f->Ashift = shift_from_mask(f->Amask);
        f->format = (f->Rshift == 16) ? SDL_PIXELFORMAT_ARGB8888 : SDL_PIXELFORMAT_ABGR8888;
    }

    s->format = f;
    s->w = w; s->h = h;
    s->pitch = w * f->BytesPerPixel;
    s->clip_rect.x = 0; s->clip_rect.y = 0;
    s->clip_rect.w = w; s->clip_rect.h = h;
    s->refcount = 1;
    s->alpha_mod = 255;
    s->blend_mode = (depth == 32) ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE;
    s->pixels = calloc((size_t)s->pitch * (size_t)h + 4u, 1);
    if (!s->pixels) {
        if (f->palette) { free(f->palette->colors); free(f->palette); }
        free(f); free(s);
        goto oom;
    }
    return s;
oom:
    {
        char msg[96];
        snprintf(msg, sizeof msg, "Surface %dx%dx%db (%d Ko) impossible",
                 w, h, depth, (int)(((size_t)w * (size_t)h * (size_t)((depth + 7) / 8)) / 1024u));
        wup_pop_show_error("PRINCE OF PERSIA - MEMOIRE", msg, "Memoire heap insuffisante");
        wup_pop_quit(1);
    }
    return NULL;
}

static SDL_Surface *alloc_surface(int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    return alloc_surface_pal(w, h, depth, 16, R, G, B, A);
}

SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    (void)flags;
    return alloc_surface(w, h, depth, R, G, B, A);
}

void SDL_FreeSurface(SDL_Surface *s) {
    if (!s) return;
    if (--s->refcount > 0) return;
    if (s->format) {
        if (s->format->palette && --s->format->palette->refcount <= 0) {
            free(s->format->palette->colors);
            free(s->format->palette);
        }
        free(s->format);
    }
    free(s->pixels);
    free(s);
}

int  SDL_LockSurface(SDL_Surface *s) { (void)s; return 0; }
void SDL_UnlockSurface(SDL_Surface *s) { (void)s; }

int SDL_SetPaletteColors(SDL_Palette *p, const SDL_Color *colors, int firstcolor, int ncolors) {
    if (!p || !p->colors || !colors) return -1;
    if (firstcolor < 0 || ncolors <= 0) return 0;
    int need = firstcolor + ncolors;
    if (need > 256) need = 256;
    if (need > p->ncolors) {
        SDL_Color *nc = (SDL_Color *)realloc(p->colors, (size_t)need * sizeof(SDL_Color));
        if (nc) {
            for (int i = p->ncolors; i < need; i++) {
                nc[i].r = nc[i].g = nc[i].b = 0; nc[i].a = 255;
            }
            p->colors = nc;
            p->ncolors = need;
        }
    }
    for (int i = 0; i < ncolors && firstcolor + i < p->ncolors; i++)
        p->colors[firstcolor + i] = colors[i];
    return 0;
}

int SDL_SetSurfacePalette(SDL_Surface *s, SDL_Palette *p) {
    if (!s || !s->format || !p) return -1;
    if (s->format->palette == p) return 0;
    if (s->format->palette && --s->format->palette->refcount <= 0) {
        free(s->format->palette->colors);
        free(s->format->palette);
    }
    p->refcount++;
    s->format->palette = p;
    return 0;
}

int SDL_SetColorKey(SDL_Surface *s, int flag, Uint32 key) {
    if (!s) return -1;
    s->has_colorkey = flag ? SDL_TRUE : SDL_FALSE;
    s->colorkey = key;
    if (s->format) s->format->colorkey = key;
    return 0;
}

int SDL_SetSurfaceAlphaMod(SDL_Surface *s, Uint8 alpha) {
    if (!s) return -1;
    s->alpha_mod = alpha;
    if (s->format) s->format->alpha = alpha;
    return 0;
}

int SDL_SetSurfaceBlendMode(SDL_Surface *s, SDL_BlendMode mode) {
    if (!s) return -1;
    s->blend_mode = mode;
    return 0;
}

SDL_bool SDL_SetClipRect(SDL_Surface *s, const SDL_Rect *rect) {
    if (!s) return SDL_FALSE;
    if (!rect) {
        s->clip_rect.x = 0; s->clip_rect.y = 0;
        s->clip_rect.w = s->w; s->clip_rect.h = s->h;
        return SDL_TRUE;
    }
    int x0 = rect->x, y0 = rect->y, x1 = x0 + rect->w, y1 = y0 + rect->h;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w; if (y1 > s->h) y1 = s->h;
    s->clip_rect.x = x0; s->clip_rect.y = y0;
    s->clip_rect.w = (x1 > x0) ? (x1 - x0) : 0;
    s->clip_rect.h = (y1 > y0) ? (y1 - y0) : 0;
    return (s->clip_rect.w > 0 && s->clip_rect.h > 0) ? SDL_TRUE : SDL_FALSE;
}

Uint32 SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b) {
    return SDL_MapRGBA(fmt, r, g, b, 255);
}

Uint32 SDL_MapRGBA(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    if (!fmt) return (Uint32)r | ((Uint32)g << 8) | ((Uint32)b << 16) | ((Uint32)a << 24);
    if (fmt->BitsPerPixel == 8 && fmt->palette && fmt->palette->colors) {
        int best = 0, best_d = 0x7FFFFFFF;
        for (int i = 0; i < fmt->palette->ncolors; i++) {
            int dr = (int)fmt->palette->colors[i].r - (int)r;
            int dg = (int)fmt->palette->colors[i].g - (int)g;
            int db = (int)fmt->palette->colors[i].b - (int)b;
            int d = dr * dr + dg * dg + db * db;
            if (d < best_d) { best_d = d; best = i; if (d == 0) break; }
        }
        return (Uint32)best;
    }
    return ((Uint32)r << fmt->Rshift) | ((Uint32)g << fmt->Gshift)
         | ((Uint32)b << fmt->Bshift) | (fmt->Amask ? ((Uint32)a << fmt->Ashift) : 0u);
}

const char *SDL_GetPixelFormatName(Uint32 format) {
    if (format == SDL_PIXELFORMAT_INDEX8)   return "INDEX8";
    if (format == SDL_PIXELFORMAT_RGB24)    return "RGB24";
    if (format == SDL_PIXELFORMAT_ABGR8888) return "ABGR8888";
    return "UNKNOWN";
}

int SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color) {
    if (!dst || !dst->pixels) return -1;
    int x0 = rect ? rect->x : 0;
    int y0 = rect ? rect->y : 0;
    int x1 = x0 + (rect ? rect->w : dst->w);
    int y1 = y0 + (rect ? rect->h : dst->h);
    int cx0 = dst->clip_rect.x, cy0 = dst->clip_rect.y;
    int cx1 = cx0 + dst->clip_rect.w, cy1 = cy0 + dst->clip_rect.h;
    if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0;
    if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1;
    if (x1 <= x0 || y1 <= y0) return 0;

    int bpp = dst->format->BytesPerPixel;
    uint8_t *base = (uint8_t *)dst->pixels;
    if (bpp == 1) {
        for (int y = y0; y < y1; y++)
            memset(base + y * dst->pitch + x0, (int)(color & 0xFF), (size_t)(x1 - x0));
    } else if (bpp == 3) {
        uint8_t r = (uint8_t)(color & 0xFF), g = (uint8_t)((color >> 8) & 0xFF), b = (uint8_t)((color >> 16) & 0xFF);
        for (int y = y0; y < y1; y++) {
            uint8_t *p = base + y * dst->pitch + x0 * 3;
            for (int x = x0; x < x1; x++, p += 3) { p[0] = r; p[1] = g; p[2] = b; }
        }
    } else if (bpp == 4) {
        for (int y = y0; y < y1; y++) {
            uint32_t *p = (uint32_t *)(base + y * dst->pitch + x0 * 4);
            for (int x = x0; x < x1; x++) *p++ = color;
        }
    }
    return 0;
}

static inline void read_pixel_rgba(const SDL_Surface *s, const uint8_t *p, int bpp,
                                   uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a, uint32_t *raw) {
    if (bpp == 1) {
        uint8_t idx = p[0];
        *raw = idx;
        if (s->format->palette && s->format->palette->colors) {
            int nc = s->format->palette->ncolors;
            SDL_Color c = s->format->palette->colors[(idx < nc) ? idx : 0];
            *r = c.r; *g = c.g; *b = c.b; *a = c.a;
        } else {
            *r = *g = *b = idx; *a = 255;
        }
    } else if (bpp == 3) {
        *r = p[0]; *g = p[1]; *b = p[2]; *a = 255;
        *raw = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    } else {
        uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        *raw = v;
        *r = (uint8_t)((v >> s->format->Rshift) & 0xFFu);
        *g = (uint8_t)((v >> s->format->Gshift) & 0xFFu);
        *b = (uint8_t)((v >> s->format->Bshift) & 0xFFu);
        *a = s->format->Amask ? (uint8_t)((v >> s->format->Ashift) & 0xFFu) : 255;
    }
}

static inline void write_pixel_rgba(const SDL_Surface *d, uint8_t *dp, int dbpp,
                                    uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (dbpp == 3) {
        dp[0] = r; dp[1] = g; dp[2] = b;
    } else if (dbpp == 4) {
        uint32_t v = ((uint32_t)r << d->format->Rshift)
                   | ((uint32_t)g << d->format->Gshift)
                   | ((uint32_t)b << d->format->Bshift)
                   | (d->format->Amask ? ((uint32_t)a << d->format->Ashift) : 0u);
        dp[0] = (uint8_t)(v & 0xFFu);
        dp[1] = (uint8_t)((v >> 8) & 0xFFu);
        dp[2] = (uint8_t)((v >> 16) & 0xFFu);
        dp[3] = (uint8_t)((v >> 24) & 0xFFu);
    }
}

int SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
    if (!src || !dst || !src->pixels || !dst->pixels) return -1;
    int sx = sr ? sr->x : 0, sy = sr ? sr->y : 0;
    int sw = sr ? sr->w : src->w, sh = sr ? sr->h : src->h;
    int dx = dr ? dr->x : 0, dy = dr ? dr->y : 0;

    if (sx < 0) { dx -= sx; sw += sx; sx = 0; }
    if (sy < 0) { dy -= sy; sh += sy; sy = 0; }
    if (sx + sw > src->w) sw = src->w - sx;
    if (sy + sh > src->h) sh = src->h - sy;

    int cx0 = dst->clip_rect.x, cy0 = dst->clip_rect.y;
    int cx1 = cx0 + dst->clip_rect.w, cy1 = cy0 + dst->clip_rect.h;
    if (dx < cx0) { int d = cx0 - dx; sx += d; sw -= d; dx = cx0; }
    if (dy < cy0) { int d = cy0 - dy; sy += d; sh -= d; dy = cy0; }
    if (dx + sw > cx1) sw = cx1 - dx;
    if (dy + sh > cy1) sh = cy1 - dy;
    if (dr) { dr->x = dx; dr->y = dy; dr->w = sw > 0 ? sw : 0; dr->h = sh > 0 ? sh : 0; }
    if (sw <= 0 || sh <= 0) return 0;

    int sbpp = src->format->BytesPerPixel;
    int dbpp = dst->format->BytesPerPixel;
    const uint8_t *sbase = (const uint8_t *)src->pixels;
    uint8_t *dbase = (uint8_t *)dst->pixels;
    int use_ck = src->has_colorkey;
    uint32_t ck = src->colorkey;
    int use_blend = (src->blend_mode == SDL_BLENDMODE_BLEND) || (src->alpha_mod < 255);
    int amod = src->alpha_mod;

    /* Fast paths for common SDLPoP blits */
    if (sbpp == 1 && dbpp == 3 && !use_blend && src->format->palette && src->format->palette->colors) {
        const SDL_Color *pal = src->format->palette->colors;
        int nc = src->format->palette->ncolors;
        uint8_t ck8 = (uint8_t)(ck & 0xFF);
        for (int r = 0; r < sh; r++) {
            const uint8_t *sp = sbase + (sy + r) * src->pitch + sx;
            uint8_t *dp = dbase + (dy + r) * dst->pitch + dx * 3;
            if (use_ck) {
                for (int c = 0; c < sw; c++, dp += 3) {
                    uint8_t v = sp[c];
                    if (v != ck8) {
                        SDL_Color col = pal[(v < nc) ? v : 0];
                        dp[0] = col.r; dp[1] = col.g; dp[2] = col.b;
                    }
                }
            } else {
                for (int c = 0; c < sw; c++, dp += 3) {
                    uint8_t v = sp[c];
                    SDL_Color col = pal[(v < nc) ? v : 0];
                    dp[0] = col.r; dp[1] = col.g; dp[2] = col.b;
                }
            }
        }
        return 0;
    }
    if (sbpp == dbpp && !use_ck && !use_blend &&
        (sbpp != 4 || src->format->Rshift == dst->format->Rshift)) {
        size_t rowb = (size_t)sw * (size_t)sbpp;
        for (int r = 0; r < sh; r++)
            memcpy(dbase + (dy + r) * dst->pitch + dx * dbpp, sbase + (sy + r) * src->pitch + sx * sbpp, rowb);
        return 0;
    }

    /* General path: handles 8/24/32 -> 8/24/32 with colorkey + alpha/add/mod blending */
    SDL_BlendMode bm = src->blend_mode;
    for (int row = 0; row < sh; row++) {
        const uint8_t *sp = sbase + (sy + row) * src->pitch + sx * sbpp;
        uint8_t *dp = dbase + (dy + row) * dst->pitch + dx * dbpp;
        for (int col = 0; col < sw; col++, sp += sbpp, dp += dbpp) {
            uint8_t sr8, sg8, sb8, sa8;
            uint32_t raw;
            read_pixel_rgba(src, sp, sbpp, &sr8, &sg8, &sb8, &sa8, &raw);
            if (use_ck && (sbpp == 1 ? (raw == (ck & 0xFF)) : ((raw & 0xFFFFFFu) == (ck & 0xFFFFFFu))))
                continue;
            if (dbpp == 1) {
                dp[0] = (sbpp == 1) ? (uint8_t)raw : (uint8_t)SDL_MapRGB(dst->format, sr8, sg8, sb8);
                continue;
            }
            int eff_a = (sbpp == 4) ? ((sa8 * amod) / 255) : amod;
            if (bm == SDL_BLENDMODE_MOD) {
                uint8_t dr8, dg8, db8, da8; uint32_t draw;
                read_pixel_rgba(dst, dp, dbpp, &dr8, &dg8, &db8, &da8, &draw);
                write_pixel_rgba(dst, dp, dbpp,
                    (uint8_t)((dr8 * sr8) / 255), (uint8_t)((dg8 * sg8) / 255),
                    (uint8_t)((db8 * sb8) / 255), da8);
            } else if (bm == SDL_BLENDMODE_ADD) {
                uint8_t dr8, dg8, db8, da8; uint32_t draw;
                read_pixel_rgba(dst, dp, dbpp, &dr8, &dg8, &db8, &da8, &draw);
                int rr = dr8 + (sr8 * eff_a) / 255; if (rr > 255) rr = 255;
                int gg = dg8 + (sg8 * eff_a) / 255; if (gg > 255) gg = 255;
                int bb = db8 + (sb8 * eff_a) / 255; if (bb > 255) bb = 255;
                write_pixel_rgba(dst, dp, dbpp, (uint8_t)rr, (uint8_t)gg, (uint8_t)bb, da8);
            } else if (use_blend && eff_a < 255) {
                if (eff_a == 0) continue;
                uint8_t dr8, dg8, db8, da8; uint32_t draw;
                read_pixel_rgba(dst, dp, dbpp, &dr8, &dg8, &db8, &da8, &draw);
                int inv = 255 - eff_a;
                write_pixel_rgba(dst, dp, dbpp,
                    (uint8_t)((sr8 * eff_a + dr8 * inv) / 255),
                    (uint8_t)((sg8 * eff_a + dg8 * inv) / 255),
                    (uint8_t)((sb8 * eff_a + db8 * inv) / 255),
                    (uint8_t)(eff_a + (da8 * inv) / 255));
            } else {
                write_pixel_rgba(dst, dp, dbpp, sr8, sg8, sb8, (uint8_t)eff_a);
            }
        }
    }
    return 0;
}

int SDL_BlitScaled(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
    if (!src || !dst || !src->pixels || !dst->pixels) return -1;
    int sx = sr ? sr->x : 0, sy = sr ? sr->y : 0;
    int sw = sr ? sr->w : src->w, sh = sr ? sr->h : src->h;
    int dx = dr ? dr->x : 0, dy = dr ? dr->y : 0;
    int dw = dr ? dr->w : dst->w, dh = dr ? dr->h : dst->h;
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return 0;
    int sbpp = src->format->BytesPerPixel, dbpp = dst->format->BytesPerPixel;
    const uint8_t *sbase = (const uint8_t *)src->pixels;
    uint8_t *dbase = (uint8_t *)dst->pixels;
    for (int y = 0; y < dh; y++) {
        int ty = dy + y;
        if (ty < 0 || ty >= dst->h) continue;
        int syi = sy + (y * sh) / dh;
        if (syi < 0) syi = 0; else if (syi >= src->h) syi = src->h - 1;
        for (int x = 0; x < dw; x++) {
            int tx = dx + x;
            if (tx < 0 || tx >= dst->w) continue;
            int sxi = sx + (x * sw) / dw;
            if (sxi < 0) sxi = 0; else if (sxi >= src->w) sxi = src->w - 1;
            uint8_t r, g, b, a; uint32_t raw;
            read_pixel_rgba(src, sbase + syi * src->pitch + sxi * sbpp, sbpp, &r, &g, &b, &a, &raw);
            uint8_t *dp = dbase + ty * dst->pitch + tx * dbpp;
            if (dbpp == 1) dp[0] = (uint8_t)raw;
            else { dp[0] = r; dp[1] = g; dp[2] = b; if (dbpp == 4) dp[3] = a; }
        }
    }
    return 0;
}

SDL_Surface *SDL_ConvertSurface(SDL_Surface *src, const SDL_PixelFormat *fmt, Uint32 flags) {
    if (!src || !fmt) return NULL;
    SDL_Surface *dst = alloc_surface(src->w, src->h, fmt->BitsPerPixel, fmt->Rmask, fmt->Gmask, fmt->Bmask, fmt->Amask);
    if (!dst) return NULL;
    if (fmt->BitsPerPixel == 8 && fmt->palette && fmt->palette->colors)
        SDL_SetPaletteColors(dst->format->palette, fmt->palette->colors, 0, fmt->palette->ncolors);
    /* Preserve colorkey -> alpha=0 when converting indexed/RGB surface to RGBA32 (used by method_3_blit_mono!) */
    if (fmt->BitsPerPixel == 32 && src->has_colorkey) {
        int sbpp = src->format->BytesPerPixel;
        const uint8_t *sbase = (const uint8_t *)src->pixels;
        uint8_t *dbase = (uint8_t *)dst->pixels;
        uint32_t ck = src->colorkey;
        for (int y = 0; y < src->h; y++) {
            const uint8_t *sp = sbase + y * src->pitch;
            uint8_t *dp = dbase + y * dst->pitch;
            for (int x = 0; x < src->w; x++, sp += sbpp, dp += 4) {
                uint8_t r, g, b, a; uint32_t raw;
                read_pixel_rgba(src, sp, sbpp, &r, &g, &b, &a, &raw);
                int is_ck = (sbpp == 1) ? (raw == (ck & 0xFFu)) : ((raw & 0xFFFFFFu) == (ck & 0xFFFFFFu));
                write_pixel_rgba(dst, dp, 4, r, g, b, is_ck ? 0 : 255);
            }
        }
        (void)flags;
        return dst;
    }
    SDL_bool old_ck = src->has_colorkey;
    SDL_BlendMode old_bm = src->blend_mode;
    Uint8 old_am = src->alpha_mod;
    src->has_colorkey = SDL_FALSE;
    src->blend_mode = SDL_BLENDMODE_NONE;
    src->alpha_mod = 255;
    SDL_BlitSurface(src, NULL, dst, NULL);
    src->has_colorkey = old_ck;
    src->blend_mode = old_bm;
    src->alpha_mod = old_am;
    (void)flags;
    return dst;
}

SDL_Surface *SDL_ConvertSurfaceFormat(SDL_Surface *src, Uint32 pixel_format, Uint32 flags) {
    int depth = 32;
    Uint32 R = 0x000000FFu, G = 0x0000FF00u, B = 0x00FF0000u, A = 0xFF000000u;
    if (pixel_format == SDL_PIXELFORMAT_INDEX8) {
        depth = 8; R = G = B = A = 0;
    } else if (pixel_format == SDL_PIXELFORMAT_RGB24) {
        depth = 24; A = 0;
    } else if (pixel_format == SDL_PIXELFORMAT_ARGB8888) {
        depth = 32; R = 0x00FF0000u; G = 0x0000FF00u; B = 0x000000FFu; A = 0xFF000000u;
    }
    SDL_Surface *tmp = alloc_surface(1, 1, depth, R, G, B, A);
    if (!tmp) return NULL;
    SDL_Surface *res = SDL_ConvertSurface(src, tmp->format, flags);
    SDL_FreeSurface(tmp);
    return res;
}

/* ---------------- RWops & PIMG Loader ---------------- */
SDL_RWops *SDL_RWFromConstMem(const void *mem, int size) {
    if (!mem || size < 0) return NULL;
    SDL_RWops *rw = (SDL_RWops *)calloc(1, sizeof(SDL_RWops));
    if (!rw) return NULL;
    rw->mem = (const uint8_t *)mem;
    rw->size = (size_t)size;
    return rw;
}
SDL_RWops *SDL_RWFromMem(void *mem, int size) {
    SDL_RWops *rw = SDL_RWFromConstMem(mem, size);
    if (rw) rw->wmem = (uint8_t *)mem;
    return rw;
}
SDL_RWops *SDL_RWFromFile(const char *file, const char *mode) {
    if (!file || !mode) return NULL;
    FILE *fp = fopen(file, mode);
    if (!fp) return NULL;
    SDL_RWops *rw = (SDL_RWops *)calloc(1, sizeof(SDL_RWops));
    if (!rw) { fclose(fp); return NULL; }
    rw->fp = fp;
    rw->autoclose = 1;
    return rw;
}
size_t SDL_RWread(SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum) {
    if (!ctx || !ptr || size == 0 || maxnum == 0) return 0;
    if (ctx->fp) return fread(ptr, size, maxnum, ctx->fp);
    size_t avail = (ctx->pos < ctx->size) ? (ctx->size - ctx->pos) : 0;
    size_t n = avail / size;
    if (n > maxnum) n = maxnum;
    if (n > 0) { memcpy(ptr, ctx->mem + ctx->pos, n * size); ctx->pos += n * size; }
    return n;
}
size_t SDL_RWwrite(SDL_RWops *ctx, const void *ptr, size_t size, size_t num) {
    if (!ctx || !ptr || size == 0 || num == 0) return 0;
    if (ctx->fp) return fwrite(ptr, size, num, ctx->fp);
    if (!ctx->wmem) return 0;
    size_t avail = (ctx->pos < ctx->size) ? (ctx->size - ctx->pos) : 0;
    size_t n = avail / size;
    if (n > num) n = num;
    if (n > 0) { memcpy(ctx->wmem + ctx->pos, ptr, n * size); ctx->pos += n * size; }
    return n;
}
Sint64 SDL_RWtell(SDL_RWops *ctx) {
    if (!ctx) return -1;
    if (ctx->fp) return (Sint64)ftell(ctx->fp);
    return (Sint64)ctx->pos;
}
int SDL_RWclose(SDL_RWops *ctx) {
    if (!ctx) return 0;
    if (ctx->fp && ctx->autoclose) fclose(ctx->fp);
    free(ctx);
    return 0;
}

static SDL_Surface *load_pimg_bytes(const uint8_t *d, size_t sz) {
    if (!d || sz < 12 || memcmp(d, "PIMG", 4) != 0) return NULL;
    uint16_t w = (uint16_t)(d[4] | (d[5] << 8));
    uint16_t h = (uint16_t)(d[6] | (d[7] << 8));
    uint8_t  bpp = d[8];
    uint16_t ncolors = (uint16_t)(d[9] | (d[10] << 8));
    if (bpp == 8) {
        size_t pal_sz = (size_t)ncolors * 3u;
        size_t pix_sz = (size_t)w * (size_t)h;
        if (12u + pal_sz + pix_sz > sz) return NULL;
        SDL_Surface *s = alloc_surface_pal(w, h, 8, (int)ncolors, 0, 0, 0, 0);
        if (!s) return NULL;
        int lim = (int)ncolors < s->format->palette->ncolors ? (int)ncolors : s->format->palette->ncolors;
        for (int i = 0; i < lim; i++) {
            s->format->palette->colors[i].r = d[12 + i * 3 + 0];
            s->format->palette->colors[i].g = d[12 + i * 3 + 1];
            s->format->palette->colors[i].b = d[12 + i * 3 + 2];
            s->format->palette->colors[i].a = (i == 0) ? 0 : 255;
        }
        memcpy(s->pixels, d + 12 + pal_sz, pix_sz);
        return s;
    } else if (bpp == 32) {
        size_t pix_sz = (size_t)w * (size_t)h * 4u;
        if (12u + pix_sz > sz) return NULL;
        SDL_Surface *s = alloc_surface(w, h, 32, 0xFFu, 0xFF00u, 0xFF0000u, 0xFF000000u);
        if (!s) return NULL;
        memcpy(s->pixels, d + 12, pix_sz);
        return s;
    }
    return NULL;
}

SDL_Surface *IMG_Load_RW(SDL_RWops *src, int freesrc) {
    if (!src) return NULL;
    SDL_Surface *res = NULL;
    if (src->mem) {
        res = load_pimg_bytes(src->mem + src->pos, src->size - src->pos);
    }
    if (freesrc) SDL_RWclose(src);
    return res;
}

SDL_Surface *IMG_Load(const char *file) {
    if (!file) return NULL;
    int sz = 0;
    void *buf = pop_vfs_load_alloc(file, &sz);
    if (!buf) return NULL;
    SDL_Surface *s = load_pimg_bytes((const uint8_t *)buf, (size_t)sz);
    free(buf);
    return s;
}

int IMG_SavePNG(SDL_Surface *surface, const char *file) { (void)surface; (void)file; return -1; }
const char *IMG_GetError(void) { return "PIMG load error"; }

/* ---------------- Core SDL2 Functions ---------------- */
int  SDL_Init(Uint32 flags) { (void)flags; raw_prev = wup_buttons(); memset(pb_prev, 0, sizeof pb_prev); return 0; }
int  SDL_InitSubSystem(Uint32 flags) { (void)flags; return 0; }
void SDL_Quit(void) { SDL_CloseAudio(); wup_rumble(0); }
const char *SDL_GetError(void) { return ""; }

Uint32 SDL_GetTicks(void) { return (Uint32)((wup_us() - t0_us) / 1000u); }
void   SDL_Delay(Uint32 ms) {
    uint32_t end = SDL_GetTicks() + ms;
    do {
        if (wup_buttons() & WUP_HOME) wup_pop_quit(0);
        tick_timers();
        uint32_t now = SDL_GetTicks();
        if ((int32_t)(end - now) <= 0) break;
        uint32_t step = end - now;
        wup_sleep(step > 8 ? 8 : (int)step);
    } while (1);
}
Uint64 SDL_GetPerformanceCounter(void)   { return (Uint64)wup_us(); }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000ULL; }

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) {
    (void)title; (void)x; (void)y; (void)w; (void)h; (void)flags;
    return &g_win;
}
void   SDL_SetWindowTitle(SDL_Window *w, const char *t) { (void)w; (void)t; }
void   SDL_SetWindowIcon(SDL_Window *w, SDL_Surface *i) { (void)w; (void)i; }
Uint32 SDL_GetWindowFlags(SDL_Window *w) { return w ? w->flags : 0; }
void   SDL_GetWindowSize(SDL_Window *w, int *wi, int *he) { (void)w; if (wi) *wi = GFX_W; if (he) *he = GFX_H; }
int    SDL_SetWindowFullscreen(SDL_Window *w, Uint32 f) { (void)w; (void)f; return 0; }
void   SDL_GL_GetDrawableSize(SDL_Window *w, int *wi, int *he) { SDL_GetWindowSize(w, wi, he); }
int    SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *msg, SDL_Window *w) {
    (void)flags; (void)w;
    wup_pop_show_error(title, msg, NULL);
    return 0;
}
SDL_bool SDL_SetHint(const char *name, const char *value) { (void)name; (void)value; return SDL_TRUE; }
int SDL_ShowCursor(int toggle) { (void)toggle; return 0; }

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, Uint32 flags) {
    (void)w; (void)index; (void)flags;
    return &g_ren;
}
int  SDL_GetRendererInfo(SDL_Renderer *r, SDL_RendererInfo *info) {
    (void)r;
    if (!info) return -1;
    memset(info, 0, sizeof *info);
    info->name = "wup";
    info->flags = SDL_RENDERER_SOFTWARE;
    return 0;
}
int  SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h) { (void)r; if (w) *w = GFX_W; if (h) *h = GFX_H; return 0; }
int  SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h) { if (r) { r->log_w = w; r->log_h = h; } return 0; }
void SDL_RenderGetLogicalSize(SDL_Renderer *r, int *w, int *h) { if (w) *w = r ? r->log_w : 320; if (h) *h = r ? r->log_h : 200; }
int  SDL_RenderSetIntegerScale(SDL_Renderer *r, SDL_bool e) { (void)r; (void)e; return 0; }
void SDL_RenderGetScale(SDL_Renderer *r, float *sx, float *sy) { (void)r; if (sx) *sx = 1.0f; if (sy) *sy = 1.0f; }
void SDL_RenderGetViewport(SDL_Renderer *r, SDL_Rect *rect) {
    (void)r;
    if (rect) { rect->x = 0; rect->y = 0; rect->w = 320; rect->h = 200; }
}
int  SDL_SetRenderTarget(SDL_Renderer *r, SDL_Texture *t) { if (r) r->target = t; return 0; }
int  SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int  SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *sr, const SDL_Rect *dr) {
    (void)r; (void)sr; (void)dr;
    if (t) g_last_tex = t;
    return 0;
}
void SDL_RenderPresent(SDL_Renderer *r) {
    (void)r;
    if (g_last_tex) present_texture(g_last_tex);
}

SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 format, int access, int w, int h) {
    (void)r; (void)access;
    SDL_Texture *t = (SDL_Texture *)calloc(1, sizeof(SDL_Texture));
    if (!t) return NULL;
    t->w = w; t->h = h; t->format = format;
    t->bpp = (format == SDL_PIXELFORMAT_RGB24 || format == SDL_PIXELFORMAT_BGR24) ? 3 : 4;
    t->pitch = w * t->bpp;
    t->pixels = NULL; /* Zero-copy: points directly to surface->pixels in SDL_UpdateTexture (saves 192 KB!) */
    return t;
}

int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *rect, const void *pixels, int pitch) {
    (void)rect;
    if (!t || !pixels) return -1;
    t->pixels = (const uint8_t *)pixels;
    t->pitch = pitch;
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
const Uint8 *SDL_GetKeyboardState(int *numkeys) {
    poll_gamepad();
    if (numkeys) *numkeys = SDL_NUM_SCANCODES;
    return key_state;
}
const char *SDL_GetScancodeName(SDL_Scancode sc) { (void)sc; return "BTN"; }
Uint32 SDL_GetMouseState(int *x, int *y) { if (x) *x = 0; if (y) *y = 0; return 0; }
void SDL_StartTextInput(void) {}
void SDL_StopTextInput(void) {}
void SDL_SetTextInputRect(SDL_Rect *r) { (void)r; }

int SDL_NumJoysticks(void) { return 0; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return NULL; }
int SDL_JoystickRumble(SDL_Joystick *j, Uint16 lo, Uint16 hi, Uint32 dur) { (void)j; if (lo || hi) wup_pop_rumble((int)dur); return 0; }
SDL_bool SDL_IsGameController(int i) { (void)i; return SDL_FALSE; }
SDL_GameController *SDL_GameControllerOpen(int i) { (void)i; return NULL; }
void SDL_GameControllerClose(SDL_GameController *gc) { (void)gc; }
SDL_GameController *SDL_GameControllerFromInstanceID(SDL_JoystickID id) { (void)id; return NULL; }
int SDL_GameControllerAddMappingsFromFile(const char *f) { (void)f; return 0; }
int SDL_GameControllerRumble(SDL_GameController *gc, Uint16 lo, Uint16 hi, Uint32 dur) { (void)gc; if (lo || hi) wup_pop_rumble((int)dur); return 0; }
SDL_Haptic *SDL_HapticOpen(int i) { (void)i; return (SDL_Haptic *)1; }
int SDL_HapticRumbleInit(SDL_Haptic *h) { (void)h; return 0; }
int SDL_HapticRumblePlay(SDL_Haptic *h, float strength, Uint32 length) { (void)h; if (strength > 0.01f) wup_pop_rumble((int)length); return 0; }

/* ---------------- Audio & AudioCVT ---------------- */
int SDL_OpenAudio(SDL_AudioSpec *des, SDL_AudioSpec *obt) {
    if (!des) return -1;
    audio_cb = des->callback;
    audio_ud = des->userdata;
    des->freq = WUP_SYNTH_RATE;
    des->format = AUDIO_S16SYS;
    des->channels = 2;
    des->samples = WUP_SLICE_SRC;
    des->size = WUP_SLICE_SRC * 4;
    if (obt) *obt = *des;
    audio_sem = wup_sem_new(1, 1);
    audio_hw_open = (!audio_muted && wup_audio_open() == 0) ? 1 : 0;
    audio_paused = 1;
    audio_running = 1;
    audio_thr = wup_thread_start(audio_thread_fn, NULL, 16384, 1);
    return 0;
}
void SDL_CloseAudio(void) {
    if (audio_running) {
        audio_running = 0;
        if (audio_thr >= 0) { wup_thread_join(audio_thr, 1000); audio_thr = -1; }
    }
    if (audio_hw_open) { wup_audio_close(); audio_hw_open = 0; }
    if (audio_sem > 0) { wup_sem_free(audio_sem); audio_sem = -1; }
    audio_cb = NULL;
}
void SDL_PauseAudio(int pause_on) { audio_paused = pause_on; }
void SDL_LockAudio(void) {
    if (audio_sem <= 0) return;
    int me = wup_thread_self();
    if (audio_lock_owner == me) {
        audio_lock_depth++;
        return;
    }
    wup_sem_wait(audio_sem, -1);
    audio_lock_owner = me;
    audio_lock_depth = 1;
}
void SDL_UnlockAudio(void) {
    if (audio_sem <= 0) return;
    int me = wup_thread_self();
    if (audio_lock_owner != me) return;
    if (--audio_lock_depth <= 0) {
        audio_lock_depth = 0;
        audio_lock_owner = -2;
        wup_sem_signal(audio_sem);
    }
}
SDL_AudioStatus SDL_GetAudioStatus(void) {
    if (!audio_running) return SDL_AUDIO_STOPPED;
    return audio_paused ? SDL_AUDIO_PAUSED : SDL_AUDIO_PLAYING;
}

int SDL_BuildAudioCVT(SDL_AudioCVT *cvt, SDL_AudioFormat sf, Uint8 sc, int sr,
                      SDL_AudioFormat df, Uint8 dc, int dr) {
    if (!cvt || sr <= 0 || dr <= 0 || sc == 0 || dc == 0) return -1;
    memset(cvt, 0, sizeof *cvt);
    cvt->src_format = sf; cvt->dst_format = df;
    cvt->src_channels = sc; cvt->dst_channels = dc;
    cvt->src_rate = sr; cvt->dst_rate = dr;
    cvt->needed = (sf != df || sc != dc || sr != dr) ? 1 : 0;
    int sbytes = SDL_AUDIO_BITSIZE(sf) / 8;
    int dbytes = SDL_AUDIO_BITSIZE(df) / 8;
    int mult = ((dr + sr - 1) / sr + 1) * ((dc + sc - 1) / sc) * ((dbytes + sbytes - 1) / sbytes);
    if (mult < 1) mult = 1;
    cvt->len_mult = mult;
    cvt->rate_incr = (double)dr / (double)sr;
    cvt->len_ratio = ((double)dr * (double)dc * (double)dbytes) / ((double)sr * (double)sc * (double)sbytes);
    return cvt->needed;
}

int SDL_ConvertAudio(SDL_AudioCVT *cvt) {
    if (!cvt || !cvt->buf || cvt->len <= 0) return -1;
    if (!cvt->needed) { cvt->len_cvt = cvt->len; return 0; }

    int sb = SDL_AUDIO_BITSIZE(cvt->src_format) / 8;
    int sc = cvt->src_channels;
    int sframes = cvt->len / (sb * sc);
    int dframes = (int)(((int64_t)sframes * cvt->dst_rate) / cvt->src_rate);
    if (dframes < 1) dframes = 1;
    int db = SDL_AUDIO_BITSIZE(cvt->dst_format) / 8;
    int dc = cvt->dst_channels;
    int out_bytes = dframes * db * dc;

    uint8_t *tmp = (uint8_t *)malloc((size_t)out_bytes);
    if (!tmp) return -1;

    uint32_t step = (uint32_t)(((uint64_t)cvt->src_rate << 16) / (uint32_t)cvt->dst_rate);
    uint32_t ph = 0;
    for (int f = 0; f < dframes; f++) {
        int si = (int)(ph >> 16);
        if (si >= sframes) si = sframes - 1;
        int16_t sl = 0, sr = 0;
        if (cvt->src_format == AUDIO_U8) {
            sl = (int16_t)(((int)cvt->buf[si * sc] - 128) << 8);
            sr = (sc >= 2) ? (int16_t)(((int)cvt->buf[si * sc + 1] - 128) << 8) : sl;
        } else if (cvt->src_format == AUDIO_S8) {
            sl = (int16_t)((int)((int8_t)cvt->buf[si * sc]) << 8);
            sr = (sc >= 2) ? (int16_t)((int)((int8_t)cvt->buf[si * sc + 1]) << 8) : sl;
        } else {
            const int16_t *p16 = (const int16_t *)cvt->buf;
            sl = p16[si * sc];
            sr = (sc >= 2) ? p16[si * sc + 1] : sl;
        }
        if (db == 2) {
            int16_t *o16 = (int16_t *)tmp;
            if (dc == 2) { o16[f * 2] = sl; o16[f * 2 + 1] = sr; }
            else         { o16[f] = (int16_t)(((int32_t)sl + (int32_t)sr) >> 1); }
        } else {
            uint8_t u8 = (uint8_t)((sl >> 8) + 128);
            if (dc == 2) { tmp[f * 2] = u8; tmp[f * 2 + 1] = (uint8_t)((sr >> 8) + 128); }
            else         { tmp[f] = u8; }
        }
        ph += step;
    }
    memcpy(cvt->buf, tmp, (size_t)out_bytes);
    free(tmp);
    cvt->len_cvt = out_bytes;
    return 0;
}

/* ---------------- Entry Point ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    if (wup_fs_ok()) {
        lfs_mkdir(&fs_lfs, "/save");
        lfs_mkdir(&fs_lfs, save_dir);
    }

    char *argv[] = { "prince", NULL };
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        wup_pop_main(1, argv);
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    SDL_CloseAudio();
    return 0;
}
