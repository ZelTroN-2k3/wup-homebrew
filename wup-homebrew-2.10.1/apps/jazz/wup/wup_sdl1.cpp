/* wup_sdl1.cpp: Native libwup SDL 1.2 backend for Jazz Jackrabbit (OpenJazz) on Wii U GamePad.
 *  - Video: 320x200x8 paletted surface scaled via fast row-cached LUT to wup_screen8()
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3), 854x480 (full), 640x400 (2x)
 *  - Audio: dedicated 48 kHz stereo thread synthesizing 24 kHz stereo libxmp PSM music + 8-bit SFX
 *  - Input: D-Pad + Left Stick, B Jump/Swim, Y/ZR Fire, X/R Change Weapon, A Enter/Yes,
 *           L Pause, PLUS Menu/Escape/No, MINUS Aspect, Touchscreen tap, HOME clean exit. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_jazz.h"
#include "oj_except.h"
#include "SDL.h"

WUP_APP("Jazz Jackrabbit");

/* ---------------- Exception Stack ---------------- */
jmp_buf oj_jmp_stack[OJ_TRY_MAX];
int     oj_jmp_top = 0;
int     oj_last_err = 0;

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static char pak_path[192] = "";
static char save_dir[128] = "/save/jazz_jackrabbit";
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- Video 8-bit ---------------- */
static SDL_Surface *primary_scr = NULL;
static uint8_t *fb8 = NULL;
static uint32_t fb8_stride = 864;
static int scale_mode = 0; /* 0: 768x480, 1: 854x480, 2: 640x400 */
static int dst_x0 = 43, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint16_t lut_x[GFX_W];
static uint16_t lut_y[GFX_H];

static void rebuild_scale_lut(int sw, int sh) {
    if (sw <= 0) sw = 320;
    if (sh <= 0) sh = 200;
    if (scale_mode == 0) {
        dst_w = 768; dst_h = 480;
    } else if (scale_mode == 1) {
        dst_w = GFX_W; dst_h = GFX_H;
    } else {
        dst_w = 640; dst_h = 400;
    }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++) lut_x[x] = (uint16_t)((x * sw) / dst_w);
    for (int y = 0; y < dst_h; y++) lut_y[y] = (uint16_t)((y * sh) / dst_h);
    if (fb8) {
        memset(fb8, 0, fb8_stride * GFX_H);
        wup_present8(0, GFX_H);
    }
}

static void blit_primary(const SDL_Surface *s) {
    if (!fb8 || !s || !s->pixels) return;
    const uint8_t *src = (const uint8_t *)s->pixels;
    int sp = s->pitch;
    int prev_sy = -1;
    uint8_t *prev_row = NULL;
    for (int y = 0; y < dst_h; y++) {
        uint8_t *dst = fb8 + (dst_y0 + y) * fb8_stride + dst_x0;
        int sy = lut_y[y];
        if (sy == prev_sy && prev_row) {
            memcpy(dst, prev_row, (size_t)dst_w);
        } else {
            const uint8_t *srow = src + sy * sp;
            for (int x = 0; x < dst_w; x++) dst[x] = srow[lut_x[x]];
            prev_sy = sy;
            prev_row = dst;
        }
    }
    wup_present8(dst_y0, dst_h);
}

void wup_jazz_cycle_aspect(void) {
    scale_mode = (scale_mode + 1) % 3;
    if (primary_scr) {
        rebuild_scale_lut(primary_scr->w, primary_scr->h);
        blit_primary(primary_scr);
    }
}

/* ---------------- Rumble & Error UI ---------------- */
void wup_jazz_rumble(int ms) {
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

void wup_jazz_show_error(const char *title, const char *line1, const char *line2) {
    if (line1) { wup_log("[jazz] "); wup_log(line1); wup_log("\n"); }
    if (line2) { wup_log("[jazz] "); wup_log(line2); wup_log("\n"); }
    if (large_rest_taken) return;
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 38, 28), C24(8, 18, 16));
    gfx_rrect(62, 95, 730, 290, 18, RGB(14, 30, 22), 240);
    gfx_rrect_outline(62, 95, 730, 290, 18, 3, RGB(58, 220, 112));
    gfx_text_c(&font_title, 427, 152, title ? title : "JAZZ JACKRABBIT - ERREUR", RGB(110, 255, 130));
    if (line1) gfx_text_c(&font_body, 427, 212, line1, RGB(245, 250, 240));
    if (line2) gfx_text_c(&font_small, 427, 254, line2, RGB(150, 225, 255));
    char fb[64];
    snprintf(fb, sizeof fb, "Flash libre : %u Ko", (unsigned)(fs_size_kb() - fs_used_kb()));
    gfx_text_c(&font_small, 427, 296, fb, RGB(185, 215, 195));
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

void wup_jazz_quit(int code) {
    (void)code;
    wup_rumble(0);
    SDL_CloseAudio();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    exit(0);
}

void wup_jazz_fatal(const char *msg) {
    wup_jazz_show_error("JAZZ JACKRABBIT - ERREUR", msg, NULL);
    wup_jazz_quit(1);
}

static int locate_pak(void) {
    const char *appd = wup_app_dir();
    char cands[6][192];
    int n = 0;
    if (appd && appd[0]) {
        snprintf(cands[n++], 192, "%s/jazzsw.pak", appd);
        snprintf(cands[n++], 192, "%s/data/jazzsw.pak", appd);
    }
    snprintf(cands[n++], 192, "/apps/jazz_jackrabbit/jazzsw.pak");
    snprintf(cands[n++], 192, "/apps/jazz/jazzsw.pak");
    snprintf(cands[n++], 192, "/jazzsw.pak");
    for (int i = 0; i < n; i++) {
        if (fs_filesize(cands[i]) > 0) {
            snprintf(pak_path, sizeof pak_path, "%s", cands[i]);
            return 0;
        }
    }
    return -1;
}

const char *wup_jazz_pak_path(void) { return pak_path; }
const char *wup_jazz_savedir(void)  { return save_dir; }

/* ---------------- Input Event Queue ---------------- */
#define EVQ_MAX 64
static SDL_Event evq[EVQ_MAX];
static int evq_r = 0, evq_w = 0;
static unsigned raw_prev = 0;
static int touch_was = 0;

static void push_ev(const SDL_Event &e) {
    int nxt = (evq_w + 1) % EVQ_MAX;
    if (nxt == evq_r) return;
    evq[evq_w] = e;
    evq_w = nxt;
}

static void push_key(SDLKey k, int down) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.keysym.sym = k;
    e.key.keysym.unicode = (k < 128) ? (Uint16)k : 0;
    push_ev(e);
}

#define STICK_DZ 300
enum {
    JB_UP = 0, JB_DOWN, JB_LEFT, JB_RIGHT,
    JB_JUMP, JB_FIRE, JB_CHANGE, JB_ENTER, JB_ESC, JB_PAUSE,
    JB_COUNT
};
static const SDLKey jb_key[JB_COUNT] = {
    SDLK_UP,
    SDLK_DOWN,
    SDLK_LEFT,
    SDLK_RIGHT,
    SDLK_SPACE,   /* Jump / Swim */
    SDLK_LALT,    /* Fire */
    SDLK_RCTRL,   /* Change weapon */
    SDLK_RETURN,  /* Confirm / Enter */
    SDLK_ESCAPE,  /* Menu / Back */
    SDLK_p        /* Pause */
};
static uint8_t jb_prev[JB_COUNT];

static void poll_gamepad(void) {
    update_rumble();
    unsigned b = wup_buttons();
    unsigned pressed = b & ~raw_prev;
    raw_prev = b;

    if (pressed & WUP_HOME) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_QUIT;
        push_ev(e);
        return;
    }
    if (pressed & WUP_MINUS) {
        wup_jazz_cycle_aspect();
    }

    int sx = wup_stick(0, 0);
    int sy = wup_stick(0, 1); /* +Y is up */

    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    int touch_enter = (td && ty < (GFX_H * 3) / 4) ? 1 : 0;
    int touch_esc   = (td && ty >= (GFX_H * 3) / 4) ? 1 : 0;
    touch_was = td;

    uint8_t cur[JB_COUNT];
    cur[JB_UP]     = ((b & WUP_UP)    || sy >  STICK_DZ) ? 1 : 0;
    cur[JB_DOWN]   = ((b & WUP_DOWN)  || sy < -STICK_DZ) ? 1 : 0;
    cur[JB_LEFT]   = ((b & WUP_LEFT)  || sx < -STICK_DZ) ? 1 : 0;
    cur[JB_RIGHT]  = ((b & WUP_RIGHT) || sx >  STICK_DZ) ? 1 : 0;
    cur[JB_JUMP]   = (b & WUP_B) ? 1 : 0;
    cur[JB_FIRE]   = (b & (WUP_Y | WUP_ZR)) ? 1 : 0;
    cur[JB_CHANGE] = (b & (WUP_X | WUP_R)) ? 1 : 0;
    cur[JB_ENTER]  = ((b & WUP_A) || touch_enter) ? 1 : 0;
    cur[JB_ESC]    = ((b & WUP_PLUS) || touch_esc) ? 1 : 0;
    cur[JB_PAUSE]  = (b & (WUP_L | WUP_ZL)) ? 1 : 0;

    for (int i = 0; i < JB_COUNT; i++) {
        if (cur[i] != jb_prev[i]) {
            push_key(jb_key[i], cur[i]);
            if (i == JB_ENTER) push_key(SDLK_y, cur[i]);
            else if (i == JB_ESC) push_key(SDLK_n, cur[i]);
            jb_prev[i] = cur[i];
        }
    }
}

/* ---------------- Audio Thread (24 kHz stereo synth -> 48 kHz stereo output) ---------------- */
#define WUP_SYNTH_RATE 24000
#define WUP_SLICE_SRC  240   /* 10 ms @ 24 kHz stereo */
#define WUP_SLICE_OUT  480   /* 10 ms @ 48 kHz stereo */

static void (*audio_cb)(void *, Uint8 *, int) = NULL;
static void *audio_ud = NULL;
static volatile int audio_running = 0;
static volatile int audio_paused = 1;
static int audio_thr = -1;
static int audio_sem = -1;
static int audio_hw_open = 0;

static void audio_thread_fn(void *arg) {
    (void)arg;
    static int16_t raw_lr[WUP_SLICE_SRC * 2];
    static int16_t out_lr[WUP_SLICE_OUT * 2];
    int16_t prev_l = 0, prev_r = 0;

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
        audio_cb(audio_ud, (Uint8 *)raw_lr, WUP_SLICE_SRC * 4);
        if (audio_sem > 0) wup_sem_signal(audio_sem);

        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int16_t cl = raw_lr[2 * i], cr = raw_lr[2 * i + 1];
            int16_t ml = (int16_t)(((int32_t)prev_l + (int32_t)cl) >> 1);
            int16_t mr = (int16_t)(((int32_t)prev_r + (int32_t)cr) >> 1);
            out_lr[4 * i + 0] = ml;
            out_lr[4 * i + 1] = mr;
            out_lr[4 * i + 2] = cl;
            out_lr[4 * i + 3] = cr;
            prev_l = cl; prev_r = cr;
        }
        wup_audio_queue(out_lr, WUP_SLICE_OUT);
    }
}

/* ---------------- SDL 1.2 Implementation ---------------- */
static SDL_Surface *alloc_surface8(int w, int h, Uint32 flags) {
    SDL_Surface *s = (SDL_Surface *)calloc(1, sizeof(SDL_Surface));
    SDL_PixelFormat *f = (SDL_PixelFormat *)calloc(1, sizeof(SDL_PixelFormat));
    SDL_Palette *p = (SDL_Palette *)calloc(1, sizeof(SDL_Palette));
    SDL_Color *cols = (SDL_Color *)calloc(256, sizeof(SDL_Color));
    if (!s || !f || !p || !cols) {
        free(cols); free(p); free(f); free(s);
        return NULL;
    }
    p->ncolors = 256;
    p->colors = cols;
    f->palette = p;
    f->BitsPerPixel = 8;
    f->BytesPerPixel = 1;
    s->flags = flags;
    s->format = f;
    s->w = w; s->h = h;
    s->pitch = (Uint16)w;
    s->clip_rect.x = 0; s->clip_rect.y = 0;
    s->clip_rect.w = (Uint16)w; s->clip_rect.h = (Uint16)h;
    s->pixels = calloc((size_t)w * (size_t)h, 1);
    if (!s->pixels) {
        free(cols); free(p); free(f); free(s);
        return NULL;
    }
    return s;
}

extern "C" {

int SDL_Init(Uint32 flags) {
    (void)flags;
    raw_prev = wup_buttons();
    memset(jb_prev, 0, sizeof jb_prev);
    return 0;
}
int  SDL_InitSubSystem(Uint32 flags) { (void)flags; return 0; }
void SDL_QuitSubSystem(Uint32 flags) { (void)flags; }
void SDL_Quit(void) { SDL_CloseAudio(); wup_rumble(0); }
const char *SDL_GetError(void) { return ""; }

Uint32 SDL_GetTicks(void) { return (Uint32)((wup_us() - t0_us) / 1000u); }
void   SDL_Delay(Uint32 ms) { wup_sleep(ms ? (int)ms : 1); }

SDL_Surface *SDL_SetVideoMode(int width, int height, int bpp, Uint32 flags) {
    (void)bpp;
    if (!fb8) {
        fb8 = wup_screen8();
        fb8_stride = wup_stride8();
        if (!large_rest_taken) {
            wup_large_take_screen_rest();
            large_rest_taken = 1;
        }
        for (int i = 0; i < 256; i++) wup_palette(i, 0);
    }
    if (primary_scr) SDL_FreeSurface(primary_scr);
    primary_scr = alloc_surface8(width, height, flags | SDL_HWPALETTE | SDL_DOUBLEBUF);
    rebuild_scale_lut(width, height);
    return primary_scr;
}

SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    (void)depth; (void)R; (void)G; (void)B; (void)A;
    return alloc_surface8(w, h, flags);
}

void SDL_FreeSurface(SDL_Surface *s) {
    if (!s) return;
    if (s == primary_scr) primary_scr = NULL;
    if (s->format) {
        if (s->format->palette) {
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

int SDL_Flip(SDL_Surface *screen) {
    blit_primary(screen ? screen : primary_scr);
    return 0;
}

int SDL_SetPalette(SDL_Surface *s, int flags, SDL_Color *colors, int firstcolor, int ncolors) {
    if (!s || !colors) return 0;
    if (((flags & SDL_LOGPAL) || (s == primary_scr && (flags & SDL_PHYSPAL))) &&
        s->format && s->format->palette && s->format->palette->colors) {
        for (int i = 0; i < ncolors && firstcolor + i < 256; i++)
            s->format->palette->colors[firstcolor + i] = colors[i];
    }
    if ((flags & SDL_PHYSPAL) && (s == primary_scr || fb8)) {
        for (int i = 0; i < ncolors && firstcolor + i < 256; i++) {
            uint32_t rgb = ((uint32_t)colors[i].r << 16)
                         | ((uint32_t)colors[i].g << 8)
                         |  (uint32_t)colors[i].b;
            wup_palette(firstcolor + i, rgb);
        }
    }
    return 1;
}

int SDL_SetColors(SDL_Surface *s, SDL_Color *colors, int firstcolor, int ncolors) {
    return SDL_SetPalette(s, SDL_LOGPAL | SDL_PHYSPAL, colors, firstcolor, ncolors);
}

int SDL_SetColorKey(SDL_Surface *s, Uint32 flag, Uint32 key) {
    if (!s || !s->format) return -1;
    if (flag & SDL_SRCCOLORKEY) {
        s->flags |= SDL_SRCCOLORKEY;
        s->format->colorkey = key;
    } else {
        s->flags &= ~SDL_SRCCOLORKEY;
    }
    return 0;
}

void SDL_SetClipRect(SDL_Surface *s, const SDL_Rect *rect) {
    if (!s) return;
    if (!rect) {
        s->clip_rect.x = 0; s->clip_rect.y = 0;
        s->clip_rect.w = (Uint16)s->w; s->clip_rect.h = (Uint16)s->h;
        return;
    }
    int x0 = rect->x, y0 = rect->y;
    int x1 = x0 + rect->w, y1 = y0 + rect->h;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w; if (y1 > s->h) y1 = s->h;
    s->clip_rect.x = (Sint16)x0;
    s->clip_rect.y = (Sint16)y0;
    s->clip_rect.w = (x1 > x0) ? (Uint16)(x1 - x0) : 0;
    s->clip_rect.h = (y1 > y0) ? (Uint16)(y1 - y0) : 0;
}

int SDL_FillRect(SDL_Surface *dst, SDL_Rect *rect, Uint32 color) {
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
    uint8_t *p = (uint8_t *)dst->pixels;
    int w = x1 - x0;
    for (int y = y0; y < y1; y++) memset(p + y * dst->pitch + x0, (int)(color & 0xFF), (size_t)w);
    return 0;
}

int SDL_BlitSurface(SDL_Surface *src, SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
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
    if (sw <= 0 || sh <= 0) return 0;

    const uint8_t *sp = (const uint8_t *)src->pixels;
    uint8_t *dp = (uint8_t *)dst->pixels;
    if (src->flags & SDL_SRCCOLORKEY) {
        uint8_t ck = (uint8_t)(src->format->colorkey & 0xFF);
        for (int r = 0; r < sh; r++) {
            const uint8_t *srow = sp + (sy + r) * src->pitch + sx;
            uint8_t *drow = dp + (dy + r) * dst->pitch + dx;
            for (int c = 0; c < sw; c++) {
                uint8_t v = srow[c];
                if (v != ck) drow[c] = v;
            }
        }
    } else {
        for (int r = 0; r < sh; r++)
            memcpy(dp + (dy + r) * dst->pitch + dx, sp + (sy + r) * src->pitch + sx, (size_t)sw);
    }
    return 0;
}

int SDL_SoftStretch(SDL_Surface *src, SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr) {
    if (!src || !dst || !src->pixels || !dst->pixels) return -1;
    int sx = sr ? sr->x : 0, sy = sr ? sr->y : 0;
    int sw = sr ? sr->w : src->w, sh = sr ? sr->h : src->h;
    int dx = dr ? dr->x : 0, dy = dr ? dr->y : 0;
    int dw = dr ? dr->w : dst->w, dh = dr ? dr->h : dst->h;
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return 0;
    const uint8_t *sp = (const uint8_t *)src->pixels;
    uint8_t *dp = (uint8_t *)dst->pixels;
    for (int y = 0; y < dh; y++) {
        int ty = dy + y;
        if (ty < 0 || ty >= dst->h) continue;
        int syi = sy + (y * sh) / dh;
        if (syi < 0) syi = 0; else if (syi >= src->h) syi = src->h - 1;
        const uint8_t *srow = sp + syi * src->pitch;
        uint8_t *drow = dp + ty * dst->pitch;
        for (int x = 0; x < dw; x++) {
            int tx = dx + x;
            if (tx < 0 || tx >= dst->w) continue;
            int sxi = sx + (x * sw) / dw;
            if (sxi < 0) sxi = 0; else if (sxi >= src->w) sxi = src->w - 1;
            drow[tx] = srow[sxi];
        }
    }
    return 0;
}

Uint32 SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b) {
    if (!fmt || !fmt->palette || !fmt->palette->colors || fmt->palette->ncolors <= 0)
        return 0;
    int best = 0;
    int best_d = 0x7FFFFFFF;
    int n = fmt->palette->ncolors;
    const SDL_Color *pal = fmt->palette->colors;
    for (int i = 0; i < n; i++) {
        int dr = (int)pal[i].r - (int)r;
        int dg = (int)pal[i].g - (int)g;
        int db = (int)pal[i].b - (int)b;
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = i;
            if (d == 0) break;
        }
    }
    return (Uint32)best;
}

int SDL_SaveBMP(SDL_Surface *surface, const char *file) {
    (void)surface; (void)file;
    return -1;
}

SDL_Rect **SDL_ListModes(SDL_PixelFormat *fmt, Uint32 flags) {
    (void)fmt; (void)flags;
    return (SDL_Rect **)-1;
}
void SDL_WM_SetCaption(const char *t, const char *i) { (void)t; (void)i; }
void SDL_WM_SetIcon(SDL_Surface *ic, Uint8 *m) { (void)ic; (void)m; }
int  SDL_ShowCursor(int toggle) { (void)toggle; return 0; }
int  SDL_EnableUNICODE(int enable) { (void)enable; return 0; }

int SDL_PollEvent(SDL_Event *ev) {
    if (evq_r == evq_w) poll_gamepad();
    if (evq_r == evq_w) return 0;
    if (ev) *ev = evq[evq_r];
    evq_r = (evq_r + 1) % EVQ_MAX;
    return 1;
}
int SDL_PushEvent(SDL_Event *ev) { if (ev) push_ev(*ev); return 0; }

char *SDL_GetKeyName(SDLKey k) {
    switch (k) {
    case SDLK_UP:     return (char *)"UP";
    case SDLK_DOWN:   return (char *)"DOWN";
    case SDLK_LEFT:   return (char *)"LEFT";
    case SDLK_RIGHT:  return (char *)"RIGHT";
    case SDLK_SPACE:  return (char *)"B (JUMP)";
    case SDLK_LALT:   return (char *)"Y/ZR (FIRE)";
    case SDLK_RCTRL:  return (char *)"X/R (WEAP)";
    case SDLK_RETURN: return (char *)"A (ENTER)";
    case SDLK_ESCAPE: return (char *)"+ (MENU)";
    case SDLK_p:      return (char *)"L (PAUSE)";
    default:          return (char *)"KEY";
    }
}

int SDL_NumJoysticks(void) { return 0; }
SDL_Joystick *SDL_JoystickOpen(int i) { (void)i; return NULL; }
void SDL_JoystickClose(SDL_Joystick *j) { (void)j; }

int SDL_OpenAudio(SDL_AudioSpec *des, SDL_AudioSpec *obt) {
    if (!des) return -1;
    audio_cb = des->callback;
    audio_ud = des->userdata;
    if (obt) {
        *obt = *des;
        obt->freq = WUP_SYNTH_RATE;
        obt->format = AUDIO_S16SYS;
        obt->channels = 2;
        obt->samples = WUP_SLICE_SRC;
        obt->size = WUP_SLICE_SRC * 4;
    }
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
void SDL_PauseAudio(int pause_on) { audio_paused = pause_on; }
void SDL_LockAudio(void)   { if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
void SDL_UnlockAudio(void) { if (audio_sem > 0) wup_sem_signal(audio_sem); }
void SDL_MixAudio(Uint8 *dst, const Uint8 *src, Uint32 len, int volume) {
    int16_t *d = (int16_t *)dst;
    const int16_t *s = (const int16_t *)src;
    uint32_t n = len / 2;
    for (uint32_t i = 0; i < n; i++) {
        int32_t v = (int32_t)d[i] + (((int32_t)s[i] * volume) >> 7);
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        d[i] = (int16_t)v;
    }
}

} /* extern "C" */

/* ---------------- Entry Point ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    if (!wup_fs_ok()) {
        wup_jazz_show_error("JAZZ JACKRABBIT - ERREUR", "Filesystem LittleFS indisponible.", NULL);
        return 0;
    }

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, save_dir);

    if (locate_pak() != 0) {
        wup_jazz_show_error(
            "JAZZ JACKRABBIT - DONNEES MANQUANTES",
            "Fichier jazzsw.pak introuvable !",
            "Installez via + Store ou copiez jazzsw.pak dans /apps/jazz_jackrabbit/");
        return 0;
    }

    char *argv[] = { (char *)"openjazz", NULL };
    int rc = 0;
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        rc = openjazz_main(1, argv);
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    SDL_CloseAudio();
    if (rc < 0) {
        const char *err = wup_jazz_last_error();
        wup_jazz_show_error("JAZZ JACKRABBIT - ERREUR",
                            (err && err[0]) ? err : "Echec de l'initialisation d'OpenJazz.",
                            NULL);
    }
    return 0;
}
