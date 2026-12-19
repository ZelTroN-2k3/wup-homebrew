/* wup_sdl.cpp: Native libwup backend (SDL 1.2 + SDL_mixer shim) for Wolfenstein 3D on Wii U GamePad.
 *  - Video: 320x200 8-bit paletted surface blitted via precomputed LUT to wup_screen8() (854x480)
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3 tall), 854x480 (full), 640x400 (2x)
 *  - Memory: uses large = yes + wup_large_take_screen_rest() (~2.7 MB write-back heap)
 *  - Audio: dedicated 48 kHz thread mixing OPL2 AdLib music/SFX + 8 digitized channels with panning
 *  - Input: Wii U GamePad dual sticks, D-pad, ZR fire (+ rumble), A/Y/X open/confirm, B/PLUS menu,
 *           L/R weapon cycle, ZL sprint, touchscreen weapon hotbar & tap, HOME clean exit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "SDL.h"
#include "SDL_mixer.h"

WUP_APP("Wolfenstein 3D");

/* ---------------- Display / Surface ---------------- */
static SDL_Surface *primary_scr = NULL;
static SDL_PixelFormat vid_fmt;
static SDL_VideoInfo vid_info;
static uint8_t *fb8 = NULL;
static uint32_t fb8_stride = 864;

static int scale_mode = 0; /* 0: 768x480 (4:3), 1: 854x480 (full), 2: 640x400 (2x) */
static int dst_x0, dst_y0, dst_w, dst_h;
static uint16_t lut_x[GFX_W];
static uint16_t lut_y[GFX_H];
static uint32_t t0_us = 0;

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

static void blit_to_lcd8(const SDL_Surface *s) {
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

static SDL_Surface *alloc_surface(int w, int h, Uint32 flags) {
    SDL_Surface *s = (SDL_Surface *)calloc(1, sizeof(SDL_Surface));
    SDL_PixelFormat *f = (SDL_PixelFormat *)calloc(1, sizeof(SDL_PixelFormat));
    SDL_Palette *p = (SDL_Palette *)calloc(1, sizeof(SDL_Palette));
    SDL_Color *cols = (SDL_Color *)calloc(256, sizeof(SDL_Color));
    if (!s || !f || !p || !cols) {
        free(s); free(f); free(p); free(cols);
        return NULL;
    }
    p->ncolors = 256;
    p->colors = cols;
    f->palette = p;
    f->BitsPerPixel = 8;
    f->BytesPerPixel = 1;
    s->flags = flags;
    s->format = f;
    s->w = w;
    s->h = h;
    s->pitch = (Uint16)w;
    s->pixels = calloc((size_t)w * (size_t)h, 1);
    if (!s->pixels) {
        free(cols); free(p); free(f); free(s);
        return NULL;
    }
    return s;
}

/* ---------------- Rumble & Timing ---------------- */
static uint32_t rumble_until_ms = 0;

extern "C" void wup_wolf_rumble(int ms) {
    uint32_t now = SDL_GetTicks();
    uint32_t end = now + (uint32_t)ms;
    if (end > rumble_until_ms) rumble_until_ms = end;
    wup_rumble(1);
}

static void update_rumble(void) {
    if (rumble_until_ms && (int32_t)(SDL_GetTicks() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0;
        wup_rumble(0);
    }
}

/* ---------------- Input Event Queue ---------------- */
#define EVQ_MAX 64
static SDL_Event evq[EVQ_MAX];
static int evq_r = 0, evq_w = 0;
static unsigned prev_btns = 0;
static int stick_dir_prev[4] = { 0, 0, 0, 0 }; /* up, down, left, right for menu nav */
static int cur_weapon = 2; /* 1..4 */
static int touch_was = 0;
static SDLKey touch_held_key = SDLK_UNKNOWN;

static void push_ev(const SDL_Event &e) {
    int nxt = (evq_w + 1) % EVQ_MAX;
    if (nxt == evq_r) return;
    evq[evq_w] = e;
    evq_w = nxt;
}
static void push_key(SDLKey k, int down) {
    if (k == SDLK_UNKNOWN) return;
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.keysym.sym = k;
    e.key.keysym.unicode = (k < 128) ? (Uint16)k : 0;
    push_ev(e);
}

static void poll_gamepad(void) {
    update_rumble();
    unsigned b = wup_buttons();
    unsigned changed = b ^ prev_btns;
    unsigned pressed = b & changed;

    /* HOME -> clean exit back to Homebrew Menu */
    if (pressed & WUP_HOME) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_QUIT;
        push_ev(e);
    }
    /* MINUS -> cycle display aspect mode */
    if (pressed & WUP_MINUS) {
        scale_mode = (scale_mode + 1) % 3;
        if (primary_scr) {
            rebuild_scale_lut(primary_scr->w, primary_scr->h);
            blit_to_lcd8(primary_scr);
        }
    }
    /* L / R -> cycle weapons 1..4 (Knife / Pistol / Machine Gun / Chaingun) */
    if (pressed & WUP_L) {
        cur_weapon = (cur_weapon <= 1) ? 4 : cur_weapon - 1;
        SDLKey wk = (SDLKey)(SDLK_0 + cur_weapon);
        push_key(wk, 1); push_key(wk, 0);
    }
    if (pressed & WUP_R) {
        cur_weapon = (cur_weapon >= 4) ? 1 : cur_weapon + 1;
        SDLKey wk = (SDLKey)(SDLK_0 + cur_weapon);
        push_key(wk, 1); push_key(wk, 0);
    }

    static const struct { unsigned bit; SDLKey key; } bmap[] = {
        { WUP_UP,    SDLK_UP },
        { WUP_DOWN,  SDLK_DOWN },
        { WUP_LEFT,  SDLK_LEFT },
        { WUP_RIGHT, SDLK_RIGHT },
        { WUP_ZR,    SDLK_LCTRL },   /* Fire */
        { WUP_A,     SDLK_RETURN },  /* Menu Confirm + Y/N Yes */
        { WUP_Y,     SDLK_SPACE },   /* Open door / secret */
        { WUP_X,     SDLK_SPACE },   /* Open door / secret */
        { WUP_B,     SDLK_ESCAPE },  /* Back / Cancel */
        { WUP_PLUS,  SDLK_ESCAPE },  /* Pause / Menu */
        { WUP_ZL,    SDLK_LSHIFT },  /* Sprint */
    };
    for (unsigned i = 0; i < sizeof(bmap) / sizeof(bmap[0]); i++) {
        if (changed & bmap[i].bit) {
            int down = (b & bmap[i].bit) ? 1 : 0;
            push_key(bmap[i].key, down);
            /* Also emit 'y' on A press so Wolf3D Y/N dialogs work directly with A */
            if (bmap[i].bit == WUP_A) {
                push_key(SDLK_y, down);
                push_key(SDLK_SPACE, down);
            } else if (bmap[i].bit == WUP_B) {
                push_key(SDLK_n, down);
            }
        }
    }

    /* Left stick navigation is handled natively in ReadAnyControl (menus) and PollControls (dual-stick gameplay) */
    (void)stick_dir_prev;

    /* Touchscreen: bottom status bar selects weapons 1..4; tap play area = Space/Enter */
    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    if (td && !touch_was) {
        if (ty >= 390) {
            int w = 1 + (tx * 4) / GFX_W;
            if (w < 1) w = 1; if (w > 4) w = 4;
            cur_weapon = w;
            touch_held_key = (SDLKey)(SDLK_0 + w);
            push_key(touch_held_key, 1);
        } else {
            touch_held_key = SDLK_RETURN;
            push_key(SDLK_RETURN, 1);
            push_key(SDLK_SPACE, 1);
        }
    } else if (!td && touch_was) {
        if (touch_held_key == SDLK_RETURN) {
            push_key(SDLK_RETURN, 0);
            push_key(SDLK_SPACE, 0);
        } else if (touch_held_key != SDLK_UNKNOWN) {
            push_key(touch_held_key, 0);
        }
        touch_held_key = SDLK_UNKNOWN;
    }
    touch_was = td;
    prev_btns = b;
}

extern "C" void wup_wolf_get_sticks(int *lx, int *ly, int *rx, int *ry) {
    if (lx) *lx = wup_stick(0, 0);
    if (ly) *ly = wup_stick(0, 1);
    if (rx) *rx = wup_stick(1, 0);
    if (ry) *ry = wup_stick(1, 1);
}

/* ---------------- Embedded Shareware .WL1 Auto-Extractor & Error UI ---------------- */
static char resolved_datadir[128] = "";

typedef struct { const char *name; uint32_t off, comp, raw; } wl1_entry_t;
extern "C" const uint8_t wl1_blob[];
extern "C" const int wl1_count;
extern "C" const wl1_entry_t wl1_entries[];

static int large_rest_taken = 0;

extern "C" void wup_wolf_show_error(const char *msg) {
    if (msg && *msg) { wup_log("[wolf3d] ERROR: "); wup_log(msg); wup_log("\n"); }
    if (large_rest_taken) return; /* RGB565 unavailable after wup_large_take_screen_rest */
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(38, 14, 16), C24(16, 8, 10));
    gfx_rrect(92, 110, 670, 260, 18, RGB(24, 14, 16), 240);
    gfx_rrect_outline(92, 110, 670, 260, 18, 3, RGB(235, 68, 62));
    gfx_text_c(&font_title, 427, 168, "WOLFENSTEIN 3D - ERREUR", RGB(255, 110, 96));
    gfx_text_c(&font_body, 427, 232, (msg && *msg) ? msg : "Erreur inconnue", RGB(255, 240, 220));
    char fb[64];
    snprintf(fb, sizeof fb, "Flash libre : %u Ko", (unsigned)(fs_size_kb() - fs_used_kb()));
    gfx_text_c(&font_small, 427, 276, fb, RGB(200, 185, 180));
    gfx_text_c(&font_body, 427, 336, "Appuyez sur [A] ou [HOME] pour revenir au menu", RGB(255, 224, 110));
    gfx_present_all();
    unsigned prev = wup_buttons();
    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev; prev = b;
        if (pr & (WUP_A | WUP_B | WUP_HOME)) break;
        wup_sleep(16);
    }
}

extern "C" int wup_wolf_ensure_data(void) {
    if (!wup_fs_ok()) {
        wup_wolf_show_error("Filesystem LittleFS indisponible.");
        return -1;
    }
    const char *appd = wup_app_dir();
    char dir[128];
    snprintf(dir, sizeof dir, "%s", (appd && appd[0]) ? appd : "/apps/wolfenstein_3d");

    /* Check if all 8 .wl1 files are already present with exact size */
    int missing = 0;
    for (int i = 0; i < wl1_count; i++) {
        char path[160];
        snprintf(path, sizeof path, "%s/%s", dir, wl1_entries[i].name);
        if (fs_filesize(path) != (int)wl1_entries[i].raw) missing++;
    }
    if (missing == 0) {
        snprintf(resolved_datadir, sizeof resolved_datadir, "%s/", dir);
        return 0;
    }

    /* Ensure target directory exists */
    lfs_mkdir(&fs_lfs, "/apps");
    lfs_mkdir(&fs_lfs, dir);

    wup_screen();
    for (int i = 0; i < wl1_count; i++) {
        const wl1_entry_t *e = &wl1_entries[i];
        char path[160], sub[64];
        snprintf(path, sizeof path, "%s/%s", dir, e->name);

        gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(24, 28, 42), C24(12, 14, 24));
        gfx_rrect(127, 130, 600, 220, 18, RGB(20, 24, 38), 240);
        gfx_rrect_outline(127, 130, 600, 220, 18, 3, RGB(215, 58, 52));
        gfx_text_c(&font_title, 427, 184, "WOLFENSTEIN 3D", RGB(255, 214, 64));
        gfx_text_c(&font_body, 427, 222, "Premier lancement : extraction Shareware (.WL1)", RGB(225, 232, 245));
        snprintf(sub, sizeof sub, "%s  (%d / %d)", e->name, i + 1, wl1_count);
        gfx_text_c(&font_small, 427, 256, sub, RGB(150, 215, 255));
        gfx_rrect(177, 282, 500, 24, 8, RGB(34, 42, 64), 256);
        int pw = ((i + 1) * 492) / wl1_count;
        gfx_rrect(181, 286, pw, 16, 6, RGB(225, 62, 56), 256);
        gfx_present_all();

        if (fs_filesize(path) == (int)e->raw) continue;

        uint8_t *buf = (uint8_t *)malloc(e->raw);
        if (!buf) {
            wup_wolf_show_error("Memoire insuffisante pendant l'extraction .WL1");
            return -2;
        }
        unsigned out_len = e->raw;
        int ir = wup_inflate(buf, &out_len, wl1_blob + e->off, e->comp);
        if (ir != 0 || out_len != e->raw) {
            free(buf);
            wup_wolf_show_error("Erreur de decompression des donnees .WL1");
            return -3;
        }
        int wr = fs_write(path, buf, out_len);
        free(buf);
        if (wr != (int)out_len) {
            char em[96];
            snprintf(em, sizeof em, "Ecriture impossible (%s, err=%d)", e->name, wr);
            wup_wolf_show_error(em);
            return -4;
        }
    }

    snprintf(resolved_datadir, sizeof resolved_datadir, "%s/", dir);
    return 0;
}

/* ---------------- Data Directory Resolver ---------------- */
extern "C" const char *wup_wolf_datadir(void) {
    if (resolved_datadir[0]) return resolved_datadir;
    const char *appd = wup_app_dir();
    const char *cands[4] = {
        (appd && appd[0]) ? appd : "/apps/wolfenstein_3d",
        "/apps/wolfenstein_3d",
        "/apps/wolf3d",
        "/wolf3d"
    };
    for (int i = 0; i < 4; i++) {
        char test[160];
        snprintf(test, sizeof test, "%s/vswap.wl1", cands[i]);
        if (fs_filesize(test) > 0) {
            snprintf(resolved_datadir, sizeof resolved_datadir, "%s/", cands[i]);
            return resolved_datadir;
        }
        snprintf(test, sizeof test, "%s/VSWAP.WL1", cands[i]);
        if (fs_filesize(test) > 0) {
            snprintf(resolved_datadir, sizeof resolved_datadir, "%s/", cands[i]);
            return resolved_datadir;
        }
    }
    snprintf(resolved_datadir, sizeof resolved_datadir, "%s/", (appd && appd[0]) ? appd : "/apps/wolfenstein_3d");
    return resolved_datadir;
}

/* ---------------- Audio Mixer (48 kHz thread) ---------------- */
typedef struct {
    const Sint16 *samples;
    int len;
    int pos;
    int active;
    int tag;
    uint32_t start_tick;
    uint8_t left_vol;
    uint8_t right_vol;
} mix_chan_t;

static mix_chan_t chans[MIX_CHANNELS];
static void (*music_hook)(void *, Uint8 *, int) = NULL;
static void *music_arg = NULL;
static void (*chan_done_cb)(int) = NULL;
static int audio_rate = 12000;
static int audio_running = 0;
static int audio_thr = -1;
static int audio_sem = -1;
static int audio_muted = 0;
static uint32_t play_seq = 0;

static void audio_lock(void)   { if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
static void audio_unlock(void) { if (audio_sem > 0) wup_sem_signal(audio_sem); }

static void audio_thread_fn(void *arg) {
    (void)arg;
    /* Work in 10 ms slices: at 12 kHz -> 120 stereo frames -> 4x upsample to 480 stereo frames at 48 kHz */
    static int16_t raw_lr[240 * 2];   /* up to 240 stereo frames (24 kHz) */
    static int16_t out_lr[480 * 2];   /* 480 stereo frames at 48 kHz = 10 ms */
    int16_t prev_l = 0, prev_r = 0;

    while (audio_running) {
        if (wup_audio_queued() > 1440 || wup_audio_room() < 480) {
            wup_thread_sleep(4);
            continue;
        }
        int ratio = 48000 / audio_rate;
        if (ratio < 1) ratio = 1;
        if (ratio > 4) ratio = 4;
        int nsrc = 480 / ratio;
        if (nsrc > 240) nsrc = 240;

        memset(raw_lr, 0, (size_t)nsrc * 4);

        audio_lock();
        if (music_hook) {
            music_hook(music_arg, (Uint8 *)raw_lr, nsrc * 4);
        }
        for (int c = 0; c < MIX_CHANNELS; c++) {
            if (!chans[c].active || !chans[c].samples) continue;
            int lv = chans[c].left_vol, rv = chans[c].right_vol;
            for (int i = 0; i < nsrc; i++) {
                if (chans[c].pos >= chans[c].len) {
                    chans[c].active = 0;
                    if (chan_done_cb) chan_done_cb(c);
                    break;
                }
                int32_t s = chans[c].samples[chans[c].pos++];
                int32_t l = (int32_t)raw_lr[2 * i] + ((s * lv) >> 8);
                int32_t r = (int32_t)raw_lr[2 * i + 1] + ((s * rv) >> 8);
                if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
                if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
                raw_lr[2 * i] = (int16_t)l;
                raw_lr[2 * i + 1] = (int16_t)r;
            }
        }
        audio_unlock();

        /* Linear upsample to 48 kHz stereo */
        int o = 0;
        for (int i = 0; i < nsrc; i++) {
            int16_t cl = raw_lr[2 * i], cr = raw_lr[2 * i + 1];
            for (int k = 1; k <= ratio; k++) {
                int16_t ul = (int16_t)(prev_l + ((int32_t)(cl - prev_l) * k) / ratio);
                int16_t ur = (int16_t)(prev_r + ((int32_t)(cr - prev_r) * k) / ratio);
                out_lr[2 * o] = ul;
                out_lr[2 * o + 1] = ur;
                o++;
            }
            prev_l = cl; prev_r = cr;
        }
        wup_audio_queue(out_lr, o);
    }
}

/* ---------------- SDL API Implementation ---------------- */
extern "C" {

int SDL_Init(Uint32 flags) {
    (void)flags;
    t0_us = wup_us();
    prev_btns = wup_buttons();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    memset(&vid_fmt, 0, sizeof vid_fmt);
    vid_fmt.BitsPerPixel = 8;
    vid_fmt.BytesPerPixel = 1;
    vid_info.vfmt = &vid_fmt;
    return 0;
}

void SDL_Quit(void) {
    Mix_CloseAudio();
    wup_rumble(0);
}

const char *SDL_GetError(void) { return ""; }
const SDL_VideoInfo *SDL_GetVideoInfo(void) { return &vid_info; }

SDL_Surface *SDL_SetVideoMode(int width, int height, int bpp, Uint32 flags) {
    (void)bpp;
    if (!fb8) {
        fb8 = wup_screen8();
        fb8_stride = wup_stride8();
        wup_large_take_screen_rest();
        large_rest_taken = 1;
    }
    if (primary_scr) SDL_FreeSurface(primary_scr);
    primary_scr = alloc_surface(width, height, flags | SDL_DOUBLEBUF | SDL_HWPALETTE);
    rebuild_scale_lut(width, height);
    return primary_scr;
}

SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A) {
    (void)depth; (void)R; (void)G; (void)B; (void)A;
    return alloc_surface(w, h, flags);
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

int  SDL_LockSurface(SDL_Surface *s)   { (void)s; return 0; }
void SDL_UnlockSurface(SDL_Surface *s) { (void)s; }

int SDL_SetColors(SDL_Surface *s, SDL_Color *colors, int firstcolor, int ncolors) {
    if (!s || !colors) return 0;
    if (s->format && s->format->palette && s->format->palette->colors) {
        for (int i = 0; i < ncolors && firstcolor + i < 256; i++)
            s->format->palette->colors[firstcolor + i] = colors[i];
    }
    if (s == primary_scr) {
        for (int i = 0; i < ncolors && firstcolor + i < 256; i++) {
            uint32_t rgb = ((uint32_t)colors[i].r << 16) | ((uint32_t)colors[i].g << 8) | colors[i].b;
            wup_palette(firstcolor + i, rgb);
        }
    }
    return 1;
}

int SDL_SetPalette(SDL_Surface *s, int flags, SDL_Color *colors, int firstcolor, int ncolors) {
    (void)flags;
    return SDL_SetColors(s, colors, firstcolor, ncolors);
}

int SDL_BlitSurface(SDL_Surface *src, SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect) {
    if (!src || !dst || !src->pixels || !dst->pixels) return -1;
    int sx = srcrect ? srcrect->x : 0;
    int sy = srcrect ? srcrect->y : 0;
    int w  = srcrect ? srcrect->w : src->w;
    int h  = srcrect ? srcrect->h : src->h;
    int dx = dstrect ? dstrect->x : 0;
    int dy = dstrect ? dstrect->y : 0;

    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (sx < 0) { dx -= sx; w += sx; sx = 0; }
    if (sy < 0) { dy -= sy; h += sy; sy = 0; }
    if (sx + w > src->w) w = src->w - sx;
    if (sy + h > src->h) h = src->h - sy;
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (w <= 0 || h <= 0) return 0;

    const uint8_t *sp = (const uint8_t *)src->pixels + sy * src->pitch + sx;
    uint8_t *dp = (uint8_t *)dst->pixels + dy * dst->pitch + dx;
    for (int y = 0; y < h; y++) {
        memcpy(dp, sp, (size_t)w);
        sp += src->pitch;
        dp += dst->pitch;
    }
    return 0;
}

int SDL_FillRect(SDL_Surface *dst, SDL_Rect *dstrect, Uint32 color) {
    if (!dst || !dst->pixels) return -1;
    int x = dstrect ? dstrect->x : 0;
    int y = dstrect ? dstrect->y : 0;
    int w = dstrect ? dstrect->w : dst->w;
    int h = dstrect ? dstrect->h : dst->h;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > dst->w) w = dst->w - x;
    if (y + h > dst->h) h = dst->h - y;
    if (w <= 0 || h <= 0) return 0;
    uint8_t *dp = (uint8_t *)dst->pixels + y * dst->pitch + x;
    for (int r = 0; r < h; r++) {
        memset(dp, (int)(color & 0xFFu), (size_t)w);
        dp += dst->pitch;
    }
    return 0;
}

int SDL_Flip(SDL_Surface *s) {
    if (s == primary_scr) blit_to_lcd8(s);
    return 0;
}

Uint32 SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b) {
    (void)fmt; (void)r; (void)g; (void)b;
    return 0;
}

int SDL_SaveBMP(SDL_Surface *s, const char *file) { (void)s; (void)file; return -1; }
void SDL_WM_SetCaption(const char *t, const char *i) { (void)t; (void)i; }
int  SDL_WM_GrabInput(int mode) { (void)mode; return SDL_GRAB_OFF; }
int  SDL_ShowCursor(int toggle) { return toggle; }
void SDL_WarpMouse(Uint16 x, Uint16 y) { (void)x; (void)y; }
Uint8 SDL_GetMouseState(int *x, int *y) {
    if (x) *x = primary_scr ? primary_scr->w / 2 : 160;
    if (y) *y = primary_scr ? primary_scr->h / 2 : 100;
    return 0;
}
Uint8 SDL_EventState(Uint8 type, int state) { (void)type; return (Uint8)state; }

int SDL_PollEvent(SDL_Event *event) {
    if (evq_r == evq_w) poll_gamepad();
    if (evq_r == evq_w) return 0;
    if (event) *event = evq[evq_r];
    evq_r = (evq_r + 1) % EVQ_MAX;
    return 1;
}

int SDL_WaitEvent(SDL_Event *event) {
    while (!SDL_PollEvent(event)) wup_sleep(5);
    return 1;
}

SDLMod SDL_GetModState(void) { return KMOD_NONE; }

Uint32 SDL_GetTicks(void) {
    return (wup_us() - t0_us) / 1000u;
}

void SDL_Delay(Uint32 ms) {
    update_rumble();
    if (ms > 0) wup_sleep((int)ms);
}

int SDL_NumJoysticks(void) { return 0; }
SDL_Joystick *SDL_JoystickOpen(int index) { (void)index; return NULL; }
void SDL_JoystickClose(SDL_Joystick *joy) { (void)joy; }
void SDL_JoystickUpdate(void) {}
int SDL_JoystickNumButtons(SDL_Joystick *joy) { (void)joy; return 0; }
int SDL_JoystickNumHats(SDL_Joystick *joy) { (void)joy; return 0; }
Sint16 SDL_JoystickGetAxis(SDL_Joystick *joy, int axis) { (void)joy; (void)axis; return 0; }
Uint8 SDL_JoystickGetButton(SDL_Joystick *joy, int button) { (void)joy; (void)button; return 0; }
Uint8 SDL_JoystickGetHat(SDL_Joystick *joy, int hat) { (void)joy; (void)hat; return 0; }

SDL_RWops *SDL_RWFromMem(void *mem, int size) {
    SDL_RWops *rw = (SDL_RWops *)malloc(sizeof(SDL_RWops));
    if (rw) { rw->mem = mem; rw->size = size; }
    return rw;
}

/* ---------------- SDL_mixer API Implementation ---------------- */
int Mix_OpenAudio(int frequency, Uint16 format, int channels, int chunksize) {
    (void)format; (void)channels; (void)chunksize;
    audio_rate = (frequency > 0) ? frequency : 12000;
    memset(chans, 0, sizeof chans);
    for (int i = 0; i < MIX_CHANNELS; i++) {
        chans[i].left_vol = 255;
        chans[i].right_vol = 255;
    }
    if (audio_muted) return 0;
    if (wup_audio_open() != 0) return -1;
    audio_sem = wup_sem_new(1, 1);
    audio_running = 1;
    audio_thr = wup_thread_start(audio_thread_fn, NULL, 16 * 1024, 1);
    return 0;
}

void Mix_CloseAudio(void) {
    if (audio_running) {
        audio_running = 0;
        if (audio_thr >= 0) {
            if (wup_thread_join(audio_thr, 500) < 0) wup_thread_kill(audio_thr);
            audio_thr = -1;
        }
        if (audio_sem > 0) { wup_sem_free(audio_sem); audio_sem = -1; }
        wup_audio_close();
    }
}

const char *Mix_GetError(void) { return ""; }

int Mix_ReserveChannels(int num) { return num; }

int Mix_GroupChannels(int from, int to, int tag) {
    audio_lock();
    for (int i = from; i <= to && i < MIX_CHANNELS; i++)
        if (i >= 0) chans[i].tag = tag;
    audio_unlock();
    return to - from + 1;
}

int Mix_GroupAvailable(int tag) {
    audio_lock();
    int res = -1;
    for (int i = 0; i < MIX_CHANNELS; i++) {
        if (chans[i].tag == tag && !chans[i].active) { res = i; break; }
    }
    audio_unlock();
    return res;
}

int Mix_GroupOldest(int tag) {
    audio_lock();
    int res = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < MIX_CHANNELS; i++) {
        if (chans[i].tag == tag && chans[i].start_tick < oldest) {
            oldest = chans[i].start_tick;
            res = i;
        }
    }
    audio_unlock();
    return res >= 0 ? res : 0;
}

void Mix_ChannelFinished(void (*channel_finished)(int channel)) {
    audio_lock();
    chan_done_cb = channel_finished;
    audio_unlock();
}

Mix_Chunk *Mix_LoadWAV_RW(SDL_RWops *src, int freesrc) {
    if (!src || !src->mem || src->size <= 44) {
        if (freesrc && src) free(src);
        return NULL;
    }
    Mix_Chunk *c = (Mix_Chunk *)malloc(sizeof(Mix_Chunk));
    if (c) {
        c->samples = (const Sint16 *)((const uint8_t *)src->mem + 44);
        c->num_samples = (src->size - 44) / 2;
    }
    if (freesrc) free(src);
    return c;
}

void Mix_FreeChunk(Mix_Chunk *chunk) {
    if (!chunk) return;
    audio_lock();
    for (int i = 0; i < MIX_CHANNELS; i++) {
        if (chans[i].samples == chunk->samples) { chans[i].active = 0; chans[i].samples = NULL; }
    }
    audio_unlock();
    free(chunk);
}

int Mix_PlayChannel(int channel, Mix_Chunk *chunk, int loops) {
    (void)loops;
    if (!chunk || !chunk->samples || chunk->num_samples <= 0) return -1;
    audio_lock();
    if (channel < 0 || channel >= MIX_CHANNELS) {
        channel = 0;
        for (int i = 0; i < MIX_CHANNELS; i++) if (!chans[i].active) { channel = i; break; }
    }
    chans[channel].samples = chunk->samples;
    chans[channel].len = chunk->num_samples;
    chans[channel].pos = 0;
    chans[channel].active = 1;
    chans[channel].start_tick = ++play_seq;
    audio_unlock();
    return channel;
}

int Mix_HaltChannel(int channel) {
    audio_lock();
    if (channel < 0) {
        for (int i = 0; i < MIX_CHANNELS; i++) {
            if (chans[i].active) { chans[i].active = 0; if (chan_done_cb) chan_done_cb(i); }
        }
    } else if (channel < MIX_CHANNELS) {
        if (chans[channel].active) { chans[channel].active = 0; if (chan_done_cb) chan_done_cb(channel); }
    }
    audio_unlock();
    return 0;
}

int Mix_SetPanning(int channel, Uint8 left, Uint8 right) {
    if (channel < 0 || channel >= MIX_CHANNELS) return 0;
    audio_lock();
    chans[channel].left_vol = left;
    chans[channel].right_vol = right;
    audio_unlock();
    return 1;
}

void Mix_HookMusic(void (*mix_func)(void *udata, Uint8 *stream, int len), void *arg) {
    audio_lock();
    music_hook = mix_func;
    music_arg = arg;
    audio_unlock();
}

} /* extern "C" */
