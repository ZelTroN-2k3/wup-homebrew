/* wup_raptor.cpp: Native libwup backend for Raptor: Call of the Shadows (Shareware v1.2).
 *  - Video: Direct 8-bit paletted blit from 320x200 I_VideoBuffer to wup_screen8()
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3), 854x480 (full), 640x400 (2x).
 *  - Audio: Native 48 kHz stereo libwup audio thread calling Raptor's FX_Fill() (OPL2 + DMX 8-bit)
 *           at 16 kHz with exact 3x linear upsampling.
 *  - Controls: Stylus Touchscreen + GamePad Stick/D-Pad + Rumble!
 *      Touchscreen  : Direct 1:1 cursor/click in Menus/Hangar/Shop + Smooth Stylus Flight in game!
 *      Left Stick / D-Pad : Fly / Navigate menus
 *      ZR / A       : Primary Fire / Confirm (with rumble!)
 *      ZL / Y       : Fire Secondary Weapon
 *      L / B        : Switch Secondary Weapon (SPACE) / Menu Back
 *      R / X        : MegaBomb! (RSHIFT + big rumble!)
 *      PLUS (+)     : Pause / Menu (ESC)
 *      MINUS (-)    : Aspect Ratio (4:3 / Full / 2x)
 *      HOME         : Clean exit to Homebrew Menu. */
#define WUP_VFS_NO_MACROS
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_vfs.h"
#include "SDL.h"
#include "i_video.h"
#include "i_lastscr.h"

WUP_APP("Raptor");

extern int raptor_main(int argc, char *argv[]);
extern int do_game;
extern int g_drawcursor;
extern int playerx, playery;
extern void I_HandleKeyboardEvent(SDL_Event *ev);
extern void I_HandleMouseEvent(SDL_Event *ev);
extern void I_HandleJoystickEvent(SDL_Event *ev);
extern void PTR_MouseHandler(void);
extern void PTR_UpdateCursor(void);
extern void IPT_GetButtons(void);

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int rumble_active = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- Video State (i_video.h) ---------------- */
int window_width = 320;
int window_height = 200;
int fullscreen = 1;
int txt_fullscreen = 1;

static pixel_t video_buf_mem[SCREENWIDTH * SCREENHEIGHT] __attribute__((aligned(4)));
pixel_t *I_VideoBuffer = video_buf_mem;

static uint8_t *fb8 = NULL;
static int fb8_stride = 0;
static int aspect_mode = 0; /* 0 = 768x480 (4:3), 1 = 854x480 (full), 2 = 640x400 (2x) */
static uint16_t lut_x[GFX_W];
static int dst_x0 = 0, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint8_t row_buf[GFX_W + 4] __attribute__((aligned(4)));
static uint8_t cur_vga_pal[768];

static void rebuild_scale_lut(void) {
    if (aspect_mode == 0) { dst_w = 768; dst_h = 480; }
    else if (aspect_mode == 1) { dst_w = GFX_W; dst_h = GFX_H; }
    else { dst_w = 640; dst_h = 400; }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++)
        lut_x[x] = (uint16_t)((x * SCREENWIDTH) / dst_w);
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

extern "C" void wup_raptor_rumble(int ms) {
    uint32_t until = get_ticks_ms() + (uint32_t)ms;
    if (until > rumble_until_ms) rumble_until_ms = until;
    if (!rumble_active) { rumble_active = 1; wup_rumble(1); }
}

static void update_rumble(void) {
    if (rumble_active && (int32_t)(get_ticks_ms() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0; rumble_active = 0; wup_rumble(0);
    }
}

extern "C" int wup_raptor_is_muted(void) { return audio_muted; }

void I_InitGraphics(uint8_t *pal) {
    init_video_early();
    memset(video_buf_mem, 0, sizeof video_buf_mem);
    if (pal) I_SetPalette(pal, 0);
}

void I_ShutdownGraphics(void) {}
void I_LASTSCR(char *mem) { (void)mem; }
void VIDEO_LoadPrefs(void) { fullscreen = 1; txt_fullscreen = 1; }
void closewindow(void) {}
bool I_GetNeedResize(bool setonlypos) { (void)setonlypos; return false; }
void I_SetGrabMouseCallback(grabmouse_callback_t func) { (void)func; }
void I_LastScr(void) {}

void I_SetPalette(uint8_t *vgapal, int start) {
    if (!vgapal) return;
    /* Raptor VGA palette uses 6-bit 0..63 RGB values */
    for (int i = start; i < 256; i++) {
        uint8_t r6 = vgapal[i * 3 + 0] & 63;
        uint8_t g6 = vgapal[i * 3 + 1] & 63;
        uint8_t b6 = vgapal[i * 3 + 2] & 63;
        cur_vga_pal[i * 3 + 0] = r6;
        cur_vga_pal[i * 3 + 1] = g6;
        cur_vga_pal[i * 3 + 2] = b6;
        uint8_t r = (uint8_t)((r6 << 2) | (r6 >> 4));
        uint8_t g = (uint8_t)((g6 << 2) | (g6 >> 4));
        uint8_t b = (uint8_t)((b6 << 2) | (b6 >> 4));
        wup_palette(i, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b);
    }
}

void I_GetPalette(uint8_t *pal) {
    if (pal) memcpy(pal, cur_vga_pal, 768);
}

void I_FinishUpdate(void) {
    if (!fb8) return;
    const uint8_t *src = video_buf_mem;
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
            int sy = (y * SCREENHEIGHT) / dst_h;
            if (sy != last_sy) {
                const uint8_t *srow = src + sy * SCREENWIDTH;
                for (int x = 0; x < dst_w; x++) row_buf[x] = srow[lut_x[x]];
                last_sy = sy;
            }
            memcpy(fb8 + (dst_y0 + y) * fb8_stride + dst_x0, row_buf, (size_t)dst_w);
        }
    }
    wup_present8(dst_y0, dst_h);
    update_rumble();
}

/* ---------------- Mouse / Stylus & GamePad Input ---------------- */
static int mouse_x = 160, mouse_y = 100;
static int prev_touch_down = 0;
static unsigned prev_btn = 0;
static int prev_dir_x = 0, prev_dir_y = 0;
static int prev_touch_x = 0, prev_touch_y = 0;

void I_GetMousePos(int *x, int *y) {
    if (x) *x = mouse_x;
    if (y) *y = mouse_y;
}

void I_SetMousePos(int x, int y) {
    if (x < 0) x = 0; else if (x > 319) x = 319;
    if (y < 0) y = 0; else if (y > 199) y = 199;
    mouse_x = x; mouse_y = y;
}

static void post_kbd(int down, SDL_Scancode sc) {
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    ev.key.state = down ? 1 : 0;
    ev.key.keysym.scancode = sc;
    I_HandleKeyboardEvent(&ev);
}

static void post_mouse_btn(int down, Uint8 btn) {
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    ev.button.which = 0; /* normal mouse mode for reliable menu clicks */
    ev.button.button = btn;
    ev.button.state = down ? 1 : 0;
    ev.button.x = mouse_x;
    ev.button.y = mouse_y;
    I_HandleMouseEvent(&ev);
}

static void sync_kbd(unsigned cur, unsigned prev, unsigned mask, SDL_Scancode sc) {
    int n = (cur & mask) != 0, o = (prev & mask) != 0;
    if (n != o) post_kbd(n, sc);
}

void I_GetEvent(void) {
    unsigned b = wup_buttons();
    if (b & WUP_HOME) wup_raptor_quit(0);

    if ((b & WUP_MINUS) && !(prev_btn & WUP_MINUS)) {
        aspect_mode = (aspect_mode + 1) % 3;
        rebuild_scale_lut();
    }

    /* True ONLY during active flight (not in Main Menu, Store, Hangar, Ship Computer, or Pause!) */
    int in_flight = (do_game != 0 && g_drawcursor == 0);
    static int prev_in_flight = 0;
    if (in_flight != prev_in_flight) {
        /* Release any mode-dependent keys cleanly on Menu <-> Flight transitions */
        post_kbd(0, SDL_SCANCODE_LCTRL);
        post_kbd(0, SDL_SCANCODE_RETURN);
        post_kbd(0, SDL_SCANCODE_SPACE);
        post_kbd(0, SDL_SCANCODE_ESCAPE);
        prev_in_flight = in_flight;
    }

    /* Touchscreen: 1:1 cursor + click in ALL menus/Store/Hangar; smooth flight steering in-flight! */
    int tx = 0, ty = 0, tdown = wup_touch(&tx, &ty);
    int touch_dx = 0, touch_dy = 0;
    if (tdown) {
        int gx = ((tx - dst_x0) * SCREENWIDTH) / dst_w;
        int gy = ((ty - dst_y0) * SCREENHEIGHT) / dst_h;
        if (gx < 0) gx = 0; else if (gx > 319) gx = 319;
        if (gy < 0) gy = 0; else if (gy > 199) gy = 199;
        mouse_x = gx;
        mouse_y = gy;
        if (in_flight) {
            /* Steer Raptor smoothly toward stylus position */
            int dx = gx - (playerx + 16);
            int dy = gy - (playery + 16);
            if (dx > 8) touch_dx = 1; else if (dx < -8) touch_dx = -1;
            if (dy > 8) touch_dy = 1; else if (dy < -8) touch_dy = -1;
        }
    }
    int touch_click = (!in_flight && tdown);
    if (touch_click != prev_touch_down) {
        post_mouse_btn(touch_click, SDL_BUTTON_LEFT);
    }
    prev_touch_down = touch_click;

    /* Combined movement: D-Pad + Left Stick + Stylus flight */
    int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
    int dir_x = 0, dir_y = 0;
    if ((b & WUP_LEFT)  || lx < -240 || touch_dx < 0) dir_x = -1;
    if ((b & WUP_RIGHT) || lx >  240 || touch_dx > 0) dir_x =  1;
    if ((b & WUP_UP)    || ly >  240 || touch_dy < 0) dir_y = -1;
    if ((b & WUP_DOWN)  || ly < -240 || touch_dy > 0) dir_y =  1;

    if (dir_x != prev_dir_x) {
        if (prev_dir_x == -1) post_kbd(0, SDL_SCANCODE_LEFT);
        if (prev_dir_x ==  1) post_kbd(0, SDL_SCANCODE_RIGHT);
        if (dir_x == -1) post_kbd(1, SDL_SCANCODE_LEFT);
        if (dir_x ==  1) post_kbd(1, SDL_SCANCODE_RIGHT);
        prev_dir_x = dir_x;
    }
    if (dir_y != prev_dir_y) {
        if (prev_dir_y == -1) post_kbd(0, SDL_SCANCODE_UP);
        if (prev_dir_y ==  1) post_kbd(0, SDL_SCANCODE_DOWN);
        if (dir_y == -1) post_kbd(1, SDL_SCANCODE_UP);
        if (dir_y ==  1) post_kbd(1, SDL_SCANCODE_DOWN);
        prev_dir_y = dir_y;
    }
    prev_touch_x = touch_dx; prev_touch_y = touch_dy;

    /* Actions:
     *   ZR / A : Primary Fire (LCTRL) in-flight, Confirm (ENTER) in menus/Store/Hangar
     *   ZL / Y : Fire Special Weapon (LALT) in-flight / Cycle portrait in pilot menu
     *   L  / B : Switch Special Weapon (SPACE) in-flight, Back/Exit (ESC) in menus/Store/Hangar
     *   R  / X : MegaBomb (RSHIFT) + rumble!
     *   PLUS   : Menu / Pause (ESC) */
    int fire_now = ((b & (WUP_ZR | WUP_A)) != 0), fire_old = ((prev_btn & (WUP_ZR | WUP_A)) != 0);
    if (fire_now != fire_old) {
        if (in_flight) {
            post_kbd(fire_now, SDL_SCANCODE_LCTRL);
            if (fire_now) wup_raptor_rumble(25);
        } else {
            post_kbd(fire_now, SDL_SCANCODE_RETURN);
        }
    }

    sync_kbd(b, prev_btn, WUP_ZL | WUP_Y, SDL_SCANCODE_LALT);

    int lb_now = ((b & (WUP_L | WUP_B)) != 0), lb_old = ((prev_btn & (WUP_L | WUP_B)) != 0);
    if (lb_now != lb_old) {
        if (in_flight) post_kbd(lb_now, SDL_SCANCODE_SPACE);
        else           post_kbd(lb_now, SDL_SCANCODE_ESCAPE);
    }

    int mega_now = ((b & (WUP_R | WUP_X)) != 0), mega_old = ((prev_btn & (WUP_R | WUP_X)) != 0);
    if (mega_now != mega_old) {
        post_kbd(mega_now, SDL_SCANCODE_RSHIFT);
        if (mega_now && in_flight) wup_raptor_rumble(140);
    }

    sync_kbd(b, prev_btn, WUP_PLUS, SDL_SCANCODE_ESCAPE);

    prev_btn = b;
    update_rumble();

    PTR_MouseHandler();
    PTR_UpdateCursor();
    IPT_GetButtons();
}

/* ---------------- Audio Thread (16 kHz -> 3x 48 kHz Stereo) ---------------- */
#define WUP_AUDIO_RATE  16000
#define WUP_SLICE_SRC   160
#define WUP_SLICE_OUT   480

static SDL_AudioCallback audio_cb = NULL;
static void *audio_ud = NULL;
static int audio_thr = -1;
static int audio_sem = -1;
static volatile int audio_running = 0;
static volatile int audio_paused = 1;
static int audio_hw_open = 0;
static int16_t src16_buf[WUP_SLICE_SRC * 2];
static int16_t out48_buf[WUP_SLICE_OUT * 2];

static void audio_thread_fn(void *arg) {
    (void)arg;
    int16_t prev_l = 0, prev_r = 0;
    while (audio_running) {
        if (!audio_hw_open) { wup_thread_sleep(10); continue; }
        if (wup_audio_queued() > 1440 || wup_audio_room() < WUP_SLICE_OUT) {
            wup_thread_sleep(4);
            continue;
        }
        if (audio_paused || audio_muted || !audio_cb) {
            memset(out48_buf, 0, sizeof out48_buf);
            prev_l = prev_r = 0;
            wup_audio_queue(out48_buf, WUP_SLICE_OUT);
            continue;
        }
        if (audio_sem > 0) wup_sem_wait(audio_sem, -1);
        audio_cb(audio_ud, (Uint8 *)src16_buf, WUP_SLICE_SRC * 4);
        if (audio_sem > 0) wup_sem_signal(audio_sem);

        /* Exact 3x linear upsample 16 kHz -> 48 kHz stereo */
        int16_t *dst = out48_buf;
        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            int16_t cl = src16_buf[i * 2 + 0];
            int16_t cr = src16_buf[i * 2 + 1];
            *dst++ = (int16_t)((prev_l * 2 + cl) / 3);
            *dst++ = (int16_t)((prev_r * 2 + cr) / 3);
            *dst++ = (int16_t)((prev_l + cl * 2) / 3);
            *dst++ = (int16_t)((prev_r + cr * 2) / 3);
            *dst++ = cl;
            *dst++ = cr;
            prev_l = cl; prev_r = cr;
        }
        wup_audio_queue(out48_buf, WUP_SLICE_OUT);
    }
}

static void shutdown_audio_hw(void) {
    audio_running = 0;
    if (audio_thr >= 0) { wup_thread_join(audio_thr, 1000); audio_thr = -1; }
    if (audio_hw_open) { wup_audio_close(); audio_hw_open = 0; }
    audio_cb = NULL;
}

/* ---------------- SDL2 C Shim ---------------- */
extern "C" {

int SDL_Init(Uint32 flags) { (void)flags; init_video_early(); return 0; }
void SDL_Quit(void) { shutdown_audio_hw(); }
void SDL_QuitSubSystem(Uint32 flags) { if (flags & SDL_INIT_AUDIO) shutdown_audio_hw(); }
int SDL_SetHint(const char *n, const char *v) { (void)n; (void)v; return 1; }
Uint32 SDL_GetTicks(void) { return get_ticks_ms(); }
void SDL_Delay(Uint32 ms) { if (ms > 0) wup_sleep((int)ms); update_rumble(); }
void SDL_StartTextInput(void) {}
void SDL_StopTextInput(void) {}
int SDL_GetNumTouchFingers(Sint64 id) { (void)id; return 0; }

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *dev, int iscap, const SDL_AudioSpec *des, SDL_AudioSpec *obt, int allow) {
    (void)dev; (void)iscap; (void)allow;
    if (!des || !des->callback) return 0;
    audio_cb = des->callback;
    audio_ud = des->userdata;
    if (obt) {
        *obt = *des;
        obt->freq = WUP_AUDIO_RATE;
        obt->format = AUDIO_S16SYS;
        obt->channels = 2;
        obt->samples = WUP_SLICE_SRC;
        obt->size = WUP_SLICE_SRC * 4;
    }
    if (audio_sem <= 0) audio_sem = wup_sem_new(1, 1);
    if (!audio_hw_open && !audio_muted)
        audio_hw_open = (wup_audio_open() == 0) ? 1 : 0;
    audio_paused = 1;
    if (!audio_running) {
        audio_running = 1;
        audio_thr = wup_thread_start(audio_thread_fn, NULL, 16384, 1);
    }
    return 1;
}

void SDL_CloseAudio(void) { shutdown_audio_hw(); }
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int p) { (void)dev; audio_paused = p ? 1 : 0; }
void SDL_LockAudioDevice(SDL_AudioDeviceID dev) { (void)dev; if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
void SDL_UnlockAudioDevice(SDL_AudioDeviceID dev) { (void)dev; if (audio_sem > 0) wup_sem_signal(audio_sem); }

void SDL_MixAudioFormat(Uint8 *dst, const Uint8 *src, SDL_AudioFormat fmt, Uint32 len, int volume) {
    (void)fmt;
    if (!dst || !src || volume <= 0) return;
    if (volume > SDL_MIX_MAXVOLUME) volume = SDL_MIX_MAXVOLUME;
    int16_t *d = (int16_t *)dst;
    const int16_t *s = (const int16_t *)src;
    Uint32 n = len / 2;
    for (Uint32 i = 0; i < n; i++) {
        int32_t v = (int32_t)d[i] + (((int32_t)s[i] * volume) >> 7);
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        d[i] = (int16_t)v;
    }
}

int SDL_NumJoysticks(void) { return 0; }
int SDL_IsGameController(int idx) { (void)idx; return 0; }
SDL_GameController *SDL_GameControllerOpen(int idx) { (void)idx; return NULL; }
void SDL_GameControllerClose(SDL_GameController *gc) { (void)gc; }
int SDL_GameControllerGetAttached(SDL_GameController *gc) { (void)gc; return 0; }
Sint16 SDL_GameControllerGetAxis(SDL_GameController *gc, SDL_GameControllerAxis a) { (void)gc; (void)a; return 0; }
Uint8 SDL_GameControllerGetButton(SDL_GameController *gc, SDL_GameControllerButton b) { (void)gc; (void)b; return 0; }
int SDL_GameControllerRumble(SDL_GameController *gc, Uint16 lo, Uint16 hi, Uint32 ms) {
    (void)gc; (void)lo; (void)hi;
    if (ms > 0) wup_raptor_rumble((int)ms);
    return 0;
}

SDL_RWops *SDL_RWFromFile(const char *file, const char *mode) {
    FILE *fp = wup_fopen(file, mode);
    if (!fp) return NULL;
    SDL_RWops *rw = (SDL_RWops *)malloc(sizeof(SDL_RWops));
    if (!rw) { wup_fclose(fp); return NULL; }
    rw->fp = fp;
    return rw;
}
Sint64 SDL_RWsize(SDL_RWops *ctx) {
    if (!ctx || !ctx->fp) return -1;
    FILE *fp = (FILE *)ctx->fp;
    long cur = wup_ftell(fp);
    wup_fseek(fp, 0, SEEK_END);
    long end = wup_ftell(fp);
    wup_fseek(fp, cur, SEEK_SET);
    return (Sint64)end;
}
size_t SDL_RWread(SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum) {
    if (!ctx || !ctx->fp) return 0;
    return wup_fread(ptr, size, maxnum, (FILE *)ctx->fp);
}
size_t SDL_RWwrite(SDL_RWops *ctx, const void *ptr, size_t size, size_t num) {
    if (!ctx || !ctx->fp) return 0;
    return wup_fwrite(ptr, size, num, (FILE *)ctx->fp);
}
int SDL_RWclose(SDL_RWops *ctx) {
    if (!ctx) return 0;
    if (ctx->fp) wup_fclose((FILE *)ctx->fp);
    free(ctx);
    return 0;
}
char *SDL_GetPrefPath(const char *org, const char *app) {
    (void)org; (void)app;
    return strdup("/save/raptor/");
}

int SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *msg, void *win) {
    (void)flags; (void)win;
    wup_raptor_show_error(title ? title : "RAPTOR - ERREUR", msg ? msg : "Erreur inconnue", NULL);
    return 0;
}

void wup_raptor_show_error(const char *title, const char *line1, const char *line2) {
    wup_rumble(0);
    shutdown_audio_hw();
    if (!large_rest_taken) {
        wup_screen();
        gfx_fill(0, 0, GFX_W, GFX_H, RGB(14, 16, 24));
        gfx_rrect(70, 120, GFX_W - 140, 240, 18, RGB(24, 26, 38), 256);
        gfx_rrect_outline(70, 120, GFX_W - 140, 240, 18, 2, RGB(239, 68, 68));
        gfx_text_c(&font_title, GFX_W / 2, 178, title ? title : "RAPTOR", RGB(251, 146, 60));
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
    wup_log("[raptor] "); if (line1) wup_log(line1); wup_log("\n");
}

void wup_raptor_quit(int code) {
    (void)code;
    wup_rumble(0);
    shutdown_audio_hw();
    wup_vfs_shutdown();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    exit(0);
}

} /* extern "C" */

/* ---------------- Main Entry ---------------- */
int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/raptor");

    const char *dir = wup_app_dir();
    char local_pak[192];
    const char *cands[3] = { NULL, "/apps/raptor/raptor.pak", "/raptor.pak" };
    if (dir && dir[0]) {
        snprintf(local_pak, sizeof local_pak, "%s/raptor.pak", dir);
        cands[0] = local_pak;
    }
    int opened = 0;
    for (int i = 0; i < 3; i++) {
        if (cands[i] && fs_filesize(cands[i]) > 0 && wup_vfs_init(cands[i]) == 0) {
            opened = 1;
            break;
        }
    }
    if (!opened) {
        wup_raptor_show_error("RAPTOR - DONNEES MANQUANTES",
            "Fichier raptor.pak introuvable !",
            "Copiez raptor.pak dans /apps/raptor/ ou installez via + Store.");
        return 0;
    }

    /* Take 8-bit framebuffer + FB1 rest (+404 KB) BEFORE Raptor allocates VM_InitMemory! */
    init_video_early();

    char *argv[] = { (char *)"raptor", NULL };
    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        raptor_main(1, argv);
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    shutdown_audio_hw();
    wup_vfs_shutdown();
    return 0;
}
